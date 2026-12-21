#include <sys/xattr.h>

#if defined(__linux__) || defined(__APPLE__)

static char* copy_xattr_name(const char* name, size_t length) {
    if (name == NULL || length == 0 || memchr(name, '\0', length) != NULL) {
        return NULL;
    }
    char* copy = (char*)malloc(length + 1);
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, name, length);
    copy[length] = '\0';
    return copy;
}

static int xattr_missing_error(int error) {
#ifdef ENOATTR
    if (error == ENOATTR) {
        return 1;
    }
#endif
#ifdef ENODATA
    if (error == ENODATA) {
        return 1;
    }
#endif
    return 0;
}

static int xattr_map_error(int error) {
    if (error == ELOOP) {
        return -3;
    }
    if (error == ENOTSUP) {
        return -4;
    }
#ifdef EOPNOTSUPP
    if (error == EOPNOTSUPP) {
        return -4;
    }
#endif
    return -1;
}

#if defined(__APPLE__)
static ssize_t mosaic_xattr_get(const char* path, const char* name, void* value, size_t size) {
    return getxattr(path, name, value, size, 0, 0);
}

static int mosaic_xattr_set(const char* path, const char* name, const void* value, size_t size) {
    return setxattr(path, name, value, size, 0, 0);
}

static int mosaic_xattr_remove(const char* path, const char* name) {
    return removexattr(path, name, 0);
}

static ssize_t mosaic_xattr_list(const char* path, char* names, size_t size) {
    return listxattr(path, names, size, 0);
}
#else
static ssize_t mosaic_xattr_get(const char* path, const char* name, void* value, size_t size) {
    return getxattr(path, name, value, size);
}

static int mosaic_xattr_set(const char* path, const char* name, const void* value, size_t size) {
    return setxattr(path, name, value, size, 0);
}

static int mosaic_xattr_remove(const char* path, const char* name) {
    return removexattr(path, name);
}

static ssize_t mosaic_xattr_list(const char* path, char* names, size_t size) {
    return listxattr(path, names, size);
}
#endif

int mosaic_fs_get_xattr(
    const char* path,
    const char* name,
    size_t name_length,
    unsigned char* value,
    size_t capacity,
    size_t* value_length
) {
    if (path == NULL || value_length == NULL || (value == NULL && capacity != 0)) {
        return -1;
    }
    char* attr = copy_xattr_name(name, name_length);
    if (attr == NULL) {
        return -1;
    }
    ssize_t size = mosaic_xattr_get(path, attr, NULL, 0);
    if (size < 0) {
        int error = errno;
        free(attr);
        if (xattr_missing_error(error)) {
            return 0;
        }
        return xattr_map_error(error);
    }
    *value_length = (size_t)size;
    if (capacity < (size_t)size) {
        free(attr);
        return -2;
    }
    if (size != 0) {
        ssize_t count = mosaic_xattr_get(path, attr, value, (size_t)size);
        if (count < 0) {
            int error = errno;
            free(attr);
            if (xattr_missing_error(error)) {
                return 0;
            }
            return xattr_map_error(error);
        }
        *value_length = (size_t)count;
    }
    free(attr);
    return 1;
}

int mosaic_fs_set_xattr(
    const char* path,
    const char* name,
    size_t name_length,
    const unsigned char* value,
    size_t value_length
) {
    if (path == NULL || (value == NULL && value_length != 0)) {
        return -1;
    }
    char* attr = copy_xattr_name(name, name_length);
    if (attr == NULL) {
        return -1;
    }
    int status = mosaic_xattr_set(path, attr, value, value_length);
    int error = errno;
    free(attr);
    return status == 0 ? 0 : xattr_map_error(error);
}

int mosaic_fs_remove_xattr(const char* path, const char* name, size_t name_length) {
    if (path == NULL) {
        return -1;
    }
    char* attr = copy_xattr_name(name, name_length);
    if (attr == NULL) {
        return -1;
    }
    int status = mosaic_xattr_remove(path, attr);
    int error = errno;
    free(attr);
    return status == 0 ? 0 : xattr_map_error(error);
}

int mosaic_fs_list_xattrs(const char* path, char* names, size_t capacity, size_t* names_length) {
    if (path == NULL || names_length == NULL || (names == NULL && capacity != 0)) {
        return -1;
    }
    ssize_t size = mosaic_xattr_list(path, NULL, 0);
    if (size < 0) {
        return xattr_map_error(errno);
    }
    *names_length = (size_t)size;
    if (capacity < (size_t)size) {
        return -2;
    }
    if (size != 0) {
        ssize_t count = mosaic_xattr_list(path, names, (size_t)size);
        if (count < 0) {
            return xattr_map_error(errno);
        }
        *names_length = (size_t)count;
    }
    return 0;
}

#else

int mosaic_fs_get_xattr(
    const char* path,
    const char* name,
    size_t name_length,
    unsigned char* value,
    size_t capacity,
    size_t* value_length
) {
    (void)path;
    (void)name;
    (void)name_length;
    (void)value;
    (void)capacity;
    (void)value_length;
    return -4;
}

int mosaic_fs_set_xattr(
    const char* path,
    const char* name,
    size_t name_length,
    const unsigned char* value,
    size_t value_length
) {
    (void)path;
    (void)name;
    (void)name_length;
    (void)value;
    (void)value_length;
    return -4;
}

int mosaic_fs_remove_xattr(const char* path, const char* name, size_t name_length) {
    (void)path;
    (void)name;
    (void)name_length;
    return -4;
}

int mosaic_fs_list_xattrs(const char* path, char* names, size_t capacity, size_t* names_length) {
    (void)path;
    (void)names;
    (void)capacity;
    (void)names_length;
    return -4;
}

#endif
