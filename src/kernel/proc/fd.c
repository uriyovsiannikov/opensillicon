#include <stdint.h>

#include "kernel/errno.h"
#include "kernel/fd.h"
#include "kernel/heap.h"
#include "kernel/log.h"
#include "kernel/process.h"
#include "kernel/spinlock.h"
#include "kernel/terminal.h"
#include "kernel/tty.h"
#include "kernel/vfs.h"

static bool console_framebuffer_enabled;
static uint8_t fd_readiness_channel;

void
fd_readiness_wake(void)
{
	process_wake_channel(&fd_readiness_channel);
}

void *
fd_readiness_wait_channel(void)
{
	return &fd_readiness_channel;
}

void
fd_console_framebuffer_enable(bool enable)
{
	console_framebuffer_enabled = enable;
}

static int
console_write(void *context, uint64_t offset, const void *buffer,
	size_t length, size_t *write_length)
{
	(void)context;
	(void)offset;
	if (buffer == NULL && length != 0)
		return -EINVAL;
	if (write_length == NULL)
		return -EINVAL;
	if ((console_framebuffer_enabled && !tty_write(buffer, length)) ||
	    !serial_write(buffer, length))
		return -EIO;
	*write_length = length;
	return 0;
}

static int
console_read(void *context, uint64_t offset, void *buffer, size_t length,
	size_t *read_length)
{
	(void)context;
	(void)offset;
	return tty_read(buffer, length, read_length);
}

static bool
console_is_terminal(void *context)
{
	(void)context;
	return true;
}

static const struct fd_operations console_operations = {
	.read = console_read,
	.write = console_write,
	.is_terminal = console_is_terminal
};

static struct fd_object standard_input = {
	.operations = &console_operations,
	.offset_lock = SPINLOCK_INITIALIZER,
	.status_flags = 0,
	.references = UINT32_MAX,
	.immortal = true
};

static struct fd_object standard_output = {
	.operations = &console_operations,
	.offset_lock = SPINLOCK_INITIALIZER,
	.status_flags = 1,
	.references = UINT32_MAX,
	.immortal = true
};

static struct fd_object standard_error = {
	.operations = &console_operations,
	.offset_lock = SPINLOCK_INITIALIZER,
	.status_flags = 1,
	.references = UINT32_MAX,
	.immortal = true
};

struct fd_object *
fd_object_create(const struct fd_operations *operations, void *context)
{
	struct fd_object *object;

	if (operations == NULL)
		return NULL;
	object = kheap_alloc(sizeof(*object));
	if (object == NULL)
		return NULL;
	*object = (struct fd_object){
		.operations = operations,
		.context = context,
		.offset_lock = SPINLOCK_INITIALIZER,
		.references = 1
	};
	return object;
}

void
fd_object_get(struct fd_object *object)
{
	if (object == NULL || object->immortal)
		return;
	if (__atomic_add_fetch(&object->references, 1, __ATOMIC_RELAXED) == 0) {
		klog("panic: file reference count overflow\n");
		kernel_halt();
	}
}

void
fd_object_put(struct fd_object *object)
{
	if (object == NULL || object->immortal)
		return;
	void (*collect)(void) = object->operations->collect;
	uint32_t previous = __atomic_fetch_sub(&object->references, 1,
	    __ATOMIC_ACQ_REL);
	if (previous == 0) {
		klog("panic: file reference count underflow\n");
		kernel_halt();
	}
	if (previous != 1) {
		if (collect != NULL) collect();
		return;
	}
	if (object->operations->close != NULL)
		object->operations->close(object->context);
	if (!kheap_free(object)) {
		klog("panic: cannot release file object\n");
		kernel_halt();
	}
	if (collect != NULL) collect();
}

void
fd_table_init_empty(struct fd_table *table)
{
	unsigned int i;

	if (table == NULL)
		return;
	table->lock.held = 0;
	for (i = 0; i < FD_TABLE_CAPACITY; i++) {
		table->entries[i] = NULL;
		table->descriptor_flags[i] = 0;
	}
}

void
fd_table_init_standard(struct fd_table *table)
{
	if (table == NULL)
		return;
	fd_table_init_empty(table);
	table->entries[0] = &standard_input;
	table->entries[1] = &standard_output;
	table->entries[2] = &standard_error;
}

