#include "bench/counters/counters.hpp"

#include <cstdint>
#include <optional>

#if defined(__linux__)
#include <linux/perf_event.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace mosaic::bench {

#if defined(__linux__) && defined(SYS_perf_event_open)

namespace {

int open_instruction_counter() {
    perf_event_attr attr{};
    attr.type = PERF_TYPE_HARDWARE;
    attr.size = sizeof(attr);
    attr.config = PERF_COUNT_HW_INSTRUCTIONS;
    attr.disabled = 1;
    attr.inherit = 0;
    attr.exclude_kernel = 1;
    attr.exclude_hv = 1;

    const long descriptor = syscall(SYS_perf_event_open, &attr, 0, -1, -1, 0UL);
    if (descriptor < 0) {
        return -1;
    }
    return static_cast<int>(descriptor);
}

}

InstructionCounter::InstructionCounter() : descriptor_(open_instruction_counter()) {
    if (descriptor_ < 0) {
        return;
    }

    start();
    if (!stop().has_value()) {
        close(descriptor_);
        descriptor_ = -1;
    }
}

InstructionCounter::~InstructionCounter() {
    if (descriptor_ >= 0) {
        close(descriptor_);
    }
}

void InstructionCounter::start() const {
    if (descriptor_ < 0) {
        return;
    }

    ioctl(descriptor_, PERF_EVENT_IOC_RESET, 0);
    ioctl(descriptor_, PERF_EVENT_IOC_ENABLE, 0);
}

std::optional<std::uint64_t> InstructionCounter::stop() const {
    if (descriptor_ < 0) {
        return std::nullopt;
    }

    ioctl(descriptor_, PERF_EVENT_IOC_DISABLE, 0);

    std::uint64_t count = 0;
    if (read(descriptor_, &count, sizeof(count)) != static_cast<long>(sizeof(count))) {
        return std::nullopt;
    }
    if (count == 0) {
        return std::nullopt;
    }
    return count;
}

#else

InstructionCounter::InstructionCounter() = default;

InstructionCounter::~InstructionCounter() = default;

void InstructionCounter::start() const {
}

std::optional<std::uint64_t> InstructionCounter::stop() const {
    return std::nullopt;
}

#endif

}
