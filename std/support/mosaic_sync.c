#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif

#if !defined(_WIN32)
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "mosaic_sync.h"

#include <stdlib.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

struct mosaic_mutex {
    SRWLOCK lock;
};

struct mosaic_rwlock {
    SRWLOCK lock;
};

struct mosaic_condvar {
    CONDITION_VARIABLE condition;
};

static long long handle_of(void* pointer) {
    return (long long)(size_t)pointer;
}

static void* pointer_of(long long handle) {
    return (void*)(size_t)handle;
}

mosaic_sync_handle mosaic_sync_mutex_new(void) {
    struct mosaic_mutex* mutex = (struct mosaic_mutex*)malloc(sizeof(struct mosaic_mutex));
    if (mutex == NULL) {
        return 0;
    }
    InitializeSRWLock(&mutex->lock);
    return handle_of(mutex);
}

int mosaic_sync_mutex_lock(mosaic_sync_handle handle) {
    struct mosaic_mutex* mutex = (struct mosaic_mutex*)pointer_of(handle);
    if (mutex == NULL) {
        return -1;
    }
    AcquireSRWLockExclusive(&mutex->lock);
    return 0;
}

int mosaic_sync_mutex_try_lock(mosaic_sync_handle handle) {
    struct mosaic_mutex* mutex = (struct mosaic_mutex*)pointer_of(handle);
    if (mutex == NULL) {
        return -1;
    }
    return TryAcquireSRWLockExclusive(&mutex->lock) ? 1 : 0;
}

int mosaic_sync_mutex_unlock(mosaic_sync_handle handle) {
    struct mosaic_mutex* mutex = (struct mosaic_mutex*)pointer_of(handle);
    if (mutex == NULL) {
        return -1;
    }
    ReleaseSRWLockExclusive(&mutex->lock);
    return 0;
}

void mosaic_sync_mutex_free(mosaic_sync_handle handle) {
    free(pointer_of(handle));
}

mosaic_sync_handle mosaic_sync_rwlock_new(void) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)malloc(sizeof(struct mosaic_rwlock));
    if (lock == NULL) {
        return 0;
    }
    InitializeSRWLock(&lock->lock);
    return handle_of(lock);
}

int mosaic_sync_rwlock_read_lock(mosaic_sync_handle handle) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)pointer_of(handle);
    if (lock == NULL) {
        return -1;
    }
    AcquireSRWLockShared(&lock->lock);
    return 0;
}

int mosaic_sync_rwlock_try_read_lock(mosaic_sync_handle handle) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)pointer_of(handle);
    if (lock == NULL) {
        return -1;
    }
    return TryAcquireSRWLockShared(&lock->lock) ? 1 : 0;
}

int mosaic_sync_rwlock_read_unlock(mosaic_sync_handle handle) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)pointer_of(handle);
    if (lock == NULL) {
        return -1;
    }
    ReleaseSRWLockShared(&lock->lock);
    return 0;
}

int mosaic_sync_rwlock_write_lock(mosaic_sync_handle handle) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)pointer_of(handle);
    if (lock == NULL) {
        return -1;
    }
    AcquireSRWLockExclusive(&lock->lock);
    return 0;
}

int mosaic_sync_rwlock_try_write_lock(mosaic_sync_handle handle) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)pointer_of(handle);
    if (lock == NULL) {
        return -1;
    }
    return TryAcquireSRWLockExclusive(&lock->lock) ? 1 : 0;
}

int mosaic_sync_rwlock_write_unlock(mosaic_sync_handle handle) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)pointer_of(handle);
    if (lock == NULL) {
        return -1;
    }
    ReleaseSRWLockExclusive(&lock->lock);
    return 0;
}

void mosaic_sync_rwlock_free(mosaic_sync_handle handle) {
    free(pointer_of(handle));
}

mosaic_sync_handle mosaic_sync_condvar_new(void) {
    struct mosaic_condvar* condvar = (struct mosaic_condvar*)malloc(sizeof(struct mosaic_condvar));
    if (condvar == NULL) {
        return 0;
    }
    InitializeConditionVariable(&condvar->condition);
    return handle_of(condvar);
}

