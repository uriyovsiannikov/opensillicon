#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "kernel/errno.h"
#include "kernel/heap.h"
#include "kernel/process.h"
#include "kernel/spinlock.h"
#include "kernel/unix_socket.h"
#include "kernel/vfs.h"
#include "abi/unix_socket.h"
#include "abi/socket.h"

/* X11, the session bus and ICE each consume endpoints for every client. */
#define UNIX_SOCKET_LIMIT 128U
#define UNIX_SOCKET_BACKLOG 8U
#define UNIX_RIGHTS_QUEUE_LIMIT 16U

struct unix_rights {
 struct unix_rights *next;
 size_t offset, count;
 struct fd_object *objects[OS_UNIX_RIGHTS_MAX];
};

struct unix_socket_state {
 struct fd_object *object;
 struct unix_rights *rights, *rights_tail;
 size_t rights_count;
	bool used;
	bool closed;
	bool listener;
	bool bound;
	bool connected;
	bool read_shutdown;
	bool write_shutdown;
	struct unix_socket_state *peer;
	struct vnode *bound_node;
	uint64_t owner_pid;
	uint64_t peer_pid;
	uint32_t owner_uid;
	uint32_t owner_gid;
	uint32_t peer_uid;
	uint32_t peer_gid;
	size_t send_capacity;
	size_t receive_capacity;
	uint8_t path[OS_UNIX_PATH_MAX];
	size_t path_length;
	uint8_t bytes[UNIX_SOCKET_BUFFER_SIZE];
	size_t head;
	size_t count;
	struct unix_socket_state *pending[UNIX_SOCKET_BACKLOG];
	size_t pending_head;
	size_t pending_count;
	uint8_t read_wait;
	uint8_t write_wait;
};

static struct unix_socket_state sockets[UNIX_SOCKET_LIMIT];
static const struct fd_operations socket_operations;
static size_t rights_record_count;
static unsigned int collector_state;
static struct spinlock socket_lock = SPINLOCK_INITIALIZER;

static uint64_t
state_guard_enter(void)
{
	return spinlock_lock_irqsave(&socket_lock);
}

static void
state_guard_leave(uint64_t flags)
{
	spinlock_unlock_irqrestore(&socket_lock, flags);
}

static struct unix_rights *
rights_detach(struct unix_socket_state *state)
{
 struct unix_rights *records = state->rights;
 state->rights = state->rights_tail = NULL;
 rights_record_count -= state->rights_count;
 state->rights_count = 0;
 return records;
}

static void
rights_release(struct unix_rights *records)
{
 while (records != NULL) {
  struct unix_rights *next = records->next;
  for (size_t i = 0; i < records->count; i++) {
   struct fd_object *object = records->objects[i];
   if (object != NULL) {
    __atomic_sub_fetch(&object->inflight_references, 1, __ATOMIC_RELAXED);
    fd_object_put(object);
   }
  }
  (void)kheap_free(records);
  records = next;
 }
}

static struct unix_socket_state *
socket_allocate(void)
{
	for (size_t i = 0; i < UNIX_SOCKET_LIMIT; i++) {
		if (!sockets[i].used) {
			sockets[i] = (struct unix_socket_state){
				.used = true,
				.send_capacity = UNIX_SOCKET_BUFFER_SIZE,
				.receive_capacity = UNIX_SOCKET_BUFFER_SIZE
			};
			return &sockets[i];
		}
	}
	return NULL;
}

static void
socket_release_if_closed(struct unix_socket_state *state)
{
	if (state == NULL || !state->closed)
		return;
	if (state->peer != NULL && !state->peer->closed)
		return;
	if (state->peer != NULL) {
		struct unix_socket_state *peer = state->peer;
		peer->peer = NULL;
		state->peer = NULL;
		if (peer->closed)
			*peer = (struct unix_socket_state){0};
	}
	*state = (struct unix_socket_state){0};
}

