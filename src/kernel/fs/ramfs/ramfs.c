#include <stdint.h>
#include <string.h>

#include "kernel/errno.h"
#include "kernel/heap.h"
#include "kernel/vfs.h"

struct ramfs_node {
	struct vnode vnode;
	struct ramfs_node *children;
	struct ramfs_node *last_child;
	struct ramfs_node *next;
	struct ramfs_node *parent;
	bool parent_held;
	size_t capacity;
	uint8_t *data;
	char name[VFS_NAME_MAX + 1];
};

static int ramfs_lookup(struct vnode *, const char *, size_t, struct vnode **);
static int ramfs_create(struct vnode *, const char *, size_t, enum vnode_type,
	uint32_t, uint32_t, uint32_t, struct vnode **);
static int ramfs_remove(struct vnode *, const char *, size_t, bool);
static int ramfs_rename_file(struct vnode *, const char *, size_t, const char *, size_t);
static int ramfs_read(struct vnode *, uint64_t, void *, size_t, size_t *);
static int ramfs_write(struct vnode *, uint64_t, const void *, size_t, size_t *);
static int ramfs_truncate(struct vnode *, uint64_t);
static int ramfs_readdir(struct vnode *, uint64_t, struct vfs_dirent *);
static void ramfs_destroy(struct vnode *);
static int ramfs_chmod(struct vnode *, uint32_t);
static int ramfs_chown(struct vnode *, uint32_t, uint32_t);

static const struct vnode_operations ramfs_operations = {
	.lookup = ramfs_lookup,
	.create = ramfs_create,
	.remove = ramfs_remove,
	.rename_file = ramfs_rename_file,
	.read = ramfs_read,
	.write = ramfs_write,
	.truncate = ramfs_truncate,
	.readdir = ramfs_readdir,
	.destroy = ramfs_destroy,
	.chmod = ramfs_chmod,
	.chown = ramfs_chown
};

static struct ramfs_node *
ramfs_from_vnode(struct vnode *node)
{
	return (struct ramfs_node *)((uintptr_t)node -
	    offsetof(struct ramfs_node, vnode));
}

static int
ramfs_remove(struct vnode *directory, const char *name, size_t length,
	bool remove_directory)
{
	struct ramfs_node *parent, *node, *previous = NULL;
	if (directory->type != VNODE_DIRECTORY)
		return -ENOTDIR;
	if (name == NULL || length == 0 || length > VFS_NAME_MAX ||
	    (length == 1 && name[0] == '.') ||
	    (length == 2 && name[0] == '.' && name[1] == '.'))
		return -EINVAL;
	parent = ramfs_from_vnode(directory);
	for (node = parent->children; node != NULL; previous = node, node = node->next)
		if (strlen(node->name) == length && memcmp(node->name, name, length) == 0)
			break;
	if (node == NULL)
		return -ENOENT;
	if ((node->vnode.type == VNODE_DIRECTORY) != remove_directory)
		return remove_directory ? -ENOTDIR : -EISDIR;
	if (node->children != NULL)
		return -ENOTEMPTY;
	if (node->vnode.type == VNODE_DIRECTORY) {
		/* Once detached from the tree, an open directory must keep '..'
		 * alive even if the parent is subsequently removed as well. */
		if (!vnode_get(directory))
			return -EINVAL;
		node->parent_held = true;
	}
	if (previous == NULL) parent->children = node->next;
	else previous->next = node->next;
	if (parent->last_child == node) parent->last_child = previous;
	node->next = NULL;
	vnode_put(&node->vnode);
	return 0;
}

static int
ramfs_rename_file(struct vnode *directory, const char *old_name, size_t old_length,
 const char *new_name, size_t new_length)
{
 struct ramfs_node *parent=ramfs_from_vnode(directory), *source=NULL, *target=NULL;
 if(parent->parent_held) return -ENOENT;
 if(!old_length || !new_length || old_length>VFS_NAME_MAX || new_length>VFS_NAME_MAX)
  return -EINVAL;
 for(struct ramfs_node *n=parent->children;n;n=n->next) {
  if(strlen(n->name)==old_length && !memcmp(n->name,old_name,old_length)) source=n;
  if(strlen(n->name)==new_length && !memcmp(n->name,new_name,new_length)) target=n;
 }
 if(!source) return -ENOENT;
 if(source==target) return 0;
 if(source->vnode.type!=VNODE_REGULAR) return -EOPNOTSUPP;
 if(target && target->vnode.type!=VNODE_REGULAR) return -EISDIR;
 if(target) {
  int error=ramfs_remove(directory,new_name,new_length,false);
  if(error) return error;
 }
 memcpy(source->name,new_name,new_length); source->name[new_length]=0;
 return 0;
}