int mosaic_sync_condvar_wait(mosaic_sync_handle cond_handle, mosaic_sync_handle mutex_handle) {
    struct mosaic_condvar* condvar = (struct mosaic_condvar*)pointer_of(cond_handle);
    struct mosaic_mutex* mutex = (struct mosaic_mutex*)pointer_of(mutex_handle);
    if (condvar == NULL || mutex == NULL) {
        return -1;
    }
    if (!SleepConditionVariableSRW(&condvar->condition, &mutex->lock, INFINITE, 0)) {
        return -1;
    }
    return 0;
}

int mosaic_sync_condvar_signal(mosaic_sync_handle handle) {
    struct mosaic_condvar* condvar = (struct mosaic_condvar*)pointer_of(handle);
    if (condvar == NULL) {
        return -1;
    }
    WakeConditionVariable(&condvar->condition);
    return 0;
}

int mosaic_sync_condvar_broadcast(mosaic_sync_handle handle) {
    struct mosaic_condvar* condvar = (struct mosaic_condvar*)pointer_of(handle);
    if (condvar == NULL) {
        return -1;
    }
    WakeAllConditionVariable(&condvar->condition);
    return 0;
}

void mosaic_sync_condvar_free(mosaic_sync_handle handle) {
    free(pointer_of(handle));
}

#else
#include <errno.h>
#include <pthread.h>

struct mosaic_mutex {
    pthread_mutex_t lock;
};

struct mosaic_rwlock {
    pthread_rwlock_t lock;
};

struct mosaic_condvar {
    pthread_cond_t condition;
};

static long long handle_of(void* pointer) {
    return (long long)(size_t)pointer;
}

static void* pointer_of(long long handle) {
    return (void*)(size_t)handle;
}

mosaic_sync_handle mosaic_sync_mutex_new(void) {
    struct mosaic_mutex* mutex = (struct mosaic_mutex*)malloc(sizeof(struct mosaic_mutex));
    if (mutex == NULL) {
        return 0;
    }
    if (pthread_mutex_init(&mutex->lock, NULL) != 0) {
        free(mutex);
        return 0;
    }
    return handle_of(mutex);
}

int mosaic_sync_mutex_lock(mosaic_sync_handle handle) {
    struct mosaic_mutex* mutex = (struct mosaic_mutex*)pointer_of(handle);
    if (mutex == NULL) {
        return -1;
    }
    return pthread_mutex_lock(&mutex->lock) == 0 ? 0 : -1;
}

int mosaic_sync_mutex_try_lock(mosaic_sync_handle handle) {
    struct mosaic_mutex* mutex = (struct mosaic_mutex*)pointer_of(handle);
    if (mutex == NULL) {
        return -1;
    }
    int status = pthread_mutex_trylock(&mutex->lock);
    if (status == 0) {
        return 1;
    }
    return status == EBUSY ? 0 : -1;
}

int mosaic_sync_mutex_unlock(mosaic_sync_handle handle) {
    struct mosaic_mutex* mutex = (struct mosaic_mutex*)pointer_of(handle);
    if (mutex == NULL) {
        return -1;
    }
    return pthread_mutex_unlock(&mutex->lock) == 0 ? 0 : -1;
}

void mosaic_sync_mutex_free(mosaic_sync_handle handle) {
    struct mosaic_mutex* mutex = (struct mosaic_mutex*)pointer_of(handle);
    if (mutex == NULL) {
        return;
    }
    pthread_mutex_destroy(&mutex->lock);
    free(mutex);
}

mosaic_sync_handle mosaic_sync_rwlock_new(void) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)malloc(sizeof(struct mosaic_rwlock));
    if (lock == NULL) {
        return 0;
    }
    if (pthread_rwlock_init(&lock->lock, NULL) != 0) {
        free(lock);
        return 0;
    }
    return handle_of(lock);
}