static struct unix_socket_state *
socket_state(const struct fd_object *object)
{
	if (object == NULL || object->operations != &socket_operations)
		return NULL;
	struct unix_socket_state *state = object->context;
	for (size_t i = 0; i < UNIX_SOCKET_LIMIT; i++)
		if (state == &sockets[i] && state->used)
			return state;
	return NULL;
}

static int
socket_receive(struct unix_socket_state *state, void *buffer, size_t length,
 struct fd_table *table, int32_t *descriptors, size_t capacity,
 uint32_t options, size_t *received, size_t *count, bool *truncated)
{
 struct unix_rights *record = NULL;
 struct fd_object *failed_installs[OS_UNIX_RIGHTS_MAX]; size_t failed_count = 0;
 *received = *count = 0;
 *truncated = false;
 if (length == 0) return 0;
 uint64_t guard = state_guard_enter();
 int error = 0;
 if (state->listener) error = -EOPNOTSUPP;
 else if (state->read_shutdown) { state_guard_leave(guard); return 0; }
 else if (state->peer == NULL) error = -ENOTCONN;
 else if (state->count == 0) {
  error = state->peer->closed || state->peer->write_shutdown ? 0 : -EAGAIN;
  state_guard_leave(guard); return error;
 }
 if (error != 0) { state_guard_leave(guard); return error; }
 size_t amount = state->count < length ? state->count : length;
 /* Stop at an ancillary boundary, so each receive delivers one FD batch
  * with the first byte it accompanies, never with preceding stream data. */
 if (state->rights != NULL) {
  if (state->rights->offset != 0) {
   if (amount > state->rights->offset) amount = state->rights->offset;
  } else {
   record = state->rights;
   if (record->next != NULL && amount > record->next->offset)
    amount = record->next->offset;
  }
 }
 size_t first = UNIX_SOCKET_BUFFER_SIZE - state->head;
 if (first > amount) first = amount;
 memcpy(buffer, state->bytes + state->head, first);
 memcpy((uint8_t *)buffer + first, state->bytes, amount - first);
 bool peek = (options & OS_UNIX_MSG_PEEK) != 0;
 if (record != NULL) {
  bool full = false;
  for (size_t i = 0; i < record->count; i++) {
   struct fd_object *file = record->objects[i];
   int fd = -EMFILE;
   if (table != NULL && *count < capacity && !full) {
    /* Keep queue ownership until after unlock. The installed reference is
     * separate, so another thread can close the new FD immediately without
     * freeing the object while this receive still updates its metadata. */
    fd_object_get(file);
    fd = fd_install_flags(table, file,
     options & OS_UNIX_MSG_CLOEXEC ? OS_FD_CLOEXEC : 0);
    if (fd < 0) failed_installs[failed_count++] = file;
    if (fd < 0) full = true;
   }
   if (fd >= 0) {
    descriptors[(*count)++] = fd;
   } else *truncated = true;
  }
 }
 if (!peek) {
  state->head = (state->head + amount) % UNIX_SOCKET_BUFFER_SIZE;
  state->count -= amount;
  if (record != NULL) {
   state->rights = record->next;
   record->next = NULL;
   if (state->rights == NULL) state->rights_tail = NULL;
   state->rights_count--;
   rights_record_count--;
  }
  for (struct unix_rights *next = state->rights; next != NULL; next = next->next)
   next->offset -= amount;
  process_wake_channel(&state->peer->write_wait);
  fd_readiness_wake();
 }
 *received = amount;
 state_guard_leave(guard);
 if (!peek) rights_release(record);
 for (size_t i = 0; i < failed_count; i++) fd_object_put(failed_installs[i]);
 return 0;
}

static int
socket_read(void *context, uint64_t offset, void *buffer, size_t length,
 size_t *read_length)
{
 (void)offset;
 if (read_length == NULL || (buffer == NULL && length != 0)) return -EINVAL;
 size_t count; bool truncated;
 return socket_receive(context, buffer, length, NULL, NULL, 0, 0,
  read_length, &count, &truncated);
}

