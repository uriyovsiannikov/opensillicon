#include <stdint.h>
#include <string.h>

#include "kernel/errno.h"
#include "kernel/fd.h"
#include "kernel/heap.h"
#include "kernel/vfs.h"

#define VFS_SEEK_SET 0
#define VFS_SEEK_CUR 1
#define VFS_SEEK_END 2

struct vfs_mount {
	char path[VFS_PATH_MAX];
	size_t path_length;
	struct vnode *root;
	/* NULL for mounts directly below the replaceable namespace root. */
	struct vnode *parent;
	struct vfs_mount *next;
};

struct vfs_file_context {
	struct vnode *node;
	uint32_t flags;
	uint32_t lock;
	struct spinlock lock_guard;
};

static struct vfs_mount *mounts;
static uint64_t next_inode = 1;
static bool initialized;

static bool
path_has_prefix(const char *path, const char *prefix, size_t length)
{
	size_t i;

	for (i = 0; i < length; i++) {
		if (path[i] == '\0' || path[i] != prefix[i])
			return false;
	}
	return true;
}

static int
canonicalize_path(const char *path, char output[VFS_PATH_MAX],
	uint32_t uid, uint32_t gid)
{
	size_t input = 1;
	size_t position = 1;

	if (path == NULL || path[0] != '/')
		return -EINVAL;
	output[0] = '/';
	for (input = 1; path[input] != '\0';) {
		size_t begin;
		size_t length;

		while (path[input] == '/')
			input++;
		if (path[input] == '\0')
			break;
		begin = input;
		while (path[input] != '\0' && path[input] != '/')
			input++;
		length = input - begin;
		if ((length == 1 && path[begin] == '.') ||
		    (length == 2 && path[begin] == '.' && path[begin + 1] == '.')) {
			struct vnode *directory = NULL;
			int error;

			/* Validate the component before '.' or '..' erases it. The
			 * accumulated prefix contains no dot components, so this lookup
			 * cannot recurse through this check again. */
			output[position] = '\0';
			error = vfs_lookup_as(output, uid, gid, &directory);
			if (error != 0)
				return error;
			if (directory->type != VNODE_DIRECTORY)
				error = -ENOTDIR;
			else if (!vfs_access(directory, uid, gid, VFS_ACCESS_EXEC))
				error = -EACCES;
			vnode_put(directory);
			if (error != 0)
				return error;
			if (length == 1)
				continue;
		}
		if (length == 2 && path[begin] == '.' && path[begin + 1] == '.') {
			while (position > 1 && output[position - 1] != '/')
				position--;
			if (position > 1)
				position--;
			continue;
		}
		if (length > VFS_NAME_MAX || position + (position > 1) + length >=
		    VFS_PATH_MAX)
			return -ENAMETOOLONG;
		if (position > 1)
			output[position++] = '/';
		for (size_t i = 0; i < length; i++)
			output[position++] = path[begin + i];
	}
	/* Keep the last slash until the operation can enforce directory type. */
	if (position > 1 && path[input - 1] == '/') {
		if (position + 1 >= VFS_PATH_MAX)
			return -ENAMETOOLONG;
		output[position++] = '/';
	}
	output[position] = '\0';
	return 0;
}

static bool
strip_final_slash(char *path)
{
	size_t length = strlen(path);
	if (length <= 1 || path[length - 1] != '/')
		return false;
	path[length - 1] = '\0';
	return true;
}

int
vfs_resolve_path(const char *base_path, const char *path, char *output,
	size_t capacity)
{
	return vfs_resolve_path_as(base_path, path, output, capacity, 0, 0);
}

int
vfs_resolve_path_as(const char *base_path, const char *path, char *output,
	size_t capacity, uint32_t uid, uint32_t gid)
{
	char combined[VFS_PATH_MAX];
	char canonical[VFS_PATH_MAX];
	size_t base_length;
	size_t path_length;
	int error;

	if (path == NULL || output == NULL || capacity == 0)
		return -EINVAL;
	if (path[0] == '\0')
		return -ENOENT;
	if (path[0] == '/')
		error = canonicalize_path(path, canonical, uid, gid);
	else {
		if (base_path == NULL || base_path[0] != '/')
			return -EINVAL;
		base_length = strlen(base_path);
		path_length = strlen(path);
		if (base_length + (base_length > 1U ? 1U : 0U) + path_length >=
		    sizeof(combined))
			return -ENAMETOOLONG;
		memcpy(combined, base_path, base_length);
		if (base_length > 1U)
			combined[base_length++] = '/';
		memcpy(combined + base_length, path, path_length + 1U);
		error = canonicalize_path(combined, canonical, uid, gid);
	}
	if (error != 0)
		return error;
	base_length = strlen(canonical) + 1U;
	if (base_length > capacity)
		return -ENAMETOOLONG;
	memcpy(output, canonical, base_length);
	return 0;
}

bool
vfs_init(void)
{
	if (initialized)
		return false;
	mounts = NULL;
	next_inode = 1;
	initialized = true;
	return true;
}

bool
vnode_get(struct vnode *node)
{
	if (node == NULL || node->references == 0 ||
	    node->references == UINT32_MAX)
		return false;
	node->references++;
	return true;
}

void
vnode_put(struct vnode *node)
{
	if (node == NULL || node->references == 0)
		return;
	node->references--;
	if (node->references != 0)
		return;
	if (node->operations->destroy != NULL)
		node->operations->destroy(node);
}

