#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

struct mosaic_directory {
    DIR* handle;
    char* path;
};

struct mosaic_mapping {
    unsigned char* data;
    size_t length;
    int writable;
};

static long long handle_of(void* pointer) {
    return (long long)(size_t)pointer;
}

static void* pointer_of(long long handle) {
    return (void*)(size_t)handle;
}

static long long stat_modified_ns(const struct stat* info) {
#if defined(__APPLE__)
    return (long long)info->st_mtimespec.tv_sec * 1000000000LL + info->st_mtimespec.tv_nsec;
#else
    return (long long)info->st_mtim.tv_sec * 1000000000LL + info->st_mtim.tv_nsec;
#endif
}

int mosaic_fs_metadata(
    const char* path,
    int follow_links,
    unsigned long long* size,
    long long* modified_ns,
    unsigned long long* inode,
    unsigned int* mode,
    int* kind
) {
    struct stat info;
    int status = follow_links ? stat(path, &info) : lstat(path, &info);
    if (status != 0) {
        return -1;
    }
    if (size != NULL) {
        *size = (unsigned long long)info.st_size;
    }
    if (modified_ns != NULL) {
        *modified_ns = stat_modified_ns(&info);
    }
    if (inode != NULL) {
        *inode = (unsigned long long)info.st_ino;
    }
    if (mode != NULL) {
        *mode = (unsigned int)(info.st_mode & 07777);
    }
    if (kind != NULL) {
        int file_kind = MOSAIC_FS_KIND_OTHER;
        if (S_ISREG(info.st_mode)) {
            file_kind = MOSAIC_FS_KIND_FILE;
        } else if (S_ISDIR(info.st_mode)) {
            file_kind = MOSAIC_FS_KIND_DIRECTORY;
        } else if (S_ISLNK(info.st_mode)) {
            file_kind = MOSAIC_FS_KIND_SYMLINK;
        }
        *kind = file_kind;
    }
    return 0;
}

void* mosaic_fs_file_open(const char* path, int create) {
    return fopen(path, create ? "wb" : "rb");
}

void* mosaic_fs_file_temporary(void) {
    return tmpfile();
}

long long mosaic_fs_file_read(void* stream, unsigned char* buffer, size_t length) {
    if (stream == NULL || (buffer == NULL && length != 0)) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    size_t count = fread(buffer, 1, length, (FILE*)stream);
    if (count == 0 && ferror((FILE*)stream) != 0) {
        return -1;
    }
    return (long long)count;
}

long long mosaic_fs_file_write(void* stream, const unsigned char* data, size_t length) {
    if (stream == NULL || (data == NULL && length != 0)) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    size_t count = fwrite(data, 1, length, (FILE*)stream);
    if (count == 0 && ferror((FILE*)stream) != 0) {
        return -1;
    }
    return (long long)count;
}

int mosaic_fs_file_seek_start(void* stream, long long offset) {
    if (stream == NULL) {
        return -1;
    }
    return fseeko((FILE*)stream, (off_t)offset, SEEK_SET) == 0 ? 0 : -1;
}

long long mosaic_fs_file_tell(void* stream) {
    if (stream == NULL) {
        return -1;
    }
    off_t position = ftello((FILE*)stream);
    return position < 0 ? -1 : (long long)position;
}

int mosaic_fs_file_flush(void* stream) {
    if (stream == NULL) {
        return -1;
    }
    return fflush((FILE*)stream) == 0 ? 0 : -1;
}

int mosaic_fs_file_close(void* stream) {
    if (stream == NULL) {
        return -1;
    }
    int flushed = fflush((FILE*)stream);
    int closed = fclose((FILE*)stream);
    return flushed == 0 && closed == 0 ? 0 : -1;
}

void mosaic_fs_file_abandon(void* stream) {
    if (stream != NULL) {
        fclose((FILE*)stream);
    }
}

int mosaic_fs_create_directory(const char* path) {
    return mkdir(path, 0777) == 0 ? 0 : -1;
}

int mosaic_fs_ownership(
    const char* path,
    int follow_links,
    unsigned int* user,
    unsigned int* group
) {
    if (path == NULL) {
        return -1;
    }
    struct stat info;
    int status = follow_links ? stat(path, &info) : lstat(path, &info);
    if (status != 0) {
        return -1;
    }
    if (user != NULL) {
        *user = (unsigned int)info.st_uid;
    }
    if (group != NULL) {
        *group = (unsigned int)info.st_gid;
    }
    return 0;
}