static int
socket_send(struct unix_socket_state *state, const void *buffer, size_t length,
 struct fd_object **rights, size_t count, size_t *written)
{
 *written = 0;
 if (length == 0) return 0;
 if (count > OS_UNIX_RIGHTS_MAX) return -EMSGSIZE;
 struct unix_rights *record = count ? kheap_alloc(sizeof(*record)) : NULL;
 if (count && record == NULL) return -ENOMEM;
 if (record != NULL) *record = (struct unix_rights){ .count = count };
 uint64_t guard = state_guard_enter();
 int error = 0;
 struct unix_socket_state *peer = state->peer;
 if (state->listener) error = -EOPNOTSUPP;
 else if (peer == NULL) error = state->connected ? -EPIPE : -ENOTCONN;
 else if (state->write_shutdown || peer->closed || peer->read_shutdown) error = -EPIPE;
 size_t capacity = peer != NULL && state->send_capacity < peer->receive_capacity ?
  state->send_capacity : peer != NULL ? peer->receive_capacity : 0;
 if (!error && (peer->count >= capacity || peer->rights_count >= UNIX_RIGHTS_QUEUE_LIMIT)) error = -EAGAIN;
 if (error != 0) {
  state_guard_leave(guard);
  if (record) (void)kheap_free(record);
  return error;
 }
 size_t amount = capacity - peer->count;
 if (amount > length) amount = length;
 size_t tail = (peer->head + peer->count) % UNIX_SOCKET_BUFFER_SIZE;
 size_t first = UNIX_SOCKET_BUFFER_SIZE - tail;
 if (first > amount) first = amount;
 memcpy(peer->bytes + tail, buffer, first);
 memcpy(peer->bytes, (const uint8_t *)buffer + first, amount - first);
 if (record != NULL) {
  record->offset = peer->count;
  for (size_t i = 0; i < count; i++) {
   record->objects[i] = rights[i];
   __atomic_add_fetch(&rights[i]->inflight_references, 1, __ATOMIC_RELAXED);
   rights[i] = NULL;
  }
  if (peer->rights_tail) peer->rights_tail->next = record;
  else peer->rights = record;
  peer->rights_tail = record;
  peer->rights_count++;
  rights_record_count++;
 }
 peer->count += amount;
 *written = amount;
 process_wake_channel(&peer->read_wait);
 fd_readiness_wake();
 state_guard_leave(guard);
 return 0;
}

static int
socket_write(void *context, uint64_t offset, const void *buffer,
 size_t length, size_t *written)
{
 (void)offset;
 if (written == NULL || (buffer == NULL && length != 0)) return -EINVAL;
 return socket_send(context, buffer, length, NULL, 0, written);
}

int
unix_socket_send_message(struct fd_object *object, const void *buffer,
 size_t length, struct fd_object **rights, size_t count, size_t *written)
{
 struct unix_socket_state *state = socket_state(object);
 if (state == NULL) return -ENOTSOCK;
 return socket_send(state, buffer, length, rights, count, written);
}

int
unix_socket_receive_message(struct fd_object *object, void *buffer,
 size_t length, struct fd_table *table, int32_t *descriptors, size_t capacity,
 uint32_t options, size_t *received, size_t *count, bool *truncated)
{
 struct unix_socket_state *state = socket_state(object);
 if (state == NULL) return -ENOTSOCK;
 return socket_receive(state, buffer, length, table, descriptors, capacity,
  options, received, count, truncated);
}