static struct vfs_mount *
find_mount(const char *path)
{
	struct vfs_mount *mount;
	struct vfs_mount *best = NULL;

	for (mount = mounts; mount != NULL; mount = mount->next) {
		if (mount->path_length > (best == NULL ? 0 : best->path_length) &&
		    path_has_prefix(path, mount->path, mount->path_length) &&
		    (mount->path_length == 1 || path[mount->path_length] == '\0' ||
		    path[mount->path_length] == '/'))
			best = mount;
	}
	return best;
}

uint64_t
vfs_allocate_inode(void)
{
	if (next_inode == UINT64_MAX)
		return 0;
	return next_inode++;
}

int
vfs_mount(const char *path, struct vnode *root)
{
	struct vfs_mount *mount;
	struct vfs_mount *existing;
	struct vnode *mountpoint = NULL;
	char canonical[VFS_PATH_MAX];
	int error;

	if (!initialized || root == NULL || root->type != VNODE_DIRECTORY)
		return -EINVAL;
	error = canonicalize_path(path, canonical, 0, 0);
	if (error != 0)
		return error;
	(void)strip_final_slash(canonical);
	for (existing = mounts; existing != NULL; existing = existing->next) {
		if (existing->path_length > strlen(canonical) &&
		    path_has_prefix(
			existing->path, canonical, strlen(canonical)) &&
		    existing->path[strlen(canonical)] == '/')
			return -EBUSY;
		if (existing->path_length == strlen(canonical) &&
		    memcmp(existing->path, canonical, existing->path_length) == 0)
			return -EBUSY;
	}
	if (strcmp(canonical, "/") != 0) {
		if (find_mount("/") == NULL)
			return -EINVAL;
		error = vfs_lookup(canonical, &mountpoint);
		if (error != 0)
			return error;
		if (mountpoint->type != VNODE_DIRECTORY) {
			vnode_put(mountpoint);
			return -ENOTDIR;
		}
	}
	mount = kheap_alloc(sizeof(*mount));
	if (mount == NULL) {
		vnode_put(mountpoint);
		return -ENOMEM;
	}
	if (!vnode_get(root)) {
		(void)kheap_free(mount);
		vnode_put(mountpoint);
		return -EINVAL;
	}
	memcpy(mount->path, canonical, strlen(canonical) + 1);
	mount->path_length = strlen(canonical);
	mount->root = root;
	mount->parent = NULL;
	char *slash = strrchr(canonical, '/');
	if (slash != canonical) {
		*slash = '\0';
		error = vfs_lookup(canonical, &mount->parent);
		if (error != 0) {
			vnode_put(root);
			vnode_put(mountpoint);
			(void)kheap_free(mount);
			return error;
		}
	}
	mount->next = mounts;
	mounts = mount;
	vnode_put(mountpoint);
	return 0;
}

int
vfs_unmount_check(const char *path)
{
	char canonical[VFS_PATH_MAX];
	int error = canonicalize_path(path, canonical, 0, 0);
	if (error)
		return error;
	(void)strip_final_slash(canonical);
	if (strcmp(canonical, "/") == 0)
		return -EBUSY;
	size_t length = strlen(canonical);
	struct vfs_mount *target = NULL;
	for (struct vfs_mount *m = mounts; m; m = m->next) {
		if (strcmp(m->path, canonical) == 0)
			target = m;
		else if (m->path_length > length &&
		    path_has_prefix(m->path, canonical, length) &&
		    m->path[length] == '/')
			return -EBUSY;
	}
	if (!target)
		return -ENOENT;
	if (!target->root->operations->can_unmount)
		return -EOPNOTSUPP;
	return target->root->operations->can_unmount(target->root);
}

int
vfs_unmount(const char *path)
{
	int error = vfs_unmount_check(path);
	if (error)
		return error;
	char canonical[VFS_PATH_MAX];
	error = canonicalize_path(path, canonical, 0, 0);
	if (error)
		return error;
	(void)strip_final_slash(canonical);
	struct vfs_mount **link = &mounts;
	while (*link && strcmp((*link)->path, canonical))
		link = &(*link)->next;
	if (!*link)
		return -ENOENT;
	struct vfs_mount *mount = *link;
	*link = mount->next;
	vnode_put(mount->root);
	vnode_put(mount->parent);
	(void)kheap_free(mount);
	return 0;
}

int
vfs_replace_root(struct vnode *root)
{
	struct vfs_mount *mount;
	struct vnode *old;

	if (!initialized || root == NULL || root->type != VNODE_DIRECTORY)
		return -EINVAL;
	for (mount = mounts; mount != NULL; mount = mount->next)
		if (mount->path_length == 1 && mount->path[0] == '/')
			break;
	if (mount == NULL || !vnode_get(root))
		return -EINVAL;
	old = mount->root;
	mount->root = root;
	vnode_put(old);
	return 0;
}

int
vfs_lookup_as(const char *path, uint32_t uid, uint32_t gid,
	struct vnode **result)
{
	char canonical[VFS_PATH_MAX];
	struct vfs_mount *mount;
	struct vnode *current;
	const char *relative;
	size_t position = 0;
	int error;

