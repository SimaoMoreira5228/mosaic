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
    return _fseeki64((FILE*)stream, offset, SEEK_SET) == 0 ? 0 : -1;
}

long long mosaic_fs_file_tell(void* stream) {
    if (stream == NULL) {
        return -1;
    }
    __int64 position = _ftelli64((FILE*)stream);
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
        fclose(stream);
    }
}