bool
fd_table_clone(struct fd_table *destination, const struct fd_table *source)
{
	unsigned int i;
	struct fd_table *mutable_source = (struct fd_table *)source;
	uint64_t flags;

	if (destination == NULL || source == NULL || destination == source)
		return false;
	fd_table_init_empty(destination);
	flags = spinlock_lock_irqsave(&mutable_source->lock);
	for (i = 0; i < FD_TABLE_CAPACITY; i++) {
		destination->entries[i] = source->entries[i];
		destination->descriptor_flags[i] = source->descriptor_flags[i];
		fd_object_get(destination->entries[i]);
	}
	spinlock_unlock_irqrestore(&mutable_source->lock, flags);
	return true;
}

void
fd_table_destroy(struct fd_table *table)
{
	unsigned int i;
	struct fd_object *detached[FD_TABLE_CAPACITY];
	uint64_t flags;

	if (table == NULL)
		return;
	flags = spinlock_lock_irqsave(&table->lock);
	for (i = 0; i < FD_TABLE_CAPACITY; i++) {
		detached[i] = table->entries[i];
		table->entries[i] = NULL;
		table->descriptor_flags[i] = 0;
	}
	spinlock_unlock_irqrestore(&table->lock, flags);
	for (i = 0; i < FD_TABLE_CAPACITY; i++)
		fd_object_put(detached[i]);
}

int
fd_find_free_descriptor(struct fd_table *table)
{
	unsigned int i;
	uint64_t flags;
	int result = -EMFILE;

	if (table == NULL)
		return -EINVAL;
	flags = spinlock_lock_irqsave(&table->lock);
	for (i = 0; i < FD_TABLE_CAPACITY; i++)
		if (table->entries[i] == NULL) { result = (int)i; break; }
	spinlock_unlock_irqrestore(&table->lock, flags);
	return result;
}

int
fd_install(struct fd_table *table, struct fd_object *object)
{
	return fd_install_flags(table, object, 0);
}

int
fd_install_flags(struct fd_table *table, struct fd_object *object, uint32_t descriptor_flags)
{
	unsigned int descriptor;
	if (descriptor_flags & ~OS_FD_CLOEXEC) return -EINVAL;
	if (object == NULL)
		return -EINVAL;
	if (table == NULL) return -EINVAL;
	uint64_t flags = spinlock_lock_irqsave(&table->lock);
	for (descriptor = 0; descriptor < FD_TABLE_CAPACITY; descriptor++)
		if (table->entries[descriptor] == NULL) break;
	if (descriptor == FD_TABLE_CAPACITY) {
		spinlock_unlock_irqrestore(&table->lock, flags);
		return -EMFILE;
	}
	table->entries[descriptor] = object;
	table->descriptor_flags[descriptor] = descriptor_flags;
	spinlock_unlock_irqrestore(&table->lock, flags);
	return (int)descriptor;
}

int
fd_install_pair(struct fd_table *table, struct fd_object *first,
	struct fd_object *second, int *first_descriptor,
	int *second_descriptor)
{
	unsigned int i;
	int first_slot = -1;
	int second_slot = -1;
	uint64_t flags;

	if (table == NULL || first == NULL || second == NULL || first == second ||
	    first_descriptor == NULL || second_descriptor == NULL)
		return -EINVAL;
	flags = spinlock_lock_irqsave(&table->lock);
	for (i = 0; i < FD_TABLE_CAPACITY; i++) {
		if (table->entries[i] != NULL)
			continue;
		if (first_slot < 0)
			first_slot = (int)i;
		else {
			second_slot = (int)i;
			break;
		}
	}
	if (second_slot < 0) {
		spinlock_unlock_irqrestore(&table->lock, flags);
		return -EMFILE;
	}
	table->entries[first_slot] = first;
	table->entries[second_slot] = second;
	table->descriptor_flags[first_slot] = 0;
	table->descriptor_flags[second_slot] = 0;
	*first_descriptor = first_slot;
	*second_descriptor = second_slot;
	spinlock_unlock_irqrestore(&table->lock, flags);
	return 0;
}