int mosaic_fs_set_ownership(
    const char* path,
    int follow_links,
    unsigned int user,
    unsigned int group
) {
    if (path == NULL) {
        return -1;
    }
    uid_t user_id = (uid_t)user;
    gid_t group_id = (gid_t)group;
    if ((unsigned int)user_id != user || (unsigned int)group_id != group) {
        return -1;
    }
    int status = follow_links ? chown(path, user_id, group_id) : lchown(path, user_id, group_id);
    return status == 0 ? 0 : -1;
}

int mosaic_fs_set_permissions(const char* path, unsigned int mode) {
    if (path == NULL || (mode & ~07777U) != 0) {
        return -1;
    }
    return chmod(path, (mode_t)mode) == 0 ? 0 : -1;
}

int mosaic_fs_remove(const char* path) {
    return remove(path) == 0 ? 0 : -1;
}

int mosaic_fs_rename(const char* old_path, const char* new_path) {
    return rename(old_path, new_path) == 0 ? 0 : -1;
}

int mosaic_fs_file_sync(void* stream) {
    if (stream == NULL) {
        return -1;
    }
    FILE* file = (FILE*)stream;
    if (fflush(file) != 0) {
        return -1;
    }
    int descriptor = fileno(file);
    if (descriptor < 0) {
        return -1;
    }
    return fsync(descriptor) == 0 ? 0 : -1;
}

mosaic_fs_handle mosaic_fs_directory_open(const char* path) {
    DIR* handle = opendir(path);
    if (handle == NULL) {
        return -1;
    }
    struct mosaic_directory* directory =
        (struct mosaic_directory*)malloc(sizeof(struct mosaic_directory));
    if (directory == NULL) {
        closedir(handle);
        return -1;
    }
    size_t length = strlen(path);
    directory->path = (char*)malloc(length + 1);
    if (directory->path == NULL) {
        closedir(handle);
        free(directory);
        return -1;
    }
    memcpy(directory->path, path, length + 1);
    directory->handle = handle;
    return handle_of(directory);
}

static int entry_kind(const struct mosaic_directory* directory, const struct dirent* entry) {
#if defined(DT_REG)
    if (entry->d_type == DT_REG) {
        return MOSAIC_FS_KIND_FILE;
    }
    if (entry->d_type == DT_DIR) {
        return MOSAIC_FS_KIND_DIRECTORY;
    }
    if (entry->d_type == DT_LNK) {
        return MOSAIC_FS_KIND_SYMLINK;
    }
    if (entry->d_type != DT_UNKNOWN) {
        return MOSAIC_FS_KIND_OTHER;
    }
#else
    (void)entry;
#endif
    size_t directory_length = strlen(directory->path);
    size_t name_length = strlen(entry->d_name);
    int separator = directory_length > 0 && directory->path[directory_length - 1] != '/';
    char* joined = (char*)malloc(directory_length + (size_t)separator + name_length + 1);
    if (joined == NULL) {
        return MOSAIC_FS_KIND_OTHER;
    }
    memcpy(joined, directory->path, directory_length);
    size_t offset = directory_length;
    if (separator) {
        joined[offset] = '/';
        offset += 1;
    }
    memcpy(joined + offset, entry->d_name, name_length + 1);
    struct stat info;
    int kind = MOSAIC_FS_KIND_OTHER;
    if (lstat(joined, &info) == 0) {
        if (S_ISREG(info.st_mode)) {
            kind = MOSAIC_FS_KIND_FILE;
        } else if (S_ISDIR(info.st_mode)) {
            kind = MOSAIC_FS_KIND_DIRECTORY;
        } else if (S_ISLNK(info.st_mode)) {
            kind = MOSAIC_FS_KIND_SYMLINK;
        }
    }
    free(joined);
    return kind;
}