static int
ramfs_chown(struct vnode *vnode, uint32_t uid, uint32_t gid)
{
	vnode->uid = uid;
	vnode->gid = gid;
	vnode->mode &= ~06000U;
	return 0;
}

static int
ramfs_chmod(struct vnode *vnode, uint32_t mode)
{
	vnode->mode = mode & 07777U;
	return 0;
}

static struct ramfs_node *
ramfs_allocate(const char *name, size_t name_length, enum vnode_type type,
	uint32_t mode)
{
	struct ramfs_node *node;
	uint64_t inode;

	if (name_length > VFS_NAME_MAX)
		return NULL;
	inode = vfs_allocate_inode();
	if (inode == 0)
		return NULL;
	node = kheap_alloc(sizeof(*node));
	if (node == NULL)
		return NULL;
	memset(node, 0, sizeof(*node));
	if (name_length != 0)
		memcpy(node->name, name, name_length);
	node->name[name_length] = '\0';
	node->vnode = (struct vnode){
		.operations = &ramfs_operations,
		.type = type,
		.mode = mode & 07777U,
		.inode = inode,
		.references = 1,
		.private_data = node
	};
	return node;
}

struct vnode *
ramfs_create_root(void)
{
	struct ramfs_node *root = ramfs_allocate("", 0, VNODE_DIRECTORY, 0755);

	return root == NULL ? NULL : &root->vnode;
}

static int
ramfs_lookup(struct vnode *directory, const char *name, size_t name_length,
	struct vnode **result)
{
	struct ramfs_node *parent;
	struct ramfs_node *child;

	if (directory->type != VNODE_DIRECTORY)
		return -ENOTDIR;
	if (name == NULL || name_length == 0 || name_length > VFS_NAME_MAX ||
	    result == NULL)
		return -EINVAL;
	parent = ramfs_from_vnode(directory);
	if ((name_length == 1 && name[0] == '.') ||
	    (name_length == 2 && name[0] == '.' && name[1] == '.')) {
		struct vnode *target = name_length == 1 || parent->parent == NULL ?
		    directory : &parent->parent->vnode;
		if (!vnode_get(target))
			return -EINVAL;
		*result = target;
		return 0;
	}
	for (child = parent->children; child != NULL; child = child->next) {
		if (strlen(child->name) == name_length &&
		    memcmp(child->name, name, name_length) == 0) {
			if (!vnode_get(&child->vnode))
				return -EINVAL;
			*result = &child->vnode;
			return 0;
		}
	}
	return -ENOENT;
}

static int
ramfs_create(struct vnode *directory, const char *name, size_t name_length,
	enum vnode_type type, uint32_t mode, uint32_t uid, uint32_t gid,
	struct vnode **result)
{
	struct ramfs_node *parent;
	struct ramfs_node *child;
	struct ramfs_node *cursor;

	if (directory->type != VNODE_DIRECTORY)
		return -ENOTDIR;
	if (name == NULL || name_length == 0 || name_length > VFS_NAME_MAX ||
	    result == NULL || (type != VNODE_REGULAR && type != VNODE_DIRECTORY &&
	    type != VNODE_SOCKET))
		return -EINVAL;
	for (size_t i = 0; i < name_length; i++) {
		if (name[i] == '/')
			return -EINVAL;
	}
	parent = ramfs_from_vnode(directory);
	if (parent->parent_held) return -ENOENT;
	for (cursor = parent->children; cursor != NULL; cursor = cursor->next) {
		if (strlen(cursor->name) == name_length &&
		    memcmp(cursor->name, name, name_length) == 0)
			return -EEXIST;
	}
	child = ramfs_allocate(name, name_length, type, mode);
	if (child == NULL)
		return -ENOMEM;
	child->vnode.uid = uid;
	child->vnode.gid = gid;
	child->parent = parent;
	child->next = NULL;
	if (parent->last_child == NULL)
		parent->children = child;
	else
		parent->last_child->next = child;
	parent->last_child = child;
	if (!vnode_get(&child->vnode)) {
		if (parent->children == child) {
			parent->children = NULL;
			parent->last_child = NULL;
		} else {
			for (cursor = parent->children; cursor->next != child;
			    cursor = cursor->next)
				;
			cursor->next = NULL;
			parent->last_child = cursor;
		}
		(void)kheap_free(child);
		return -EINVAL;
	}
	*result = &child->vnode;
	return 0;
}