	if (!initialized || result == NULL)
		return -EINVAL;
	*result = NULL;
	error = canonicalize_path(path, canonical, uid, gid);
	if (error != 0)
		return error;
	mount = find_mount(canonical);
	if (mount == NULL)
		return -ENOENT;
	/* The mount shortcut must not bypass search rights in its ancestors. */
	if (mount->path_length > 1) {
		char parent_path[VFS_PATH_MAX];
		char *slash;
		struct vnode *parent = NULL;

		memcpy(parent_path, mount->path, mount->path_length + 1);
		slash = strrchr(parent_path, '/');
		if (slash == parent_path)
			slash[1] = '\0';
		else
			*slash = '\0';
		error = vfs_lookup_as(parent_path, uid, gid, &parent);
		if (error != 0)
			return error;
		if (parent->type != VNODE_DIRECTORY)
			error = -ENOTDIR;
		else if (!vfs_access(parent, uid, gid, VFS_ACCESS_EXEC))
			error = -EACCES;
		vnode_put(parent);
		if (error != 0)
			return error;
	}
	if (!vnode_get(mount->root))
		return -EINVAL;
	current = mount->root;
	relative = mount->path_length == 1 ? canonical + 1 :
	    canonical + mount->path_length;
	if (*relative == '/')
		relative++;
	while (relative[position] != '\0') {
		size_t begin = position;
		size_t length;
		struct vnode *next = NULL;

		while (relative[position] != '\0' && relative[position] != '/')
			position++;
		length = position - begin;
		while (relative[position] == '/')
			position++;
		if (current->type != VNODE_DIRECTORY ||
		    current->operations->lookup == NULL) {
			vnode_put(current);
			return -ENOTDIR;
		}
		if (!vfs_access(current, uid, gid, VFS_ACCESS_EXEC)) {
			vnode_put(current);
			return -EACCES;
		}
		error = current->operations->lookup(current, relative + begin,
		    length, &next);
		vnode_put(current);
		if (error != 0)
			return error;
		if (next == NULL)
			return -EIO;
		current = next;
	}
	if (canonical[strlen(canonical) - 1] == '/' &&
	    current->type != VNODE_DIRECTORY) {
		vnode_put(current);
		return -ENOTDIR;
	}
	*result = current;
	return 0;
}

int
vfs_lookup(const char *path, struct vnode **result)
{
	return vfs_lookup_as(path, 0, 0, result);
}

int
vfs_lookup_at_as(const char *base_path, const char *path,
	uint32_t uid, uint32_t gid, struct vnode **result)
{
	char base[VFS_PATH_MAX];
	char combined[VFS_PATH_MAX];
	char canonical[VFS_PATH_MAX];
	size_t base_length;
	size_t path_length;
	int error;

	if (path == NULL || result == NULL)
		return -EINVAL;
	if (path[0] == '/')
		return vfs_lookup_as(path, uid, gid, result);
	if (path[0] == '\0')
		return -ENOENT;
	if (base_path == NULL)
		return -EINVAL;
	error = canonicalize_path(base_path, base, uid, gid);
	if (error != 0)
		return error;
	base_length = strlen(base);
	path_length = strlen(path);
	if (base_length + (base_length > 1U ? 1U : 0U) + path_length >=
	    sizeof(combined))
		return -ENAMETOOLONG;
	memcpy(combined, base, base_length);
	if (base_length > 1U)
		combined[base_length++] = '/';
	memcpy(combined + base_length, path, path_length + 1U);
	error = canonicalize_path(combined, canonical, uid, gid);
	if (error != 0)
		return error;
	return vfs_lookup_as(canonical, uid, gid, result);
}

/* Resolve from the referenced object, without re-resolving a cached pathname
 * or checking ancestors above the supplied directory capability. */
int
vfs_lookup_from_as(struct vnode *directory, const char *path,
	uint32_t uid, uint32_t gid, struct vnode **result)
{
	struct vnode *current;
	struct vfs_mount *root_mount;
	size_t position = 0;
	int error;

	if (path == NULL || result == NULL)
		return -EINVAL;
	*result = NULL;
	if (path[0] == '/')
		return vfs_lookup_as(path, uid, gid, result);
	if (path[0] == '\0')
		return -ENOENT;
	if (strlen(path) >= VFS_PATH_MAX)
		return -ENAMETOOLONG;
	if (directory == NULL || directory->type != VNODE_DIRECTORY)
		return -ENOTDIR;
	root_mount = find_mount("/");
	if (root_mount == NULL || !vnode_get(directory))
		return -EINVAL;
	current = directory;
	while (path[position] != '\0') {
		size_t begin = position, length;
		struct vnode *next = NULL;
		while (path[position] != '\0' && path[position] != '/')
			position++;
		length = position - begin;
		while (path[position] == '/')
			position++;
		if (current->type != VNODE_DIRECTORY) {
			error = -ENOTDIR;
			goto fail;
		}
		if (!vfs_access(current, uid, gid, VFS_ACCESS_EXEC)) {
			error = -EACCES;
			goto fail;
		}
		if (length == 1 && path[begin] == '.') {
			if (!vnode_get(current)) {
				error = -EOVERFLOW;
				goto fail;
			}
			next = current;
		} else {
			bool parent = length == 2 && path[begin] == '.' &&
			    path[begin + 1] == '.';
			for (struct vfs_mount *mount = mounts; mount != NULL;
			    mount = mount->next) {
				struct vnode *target = NULL;
				struct vnode *mount_parent = mount->parent == NULL ?
				    root_mount->root : mount->parent;
				const char *name = strrchr(mount->path, '/') + 1;
				if (parent && current == mount->root)
					target = mount->path_length == 1 ? current : mount_parent;
				else if (!parent && mount->path_length > 1 &&
				    current == mount_parent && strlen(name) == length &&
				    memcmp(name, path + begin, length) == 0)
					target = mount->root;
				if (target == NULL)
					continue;
				if (!vnode_get(target)) {
					error = -EOVERFLOW;
					goto fail;
				}
				next = target;
				break;
			}
			if (next == NULL) {
				if (current->operations->lookup == NULL) {
					error = -ENOTDIR;
					goto fail;
				}
				error = current->operations->lookup(current, path + begin,
				    length, &next);
				if (error != 0)
					goto fail;
				if (next == NULL) {
					error = -EIO;
					goto fail;
				}
			}
		}
		vnode_put(current);
		current = next;
	}
	if (path[position - 1] == '/' && current->type != VNODE_DIRECTORY) {
		error = -ENOTDIR;
		goto fail;
	}
	*result = current;
	return 0;
fail:
	vnode_put(current);
	return error;
}