struct fd_object *
fd_object_acquire(struct fd_table *table, uint64_t descriptor)
{
	struct fd_object *object;
	uint64_t flags;
	if (table == NULL || descriptor >= FD_TABLE_CAPACITY) return NULL;
	flags = spinlock_lock_irqsave(&table->lock);
	object = table->entries[descriptor];
	fd_object_get(object);
	spinlock_unlock_irqrestore(&table->lock, flags);
	return object;
}

int
fd_get_descriptor_flags(struct fd_table *table, uint64_t descriptor,
	uint32_t *flags)
{
	uint64_t lock_flags;
	if (table == NULL || flags == NULL || descriptor >= FD_TABLE_CAPACITY)
		return -EBADF;
	lock_flags = spinlock_lock_irqsave(&table->lock);
	if (table->entries[descriptor] == NULL) {
		spinlock_unlock_irqrestore(&table->lock, lock_flags);
		return -EBADF;
	}
	*flags = table->descriptor_flags[descriptor];
	spinlock_unlock_irqrestore(&table->lock, lock_flags);
	return 0;
}

int
fd_set_descriptor_flags(struct fd_table *table, uint64_t descriptor,
	uint32_t flags)
{
	uint64_t lock_flags;
	if (table == NULL || descriptor >= FD_TABLE_CAPACITY)
		return -EBADF;
	if ((flags & ~OS_FD_CLOEXEC) != 0)
		return -EINVAL;
	lock_flags = spinlock_lock_irqsave(&table->lock);
	if (table->entries[descriptor] == NULL) {
		spinlock_unlock_irqrestore(&table->lock, lock_flags);
		return -EBADF;
	}
	table->descriptor_flags[descriptor] = flags;
	spinlock_unlock_irqrestore(&table->lock, lock_flags);
	return 0;
}

void
fd_table_close_on_exec(struct fd_table *table)
{
	unsigned int i;
	if (table == NULL)
		return;
	for (i = 0; i < FD_TABLE_CAPACITY; i++)
		if ((table->descriptor_flags[i] & OS_FD_CLOEXEC) != 0)
			(void)fd_close(table, i);
}

bool
fd_object_is_terminal(const struct fd_object *object)
{
	return object != NULL && object->operations != NULL &&
	    object->operations->is_terminal != NULL &&
	    object->operations->is_terminal(object->context);
}

bool
fd_object_is_console(const struct fd_object *object)
{
	return object != NULL && object->operations == &console_operations;
}

uint32_t
fd_object_poll(struct fd_object *object, uint32_t events)
{
	uint32_t ready = 0;
	if (object == NULL || object->operations == NULL)
		return 0;
	if (object->operations->poll != NULL)
		return object->operations->poll(object->context, events) & events;
	if ((events & FD_POLL_READ) != 0) {
		if (fd_object_is_terminal(object)) {
			if (terminal_input_available())
				ready |= FD_POLL_READ;
		} else if (object->operations->read != NULL ||
		    object->operations->readdir != NULL) {
			ready |= FD_POLL_READ;
		}
	}
	if ((events & FD_POLL_WRITE) != 0 &&
	    object->operations->write != NULL)
		ready |= FD_POLL_WRITE;
	return ready;
}

bool
fd_object_nonblocking(const struct fd_object *object)
{
	return object != NULL &&
	    (__atomic_load_n(&object->status_flags, __ATOMIC_RELAXED) & OS_O_NONBLOCK) != 0;
}

int
fd_close(struct fd_table *table, uint64_t descriptor)
{
	struct fd_object *object;
	uint64_t flags;

	if (table == NULL || descriptor >= FD_TABLE_CAPACITY)
		return -EBADF;
	flags = spinlock_lock_irqsave(&table->lock);
	if (table->entries[descriptor] == NULL) {
		spinlock_unlock_irqrestore(&table->lock, flags);
		return -EBADF;
	}
	object = table->entries[descriptor];
	table->entries[descriptor] = NULL;
	table->descriptor_flags[descriptor] = 0;
	spinlock_unlock_irqrestore(&table->lock, flags);
	fd_object_put(object);
	return 0;
}