static uint32_t
socket_poll(void *context, uint32_t events)
{
	struct unix_socket_state *state = context;
	uint32_t ready = 0;
	uint64_t flags = state_guard_enter();
	if (state->listener) {
		if ((events & FD_POLL_READ) != 0 && state->pending_count != 0)
			ready |= FD_POLL_READ;
	} else if (state->connected &&
	    (state->peer == NULL || state->peer->closed)) {
		if ((events & FD_POLL_READ) != 0 &&
		    (state->count != 0 || state->peer == NULL || state->peer->closed))
			ready |= FD_POLL_READ;
		if ((events & FD_POLL_HANGUP) != 0)
			ready |= FD_POLL_HANGUP;
	} else if (!state->connected) {
		/* Unconnected streams are neither readable nor writable. */
	} else {
		if ((events & FD_POLL_READ) != 0 &&
		    (state->read_shutdown || state->count != 0 ||
		    state->peer->write_shutdown))
			ready |= FD_POLL_READ;
		if ((events & FD_POLL_WRITE) != 0) {
			size_t capacity = state->send_capacity <
			    state->peer->receive_capacity ? state->send_capacity :
			    state->peer->receive_capacity;
			if (state->write_shutdown || state->peer->read_shutdown ||
			    (state->peer->count < capacity &&
			    state->peer->rights_count < UNIX_RIGHTS_QUEUE_LIMIT))
				ready |= FD_POLL_WRITE;
		}
		if ((events & FD_POLL_ERROR) != 0 &&
		    (state->write_shutdown || state->peer->read_shutdown))
			ready |= FD_POLL_ERROR;
	}
	state_guard_leave(flags);
	return ready;
}

static void
socket_close(void *context)
{
	struct unix_socket_state *state = context;
	/* An accept wrapper owns its queued socket only after FD installation. */
	if (state == NULL)
		return;
	uint64_t flags = state_guard_enter();
	state->closed = true;
	state->object = NULL;
	struct unix_rights *discard = rights_detach(state);
	state->bound = false;
	struct vnode *bound_node = state->bound_node;
	state->bound_node = NULL;
	if (state->peer != NULL) {
		process_wake_channel(&state->peer->read_wait);
		process_wake_channel(&state->peer->write_wait);
	}
	fd_readiness_wake();
	for (size_t i = 0; i < state->pending_count; i++) {
		struct unix_socket_state *pending = state->pending[
		    (state->pending_head + i) % UNIX_SOCKET_BACKLOG];
		if (pending != NULL) {
			pending->closed = true;
			struct unix_rights *records = rights_detach(pending);
			if (records != NULL) {
			 struct unix_rights *last = records;
			 while (last->next) last = last->next;
			 last->next = discard; discard = records;
			}
			socket_release_if_closed(pending);
		}
	}
	socket_release_if_closed(state);
	state_guard_leave(flags);
	vnode_put(bound_node);
	rights_release(discard);
}

static const struct fd_operations socket_operations = {
	.read = socket_read,
	.write = socket_write,
	.poll = socket_poll,
	.close = socket_close,
	.collect = unix_socket_collect_inflight
};

int
unix_socket_create(struct fd_table *table)
{
	struct os_credentials credentials;
	if (table == NULL)
		return -EINVAL;
	if (!process_current_credentials(&credentials))
		return -ESRCH;
	uint64_t flags = state_guard_enter();
	struct unix_socket_state *state = socket_allocate();
	if (state != NULL) {
		state->owner_pid = process_current_pid();
		state->owner_uid = credentials.effective_uid;
		state->owner_gid = credentials.effective_gid;
	}
	state_guard_leave(flags);
	if (state == NULL)
		return -ENOBUFS;
	struct fd_object *object = fd_object_create(&socket_operations, state);
	if (object == NULL) {
		flags = state_guard_enter();
		*state = (struct unix_socket_state){0};
		state_guard_leave(flags);
		return -ENOMEM;
	}
	object->status_flags = 2;
	flags = state_guard_enter(); state->object = object; state_guard_leave(flags);
	int descriptor = fd_install(table, object);
	if (descriptor < 0)
		fd_object_put(object);
	return descriptor;
}

