#pragma once

#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "exec/plan.hpp"
#include "memory/memory.hpp"
#include "program/program.hpp"
#include "run.hpp"
#include "source_map.hpp"
#include "types/drop.hpp"
#include "types/layout.hpp"
#include "types/store.hpp"

namespace mosaic::interp {

struct FnRef {
    sema::DefId def;
    std::uint32_t first = 0;
    std::uint32_t count = 0;
};

struct ThreadTask {
    std::uint32_t body = no_body;
    std::vector<SubstEntry> subst;
    RType result_type;
    std::uint64_t env_addr = 0;
    std::uint64_t result_addr = 0;
    bool closure = false;
    bool consumes_env = false;
};

struct ThreadSlot {
    std::thread thread;
    bool finished = false;
    RType result_type;
    std::uint64_t result_addr = 0;
};

struct ChannelSlot {
    RType item_type;
    RType allocator_type;
    std::uint64_t buffer = 0;
    std::uint64_t capacity = 0;
    std::uint64_t item_size = 0;
    std::uint64_t item_align = 0;
    std::uint64_t head = 0;
    std::uint64_t tail = 0;
    std::uint64_t count = 0;
    std::uint64_t senders = 1;
    std::uint64_t refs = 2;
    bool receiver_alive = true;
    std::uint64_t alloc_storage = 0;
    std::uint64_t alloc_size = 0;
    std::uint64_t alloc_align = 0;
    FnRef release;
    std::condition_variable not_full;
    std::condition_variable not_empty;
};

struct Runtime {
    Runtime(
        const mir::Mir& mir,
        const mir::Env& env,
        const base::SourceMap& sources,
        const Options& options_value,
        const Streams& streams_value
    );

    Memory memory;
    Program program;
    TypeStore types;
    Layouts layouts;
    DropShapes drops;
    Plans plans;
    Options options;
    Streams streams;
    std::mutex mutex;
    std::condition_variable thread_done;
    std::vector<FnRef> fn_refs;
    std::vector<SubstEntry> fn_substs;
    std::vector<std::uint64_t> const_values;
    std::vector<std::uint8_t> const_done;
    sema::DefId trap_handler_def;
    std::vector<SubstEntry> trap_handler_subst;
    bool in_trap_handler = false;
    std::uint64_t next_handle = 1;
    std::unordered_map<std::uint64_t, std::shared_ptr<ThreadSlot>> threads;
    std::vector<std::shared_ptr<ThreadSlot>> detached;
    std::unordered_map<std::uint64_t, std::shared_ptr<ChannelSlot>> channels;
};

}