int
fd_dup_from(struct fd_table *table, uint64_t source, uint64_t minimum,
	uint32_t flags)
{
	struct fd_object *object;
	unsigned int descriptor;
	uint64_t lock_flags;

	if (table == NULL || source >= FD_TABLE_CAPACITY)
		return -EBADF;
	if (minimum >= FD_TABLE_CAPACITY || (flags & ~OS_FD_CLOEXEC) != 0)
		return -EINVAL;
	lock_flags = spinlock_lock_irqsave(&table->lock);
	if (table->entries[source] == NULL) {
		spinlock_unlock_irqrestore(&table->lock, lock_flags);
		return -EBADF;
	}
	for (descriptor = minimum; descriptor < FD_TABLE_CAPACITY; descriptor++)
		if (table->entries[descriptor] == NULL)
			break;
	if (descriptor == FD_TABLE_CAPACITY) {
		spinlock_unlock_irqrestore(&table->lock, lock_flags);
		return -EMFILE;
	}
	object = table->entries[source];
	fd_object_get(object);
	table->entries[descriptor] = object;
	table->descriptor_flags[descriptor] = flags;
	spinlock_unlock_irqrestore(&table->lock, lock_flags);
	return (int)descriptor;
}

int
fd_dup_to(struct fd_table *table, uint64_t source, uint64_t destination,
	uint32_t flags)
{
	struct fd_object *source_object;
	struct fd_object *old_destination;
	uint64_t lock_flags;

	if (source == destination || (flags & ~OS_FD_CLOEXEC) != 0)
		return -EINVAL;
	if (table == NULL || source >= FD_TABLE_CAPACITY ||
	    destination >= FD_TABLE_CAPACITY)
		return -EBADF;
	lock_flags = spinlock_lock_irqsave(&table->lock);
	if (table->entries[source] == NULL) {
		spinlock_unlock_irqrestore(&table->lock, lock_flags);
		return -EBADF;
	}
	source_object = table->entries[source];
	fd_object_get(source_object);
	old_destination = table->entries[destination];
	table->entries[destination] = source_object;
	table->descriptor_flags[destination] = flags;
	spinlock_unlock_irqrestore(&table->lock, lock_flags);
	fd_object_put(old_destination);
	return (int)destination;
}

int
fd_object_read_to(struct fd_object *object, void *buffer, size_t length,
	size_t *read_length, bool (*copy)(void *, const void *, size_t),
	void *copy_context)
{
	uint64_t offset;
	uint64_t lock_flags = 0;
	size_t amount = 0;
	int error;

	if (object == NULL)
		return -EBADF;
	if (object->operations->read == NULL)
		return -9;
	if (read_length == NULL || (buffer == NULL && length != 0))
		return -EINVAL;
	bool positioned = object->operations->seek != NULL;
	if (positioned)
		lock_flags = spinlock_lock_irqsave(&object->offset_lock);
	offset = __atomic_load_n(&object->offset, __ATOMIC_RELAXED);
	error = object->operations->read(object->context, offset, buffer, length,
	    &amount);
	if (error != 0) {
		if (positioned)
			spinlock_unlock_irqrestore(&object->offset_lock, lock_flags);
		return error;
	}
	if (amount > length || offset > UINT64_MAX - amount) {
		if (positioned)
			spinlock_unlock_irqrestore(&object->offset_lock, lock_flags);
		return -EIO;
	}
	/* Positioned reads publish their cursor only after delivery succeeds.
	 * Stream callbacks may already have consumed bytes; their position is
	 * never rewound after a failed copy. The callback must not sleep. */
	if (amount != 0 && copy != NULL && !copy(copy_context, buffer, amount)) {
		if (positioned)
			spinlock_unlock_irqrestore(&object->offset_lock, lock_flags);
		return -EFAULT;
	}
	if (positioned)
		__atomic_store_n(&object->offset, offset + amount, __ATOMIC_RELAXED);
	else
		(void)__atomic_fetch_add(&object->offset, amount, __ATOMIC_RELAXED);
	*read_length = amount;
	if (positioned)
		spinlock_unlock_irqrestore(&object->offset_lock, lock_flags);
	return 0;
}

int
fd_object_read(struct fd_object *object, void *buffer, size_t length,
	size_t *read_length)
{
	return fd_object_read_to(object, buffer, length, read_length, NULL, NULL);
}

int
fd_read(struct fd_table *table, uint64_t descriptor, void *buffer,
	size_t length, size_t *read_length)
{
	struct fd_object *object = fd_object_acquire(table, descriptor);
	int error;
	if (object == NULL) return -EBADF;
	error = fd_object_read(object, buffer, length, read_length);
	fd_object_put(object);
	return error;
}