int
unix_socket_pair(struct fd_table *table, int descriptors[2])
{
	int first = unix_socket_create(table);
	int second;
	struct fd_object *left_object, *right_object;
	struct unix_socket_state *left, *right;
	uint64_t flags;

	if (descriptors == NULL)
		return -EINVAL;
	if (first < 0)
		return first;
	second = unix_socket_create(table);
	if (second < 0) {
		(void)fd_close(table, first);
		return second;
	}
	left_object = fd_object_acquire(table, first);
	right_object = fd_object_acquire(table, second);
	left = socket_state(left_object);
	right = socket_state(right_object);
	if (left == NULL || right == NULL) {
		fd_object_put(left_object);
		fd_object_put(right_object);
		(void)fd_close(table, first);
		(void)fd_close(table, second);
		return -EBADF;
	}
	flags = state_guard_enter();
	left->peer = right;
	right->peer = left;
	left->connected = right->connected = true;
	left->peer_pid = right->owner_pid;
	left->peer_uid = right->owner_uid;
	left->peer_gid = right->owner_gid;
	right->peer_pid = left->owner_pid;
	right->peer_uid = left->owner_uid;
	right->peer_gid = left->owner_gid;
	state_guard_leave(flags);
	fd_object_put(left_object);
	fd_object_put(right_object);
	descriptors[0] = first;
	descriptors[1] = second;
	return 0;
}

/* Socket names go through normal cwd, directory search and inode checks. */
static int
resolve_address(const struct os_unix_address *address, size_t length,
    size_t *name_length, char canonical[VFS_PATH_MAX])
{
	char path[OS_UNIX_PATH_MAX + 1];
	if (address == NULL || address->family != OS_AF_UNIX ||
	    length < sizeof(address->family) + 1 || length > sizeof(*address))
		return -EINVAL;
	*name_length = length - sizeof(address->family);
	if (address->path[0] == 0)
		return -EINVAL;
	size_t i = 0;
	while (i < *name_length && address->path[i] != 0) {
		path[i] = (char)address->path[i];
		i++;
	}
	if (i == OS_UNIX_PATH_MAX)
		return -ENAMETOOLONG;
	path[i] = 0;
	*name_length = i + 1;
	return process_resolve_path(path, canonical, VFS_PATH_MAX);
}

int
unix_socket_bind(struct fd_object *object,
	const struct os_unix_address *address, size_t length)
{
	struct unix_socket_state *state = socket_state(object);
	struct os_credentials credentials;
	char canonical[VFS_PATH_MAX];
	size_t path_length;
	int error;
	if (state == NULL)
		return -ENOTSOCK;
	error = resolve_address(address, length, &path_length, canonical);
	if (error != 0)
		return error;
	if (!process_current_credentials(&credentials))
		return -ESRCH;
	uint32_t mode = 0777U & ~process_get_umask();
	uint64_t flags = state_guard_enter();
	if (state->bound || state->listener || state->connected || state->closed) {
		state_guard_leave(flags);
		return -EINVAL;
	}
	error = vfs_create_path_as(canonical, VNODE_SOCKET, mode,
	    credentials.effective_uid, credentials.effective_gid,
	    &state->bound_node);
	if (error != 0) {
		state_guard_leave(flags);
		return error == -EEXIST ? -EADDRINUSE : error;
	}
	memcpy(state->path, address->path, path_length);
	state->path_length = path_length;
	state->bound = true;
	state_guard_leave(flags);
	return 0;
}

int
unix_socket_get_name(struct fd_object *object, bool peer,
    struct os_unix_address *address, size_t *length)
{
	uint64_t flags = state_guard_enter();
	struct unix_socket_state *state = socket_state(object);
	int result = 0;

	if (state == NULL) {
		result = -ENOTSOCK;
		goto out;
	}
	if (address == NULL || length == NULL) {
		result = -EINVAL;
		goto out;
	}
	if (peer) {
		if (!state->connected || state->peer == NULL) {
			result = -ENOTCONN;
			goto out;
		}
		state = state->peer;
	}
	*address = (struct os_unix_address){.family = OS_AF_UNIX};
	memcpy(address->path, state->path, state->path_length);
	*length = sizeof(address->family) + state->path_length;
out:
	state_guard_leave(flags);
	return result;
}