int mosaic_fs_directory_next(
    mosaic_fs_handle handle,
    char* name,
    size_t capacity,
    size_t* name_length,
    int* kind
) {
    struct mosaic_directory* directory = (struct mosaic_directory*)pointer_of(handle);
    if (directory == NULL) {
        return -1;
    }
    struct dirent* entry = NULL;
    while ((entry = readdir(directory->handle)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        size_t length = strlen(entry->d_name);
        if (name_length != NULL) {
            *name_length = length;
        }
        if (capacity <= length) {
            return -2;
        }
        memcpy(name, entry->d_name, length + 1);
        if (kind != NULL) {
            *kind = entry_kind(directory, entry);
        }
        return 1;
    }
    return 0;
}

int mosaic_fs_directory_close(mosaic_fs_handle handle) {
    struct mosaic_directory* directory = (struct mosaic_directory*)pointer_of(handle);
    if (directory == NULL) {
        return -1;
    }
    int status = closedir(directory->handle);
    free(directory->path);
    free(directory);
    return status == 0 ? 0 : -1;
}

mosaic_fs_handle mosaic_fs_map(const char* path, int writable) {
    int descriptor = open(path, writable ? O_RDWR : O_RDONLY);
    if (descriptor < 0) {
        return -1;
    }
    struct stat info;
    if (fstat(descriptor, &info) != 0 || info.st_size < 0 ||
        (unsigned long long)info.st_size > (unsigned long long)SIZE_MAX) {
        close(descriptor);
        return -1;
    }
    struct mosaic_mapping* mapping = (struct mosaic_mapping*)malloc(sizeof(struct mosaic_mapping));
    if (mapping == NULL) {
        close(descriptor);
        return -1;
    }
    mapping->length = (size_t)info.st_size;
    mapping->writable = writable;
    mapping->data = NULL;
    if (mapping->length != 0) {
        int protection = PROT_READ | (writable ? PROT_WRITE : 0);
        void* address = mmap(NULL, mapping->length, protection, MAP_SHARED, descriptor, 0);
        if (address == MAP_FAILED) {
            close(descriptor);
            free(mapping);
            return -1;
        }
        mapping->data = (unsigned char*)address;
    }
    close(descriptor);
    return handle_of(mapping);
}

unsigned char* mosaic_fs_mapping_data(mosaic_fs_handle handle) {
    struct mosaic_mapping* mapping = (struct mosaic_mapping*)pointer_of(handle);
    return mapping == NULL ? NULL : mapping->data;
}

size_t mosaic_fs_mapping_length(mosaic_fs_handle handle) {
    struct mosaic_mapping* mapping = (struct mosaic_mapping*)pointer_of(handle);
    return mapping == NULL ? 0 : mapping->length;
}

int mosaic_fs_mapping_flush(mosaic_fs_handle handle) {
    struct mosaic_mapping* mapping = (struct mosaic_mapping*)pointer_of(handle);
    if (mapping == NULL) {
        return -1;
    }
    if (!mapping->writable || mapping->data == NULL || mapping->length == 0) {
        return 0;
    }
    return msync(mapping->data, mapping->length, MS_SYNC) == 0 ? 0 : -1;
}

int mosaic_fs_mapping_close(mosaic_fs_handle handle) {
    struct mosaic_mapping* mapping = (struct mosaic_mapping*)pointer_of(handle);
    if (mapping == NULL) {
        return -1;
    }
    int status = 0;
    if (mapping->data != NULL && munmap(mapping->data, mapping->length) != 0) {
        status = -1;
    }
    free(mapping);
    return status;
}

int mosaic_fs_temporary_directory(
    const char* prefix,
    size_t prefix_length,
    char* path,
    size_t capacity,
    size_t* path_length
) {
    const char* base = getenv("TMPDIR");
    if (base == NULL || base[0] == '\0') {
        base = "/tmp";
    }
    size_t base_length = strlen(base);
    int separator = base_length > 0 && base[base_length - 1] != '/';
    size_t total = base_length + (size_t)separator + prefix_length + 6;
    char* template = (char*)malloc(total + 1);
    if (template == NULL) {
        return -1;
    }
    memcpy(template, base, base_length);
    size_t offset = base_length;
    if (separator) {
        template[offset] = '/';
        offset += 1;
    }
    if (prefix_length != 0) {
        memcpy(template + offset, prefix, prefix_length);
        offset += prefix_length;
    }
    memcpy(template + offset, "XXXXXX", 7);
    if (mkdtemp(template) == NULL) {
        free(template);
        return -1;
    }
    size_t length = strlen(template);
    if (path_length != NULL) {
        *path_length = length;
    }
    if (capacity <= length) {
        rmdir(template);
        free(template);
        return -2;
    }
    memcpy(path, template, length + 1);
    free(template);
    return 0;
}

static int copy_resolved_path(char* resolved, char* out, size_t capacity, size_t* out_length) {
    size_t length = strlen(resolved);
    if (out_length != NULL) {
        *out_length = length;
    }
    if (capacity <= length) {
        return -2;
    }
    memcpy(out, resolved, length + 1);
    return 0;
}

int mosaic_fs_canonicalize_with(
    const char* path,
    int follow_links,
    char* out,
    size_t capacity,
    size_t* out_length
) {
    if (path == NULL || out == NULL) {
        return -1;
    }
    size_t length = strlen(path);
    if (length == 0) {
        return -1;
    }
    if (!follow_links && path[length - 1] != '/') {
        struct stat info;
        if (lstat(path, &info) != 0) {
            return errno == ELOOP ? -3 : -1;
        }
        if (S_ISLNK(info.st_mode)) {
            const char* slash = strrchr(path, '/');
            const char* base = path;
            const char* parent = ".";
            size_t parent_length = 1;
            if (slash != NULL) {
                base = slash + 1;
                if (slash == path) {
                    parent = "/";
                    parent_length = 1;
                } else {
                    parent = path;
                    parent_length = (size_t)(slash - path);
                }
            }
            char* parent_copy = (char*)malloc(parent_length + 1);
            if (parent_copy == NULL) {
                return -1;
            }
            memcpy(parent_copy, parent, parent_length);
            parent_copy[parent_length] = '\0';
            char* resolved_parent = realpath(parent_copy, NULL);
            int parent_error = errno;
            free(parent_copy);
            if (resolved_parent == NULL) {
                return parent_error == ELOOP ? -3 : -1;
            }
            size_t resolved_length = strlen(resolved_parent);
            size_t base_length = strlen(base);
            int separator =
                resolved_length > 0 && resolved_parent[resolved_length - 1] != '/' ? 1 : 0;
            size_t total = resolved_length + (size_t)separator + base_length;
            if (out_length != NULL) {
                *out_length = total;
            }
            if (capacity <= total) {
                free(resolved_parent);
                return -2;
            }
            memcpy(out, resolved_parent, resolved_length);
            size_t offset = resolved_length;
            if (separator != 0) {
                out[offset] = '/';
                offset += 1;
            }
            memcpy(out + offset, base, base_length);
            out[total] = '\0';
            free(resolved_parent);
            return 0;
        }
    }
    char* resolved = realpath(path, NULL);
    if (resolved == NULL) {
        return errno == ELOOP ? -3 : -1;
    }
    int status = copy_resolved_path(resolved, out, capacity, out_length);
    free(resolved);
    return status;
}

int mosaic_fs_canonicalize(const char* path, char* out, size_t capacity, size_t* out_length) {
    return mosaic_fs_canonicalize_with(path, 1, out, capacity, out_length);
}

#include "mosaic_fs_posix_xattr.inc"

int mosaic_fs_symlink_file(const char* target, const char* link_path) {
    if (target == NULL || link_path == NULL) {
        return -1;
    }
    return symlink(target, link_path) == 0 ? 0 : -1;
}

int mosaic_fs_symlink_directory(const char* target, const char* link_path) {
    return mosaic_fs_symlink_file(target, link_path);
}

int mosaic_fs_read_link(const char* path, char* out, size_t capacity, size_t* out_length) {
    if (path == NULL || out == NULL) {
        return -1;
    }
    size_t buffer_size = 256;
    while (buffer_size <= 1048576) {
        char* buffer = (char*)malloc(buffer_size);
        if (buffer == NULL) {
            return -1;
        }
        ssize_t count = readlink(path, buffer, buffer_size);
        if (count < 0) {
            free(buffer);
            return -1;
        }
        if ((size_t)count < buffer_size) {
            size_t length = (size_t)count;
            if (out_length != NULL) {
                *out_length = length;
            }
            if (capacity <= length) {
                free(buffer);
                return -2;
            }
            memcpy(out, buffer, length);
            out[length] = '\0';
            free(buffer);
            return 0;
        }
        free(buffer);
        buffer_size *= 2;
    }
    return -1;
}