static int
ramfs_read(struct vnode *node, uint64_t offset, void *buffer, size_t length,
	size_t *read_length)
{
	struct ramfs_node *file;
	size_t amount;

	if (node->type != VNODE_REGULAR)
		return -EISDIR;
	if (read_length == NULL || (buffer == NULL && length != 0))
		return -EINVAL;
	file = ramfs_from_vnode(node);
	if (offset >= node->size || length == 0) {
		*read_length = 0;
		return 0;
	}
	amount = node->size - offset < length ? (size_t)(node->size - offset) :
	    length;
	memcpy(buffer, file->data + (size_t)offset, amount);
	*read_length = amount;
	return 0;
}

static int
ramfs_resize(struct ramfs_node *file, uint64_t size)
{
	uint8_t *data;
	size_t new_capacity;

	if (size > SIZE_MAX)
		return -EOVERFLOW;
	if ((size_t)size > file->capacity) {
		new_capacity = file->capacity == 0 ? 64 : file->capacity;
		while (new_capacity < size) {
			if (new_capacity > SIZE_MAX / 2) {
				new_capacity = (size_t)size;
				break;
			}
			new_capacity *= 2;
		}
		data = kheap_alloc(new_capacity);
		if (data == NULL)
			return -ENOMEM;
		memset(data, 0, new_capacity);
		if (file->vnode.size != 0)
			memcpy(data, file->data, (size_t)file->vnode.size);
		if (file->data != NULL)
			(void)kheap_free(file->data);
		file->data = data;
		file->capacity = new_capacity;
	}
	if (size > file->vnode.size)
		memset(file->data + file->vnode.size, 0,
		    (size_t)(size - file->vnode.size));
	file->vnode.size = size;
	return 0;
}

static int
ramfs_write(struct vnode *node, uint64_t offset, const void *buffer,
	size_t length, size_t *write_length)
{
	struct ramfs_node *file;
	uint64_t end;
	int error;

	if (node->type != VNODE_REGULAR)
		return -EISDIR;
	if (write_length == NULL || (buffer == NULL && length != 0))
		return -EINVAL;
	if (length > UINT64_MAX - offset)
		return -EOVERFLOW;
	if (length == 0) {
		*write_length = 0;
		return 0;
	}
	end = offset + length;
	file = ramfs_from_vnode(node);
	error = ramfs_resize(file, end > node->size ? end : node->size);
	if (error != 0)
		return error;
	memcpy(file->data + (size_t)offset, buffer, length);
	*write_length = length;
	return 0;
}

static int
ramfs_truncate(struct vnode *node, uint64_t size)
{
	if (node->type != VNODE_REGULAR)
		return -EISDIR;
	return ramfs_resize(ramfs_from_vnode(node), size);
}

static int
ramfs_readdir(struct vnode *directory, uint64_t index,
	struct vfs_dirent *entry)
{
	struct ramfs_node *child;

	if (directory->type != VNODE_DIRECTORY)
		return -ENOTDIR;
	if (entry == NULL)
		return -EINVAL;
	child = ramfs_from_vnode(directory)->children;
	while (child != NULL && index != 0) {
		child = child->next;
		index--;
	}
	if (child == NULL)
		return 0;
	memset(entry, 0, sizeof(*entry));
	entry->inode = child->vnode.inode;
	entry->type = (uint32_t)child->vnode.type;
	memcpy(entry->name, child->name, strlen(child->name) + 1);
	return 1;
}

static void
ramfs_destroy(struct vnode *node)
{
	struct ramfs_node *ramnode = ramfs_from_vnode(node);
	struct ramfs_node *child = ramnode->children;

	while (child != NULL) {
		struct ramfs_node *next = child->next;

		child->next = NULL;
		/* Root replacement can leave external references to these nodes. */
		child->parent = NULL;
		vnode_put(&child->vnode);
		child = next;
	}
	if (ramnode->data != NULL)
		(void)kheap_free(ramnode->data);
	if (ramnode->parent_held)
		vnode_put(&ramnode->parent->vnode);
	(void)kheap_free(ramnode);
}