int
unix_socket_listen(struct fd_object *object)
{
	struct unix_socket_state *state = socket_state(object);
	struct os_credentials credentials;
	if (state == NULL)
		return -ENOTSOCK;
	if (!process_current_credentials(&credentials))
		return -ESRCH;
	uint64_t flags = state_guard_enter();
	if (!state->bound || state->closed) {
		state_guard_leave(flags);
		return -EINVAL;
	}
	state->owner_pid = process_current_pid();
	state->owner_uid = credentials.effective_uid;
	state->owner_gid = credentials.effective_gid;
	state->listener = true;
	state_guard_leave(flags);
	return 0;
}

int
unix_socket_connect(struct fd_object *object,
	const struct os_unix_address *address, size_t length)
{
	struct unix_socket_state *client = socket_state(object);
	struct unix_socket_state *listener = NULL;
	struct os_credentials credentials;
	struct vnode *node = NULL;
	char canonical[VFS_PATH_MAX];
	size_t path_length;
	int error;
	if (client == NULL)
		return -ENOTSOCK;
	error = resolve_address(address, length, &path_length, canonical);
	if (error != 0)
		return error;
	if (!process_current_credentials(&credentials))
		return -ESRCH;
	error = vfs_lookup_as(canonical, credentials.effective_uid,
	    credentials.effective_gid, &node);
	if (error != 0)
		return error;
	if (node->type != VNODE_SOCKET)
		error = -ECONNREFUSED;
	else if (!vfs_access(node, credentials.effective_uid,
	    credentials.effective_gid, VFS_ACCESS_WRITE))
		error = -EACCES;
	if (error != 0) {
		vnode_put(node);
		return error;
	}
	uint64_t flags = state_guard_enter();
	for (size_t i = 0; i < UNIX_SOCKET_LIMIT; i++) {
		struct unix_socket_state *candidate = &sockets[i];
		if (!candidate->used || !candidate->bound || !candidate->listener ||
		    candidate->closed || candidate->bound_node != node)
			continue;
		listener = candidate;
		break;
	}
	vnode_put(node);
	if (listener == NULL) {
		state_guard_leave(flags);
		return -ECONNREFUSED;
	}
	if (client->peer != NULL || client->listener || client->closed) {
		state_guard_leave(flags);
		return -EINVAL;
	}
	if (listener->pending_count == UNIX_SOCKET_BACKLOG) {
		state_guard_leave(flags);
		return -EAGAIN;
	}
	struct unix_socket_state *server = socket_allocate();
	if (server == NULL) {
		state_guard_leave(flags);
		return -ENOBUFS;
	}
	client->owner_pid = process_current_pid();
	client->owner_uid = credentials.effective_uid;
	client->owner_gid = credentials.effective_gid;
	server->peer = client;
	client->peer = server;
	server->connected = true;
	memcpy(server->path, listener->path, listener->path_length);
	server->path_length = listener->path_length;
	client->connected = true;
	server->owner_pid = listener->owner_pid;
	server->peer_pid = client->owner_pid;
	server->peer_uid = client->owner_uid;
	server->peer_gid = client->owner_gid;
	client->peer_pid = listener->owner_pid;
	client->peer_uid = listener->owner_uid;
	client->peer_gid = listener->owner_gid;
	size_t tail = (listener->pending_head + listener->pending_count) %
	    UNIX_SOCKET_BACKLOG;
	listener->pending[tail] = server;
	listener->pending_count++;
	process_wake_channel(&listener->read_wait);
	fd_readiness_wake();
	state_guard_leave(flags);
	return 0;
}

