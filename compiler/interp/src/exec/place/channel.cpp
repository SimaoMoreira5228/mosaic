#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <utility>

#include "exec/machine.hpp"

namespace mosaic::interp {

void Machine::eval_channel(const mir::Channel& channel, Loc dest) {
    const auto release_channel = [&](const std::shared_ptr<ChannelSlot>& state) {
        if (state->release.def.valid()) {
            const std::array<std::uint64_t, 4> args{
                state->alloc_storage,
                state->buffer,
                state->capacity * state->item_size,
                state->item_align,
            };
            call_fn_ref(state->release, args);
        }
        if (options_.paranoid && state->alloc_storage != 0) {
            memory_.poison(state->alloc_storage, state->alloc_size);
        }
    };

    if (channel.op == mir::ChannelOp::Create) {
        const RType element =
            types_.convert(body_->types, channel.element_type, plans_.subst_of(plan()));
        const Loc buffer = operand_loc(channel.buffer, 1);
        const Loc capacity_loc = operand_loc(channel.capacity, 2);
        const Loc allocator = operand_loc(channel.allocator, 3);
        const Loc release = operand_loc(channel.release, 4);
        if (!element.valid() || !buffer.ok || !capacity_loc.ok || !allocator.ok || !release.ok) {
            return;
        }

        const Layout element_layout = layouts_.of(element);
        const Layout allocator_layout = layouts_.of(allocator.type);
        if (!element_layout.ok() || !allocator_layout.ok()) {
            fault("E-INTERP-TYPE", "channel allocation has no concrete runtime layout");
            return;
        }

        const std::uint64_t buffer_addr = memory_.load<std::uint64_t>(buffer.address);
        const std::uint64_t capacity = load_scalar(capacity_loc);
        const FnRef release_fn = resolve_fn_value(release);
        if (!running()) {
            return;
        }

        const std::uint64_t alloc_storage = memory_.allocate_persistent(
            allocator_layout.size == 0 ? 1 : allocator_layout.size,
            allocator_layout.align
        );
        if (alloc_storage == 0) {
            raise_named("stack_overflow", "the interpreter memory is exhausted");
            return;
        }
        if (allocator_layout.size != 0) {
            memory_.copy(alloc_storage, allocator.address, allocator_layout.size);
        }

        const std::uint64_t item_size = element_layout.size;
        const bool valid = capacity != 0 && item_size != 0 && buffer_addr != 0 &&
            capacity <= std::numeric_limits<std::uint64_t>::max() / item_size;
        if (!valid) {
            if (release_fn.def.valid()) {
                const std::array<std::uint64_t, 4> args{
                    alloc_storage,
                    buffer_addr,
                    capacity <= std::numeric_limits<std::uint64_t>::max() / item_size
                        ? capacity * item_size
                        : 0,
                    element_layout.align,
                };
                call_fn_ref(release_fn, args);
            }
            memory_.store_sized(dest.address, layouts_.size_of(dest.type), 0);
            return;
        }

        const std::shared_ptr<ChannelSlot> state = std::make_shared<ChannelSlot>();
        state->item_type = element;
        state->allocator_type = allocator.type;
        state->buffer = buffer_addr;
        state->capacity = capacity;
        state->item_size = item_size;
        state->item_align = element_layout.align;
        state->alloc_storage = alloc_storage;
        state->alloc_size = allocator_layout.size;
        state->alloc_align = allocator_layout.align;
        state->release = release_fn;
        const std::uint64_t id = runtime_->next_handle++;
        runtime_->channels.emplace(id, state);
        memory_.store_sized(dest.address, layouts_.size_of(dest.type), id);
        return;
    }

    if (channel.op == mir::ChannelOp::Send) {
        const RType element =
            types_.convert(body_->types, channel.element_type, plans_.subst_of(plan()));
        const Loc handle = operand_loc(channel.handle, 1);
        const Loc value = operand_loc(channel.value, 2);
        if (!element.valid() || !handle.ok || !value.ok) {
            return;
        }

        const Layout result_layout = layouts_.of(dest.type);
        if (!result_layout.ok() || result_layout.variants < 2 ||
            layouts_.field_count(result_layout, 1) == 0) {
            fault("E-INTERP-TYPE", "channel send result has no error payload");
            return;
        }
        const Field error = layouts_.field(result_layout, 1, 0);
        const std::uint32_t item_size = layouts_.size_of(element);
        const auto reject = [&] {
            memory_.zero(dest.address, layouts_.size_of(dest.type));
            memory_.store_sized(dest.address, result_layout.tag_size, 1);
            if (item_size != 0) {
                memory_.copy(dest.address + error.offset, value.address, item_size);
            }
        };

        const std::uint64_t id = load_scalar(handle);
        const auto found = runtime_->channels.find(id);
        if (found == runtime_->channels.end()) {
            reject();
            return;
        }

        const std::shared_ptr<ChannelSlot> state = found->second;
        while (running() && state->receiver_alive && state->count >= state->capacity) {
            state->not_full.wait(step_lock_, [&] {
                return !state->receiver_alive || state->count < state->capacity;
            });
        }
        if (!running()) {
            return;
        }
        if (!state->receiver_alive) {
            reject();
            return;
        }

        const std::uint64_t slot = state->buffer + (state->tail * state->item_size);
        memory_.copy(slot, value.address, item_size);
        state->tail = (state->tail + 1) % state->capacity;
        state->count += 1;
        state->not_empty.notify_one();

        memory_.zero(dest.address, layouts_.size_of(dest.type));
        memory_.store_sized(dest.address, result_layout.tag_size, 0);
        return;
    }

    if (channel.op == mir::ChannelOp::Recv) {
        const RType element =
            types_.convert(body_->types, channel.element_type, plans_.subst_of(plan()));
        const Loc handle = operand_loc(channel.handle, 1);
        if (!element.valid() || !handle.ok) {
            return;
        }

        const Layout option_layout = layouts_.of(dest.type);
        if (!option_layout.ok() || option_layout.variants < 2 ||
            layouts_.field_count(option_layout, 0) == 0) {
            fault("E-INTERP-TYPE", "channel receive result has no payload");
            return;
        }
        const Field payload = layouts_.field(option_layout, 0, 0);
        const auto empty = [&] {
            memory_.zero(dest.address, layouts_.size_of(dest.type));
            memory_.store_sized(dest.address, option_layout.tag_size, 1);
        };

        const std::uint64_t id = load_scalar(handle);
        const auto found = runtime_->channels.find(id);
        if (found == runtime_->channels.end()) {
            empty();
            return;
        }

        const std::shared_ptr<ChannelSlot> state = found->second;
        while (running() && state->count == 0 && state->senders != 0) {
            state->not_empty.wait(step_lock_, [&] {
                return state->count != 0 || state->senders == 0;
            });
        }
        if (!running()) {
            return;
        }
        if (state->count == 0) {
            empty();
            return;
        }

        const std::uint64_t slot = state->buffer + (state->head * state->item_size);
        memory_.zero(dest.address, layouts_.size_of(dest.type));
        memory_.store_sized(dest.address, option_layout.tag_size, 0);
        if (state->item_size != 0) {
            memory_.copy(dest.address + payload.offset, slot, state->item_size);
        }
        state->head = (state->head + 1) % state->capacity;
        state->count -= 1;
        state->not_full.notify_one();
        return;
    }

    if (channel.op == mir::ChannelOp::CloneSender) {
        const Loc handle = operand_loc(channel.handle, 1);
        if (!handle.ok) {
            return;
        }
        const std::uint64_t id = load_scalar(handle);
        const auto found = runtime_->channels.find(id);
        if (found == runtime_->channels.end()) {
            return;
        }
        found->second->senders += 1;
        found->second->refs += 1;
        return;
    }

    if (channel.op == mir::ChannelOp::CloseSender) {
        const Loc handle = operand_loc(channel.handle, 1);
        if (!handle.ok) {
            return;
        }
        const std::uint64_t id = load_scalar(handle);
        const auto found = runtime_->channels.find(id);
        if (found == runtime_->channels.end()) {
            return;
        }
        const std::shared_ptr<ChannelSlot> state = found->second;
        if (state->senders != 0) {
            state->senders -= 1;
        }
        if (state->refs != 0) {
            state->refs -= 1;
        }
        if (state->senders == 0) {
            state->not_empty.notify_all();
        }
        if (state->refs == 0) {
            runtime_->channels.erase(found);
            release_channel(state);
        }
        return;
    }

    if (channel.op == mir::ChannelOp::CloseReceiver) {
        const Loc handle = operand_loc(channel.handle, 1);
        if (!handle.ok) {
            return;
        }
        const std::uint64_t id = load_scalar(handle);
        const auto found = runtime_->channels.find(id);
        if (found == runtime_->channels.end()) {
            return;
        }
        const std::shared_ptr<ChannelSlot> state = found->second;
        if (!state->receiver_alive) {
            return;
        }

        state->receiver_alive = false;
        if (state->refs != 0) {
            state->refs -= 1;
        }
        const std::uint64_t pending = state->count;
        const std::uint64_t first = state->head;
        state->head = 0;
        state->tail = 0;
        state->count = 0;
        state->refs += 1;
        state->not_full.notify_all();
        state->not_empty.notify_all();

        for (std::uint64_t i = 0; i < pending && running(); ++i) {
            const std::uint64_t index = (first + i) % state->capacity;
            const std::uint64_t slot = state->buffer + (index * state->item_size);
            run_drop_value(state->item_type, slot);
        }
        if (!running()) {
            return;
        }

        state->refs -= 1;
        if (state->refs == 0) {
            runtime_->channels.erase(id);
            release_channel(state);
        }
        return;
    }
}

}
