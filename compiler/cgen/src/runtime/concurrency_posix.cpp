#include "runtime/runtime.hpp"

namespace mosaic::cgen {

std::string_view runtime_concurrency_posix() {
    return R"MOSAIC(
typedef struct mo_thread_slot {
    pthread_t thread;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int finished;
    int detached;
    void* result;
    void* result_raw;
} mo_thread_slot;

typedef struct mo_thread_job {
    mo_thread_slot* slot;
    void (*worker)(void*, void*);
    void* env;
} mo_thread_job;

static void mo_thread_slot_cleanup(mo_thread_slot* slot);

static void* mo_thread_tramp(void* raw) {
    mo_thread_job* job = (mo_thread_job*)raw;
    mo_thread_slot* slot = job->slot;
    job->worker(job->env, slot->result);
    free(job->env);
    free(job);
    pthread_mutex_lock(&slot->mu);
    slot->finished = 1;
    int cleanup = slot->detached;
    pthread_cond_broadcast(&slot->cv);
    pthread_mutex_unlock(&slot->mu);
    if (cleanup) {
        mo_thread_slot_cleanup(slot);
    }
    return NULL;
}

static void* mo_align_alloc(uint64_t size, uint64_t align, void** raw_out) {
    void* raw;
    uintptr_t base;
    uintptr_t aligned;
    uintptr_t mask;
    if (size == 0) {
        size = 1;
    }
    if (align < sizeof(void*)) {
        align = sizeof(void*);
    }
    if (align == 0 || (align & (align - 1)) != 0) {
        align = sizeof(void*);
    }
    raw = malloc((size_t)size + (size_t)align);
    if (raw == NULL) {
        *raw_out = NULL;
        return NULL;
    }
    base = (uintptr_t)raw;
    mask = (uintptr_t)align - 1;
    aligned = (base + mask) & ~mask;
    *raw_out = raw;
    return (void*)aligned;
}

static void mo_thread_slot_cleanup(mo_thread_slot* slot) {
    free(slot->result_raw);
    pthread_cond_destroy(&slot->cv);
    pthread_mutex_destroy(&slot->mu);
    free(slot);
}

uint64_t mo_thread_spawn(void (*worker)(void*, void*), const void* env, uint64_t env_size, uint64_t result_size, uint64_t result_align, void (*drop_env)(void*)) {
    mo_thread_slot* slot;
    mo_thread_job* job;
    void* env_copy;
    size_t copy_size;
    slot = (mo_thread_slot*)calloc(1, sizeof(mo_thread_slot));
    if (slot == NULL) {
        if (drop_env != NULL) {
            drop_env((void*)env);
        }
        return 0;
    }
    if (pthread_mutex_init(&slot->mu, NULL) != 0) {
        if (drop_env != NULL) {
            drop_env((void*)env);
        }
        free(slot);
        return 0;
    }
    if (pthread_cond_init(&slot->cv, NULL) != 0) {
        if (drop_env != NULL) {
            drop_env((void*)env);
        }
        pthread_mutex_destroy(&slot->mu);
        free(slot);
        return 0;
    }
    copy_size = env_size == 0 ? 1 : (size_t)env_size;
    env_copy = malloc(copy_size);
    if (env_copy == NULL) {
        if (drop_env != NULL) {
            drop_env((void*)env);
        }
        mo_thread_slot_cleanup(slot);
        return 0;
    }
    if (env_size != 0) {
        memcpy(env_copy, env, (size_t)env_size);
    }
    if (result_size != 0) {
        slot->result = mo_align_alloc(result_size, result_align, &slot->result_raw);
        if (slot->result == NULL) {
            if (drop_env != NULL) {
                drop_env(env_copy);
            }
            free(env_copy);
            mo_thread_slot_cleanup(slot);
            return 0;
        }
    }
    job = (mo_thread_job*)malloc(sizeof(mo_thread_job));
    if (job == NULL) {
        if (drop_env != NULL) {
            drop_env(env_copy);
        }
        free(env_copy);
        free(slot->result_raw);
        mo_thread_slot_cleanup(slot);
        return 0;
    }
    job->slot = slot;
    job->worker = worker;
    job->env = env_copy;
    if (pthread_create(&slot->thread, NULL, mo_thread_tramp, job) != 0) {
        if (drop_env != NULL) {
            drop_env(env_copy);
        }
        free(env_copy);
        free(job);
        free(slot->result_raw);
        mo_thread_slot_cleanup(slot);
        return 0;
    }
    return (uint64_t)(uintptr_t)slot;
}

void mo_thread_join(uint64_t handle, void* out, uint64_t result_size) {
    mo_thread_slot* slot = (mo_thread_slot*)(uintptr_t)handle;
    if (slot == NULL) {
        if (out != NULL && result_size != 0) {
            memset(out, 0, (size_t)result_size);
        }
        return;
    }
    pthread_mutex_lock(&slot->mu);
    while (!slot->finished) {
        pthread_cond_wait(&slot->cv, &slot->mu);
    }
    pthread_mutex_unlock(&slot->mu);
    pthread_join(slot->thread, NULL);
    if (out != NULL && result_size != 0 && slot->result != NULL) {
        memcpy(out, slot->result, (size_t)result_size);
    }
    mo_thread_slot_cleanup(slot);
}

void mo_thread_detach(uint64_t handle) {
    mo_thread_slot* slot = (mo_thread_slot*)(uintptr_t)handle;
    if (slot == NULL) {
        return;
    }
    pthread_detach(slot->thread);
    pthread_mutex_lock(&slot->mu);
    slot->detached = 1;
    int cleanup = slot->finished;
    pthread_mutex_unlock(&slot->mu);
    if (cleanup) {
        mo_thread_slot_cleanup(slot);
    }
}

typedef struct mo_channel {
    pthread_mutex_t mu;
    pthread_cond_t not_full;
    pthread_cond_t not_empty;
    uint8_t* buffer;
    uint64_t capacity;
    uint64_t item_size;
    uint64_t head;
    uint64_t tail;
    uint64_t count;
    uint64_t senders;
    uint64_t refs;
    int receiver_alive;
    void (*drop_item)(void*);
    void (*release_alloc)(void*, uint8_t*, uint64_t, uint64_t);
    void* alloc_storage;
    uint64_t buffer_size;
    uint64_t item_align;
} mo_channel;

static void mo_channel_destroy(mo_channel* channel) {
    pthread_cond_destroy(&channel->not_full);
    pthread_cond_destroy(&channel->not_empty);
    pthread_mutex_destroy(&channel->mu);
    if (channel->release_alloc != NULL) {
        channel->release_alloc(channel->alloc_storage, channel->buffer, channel->buffer_size, channel->item_align);
    }
    free(channel->alloc_storage);
    free(channel);
}

static void mo_channel_sync_cleanup(mo_channel* channel, int mutex, int full, int empty) {
    if (empty) {
        pthread_cond_destroy(&channel->not_empty);
    }
    if (full) {
        pthread_cond_destroy(&channel->not_full);
    }
    if (mutex) {
        pthread_mutex_destroy(&channel->mu);
    }
    free(channel->alloc_storage);
    free(channel);
}

uint64_t mo_channel_create(uint8_t* buffer, uint64_t capacity, uint64_t item_size, uint64_t item_align, const void* allocator, uint64_t allocator_size, void (*drop_item)(void*), void (*release_alloc)(void*, uint8_t*, uint64_t, uint64_t)) {
    mo_channel* channel;
    uint64_t buffer_size;
    int mutex_ready = 0;
    int full_ready = 0;
    int empty_ready = 0;
    if (capacity == 0 || item_size == 0 || buffer == NULL || allocator == NULL || release_alloc == NULL) {
        return 0;
    }
    if (capacity > UINT64_MAX / item_size) {
        release_alloc((void*)allocator, buffer, 0, item_align);
        return 0;
    }
    buffer_size = capacity * item_size;
    channel = (mo_channel*)calloc(1, sizeof(mo_channel));
    if (channel == NULL) {
        release_alloc((void*)allocator, buffer, buffer_size, item_align);
        return 0;
    }
    channel->alloc_storage = malloc(allocator_size == 0 ? 1 : (size_t)allocator_size);
    if (channel->alloc_storage == NULL) {
        release_alloc((void*)allocator, buffer, buffer_size, item_align);
        free(channel);
        return 0;
    }
    if (allocator_size != 0) {
        memcpy(channel->alloc_storage, allocator, (size_t)allocator_size);
    }
    if (pthread_mutex_init(&channel->mu, NULL) != 0) {
        release_alloc(channel->alloc_storage, buffer, buffer_size, item_align);
        free(channel->alloc_storage);
        free(channel);
        return 0;
    }
    mutex_ready = 1;
    if (pthread_cond_init(&channel->not_full, NULL) != 0) {
        release_alloc(channel->alloc_storage, buffer, buffer_size, item_align);
        mo_channel_sync_cleanup(channel, mutex_ready, full_ready, empty_ready);
        return 0;
    }
    full_ready = 1;
    if (pthread_cond_init(&channel->not_empty, NULL) != 0) {
        release_alloc(channel->alloc_storage, buffer, buffer_size, item_align);
        mo_channel_sync_cleanup(channel, mutex_ready, full_ready, empty_ready);
        return 0;
    }
    empty_ready = 1;
    (void)empty_ready;
    channel->buffer = buffer;
    channel->capacity = capacity;
    channel->item_size = item_size;
    channel->senders = 1;
    channel->refs = 2;
    channel->receiver_alive = 1;
    channel->drop_item = drop_item;
    channel->release_alloc = release_alloc;
    channel->buffer_size = buffer_size;
    channel->item_align = item_align;
    return (uint64_t)(uintptr_t)channel;
}

int mo_channel_send(uint64_t handle, const void* value) {
    mo_channel* channel = (mo_channel*)(uintptr_t)handle;
    if (channel == NULL) {
        return 0;
    }
    pthread_mutex_lock(&channel->mu);
    for (;;) {
        if (!channel->receiver_alive) {
            pthread_mutex_unlock(&channel->mu);
            return 0;
        }
        if (channel->count < channel->capacity) {
            memcpy(channel->buffer + (size_t)(channel->tail * channel->item_size), value, (size_t)channel->item_size);
            channel->tail = (channel->tail + 1) % channel->capacity;
            channel->count++;
            pthread_cond_signal(&channel->not_empty);
            pthread_mutex_unlock(&channel->mu);
            return 1;
        }
        pthread_cond_wait(&channel->not_full, &channel->mu);
    }
}

int mo_channel_recv(uint64_t handle, void* out) {
    mo_channel* channel = (mo_channel*)(uintptr_t)handle;
    if (channel == NULL) {
        return 0;
    }
    pthread_mutex_lock(&channel->mu);
    for (;;) {
        if (channel->count > 0) {
            memcpy(out, channel->buffer + (size_t)(channel->head * channel->item_size), (size_t)channel->item_size);
            channel->head = (channel->head + 1) % channel->capacity;
            channel->count--;
            pthread_cond_signal(&channel->not_full);
            pthread_mutex_unlock(&channel->mu);
            return 1;
        }
        if (channel->senders == 0) {
            pthread_mutex_unlock(&channel->mu);
            return 0;
        }
        pthread_cond_wait(&channel->not_empty, &channel->mu);
    }
}

void mo_channel_close_sender(uint64_t handle) {
    mo_channel* channel = (mo_channel*)(uintptr_t)handle;
    int destroy = 0;
    if (channel == NULL) {
        return;
    }
    pthread_mutex_lock(&channel->mu);
    if (channel->senders > 0) {
        channel->senders--;
    }
    if (channel->refs > 0) {
        channel->refs--;
    }
    if (channel->senders == 0) {
        pthread_cond_broadcast(&channel->not_empty);
    }
    destroy = channel->refs == 0;
    pthread_mutex_unlock(&channel->mu);
    if (destroy) {
        mo_channel_destroy(channel);
    }
}

void mo_channel_close_receiver(uint64_t handle) {
    mo_channel* channel = (mo_channel*)(uintptr_t)handle;
    uint64_t pending;
    uint64_t first;
    uint64_t i;
    int destroy = 0;
    if (channel == NULL) {
        return;
    }
    pthread_mutex_lock(&channel->mu);
    if (!channel->receiver_alive) {
        pthread_mutex_unlock(&channel->mu);
        return;
    }
    channel->receiver_alive = 0;
    if (channel->refs > 0) {
        channel->refs--;
    }
    pending = channel->count;
    first = channel->head;
    channel->head = 0;
    channel->tail = 0;
    channel->count = 0;
    channel->refs++;
    pthread_cond_broadcast(&channel->not_full);
    pthread_mutex_unlock(&channel->mu);
    for (i = 0; i < pending; i++) {
        uint64_t index = (first + i) % channel->capacity;
        if (channel->drop_item != NULL) {
            channel->drop_item(channel->buffer + (size_t)(index * channel->item_size));
        }
    }
    pthread_mutex_lock(&channel->mu);
    if (channel->refs > 0) {
        channel->refs--;
    }
    destroy = channel->refs == 0;
    pthread_mutex_unlock(&channel->mu);
    if (destroy) {
        mo_channel_destroy(channel);
    }
}

void mo_channel_clone_sender(uint64_t handle) {
    mo_channel* channel = (mo_channel*)(uintptr_t)handle;
    if (channel == NULL) {
        return;
    }
    pthread_mutex_lock(&channel->mu);
    channel->senders++;
    channel->refs++;
    pthread_mutex_unlock(&channel->mu);
}
)MOSAIC";
}

}