int
unix_socket_accept(struct fd_table *table, struct fd_object *object)
{
	struct unix_socket_state *listener = socket_state(object);
	if (table == NULL || listener == NULL)
		return -ENOTSOCK;
	uint64_t flags = state_guard_enter();
	if (!listener->listener || listener->closed) {
		state_guard_leave(flags);
		return -EINVAL;
	}
	if (listener->pending_count == 0) {
		state_guard_leave(flags);
		return -EAGAIN;
	}
	struct unix_socket_state *state = listener->pending[
	    listener->pending_head];
	int descriptor = fd_find_free_descriptor(table);
	if (descriptor < 0) {
		state_guard_leave(flags);
		return descriptor;
	}
	struct fd_object *accepted = fd_object_create(&socket_operations, NULL);
	if (accepted == NULL) {
		state_guard_leave(flags);
		return -ENOMEM;
	}
	accepted->status_flags = 2;
	descriptor = fd_install(table, accepted);
	if (descriptor < 0) {
		state_guard_leave(flags);
		fd_object_put(accepted);
		return descriptor;
	}
	/* Nothing after this ownership transfer can fail. */
	accepted->context = state;
	state->object = accepted;
	listener->pending[listener->pending_head] = NULL;
	listener->pending_head = (listener->pending_head + 1) %
	    UNIX_SOCKET_BACKLOG;
	listener->pending_count--;
	fd_readiness_wake();
	state_guard_leave(flags);
	return descriptor;
}

int
unix_socket_shutdown(struct fd_object *object, uint64_t how)
{
	struct unix_socket_state *state = socket_state(object);
	if (state == NULL)
		return -ENOTSOCK;
	if (how > OS_SHUT_RDWR)
		return -EINVAL;
	uint64_t flags = state_guard_enter();
	if (!state->connected || state->listener) {
		state_guard_leave(flags);
		return -ENOTCONN;
	}
	struct unix_rights *discard = NULL;
	if (how == OS_SHUT_RD || how == OS_SHUT_RDWR) {
		discard = rights_detach(state);
		state->read_shutdown = true;
		state->head = 0;
		state->count = 0;
		if (state->peer != NULL)
			process_wake_channel(&state->peer->write_wait);
	}
	if (how == OS_SHUT_WR || how == OS_SHUT_RDWR) {
		state->write_shutdown = true;
		if (state->peer != NULL)
			process_wake_channel(&state->peer->read_wait);
	}
	fd_readiness_wake();
	state_guard_leave(flags);
	rights_release(discard);
	return 0;
}

int
unix_socket_get_option(struct fd_object *object, uint64_t option, void *value,
	size_t *length)
{
	struct unix_socket_state *state = socket_state(object);
	if (state == NULL)
		return -ENOTSOCK;
	if (value == NULL || length == NULL)
		return -EINVAL;
	uint64_t flags = state_guard_enter();
	if (option == OS_SO_PEERCRED) {
		struct os_unix_ucred credential;
		if (!state->connected || state->peer == NULL) {
			state_guard_leave(flags);
			return -ENOTCONN;
		}
		if (*length < sizeof(credential)) {
			state_guard_leave(flags);
			return -EINVAL;
		}
		credential = (struct os_unix_ucred){
			.pid = (int32_t)state->peer_pid,
			.uid = state->peer_uid,
			.gid = state->peer_gid
		};
		*(struct os_unix_ucred *)value = credential;
		*length = sizeof(credential);
	} else if (option == OS_SO_SNDBUF ||
	    option == OS_SO_RCVBUF) {
		if (*length < sizeof(int)) {
			state_guard_leave(flags);
			return -EINVAL;
		}
		*(int *)value = (int)(option == OS_SO_SNDBUF ?
		    state->send_capacity : state->receive_capacity);
		*length = sizeof(int);
	} else {
		state_guard_leave(flags);
		return -ENOPROTOOPT;
	}
	state_guard_leave(flags);
	return 0;
}