int
vfs_create_path_as(const char *path, enum vnode_type type, uint32_t mode,
	uint32_t uid, uint32_t gid, struct vnode **result)
{
	char canonical[VFS_PATH_MAX];
	char parent_path[VFS_PATH_MAX];
	struct vnode *parent;
	bool parent_is_directory;
	const char *name;
	char *slash;
	uint32_t caller_gid = gid;
	int error;

	if (!initialized || result == NULL ||
	    (type != VNODE_REGULAR && type != VNODE_DIRECTORY &&
	    type != VNODE_SOCKET))
		return -EINVAL;
	*result = NULL;
	error = canonicalize_path(path, canonical, uid, gid);
	if (error != 0)
		return error;
	if (strip_final_slash(canonical) && type != VNODE_DIRECTORY)
		return -ENOTDIR;
	if (strcmp(canonical, "/") == 0)
		return -EEXIST;
	slash = strrchr(canonical, '/');
	name = slash + 1;
	if (slash == canonical) {
		parent_path[0] = '/';
		parent_path[1] = '\0';
	} else {
		size_t parent_length = (size_t)(slash - canonical);
		memcpy(parent_path, canonical, parent_length);
		parent_path[parent_length] = '\0';
	}
	error = vfs_lookup_as(parent_path, uid, gid, &parent);
	if (error != 0)
		return error;
	if (parent->type != VNODE_DIRECTORY || parent->operations->create == NULL) {
		parent_is_directory = parent->type == VNODE_DIRECTORY;
		vnode_put(parent);
		return parent_is_directory ? -EROFS : -ENOTDIR;
	}
	if (!vfs_access(parent, uid, gid,
	    VFS_ACCESS_WRITE | VFS_ACCESS_EXEC)) {
		vnode_put(parent);
		return -EACCES;
	}
	if ((parent->mode & 02000U) != 0) {
		gid = parent->gid;
		if (type == VNODE_DIRECTORY)
			mode |= 02000U;
	}
	/* Inheriting a directory's group does not grant the caller the right
	 * to create a setgid executable for that group. */
	if (uid != 0 && type == VNODE_REGULAR && gid != caller_gid)
		mode &= ~02000U;
	error = parent->operations->create(parent, name, strlen(name), type, mode,
	    uid, gid, result);
	vnode_put(parent);
	return error;
}

int
vfs_create_path(const char *path, enum vnode_type type, uint32_t mode,
	struct vnode **result)
{
	return vfs_create_path_as(path, type, mode, 0, 0, result);
}

bool
vfs_path_has_dot_basename(const char *path)
{
	size_t end, begin;
	if (path == NULL)
		return false;
	end = strlen(path);
	while (end > 0 && path[end - 1] == '/')
		end--;
	begin = end;
	while (begin > 0 && path[begin - 1] != '/')
		begin--;
	return (end - begin == 1 && path[begin] == '.') ||
	    (end - begin == 2 && path[begin] == '.' && path[begin + 1] == '.');
}

int
vfs_remove_path_as(const char *path, bool directory, uint32_t uid,
	uint32_t gid)
{
	char canonical[VFS_PATH_MAX], parent_path[VFS_PATH_MAX];
	struct vnode *parent = NULL;
	struct vfs_mount *mount;
	char *slash;
	const char *name;
	int error;
	if (!initialized || path == NULL)
		return -EINVAL;
	if (vfs_path_has_dot_basename(path))
		return directory ? -EINVAL : -EISDIR;
	error = canonicalize_path(path, canonical, uid, gid);
	if (error != 0) return error;
	if (strcmp(canonical, "/") == 0) return -EBUSY;
	if (canonical[strlen(canonical) - 1] == '/') {
		struct vnode *target = NULL;
		error = vfs_lookup_as(canonical, uid, gid, &target);
		if (error != 0)
			return error;
		vnode_put(target);
		(void)strip_final_slash(canonical);
	}
	for (mount = mounts; mount != NULL; mount = mount->next)
		if (strcmp(mount->path, canonical) == 0) return -EBUSY;
	slash = strrchr(canonical, '/');
	name = slash + 1;
	if (slash == canonical) {
		parent_path[0] = '/'; parent_path[1] = '\0';
	} else {
		size_t n = (size_t)(slash - canonical);
		memcpy(parent_path, canonical, n); parent_path[n] = '\0';
	}
	error = vfs_lookup_as(parent_path, uid, gid, &parent);
	if (error != 0) return error;
	if (parent->type != VNODE_DIRECTORY || parent->operations->remove == NULL)
		error = parent->type == VNODE_DIRECTORY ? -EROFS : -ENOTDIR;
	else if (!vfs_access(parent, uid, gid,
	    VFS_ACCESS_WRITE | VFS_ACCESS_EXEC))
		error = -EACCES;
	else {
		/* A writable sticky directory still protects other users' entries. */
		if ((parent->mode & 01000U) != 0 && uid != 0 &&
		    uid != parent->uid) {
			struct vnode *target = NULL;
			if (parent->operations->lookup == NULL)
				error = -EIO;
			else
				error = parent->operations->lookup(parent, name,
				    strlen(name), &target);
			if (error == 0)
				error = target == NULL ? -EIO :
				    uid == target->uid ? 0 : -EPERM;
			vnode_put(target);
		}
		if (error == 0)
			error = parent->operations->remove(parent, name,
			    strlen(name), directory);
	}
	vnode_put(parent);
	return error;
}