int
fd_object_write(struct fd_object *object, const void *buffer, size_t length,
	size_t *write_length)
{
	return fd_object_write_as(object, buffer, length, write_length, 0);
}

int
fd_object_write_as(struct fd_object *object, const void *buffer, size_t length,
	size_t *write_length, uint32_t uid)
{
	uint64_t offset;
	uint64_t lock_flags = 0;
	size_t amount = 0;
	int error;
	bool positioned;

	if (object == NULL)
		return -EBADF;
	if (object->operations->write == NULL)
		return -9;
	if (write_length == NULL || (buffer == NULL && length != 0))
		return -EINVAL;
	if (length != 0 && object->operations->prepare_write != NULL) {
		error = object->operations->prepare_write(object->context, uid);
		if (error != 0)
			return error;
	}
	positioned = object->operations->seek != NULL;
	if (positioned)
		lock_flags = spinlock_lock_irqsave(&object->offset_lock);
	/* Serialize append selection and the write through this shared open
	 * description, including writes through duplicated FDs. */
	if (length && (__atomic_load_n(&object->status_flags, __ATOMIC_RELAXED) &
	    OS_O_APPEND) && object->operations->stat != NULL) {
		struct fd_metadata metadata;
		error = object->operations->stat(object->context, &metadata);
		if (error) {
			if (positioned)
				spinlock_unlock_irqrestore(&object->offset_lock, lock_flags);
			return error;
		}
		if (metadata.type == VNODE_REGULAR)
			__atomic_store_n(&object->offset, metadata.size, __ATOMIC_RELAXED);
	}
	offset = __atomic_load_n(&object->offset, __ATOMIC_RELAXED);
	error = object->operations->write(object->context, offset, buffer, length,
	    &amount);
	if (error != 0) {
		if (positioned)
			spinlock_unlock_irqrestore(&object->offset_lock, lock_flags);
		return error;
	}
	if (amount > length || offset > UINT64_MAX - amount) {
		if (positioned)
			spinlock_unlock_irqrestore(&object->offset_lock, lock_flags);
		return -EIO;
	}
	if (positioned)
		__atomic_store_n(&object->offset, offset + amount, __ATOMIC_RELAXED);
	else
		(void)__atomic_fetch_add(&object->offset, amount, __ATOMIC_RELAXED);
	*write_length = amount;
	if (positioned)
		spinlock_unlock_irqrestore(&object->offset_lock, lock_flags);
	return 0;
}

int
fd_write_as(struct fd_table *table, uint64_t descriptor, const void *buffer,
	size_t length, size_t *write_length, uint32_t uid)
{
	struct fd_object *object = fd_object_acquire(table, descriptor);
	int error;
	if (object == NULL) return -EBADF;
	error = fd_object_write_as(object, buffer, length, write_length, uid);
	fd_object_put(object);
	return error;
}

int
fd_readdir(struct fd_table *table, uint64_t descriptor,
	struct vfs_dirent *entry)
{
	struct fd_object *object = fd_object_acquire(table, descriptor);
	uint64_t lock_flags = 0;
	int result;

	if (object == NULL)
		return -EBADF;
	if (object->operations->readdir == NULL) {
		fd_object_put(object);
		return -ENOTDIR;
	}
	if (entry == NULL) {
		fd_object_put(object);
		return -EINVAL;
	}
	bool positioned = object->operations->seek != NULL;
	if (positioned)
		lock_flags = spinlock_lock_irqsave(&object->offset_lock);
	result = object->operations->readdir(object->context,
	    __atomic_load_n(&object->offset, __ATOMIC_RELAXED),
	    entry);
	if (result > 0) {
		uint64_t offset = __atomic_load_n(&object->offset, __ATOMIC_RELAXED);
		if (offset == UINT64_MAX) {
			if (positioned)
				spinlock_unlock_irqrestore(&object->offset_lock, lock_flags);
			fd_object_put(object);
			return -EOVERFLOW;
		}
		if (positioned)
			__atomic_store_n(&object->offset, offset + 1, __ATOMIC_RELAXED);
		else
			(void)__atomic_fetch_add(&object->offset, 1, __ATOMIC_RELAXED);
	}
	if (positioned)
		spinlock_unlock_irqrestore(&object->offset_lock, lock_flags);
	fd_object_put(object);
	return result;
}

