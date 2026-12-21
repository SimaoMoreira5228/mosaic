#include <cstdint>
#include <string>
#include <utility>

#include "emit/generator.hpp"

namespace mosaic::cgen {

std::string Generator::drop_thunk(RType type) {
    if (!drops_.needs_drop(type)) {
        return "NULL";
    }

    const auto found = drop_thunks_.find(type.value);
    if (found != drop_thunks_.end()) {
        return found->second;
    }

    const std::string name = "mo_vdrop" + std::to_string(concurrency_helpers_++);
    drop_thunks_.emplace(type.value, name);
    protos_ << "void " << name << "(void* p);\n";
    const std::string type_name(ctypes_.name(type));
    const std::string glue = drop_call(type, "((" + type_name + "*)p)");
    helpers_ << "void " << name << "(void* p) {\n    " << glue << "\n}\n\n";
    return name;
}

void Generator::emit_thread(const mir::Thread& thread, const Val& dest) {
    uses_concurrency_ = true;

    if (thread.op == mir::ThreadOp::Join) {
        const RType result = convert(*frame_.body, thread.result_type, frame_.subst);
        const Val handle = operand_val(thread.handle, 1);
        if (!result.valid() || !handle.ok) {
            line_fault("E-INTERP-TYPE", "thread join has no concrete runtime type");
            return;
        }

        const std::uint32_t id = concurrency_helpers_++;
        const sema::TypeKind kind = types_.kind(result);
        if (kind == sema::TypeKind::Void || kind == sema::TypeKind::Never) {
            body_ << "    mo_thread_join((uint64_t)" << text(handle) << ", NULL, 0);\n";
            return;
        }

        const std::string type_name(ctypes_.name(result));
        body_ << "    " << type_name << " mo_join" << id << ";\n";
        body_ << "    mo_thread_join((uint64_t)" << text(handle) << ", &mo_join" << id
              << ", UINT64_C(" << layouts_.size_of(result) << "));\n";
        body_ << "    " << text(dest) << " = mo_join" << id << ";\n";
        return;
    }

    if (thread.op == mir::ThreadOp::Detach) {
        const Val handle = operand_val(thread.handle, 1);
        if (!handle.ok) {
            line_fault("E-INTERP-TYPE", "thread detach has no concrete runtime type");
            return;
        }
        body_ << "    mo_thread_detach((uint64_t)" << text(handle) << ");\n";
        return;
    }

    const RType entry = convert(*frame_.body, thread.entry_type, frame_.subst);
    const RType result = convert(*frame_.body, thread.result_type, frame_.subst);
    const Val value = operand_val(thread.entry, 1);
    if (!entry.valid() || !result.valid() || !value.ok) {
        line_fault("E-INTERP-TYPE", "thread spawn has no concrete runtime type");
        return;
    }

    const std::uint32_t id = concurrency_helpers_++;
    const std::string worker = "mo_thread_worker" + std::to_string(id);
    const std::string entry_name(ctypes_.name(entry));
    const std::string result_name(ctypes_.name(result));
    const sema::TypeKind result_kind = types_.kind(result);
    const bool unit = result_kind == sema::TypeKind::Void || result_kind == sema::TypeKind::Never;

    std::string callee;
    const sema::TypeKind kind = types_.kind(entry);
    if (kind == sema::TypeKind::Closure) {
        const std::uint32_t closure = types_.node(entry).a;
        const std::uint32_t body = closure < by_closure_.size() ? by_closure_[closure] : no_body;
        if (body == no_body) {
            line_fault("E-INTERP-NO-BODY", "this closure has no lowered body");
            return;
        }

        const sema::ClosureInfo& info = env_.typed.closures.info(closure);
        const std::vector<SubstEntry> subst = types_.closure_subst(entry);
        const std::uint32_t target = instance(body, subst);
        if (info.consumes_captures()) {
            callee = std::string(instance_name(target)) + "(*((" + entry_name + "*)mo_env_ptr))";
        } else {
            callee = std::string(instance_name(target)) + "((" + entry_name + "*)mo_env_ptr)";
        }
    } else if (sema::is_fn_signature(kind)) {
        callee = "mo_fn()";
    } else {
        line_fault("E-INTERP-TYPE", "thread spawn needs a callable entry");
        return;
    }

    protos_ << "void " << worker << "(void* mo_env_ptr, void* mo_out_ptr);\n";
    helpers_ << "void " << worker << "(void* mo_env_ptr, void* mo_out_ptr) {\n";
    if (unit) {
        helpers_ << "    (void)mo_out_ptr;\n";
    }
    if (sema::is_fn_signature(kind)) {
        helpers_ << "    " << entry_name << " mo_fn;\n";
        helpers_ << "    memcpy(&mo_fn, mo_env_ptr, sizeof mo_fn);\n";
    }
    if (unit) {
        helpers_ << "    " << callee << ";\n";
    } else {
        helpers_ << "    " << result_name << " mo_result = " << callee << ";\n";
        helpers_ << "    memcpy(mo_out_ptr, &mo_result, UINT64_C(" << layouts_.size_of(result)
                 << "));\n";
    }
    helpers_ << "}\n\n";

    const std::uint64_t result_size = unit ? 0 : layouts_.size_of(result);
    const std::uint64_t result_align = unit ? 1 : layouts_.of(result).align;
    const std::string thunk = drop_thunk(entry);
    body_ << "    " << entry_name << " mo_entry" << id << " = " << text(value) << ";\n";
    body_ << "    " << text(dest) << " = (uint64_t)mo_thread_spawn(" << worker << ", &mo_entry"
          << id << ", (uint64_t)sizeof mo_entry" << id << ", UINT64_C(" << result_size
          << "), UINT64_C(" << result_align << "), " << thunk << ");\n";
}

void Generator::emit_channel(const mir::Channel& channel, const Val& dest) {
    uses_concurrency_ = true;

    switch (channel.op) {
    case mir::ChannelOp::Create: {
        const RType element = convert(*frame_.body, channel.element_type, frame_.subst);
        const Val buffer = operand_val(channel.buffer, 1);
        const Val capacity = operand_val(channel.capacity, 2);
        const Val allocator = operand_val(channel.allocator, 3);
        const Val release = operand_val(channel.release, 4);
        if (!element.valid() || !buffer.ok || !capacity.ok || !allocator.ok || !release.ok) {
            line_fault("E-INTERP-TYPE", "channel creation has no concrete runtime type");
            return;
        }

        const std::uint32_t id = concurrency_helpers_++;
        const std::string alloc_name(ctypes_.name(allocator.type));
        const std::string item_drop = drop_thunk(element);
        body_ << "    " << alloc_name << " mo_alloc" << id << " = " << text(allocator) << ";\n";
        body_ << "    " << text(dest) << " = (uint64_t)mo_channel_create((uint8_t*)" << text(buffer)
              << ", (uint64_t)" << text(capacity) << ", UINT64_C(" << layouts_.size_of(element)
              << "), UINT64_C(" << layouts_.of(element).align << "), &mo_alloc" << id
              << ", (uint64_t)sizeof mo_alloc" << id << ", " << item_drop << ", " << text(release)
              << ");\n";
        return;
    }
    case mir::ChannelOp::Send: {
        const RType element = convert(*frame_.body, channel.element_type, frame_.subst);
        const Val handle = operand_val(channel.handle, 1);
        const Val value = operand_val(channel.value, 2);
        if (!element.valid() || !handle.ok || !value.ok) {
            line_fault("E-INTERP-TYPE", "channel send has no concrete runtime type");
            return;
        }

        const std::uint32_t id = concurrency_helpers_++;
        const std::string value_name(ctypes_.name(element));
        const interp::Layout layout = layouts_.of(dest.type);
        if (!layout.ok() || layout.variants < 2 || layouts_.field_count(layout, 1) == 0) {
            line_fault("E-INTERP-TYPE", "channel send result has no error payload");
            return;
        }
        const interp::Field error = layouts_.field(layout, 1, 0);
        body_ << "    " << value_name << " mo_value" << id << " = " << text(value) << ";\n";
        body_ << "    int mo_sent" << id << " = mo_channel_send((uint64_t)" << text(handle)
              << ", &mo_value" << id << ");\n";
        body_ << "    memset(&" << text(dest) << ", 0, sizeof(" << ctypes_.name(dest.type)
              << "));\n";
        body_ << "    if (mo_sent" << id << " != 0) {\n        " << text(dest)
              << ".tag = 0;\n    } else {\n        " << text(dest)
              << ".tag = 1;\n        memcpy((uint8_t*)&" << text(dest) << " + " << error.offset
              << ", &mo_value" << id << ", UINT64_C(" << layouts_.size_of(element) << "));\n"
              << "    }\n";
        return;
    }
    case mir::ChannelOp::Recv: {
        const RType element = convert(*frame_.body, channel.element_type, frame_.subst);
        const Val handle = operand_val(channel.handle, 1);
        if (!element.valid() || !handle.ok) {
            line_fault("E-INTERP-TYPE", "channel receive has no concrete runtime type");
            return;
        }

        const std::uint32_t id = concurrency_helpers_++;
        const std::string value_name(ctypes_.name(element));
        const interp::Layout layout = layouts_.of(dest.type);
        if (!layout.ok() || layout.variants < 2 || layouts_.field_count(layout, 0) == 0) {
            line_fault("E-INTERP-TYPE", "channel receive result has no payload");
            return;
        }
        const interp::Field payload = layouts_.field(layout, 0, 0);
        body_ << "    " << value_name << " mo_value" << id << ";\n";
        body_ << "    int mo_got" << id << " = mo_channel_recv((uint64_t)" << text(handle)
              << ", &mo_value" << id << ");\n";
        body_ << "    memset(&" << text(dest) << ", 0, sizeof(" << ctypes_.name(dest.type)
              << "));\n";
        body_ << "    if (mo_got" << id << " != 0) {\n        " << text(dest)
              << ".tag = 0;\n        memcpy((uint8_t*)&" << text(dest) << " + " << payload.offset
              << ", &mo_value" << id << ", UINT64_C(" << layouts_.size_of(element) << "));\n"
              << "    } else {\n        " << text(dest) << ".tag = 1;\n    }\n";
        return;
    }
    case mir::ChannelOp::CloseSender:
    case mir::ChannelOp::CloseReceiver:
    case mir::ChannelOp::CloneSender: {
        const Val handle = operand_val(channel.handle, 1);
        if (!handle.ok) {
            return;
        }

        const char* helper = "mo_channel_close_sender";
        if (channel.op == mir::ChannelOp::CloseReceiver) {
            helper = "mo_channel_close_receiver";
        } else if (channel.op == mir::ChannelOp::CloneSender) {
            helper = "mo_channel_clone_sender";
        }
        body_ << "    " << helper << "((uint64_t)" << text(handle) << ");\n";
        return;
    }
    }
}

}