/* Namespace mutations and regular-file syscalls are BSP-owned. The backend
 * commits directory records together; open descriptions retain their inodes. */
int
vfs_rename_file_as(const char *old_path, const char *new_path,
 uint32_t uid, uint32_t gid)
{
 char old_full[VFS_PATH_MAX], new_full[VFS_PATH_MAX];
 char old_parent[VFS_PATH_MAX], new_parent[VFS_PATH_MAX];
 struct vnode *source=NULL, *target=NULL, *parent=NULL;
 int error;
 if(!initialized || !old_path || !new_path) return -EINVAL;
 if(vfs_path_has_dot_basename(old_path) || vfs_path_has_dot_basename(new_path))
  return -EINVAL;
 error=canonicalize_path(old_path,old_full,uid,gid);
 if(error) return error;
 error=canonicalize_path(new_path,new_full,uid,gid);
 if(error) return error;
 for(struct vfs_mount *m=mounts;m;m=m->next)
  if(!strcmp(m->path,old_full) || !strcmp(m->path,new_full)) return -EBUSY;
 error=vfs_lookup_as(old_full,uid,gid,&source);
 if(error) return error;
 if(source->type!=VNODE_REGULAR) { error=-EOPNOTSUPP; goto out; }
 if(new_full[strlen(new_full)-1]=='/') { error=-ENOTDIR; goto out; }
 if(find_mount(old_full)!=find_mount(new_full)) { error=-EXDEV; goto out; }
 char *old_name=strrchr(old_full,'/')+1;
 char *new_name=strrchr(new_full,'/')+1;
 size_t old_prefix=(size_t)(old_name-old_full)-1;
 size_t new_prefix=(size_t)(new_name-new_full)-1;
 if(old_prefix==0) { old_parent[0]='/'; old_parent[1]=0; }
 else { memcpy(old_parent,old_full,old_prefix); old_parent[old_prefix]=0; }
 if(new_prefix==0) { new_parent[0]='/'; new_parent[1]=0; }
 else { memcpy(new_parent,new_full,new_prefix); new_parent[new_prefix]=0; }
 if(strcmp(old_parent,new_parent)) { error=-EOPNOTSUPP; goto out; }
 error=vfs_lookup_as(old_parent,uid,gid,&parent);
 if(error) goto out;
 if(!vfs_access(parent,uid,gid,VFS_ACCESS_WRITE|VFS_ACCESS_EXEC)) {
  error=-EACCES; goto out;
 }
 error=vfs_lookup_as(new_full,uid,gid,&target);
 if(error!=-ENOENT && error) goto out;
 error=0;
 if(target && target->type!=VNODE_REGULAR) { error=-EISDIR; goto out; }
 if((parent->mode&01000U) && uid && uid!=parent->uid &&
     (uid!=source->uid || (target && uid!=target->uid))) {
  error=-EPERM; goto out;
 }
 if(!parent->operations->rename_file) { error=-EROFS; goto out; }
 error=parent->operations->rename_file(parent,old_name,strlen(old_name),
     new_name,strlen(new_name));
out:
 vnode_put(target); vnode_put(source); vnode_put(parent);
 return error;
}

bool
vfs_access(const struct vnode *node, uint32_t uid, uint32_t gid,
	unsigned int requested)
{
	unsigned int bits;
	if (node == NULL || (requested & ~(VFS_ACCESS_EXEC | VFS_ACCESS_WRITE |
	    VFS_ACCESS_READ)) != 0)
		return false;
	if (uid == 0) {
		if ((requested & VFS_ACCESS_EXEC) != 0 &&
		    node->type == VNODE_REGULAR && (node->mode & 0111U) == 0)
			return false;
		return true;
	}
	if (uid == node->uid)
		bits = (node->mode >> 6) & 7U;
	else if (gid == node->gid)
		bits = (node->mode >> 3) & 7U;
	else
		bits = node->mode & 7U;
	return ((requested & VFS_ACCESS_READ) == 0 || (bits & 4U) != 0) &&
	    ((requested & VFS_ACCESS_WRITE) == 0 || (bits & 2U) != 0) &&
	    ((requested & VFS_ACCESS_EXEC) == 0 || (bits & 1U) != 0);
}

int
vfs_chmod_node_as(struct vnode *node, uint32_t mode, uint32_t uid,
	uint32_t gid)
{
	int error;
	if (node == NULL)
		return -EINVAL;
	if (uid != 0 && uid != node->uid) {
		return -EACCES;
	}
	if (uid != 0 && (mode & 02000U) != 0 && gid != node->gid)
		return -EACCES;
	if (node->operations->chmod == NULL)
		return -EROFS;
	error = node->operations->chmod(node, mode & 07777U);
	return error;
}

