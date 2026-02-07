#include <format>
#include <span>

#include "exec/machine.hpp"

namespace mosaic::interp {

namespace {

struct TrapText {
    std::string_view name;
    std::string_view message;
};

TrapText text_of(mir::TrapKind kind) {
    switch (kind) {
    case mir::TrapKind::Overflow:
        return TrapText{.name = "overflow", .message = "arithmetic overflow"};
    case mir::TrapKind::BoundsCheck:
        return TrapText{.name = "bounds_check", .message = "index out of bounds"};
    case mir::TrapKind::SliceRange:
        return TrapText{.name = "slice_range", .message = "slice range out of bounds"};
    case mir::TrapKind::AssertFailed:
        return TrapText{.name = "assert_failed", .message = "assertion failed"};
    case mir::TrapKind::Unreachable:
        return TrapText{.name = "unreachable", .message = "entered unreachable code"};
    case mir::TrapKind::CastRange:
        return TrapText{.name = "cast_range", .message = "cast out of range for the target type"};
    }
    return TrapText{.name = "unknown", .message = "unknown trap"};
}

}

void Machine::note_span(base::Span span) {
    if (span.empty()) {
        return;
    }

    last_span_ = span;
    last_body_ = body_index_;
}

std::string Machine::location() const {
    const base::SourceFile& file = program_.file_of(last_body_);
    const base::LineColumn where = file.line_column(last_span_.start);
    const mir::Body& body = program_.body(last_body_);
    const std::string_view function = program_.env().interner.resolve(body.name);

    return std::format(
        "  --> {}:{}:{} (in {})\n",
        file.path(),
        where.line,
        where.byte_column,
        function
    );
}

void Machine::raise(mir::TrapKind kind) {
    const TrapText text = text_of(kind);
    std::string message = reason_.empty() ? std::string(text.message) : reason_;
    reason_.clear();

    raise_named(text.name, std::move(message));
}

void Machine::raise_named(std::string_view name, std::string message) {
    if (!running()) {
        return;
    }

    if (trap_handler_def_.valid() && !in_trap_handler_) {
        const std::uint32_t body = program_.body_of(trap_handler_def_);
        if (body != no_body) {
            in_trap_handler_ = true;
            const std::size_t depth = frames_.size();
            const bool pushed = push_frame(body, trap_handler_subst_, 0, mir::BlockId::none);
            if (pushed) {
                const Frame callee = frames_.back();
                const Plan& plan = plans_.plan(callee.plan);
                const base::SourceFile& source = program_.file_of(last_body_);
                const std::string_view texts[] = {name, message, source.path()};

                for (std::uint32_t i = 0; i < 3; ++i) {
                    const LocalSlot& slot = plans_.local(plan, 1 + i);
                    const std::uint64_t address = callee.base + slot.offset;
                    const std::uint64_t data =
                        memory_.add_static(std::as_bytes(std::span(texts[i])));
                    memory_.store<std::uint64_t>(address, data);
                    memory_.store<std::uint64_t>(address + 8, texts[i].size());
                    states_[callee.states + 1 + i] = LocalState::Init;
                }

                const LocalSlot& line_slot = plans_.local(plan, 4);
                const std::uint32_t line = source.line_column(last_span_.start).line;
                memory_.store_sized(
                    callee.base + line_slot.offset,
                    layouts_.size_of(line_slot.type),
                    line
                );
                states_[callee.states + 4] = LocalState::Init;

                streams_.out.flush();
                sync();
                while (running() && frames_.size() > depth) {
                    step();
                }

                in_trap_handler_ = false;
                if (!running()) {
                    return;
                }

                status_ = Status::Trapped;
                exit_code_ = exit_trap;
                streams_.err << "trap handler returned\n";
                return;
            }
            in_trap_handler_ = false;
        }
    }

    status_ = Status::Trapped;
    exit_code_ = exit_trap;
    streams_.out.flush();
    streams_.err << std::format("trap[{}]: {}\n", name, message) << location();
}

void Machine::fault(std::string_view code, std::string message) {
    if (!running()) {
        return;
    }

    status_ = Status::Faulted;
    exit_code_ = exit_fault;
    streams_.out.flush();
    streams_.err << std::format("error[{}]: {}\n", code, message);

    if (!frames_.empty()) {
        streams_.err << location();
    }
}

void Machine::trace_line(std::string_view what) {
    if (!options_.trace) {
        return;
    }

    const Frame& current = frames_.back();
    const mir::Body& body = program_.body(current.body);
    const base::SourceFile& file = program_.file_of(last_body_);
    const std::string_view function = program_.env().interner.resolve(body.name);

    streams_.err << std::format(
        "trace: {} bb{}.{} {} {}:{}\n",
        function,
        current.block,
        current.stmt,
        what,
        file.path(),
        file.line_column(last_span_.start).line
    );
}

}
