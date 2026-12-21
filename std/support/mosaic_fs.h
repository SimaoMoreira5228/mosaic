#ifndef MOSAIC_FS_H
#define MOSAIC_FS_H

#include <stddef.h>

typedef long long mosaic_fs_handle;

enum {
    MOSAIC_FS_KIND_FILE = 0,
    MOSAIC_FS_KIND_DIRECTORY = 1,
    MOSAIC_FS_KIND_SYMLINK = 2,
    MOSAIC_FS_KIND_OTHER = 3,
};

int mosaic_fs_metadata(
    const char* path,
    int follow_links,
    unsigned long long* size,
    long long* modified_ns,
    unsigned long long* inode,
    unsigned int* mode,
    int* kind
);
void* mosaic_fs_file_open(const char* path, int create);
void* mosaic_fs_file_temporary(void);
long long mosaic_fs_file_read(void* stream, unsigned char* buffer, size_t length);
long long mosaic_fs_file_write(void* stream, const unsigned char* data, size_t length);
int mosaic_fs_file_seek_start(void* stream, long long offset);
long long mosaic_fs_file_tell(void* stream);
int mosaic_fs_file_flush(void* stream);
int mosaic_fs_file_close(void* stream);
void mosaic_fs_file_abandon(void* stream);
int mosaic_fs_create_directory(const char* path);
int mosaic_fs_remove(const char* path);
int mosaic_fs_rename(const char* old_path, const char* new_path);
int mosaic_fs_ownership(
    const char* path,
    int follow_links,
    unsigned int* user,
    unsigned int* group
);
int mosaic_fs_set_ownership(
    const char* path,
    int follow_links,
    unsigned int user,
    unsigned int group
);
int mosaic_fs_set_permissions(const char* path, unsigned int mode);
int mosaic_fs_canonicalize(const char* path, char* out, size_t capacity, size_t* out_length);
int mosaic_fs_canonicalize_with(
    const char* path,
    int follow_links,
    char* out,
    size_t capacity,
    size_t* out_length
);
int mosaic_fs_get_xattr(
    const char* path,
    const char* name,
    size_t name_length,
    unsigned char* value,
    size_t capacity,
    size_t* value_length
);
int mosaic_fs_set_xattr(
    const char* path,
    const char* name,
    size_t name_length,
    const unsigned char* value,
    size_t value_length
);
int mosaic_fs_remove_xattr(const char* path, const char* name, size_t name_length);
int mosaic_fs_list_xattrs(const char* path, char* names, size_t capacity, size_t* names_length);
int mosaic_fs_symlink_file(const char* target, const char* link_path);
int mosaic_fs_symlink_directory(const char* target, const char* link_path);
int mosaic_fs_read_link(const char* path, char* out, size_t capacity, size_t* out_length);
int mosaic_fs_file_sync(void* stream);

mosaic_fs_handle mosaic_fs_directory_open(const char* path);
int mosaic_fs_directory_next(
    mosaic_fs_handle directory,
    char* name,
    size_t capacity,
    size_t* name_length,
    int* kind
);
int mosaic_fs_directory_close(mosaic_fs_handle directory);

mosaic_fs_handle mosaic_fs_map(const char* path, int writable);
unsigned char* mosaic_fs_mapping_data(mosaic_fs_handle mapping);
size_t mosaic_fs_mapping_length(mosaic_fs_handle mapping);
int mosaic_fs_mapping_flush(mosaic_fs_handle mapping);
int mosaic_fs_mapping_close(mosaic_fs_handle mapping);

int mosaic_fs_temporary_directory(
    const char* prefix,
    size_t prefix_length,
    char* path,
    size_t capacity,
    size_t* path_length
);

#endif