int
vfs_chmod_as(const char *path, uint32_t mode, uint32_t uid, uint32_t gid)
{
	struct vnode *node;
	int error = vfs_lookup_as(path, uid, gid, &node);
	if (error != 0)
		return error;
	error = vfs_chmod_node_as(node, mode, uid, gid);
	vnode_put(node);
	return error;
}

int
vfs_chown_as(const char *path, uint32_t owner, uint32_t group,
	uint32_t euid, uint32_t egid)
{
	struct vnode *node;
	int error;
	(void)egid;
	if (euid != 0)
		return -EPERM;
	error = vfs_lookup_as(path, euid, 0, &node);
	if (error != 0)
		return error;
	if (node->operations->chown == NULL)
		error = -EROFS;
	else
		error = node->operations->chown(node,
		    owner == UINT32_MAX ? node->uid : owner,
		    group == UINT32_MAX ? node->gid : group);
	vnode_put(node);
	return error;
}

static int
file_read(void *context, uint64_t offset, void *buffer, size_t length,
	size_t *read_length)
{
	struct vfs_file_context *file = context;

	if ((file->flags & OS_O_ACCMODE) == OS_O_WRONLY)
		return -EBADF;
	if (file->node->type == VNODE_DIRECTORY)
		return -EISDIR;
	if (file->node->operations->read == NULL)
		return -EBADF;
	return file->node->operations->read(file->node, offset, buffer, length,
	    read_length);
}

static int
prepare_node_write(struct vnode *node, uint32_t uid)
{
	if (uid == 0 || node->type != VNODE_REGULAR || (node->mode & 06000U) == 0)
		return 0;
	if (node->operations->chmod == NULL)
		return -EROFS;
	/* A writable descriptor permits data changes, not retaining the owner's
	 * set-ID authority on content supplied by another process. */
	return node->operations->chmod(node, node->mode & ~06000U);
}

static int
file_prepare_write(void *context, uint32_t uid)
{
	struct vfs_file_context *file = context;
	if ((file->flags & OS_O_ACCMODE) == OS_O_RDONLY)
		return -EBADF;
	if (file->node->operations->write == NULL)
		return -EROFS;
	return prepare_node_write(file->node, uid);
}

static int
file_write(void *context, uint64_t offset, const void *buffer, size_t length,
	size_t *write_length)
{
	struct vfs_file_context *file = context;

	if ((file->flags & OS_O_ACCMODE) == OS_O_RDONLY)
		return -EBADF;
	if (file->node->type == VNODE_DIRECTORY)
		return -EISDIR;
	if (file->node->operations->write == NULL)
		return -EROFS;
	return file->node->operations->write(file->node, offset, buffer, length,
	    write_length);
}

static int
file_readdir(void *context, uint64_t index, struct vfs_dirent *entry)
{
	struct vfs_file_context *file = context;

	if (file->node->type != VNODE_DIRECTORY)
		return -ENOTDIR;
	if ((file->flags & OS_O_ACCMODE) != OS_O_RDONLY)
		return -EBADF;
	if (file->node->operations->readdir == NULL)
		return -EBADF;
	return file->node->operations->readdir(file->node, index, entry);
}

static int
file_seek(void *context, uint64_t current, int64_t offset, int whence,
	uint64_t *result)
{
	struct vfs_file_context *file = context;
	uint64_t base;
	uint64_t target;

	if (file->node->type == VNODE_DIRECTORY && whence == VFS_SEEK_SET &&
	    offset == 0) {
		*result = 0;
		return 0;
	}
	if (file->node->type != VNODE_REGULAR &&
	    !(file->node->type == VNODE_DEVICE && file->node->operations->seekable))
		return -ESPIPE;
	switch (whence) {
	case VFS_SEEK_SET:
		base = 0;
		break;
	case VFS_SEEK_CUR:
		base = current;
		break;
	case VFS_SEEK_END:
		base = file->node->size;
		break;
	default:
		return -EINVAL;
	}
	if (offset < 0) {
		uint64_t magnitude = (uint64_t)(-(offset + 1)) + 1U;
		if (magnitude > base)
			return -EINVAL;
		target = base - magnitude;
	} else {
		if ((uint64_t)offset > UINT64_MAX - base)
			return -EOVERFLOW;
		target = base + (uint64_t)offset;
	}
	if (target > INT64_MAX)
		return -EOVERFLOW;
	*result = target;
	return 0;
}

static int
file_stat(void *context, struct fd_metadata *metadata)
{
	struct vfs_file_context *file = context;
	struct vnode *node = file->node;

	if (node->type != VNODE_REGULAR && node->type != VNODE_DIRECTORY &&
	    node->type != VNODE_DEVICE)
		return -EINVAL;
	*metadata = (struct fd_metadata){
		.size = node->size,
		.inode = node->inode,
		.mode = node->mode,
		.type = (uint32_t)node->type,
		.uid = node->uid,
		.gid = node->gid
	};
	return 0;
}

static int
file_chmod(void *context, uint32_t mode)
{
	struct vfs_file_context *file = context;
	return file->node->operations->chmod == NULL ? -EROFS :
	    file->node->operations->chmod(file->node, mode & 07777U);
}

static int
file_chown(void *context, uint32_t uid, uint32_t gid)
{
	struct vfs_file_context *file = context;
	struct vnode *node = file->node;
	return node->operations->chown == NULL ? -EROFS :
	    node->operations->chown(node, uid == UINT32_MAX ? node->uid : uid,
	    gid == UINT32_MAX ? node->gid : gid);
}