int
unix_socket_set_option(struct fd_object *object, uint64_t option,
	const void *value, size_t length)
{
	struct unix_socket_state *state = socket_state(object);
	if (state == NULL)
		return -ENOTSOCK;
	if (option == OS_SO_SNDBUF ||
	    option == OS_SO_RCVBUF) {
		if (value == NULL || length != sizeof(int))
			return -EINVAL;
		int capacity = *(const int *)value;
		if (capacity < 1024 || capacity > (int)UNIX_SOCKET_BUFFER_SIZE)
			return -EINVAL;
		uint64_t flags = state_guard_enter();
		if (option == OS_SO_SNDBUF)
			state->send_capacity = (size_t)capacity;
		else
			state->receive_capacity = (size_t)capacity;
		fd_readiness_wake();
		state_guard_leave(flags);
		return 0;
	}
	return -ENOPROTOOPT;
}

int
unix_socket_bytes_available(struct fd_object *object, size_t *available)
{
	struct unix_socket_state *state = socket_state(object);
	if (state == NULL)
		return -ENOTSOCK;
	if (available == NULL)
		return -EINVAL;
	uint64_t flags = state_guard_enter();
	*available = state->count;
	state_guard_leave(flags);
	return 0;
}

bool
unix_socket_is_object(const struct fd_object *object)
{
	return object != NULL && object->operations == &socket_operations;
}

void *
unix_socket_wait_channel(struct fd_object *object, bool reading)
{
	struct unix_socket_state *state = socket_state(object);
	if (state == NULL)
		return NULL;
	return reading ? (void *)&state->read_wait : (void *)&state->write_wait;
}

/* Queued descriptors can contain UNIX sockets, including cycles. Treat every
 * reference not owned by an ancillary queue as a root, then mark the queued
 * descriptor graph. Detach unreachable queues before releasing references,
 * so destructors never run under socket_lock. A pending request bit prevents
 * losing a concurrent final external close while a collection is running. */
void
unix_socket_collect_inflight(void)
{
 unsigned int old = __atomic_load_n(&collector_state, __ATOMIC_ACQUIRE);
 for (;;) {
  unsigned int next = old & 1U ? old | 2U : 1U;
  if (__atomic_compare_exchange_n(&collector_state, &old, next, false,
      __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
   if (old & 1U) return;
   break;
  }
 }
 for (;;) {
  bool marked[UNIX_SOCKET_LIMIT] = {false};
  struct unix_rights *discard = NULL;
  uint64_t guard = state_guard_enter();
  if (rights_record_count != 0) {
   for (size_t i = 0; i < UNIX_SOCKET_LIMIT; i++) {
    struct unix_socket_state *state = &sockets[i];
    if (!state->used || state->closed) continue;
    struct fd_object *object = state->object;
    marked[i] = object == NULL ||
     __atomic_load_n(&object->references, __ATOMIC_ACQUIRE) >
     __atomic_load_n(&object->inflight_references, __ATOMIC_RELAXED);
   }
   bool changed;
   do {
    changed = false;
    for (size_t i = 0; i < UNIX_SOCKET_LIMIT; i++) {
     if (!marked[i]) continue;
     for (struct unix_rights *r = sockets[i].rights; r; r = r->next) {
      for (size_t j = 0; j < r->count; j++) {
       struct unix_socket_state *target = socket_state(r->objects[j]);
       if (target != NULL && !marked[target - sockets]) {
        marked[target - sockets] = true; changed = true;
       }
      }
     }
    }
   } while (changed);
   for (size_t i = 0; i < UNIX_SOCKET_LIMIT; i++) {
    if (sockets[i].used && !marked[i] && sockets[i].rights != NULL) {
     discard = rights_detach(&sockets[i]);
     break;
    }
   }
  }
  state_guard_leave(guard);
  if (discard != NULL) { rights_release(discard); continue; }
  old = 1U;
  if (__atomic_compare_exchange_n(&collector_state, &old, 0U, false,
      __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
  __atomic_fetch_and(&collector_state, ~2U, __ATOMIC_ACQ_REL);
 }
}