int
fd_object_seek(struct fd_object *object, int64_t offset, int whence,
	uint64_t *result)
{
	uint64_t new_offset;
	uint64_t lock_flags;
	int error;

	if (object == NULL)
		return -EBADF;
	if (result == NULL)
		return -EINVAL;
	if (object->operations->seek == NULL)
		return -ESPIPE;
	lock_flags = spinlock_lock_irqsave(&object->offset_lock);
	error = object->operations->seek(object->context,
	    __atomic_load_n(&object->offset, __ATOMIC_RELAXED),
	    offset, whence, &new_offset);
	if (error != 0) {
		spinlock_unlock_irqrestore(&object->offset_lock, lock_flags);
		return error;
	}
	__atomic_store_n(&object->offset, new_offset, __ATOMIC_RELAXED);
	*result = new_offset;
	spinlock_unlock_irqrestore(&object->offset_lock, lock_flags);
	return 0;
}

int
fd_seek(struct fd_table *table, uint64_t descriptor, int64_t offset,
	int whence, uint64_t *result)
{
	struct fd_object *object = fd_object_acquire(table, descriptor);
	int error;
	if (object == NULL) return -EBADF;
	error = fd_object_seek(object, offset, whence, result);
	fd_object_put(object);
	return error;
}

int
fd_object_stat(struct fd_object *object, struct fd_metadata *metadata)
{
	if (object == NULL)
		return -EBADF;
	if (metadata == NULL)
		return -EINVAL;
	if (object->operations->stat == NULL)
		return -EOPNOTSUPP;
	return object->operations->stat(object->context, metadata);
}

int
fd_object_chmod(struct fd_object *object, uint32_t mode)
{
	if (object == NULL)
		return -EBADF;
	if (object->operations->chmod == NULL)
		return -EOPNOTSUPP;
	return object->operations->chmod(object->context, mode);
}

int
fd_object_chown(struct fd_object *object, uint32_t uid, uint32_t gid)
{
	if (object == NULL)
		return -EBADF;
	if (object->operations->chown == NULL)
		return -EOPNOTSUPP;
	return object->operations->chown(object->context, uid, gid);
}

int
fd_object_lookup_at_as(struct fd_object *object, const char *path,
	uint32_t uid, uint32_t gid, struct vnode **result)
{
	if (result == NULL)
		return -EINVAL;
	*result = NULL;
	if (object == NULL)
		return -EBADF;
	if (object->operations->lookup_at == NULL)
		return -ENOTDIR;
	return object->operations->lookup_at(object->context, path, uid, gid, result);
}

uint64_t
fd_get_offset(const struct fd_table *table, uint64_t descriptor)
{
	struct fd_object *object = fd_object_acquire((struct fd_table *)table,
	    descriptor);
	if (object == NULL) return UINT64_MAX;
	uint64_t offset = fd_object_get_offset(object);
	fd_object_put(object);
	return offset;
}

bool
fd_set_offset(struct fd_table *table, uint64_t descriptor, uint64_t offset)
{
	struct fd_object *object = fd_object_acquire(table, descriptor);
	if (object == NULL) return false;
	bool result = fd_object_set_offset(object, offset);
	fd_object_put(object);
	return result;
}

uint64_t
fd_object_get_offset(struct fd_object *object)
{
	uint64_t offset, flags = 0;
	bool positioned;
	if (object == NULL)
		return UINT64_MAX;
	positioned = object->operations->seek != NULL;
	if (positioned)
		flags = spinlock_lock_irqsave(&object->offset_lock);
	offset = __atomic_load_n(&object->offset, __ATOMIC_RELAXED);
	if (positioned)
		spinlock_unlock_irqrestore(&object->offset_lock, flags);
	return offset;
}

bool
fd_object_set_offset(struct fd_object *object, uint64_t offset)
{
	uint64_t flags = 0;
	bool positioned;
	if (object == NULL)
		return false;
	positioned = object->operations->seek != NULL;
	if (positioned)
		flags = spinlock_lock_irqsave(&object->offset_lock);
	__atomic_store_n(&object->offset, offset, __ATOMIC_RELAXED);
	if (positioned)
		spinlock_unlock_irqrestore(&object->offset_lock, flags);
	return true;
}