static int
file_lookup_at(void *context, const char *path, uint32_t uid, uint32_t gid,
	struct vnode **result)
{
	struct vfs_file_context *file = context;
	return vfs_lookup_from_as(file->node, path, uid, gid, result);
}

/* A lock belongs to an open file description, so dup/fork share ownership.
 * lock_guard serializes ownership transitions through a shared description;
 * the vnode atomic accounts for contention between separate descriptions.
 * Final close has exclusive context ownership through the object refcount. */
#define VFS_LOCK_EXCLUSIVE (1U << 31)

static void
file_unlock(struct vfs_file_context *file)
{
	if (file->node == NULL || file->lock == 0)
		return;
	__atomic_fetch_sub(&file->node->advisory_locks,
	    file->lock == OS_LOCK_EX ? VFS_LOCK_EXCLUSIVE : 1U, __ATOMIC_RELEASE);
	file->lock = 0;
	fd_readiness_wake();
}

static int
file_flock_locked(struct vfs_file_context *file, uint32_t operation)
{
	uint32_t desired = operation & ~OS_LOCK_NB;

	if (file->node->type != VNODE_REGULAR && file->node->type != VNODE_DIRECTORY)
		return -EOPNOTSUPP;
	if (desired == file->lock)
		return 0;
	/* Conversion releases the old lock before trying to acquire the new one. */
	file_unlock(file);
	if (desired == OS_LOCK_UN)
		return 0;
	uint32_t observed = __atomic_load_n(&file->node->advisory_locks, __ATOMIC_ACQUIRE);
	for (;;) {
		if ((observed & VFS_LOCK_EXCLUSIVE) != 0 ||
		    (desired == OS_LOCK_EX && observed != 0))
			return -EAGAIN;
		uint32_t next = desired == OS_LOCK_EX ? VFS_LOCK_EXCLUSIVE : observed + 1U;
		if (next == VFS_LOCK_EXCLUSIVE && desired == OS_LOCK_SH)
			return -ENOLCK;
		if (__atomic_compare_exchange_n(&file->node->advisory_locks, &observed,
		    next, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
			file->lock = desired;
			return 0;
		}
	}
}

static int
file_flock(void *context, uint32_t operation)
{
	struct vfs_file_context *file = context;
	uint64_t flags = spinlock_lock_irqsave(&file->lock_guard);
	int result = file_flock_locked(file, operation);
	spinlock_unlock_irqrestore(&file->lock_guard, flags);
	return result;
}

static void
file_close(void *context)
{
	struct vfs_file_context *file = context;

	file_unlock(file);
	vnode_put(file->node);
	(void)kheap_free(file);
}

static int
file_ioctl(void *context, uint64_t request, void *argument)
{
	struct vfs_file_context *file = context;
	if (file->node->operations->ioctl == NULL)
		return -ENOTTY;
	return file->node->operations->ioctl(file->node, request, argument);
}

static int
file_sync(void *context)
{
	struct vfs_file_context *file = context;
	return file->node->operations->sync
	    ? file->node->operations->sync(file->node)
	    : -EOPNOTSUPP;
}

static const struct fd_operations vfs_file_operations = {.sync = file_sync,
    .flock = file_flock,
    .ioctl = file_ioctl,
    .read = file_read,
    .write = file_write,
    .prepare_write = file_prepare_write,
    .readdir = file_readdir,
    .seek = file_seek,
    .stat = file_stat,
    .chmod = file_chmod,
    .chown = file_chown,
    .lookup_at = file_lookup_at,
    .close = file_close};

/* Resolve creation from the held directory node, without rechecking ancestors
 * or substituting another directory that later occupies a cached pathname. */
static int
create_from_as(struct vnode *directory, const char *path, uint32_t mode,
 uint32_t uid, uint32_t gid, struct vnode **result)
{
 char parent_path[VFS_PATH_MAX];
 size_t length = strlen(path);
 if (!length) return -ENOENT;
 if (length >= sizeof(parent_path)) return -ENAMETOOLONG;
 if (path[length-1] == '/') return -ENOTDIR;
 memcpy(parent_path,path,length+1);
 char *name = strrchr(parent_path,'/');
 struct vnode *parent;
 int error;
 if (name != NULL) {
  *name++ = 0;
  error = vfs_lookup_from_as(directory,parent_path,uid,gid,&parent);
 } else {
  name = parent_path;
  error = vfs_lookup_from_as(directory,".",uid,gid,&parent);
 }
 if (error) return error;
 if (!strcmp(name,".") || !strcmp(name,"..")) error = -EEXIST;
 else if (parent->type != VNODE_DIRECTORY) error = -ENOTDIR;
 else if (!parent->operations->create) error = -EROFS;
 else if (!vfs_access(parent,uid,gid,VFS_ACCESS_WRITE|VFS_ACCESS_EXEC)) error = -EACCES;
 else {
  uint32_t owner_gid = parent->mode & 02000U ? parent->gid : gid;
  if (uid && owner_gid != gid) mode &= ~02000U;
  error = parent->operations->create(parent,name,strlen(name),VNODE_REGULAR,mode,
      uid,owner_gid,result);
 }
 vnode_put(parent);
 return error;
}

static int
open_from_as(struct vnode *directory, const char *path, uint32_t flags,
 uint32_t mode, uint32_t uid, uint32_t gid, struct fd_object **result)

{
	const uint32_t allowed = OS_O_ACCMODE | OS_O_CREAT | OS_O_EXCL | OS_O_TRUNC |
	    OS_O_DIRECTORY | OS_O_NONBLOCK | OS_O_APPEND | OS_O_CLOEXEC;
	struct vfs_file_context *context;
	struct vnode *node = NULL;
	struct fd_object *file;
	char canonical[VFS_PATH_MAX];
	bool created = false;
	int error;

	if (result == NULL || (flags & ~allowed) != 0 ||
	    (flags & OS_O_ACCMODE) == OS_O_ACCMODE ||
	    ((flags & (OS_O_CREAT | OS_O_DIRECTORY)) ==
	    (OS_O_CREAT | OS_O_DIRECTORY)) ||
	    ((flags & OS_O_TRUNC) != 0 &&
	    (flags & OS_O_ACCMODE) == OS_O_RDONLY))
		return -EINVAL;
	*result = NULL;
	if (directory == NULL) error = canonicalize_path(path, canonical, uid, gid);
	else {
		error = !path || !*path ? -ENOENT :
		    strlen(path) >= VFS_PATH_MAX ? -ENAMETOOLONG : 0;
	}
	if (error != 0)
		return error;
	/* Allocate the open-file resources before any create/truncate side
	 * effect. Once attached, the context owns the lookup's vnode reference. */
	context = kheap_alloc(sizeof(*context));
	if (context == NULL)
		return -ENOMEM;
	context->node = NULL;
	context->flags = flags;
	context->lock = 0;
	context->lock_guard = (struct spinlock)SPINLOCK_INITIALIZER;
	file = fd_object_create(&vfs_file_operations, context);
	if (file == NULL) {
		(void)kheap_free(context);
		return -ENOMEM;
	}
	file->status_flags = flags & (OS_O_ACCMODE | OS_O_NONBLOCK | OS_O_APPEND);
	error = directory ? vfs_lookup_from_as(directory,path,uid,gid,&node) :
	    vfs_lookup_as(canonical, uid, gid, &node);
	context->node = node;
	if (error == 0 && (flags & (OS_O_CREAT | OS_O_EXCL)) ==
	    (OS_O_CREAT | OS_O_EXCL)) {
		error = -EEXIST;
		goto fail;
	}
	if (error == -ENOENT && (flags & OS_O_CREAT) != 0) {
		error = directory ? create_from_as(directory,path,mode,uid,gid,&node) :
		    vfs_create_path_as(path, VNODE_REGULAR, mode, uid, gid, &node);
		context->node = node;
		created = error == 0;
	}
	if (error != 0)
		goto fail;
	if (node->type == VNODE_SOCKET) {
		error = -ENXIO;
		goto fail;
	}
	if (node->type == VNODE_DIRECTORY &&
	    (flags & OS_O_ACCMODE) != OS_O_RDONLY) {
		error = -EISDIR;
		goto fail;
	}
	if ((flags & OS_O_DIRECTORY) != 0 && node->type != VNODE_DIRECTORY) {
		error = -ENOTDIR;
		goto fail;
	}
	{
		unsigned int requested = 0;
		if ((flags & OS_O_ACCMODE) == OS_O_RDONLY ||
		    (flags & OS_O_ACCMODE) == OS_O_RDWR)
			requested |= VFS_ACCESS_READ;
		if ((flags & OS_O_ACCMODE) == OS_O_WRONLY ||
		    (flags & OS_O_ACCMODE) == OS_O_RDWR)
			requested |= VFS_ACCESS_WRITE;
		/* The parent-directory check authorizes the descriptor of a new
		 * file even when the creation mode itself grants no further access. */
		if (!created && !vfs_access(node, uid, gid, requested)) {
			error = -EACCES;
			goto fail;
		}
	}
	if ((flags & OS_O_ACCMODE) != OS_O_RDONLY &&
	    node->operations->write == NULL && node->operations->open_device == NULL) {
		error = -EROFS;
		goto fail;
	}
	if ((flags & OS_O_TRUNC) != 0) {
		if (node->type == VNODE_DIRECTORY || node->operations->truncate == NULL) {
			error = node->type == VNODE_DIRECTORY ? -EISDIR : -EROFS;
			goto fail;
		}
		error = prepare_node_write(node, uid);
		if (error == 0)
			error = node->operations->truncate(node, 0);
		if (error != 0)
			goto fail;
	}
    if (node->operations->open_device != NULL) {
        struct fd_object *device = NULL;
        error = node->operations->open_device(node, flags & ~OS_O_CLOEXEC, &device);
        if (error != 0) goto fail;
        if (device == NULL) { error = -ENOMEM; goto fail; }
        device->status_flags = flags & (OS_O_ACCMODE | OS_O_NONBLOCK | OS_O_APPEND);
        fd_object_put(file);
        *result = device;
        return 0;
    }
	*result = file;
	return 0;
fail:
	fd_object_put(file);
	return error;
}

int
vfs_open_as(const char *path, uint32_t flags, uint32_t mode,
 uint32_t uid, uint32_t gid, struct fd_object **result)
{
 return open_from_as(NULL,path,flags,mode,uid,gid,result);
}

int
vfs_open_from_as(struct vnode *directory, const char *path, uint32_t flags,
 uint32_t mode, uint32_t uid, uint32_t gid, struct fd_object **result)
{
 if (path && path[0]=='/') return vfs_open_as(path,flags,mode,uid,gid,result);
 return open_from_as(directory,path,flags,mode,uid,gid,result);
}

int
vfs_open(const char *path, uint32_t flags, uint32_t mode,
	struct fd_object **result)
{
	return vfs_open_as(path, flags, mode, 0, 0, result);
}