int mosaic_sync_rwlock_read_lock(mosaic_sync_handle handle) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)pointer_of(handle);
    if (lock == NULL) {
        return -1;
    }
    return pthread_rwlock_rdlock(&lock->lock) == 0 ? 0 : -1;
}

int mosaic_sync_rwlock_try_read_lock(mosaic_sync_handle handle) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)pointer_of(handle);
    if (lock == NULL) {
        return -1;
    }
    int status = pthread_rwlock_tryrdlock(&lock->lock);
    if (status == 0) {
        return 1;
    }
    return status == EBUSY ? 0 : -1;
}

int mosaic_sync_rwlock_read_unlock(mosaic_sync_handle handle) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)pointer_of(handle);
    if (lock == NULL) {
        return -1;
    }
    return pthread_rwlock_unlock(&lock->lock) == 0 ? 0 : -1;
}

int mosaic_sync_rwlock_write_lock(mosaic_sync_handle handle) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)pointer_of(handle);
    if (lock == NULL) {
        return -1;
    }
    return pthread_rwlock_wrlock(&lock->lock) == 0 ? 0 : -1;
}

int mosaic_sync_rwlock_try_write_lock(mosaic_sync_handle handle) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)pointer_of(handle);
    if (lock == NULL) {
        return -1;
    }
    int status = pthread_rwlock_trywrlock(&lock->lock);
    if (status == 0) {
        return 1;
    }
    return status == EBUSY ? 0 : -1;
}

int mosaic_sync_rwlock_write_unlock(mosaic_sync_handle handle) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)pointer_of(handle);
    if (lock == NULL) {
        return -1;
    }
    return pthread_rwlock_unlock(&lock->lock) == 0 ? 0 : -1;
}

void mosaic_sync_rwlock_free(mosaic_sync_handle handle) {
    struct mosaic_rwlock* lock = (struct mosaic_rwlock*)pointer_of(handle);
    if (lock == NULL) {
        return;
    }
    pthread_rwlock_destroy(&lock->lock);
    free(lock);
}

mosaic_sync_handle mosaic_sync_condvar_new(void) {
    struct mosaic_condvar* condvar = (struct mosaic_condvar*)malloc(sizeof(struct mosaic_condvar));
    if (condvar == NULL) {
        return 0;
    }
    if (pthread_cond_init(&condvar->condition, NULL) != 0) {
        free(condvar);
        return 0;
    }
    return handle_of(condvar);
}

int mosaic_sync_condvar_wait(mosaic_sync_handle cond_handle, mosaic_sync_handle mutex_handle) {
    struct mosaic_condvar* condvar = (struct mosaic_condvar*)pointer_of(cond_handle);
    struct mosaic_mutex* mutex = (struct mosaic_mutex*)pointer_of(mutex_handle);
    if (condvar == NULL || mutex == NULL) {
        return -1;
    }
    return pthread_cond_wait(&condvar->condition, &mutex->lock) == 0 ? 0 : -1;
}

int mosaic_sync_condvar_signal(mosaic_sync_handle handle) {
    struct mosaic_condvar* condvar = (struct mosaic_condvar*)pointer_of(handle);
    if (condvar == NULL) {
        return -1;
    }
    return pthread_cond_signal(&condvar->condition) == 0 ? 0 : -1;
}

int mosaic_sync_condvar_broadcast(mosaic_sync_handle handle) {
    struct mosaic_condvar* condvar = (struct mosaic_condvar*)pointer_of(handle);
    if (condvar == NULL) {
        return -1;
    }
    return pthread_cond_broadcast(&condvar->condition) == 0 ? 0 : -1;
}

void mosaic_sync_condvar_free(mosaic_sync_handle handle) {
    struct mosaic_condvar* condvar = (struct mosaic_condvar*)pointer_of(handle);
    if (condvar == NULL) {
        return;
    }
    pthread_cond_destroy(&condvar->condition);
    free(condvar);
}

#endif
