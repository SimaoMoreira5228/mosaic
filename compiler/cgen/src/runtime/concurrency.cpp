#include "runtime/runtime.hpp"

namespace mosaic::cgen {

std::string_view runtime_concurrency_includes() {
    return R"MOSAIC(#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <pthread.h>
#endif

)MOSAIC";
}

std::string_view runtime_concurrency_decls() {
    return R"MOSAIC(uint64_t mo_thread_spawn(void (*worker)(void*, void*), const void* env, uint64_t env_size, uint64_t result_size, uint64_t result_align, void (*drop_env)(void*));
void mo_thread_join(uint64_t handle, void* out, uint64_t result_size);
void mo_thread_detach(uint64_t handle);
uint64_t mo_channel_create(uint8_t* buffer, uint64_t capacity, uint64_t item_size, uint64_t item_align, const void* allocator, uint64_t allocator_size, void (*drop_item)(void*), void (*release_alloc)(void*, uint8_t*, uint64_t, uint64_t));
int mo_channel_send(uint64_t handle, const void* value);
int mo_channel_recv(uint64_t handle, void* out);
void mo_channel_close_sender(uint64_t handle);
void mo_channel_close_receiver(uint64_t handle);
void mo_channel_clone_sender(uint64_t handle);

)MOSAIC";
}

void runtime_concurrency(std::string& out) {
    out += "#if defined(_WIN32)\n";
    out += runtime_concurrency_win32();
    out += "#else\n";
    out += runtime_concurrency_posix();
    out += "#endif\n\n";
}

}
