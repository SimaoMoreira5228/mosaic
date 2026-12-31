#pragma once

#include <cstdint>
#include <deque>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "abi/abi.hpp"
#include "emit.hpp"
#include "ir/body.hpp"
#include "ir/env.hpp"
#include "source_map.hpp"
#include "tables/id_table.hpp"
#include "text/buffer.hpp"
#include "types/ctypes.hpp"
#include "types/drop.hpp"
#include "types/layout.hpp"
#include "types/store.hpp"

namespace mosaic::cgen {

using interp::SubstEntry;

inline constexpr std::uint32_t no_body = IdTable::none;

struct Instance {
    std::uint32_t body = 0;
    std::uint32_t first = 0;
    std::uint32_t count = 0;
    std::uint32_t name = 0;
    std::uint32_t name_length = 0;
};

struct Val {
    std::uint32_t slot = 0;
    RType type;
    bool ok = false;
};

struct SourceLoc {
    std::uint32_t unit = 0;
    std::uint32_t offset = 0;
    base::Symbol function;
};

struct IntKind {
    unsigned bits = 64;
    bool is_signed = false;
};

class Generator {
  public:
    Generator(
        const mir::Mir& mir,
        const mir::Env& env,
        const base::SourceMap& sources,
        const Options& options,
        bool tests = false
    );

    [[nodiscard]] std::expected<void, Error> run(std::string& out);
    [[nodiscard]] std::expected<void, Error> run(SplitC& out);

  private:
    struct Frame {
        const mir::Body* body = nullptr;
        std::uint32_t body_index = 0;
        std::vector<SubstEntry> subst;
        std::vector<RType> locals;
        std::vector<RType> constants;
        std::vector<std::uint8_t> used;
        std::vector<std::uint8_t> read;
        std::vector<std::uint8_t> flagged;
        std::vector<std::uint8_t> reachable;
        std::vector<std::uint8_t> targeted;
        std::vector<std::uint32_t> stack;
        std::vector<base::Span> entry_span;
        std::vector<std::uint32_t> moved;
        base::Span last;
        base::FileId line_file;
        std::uint32_t line_number = 0;
    };

    void fail(std::string_view code, std::string message);
    void index_bodies();
    [[nodiscard]] bool enqueue_roots();
    void emit_exports();
    void emit_export(sema::DefId def);
    [[nodiscard]] bool prepare();
    void write_profile_prelude(std::string& out) const;
    void assemble_header(std::string& out);
    void append_definitions(std::string& out);
    void assemble(std::string& out);
    void assemble_split(SplitC& out);
    void emit_test_runner(std::string& out);
    [[nodiscard]] std::string module_path(std::uint32_t unit) const;
    void write_locations(Buffer& out) const;
    [[nodiscard]] const sema::AdtInfo* state_adt() const;
    void emit_state_abi();

    [[nodiscard]] RType
    convert(const mir::Body& body, sema::TypeRef type, std::span<const SubstEntry> subst);
    [[nodiscard]] std::uint32_t instance(std::uint32_t body, std::span<const SubstEntry> subst);
    [[nodiscard]] std::string_view instance_name(std::uint32_t id) const;
    [[nodiscard]] std::uint32_t const_accessor(std::uint32_t body);
    [[nodiscard]] std::uint32_t string_static(std::uint32_t body, mir::ConstId id);
    [[nodiscard]] std::uint32_t location(base::Span span);
    [[nodiscard]] bool build_subst(mir::List<mir::TypeArg> args);
    void remap_method_subst(sema::DefId declared, sema::DefId found);
    void bind_extend_generics(sema::DefId method, RType receiver);
    [[nodiscard]] std::uint32_t resolve_method(sema::DefId def, RType receiver);
    [[nodiscard]] bool is_c_function(sema::DefId def) const;
    [[nodiscard]] bool is_imported_c_function(sema::DefId def) const;
    [[nodiscard]] bool c_wrapper_supported(sema::DefId def);
    [[nodiscard]] std::string c_wrapper_name(sema::DefId def) const;
    [[nodiscard]] std::string_view wrapper_type(RType type);
    void emit_c_wrappers();
    void write_global(Buffer& out, sema::DefId def);
    void emit_extern_call(const mir::Call& call, sema::DefId def, const Val& dest);
    [[nodiscard]] std::uint32_t drop_body(RType type) const;
    void write_signature(Buffer& out, std::uint32_t id, bool named);

    void emit_instance(std::uint32_t id);
    void analyze(const mir::Body& body);
    [[nodiscard]] RType mir_type(const mir::Operand& operand);
    [[nodiscard]] bool is_user_adt(RType type) const;
    [[nodiscard]] bool traps_inline(const mir::Checked& checked);
    void touch_place(const mir::Place& place, bool read);
    void touch_operand(const mir::Operand& operand);
    void touch_statement(const mir::Statement& statement);
    void touch_terminator(const mir::Terminator& terminator);
    void emit_block(mir::BlockId id);
    void emit_statement(const mir::Statement& statement);
    void emit_terminator(const mir::Terminator& terminator);
    void write_line(Buffer& out, base::Span span);
    void emit_entry(std::uint32_t body);

    void emit_assign(const mir::Assign& assign);
    void emit_rvalue(const mir::Rvalue& value, const Val& dest);
    void emit_use(const mir::Use& use, const Val& dest);
    void emit_aggregate(const mir::Aggregate& aggregate, const Val& dest);
    void emit_array_repeat(const mir::ArrayRepeat& repeat, const Val& dest);
    void emit_borrow(const mir::Borrow& borrow, const Val& dest);
    void emit_discriminant(const mir::Discriminant& discriminant, const Val& dest);
    void emit_len(const mir::Len& len, const Val& dest);
    void emit_raw_memory(const mir::RawMemory& memory, const Val& dest);
    void emit_subslice(const mir::Subslice& subslice, const Val& dest);
    void emit_thread(const mir::Thread& thread, const Val& dest);
    void emit_channel(const mir::Channel& channel, const Val& dest);
    [[nodiscard]] std::string drop_thunk(RType type);
    void emit_unary(const mir::Unary& unary, const Val& dest);
    void emit_binary(const mir::Binary& binary, const Val& dest);
    void emit_cast(const mir::Cast& cast, const Val& dest);
    void emit_coerce(const Val& source, const Val& dest);
    void emit_drop(const mir::DropIfAvailable& drop);
    void emit_checked(const mir::Checked& checked);
    void emit_call(const mir::Call& call);
    void emit_branch(const mir::Branch& branch);
    void emit_switch(const mir::Switch& select);
    void emit_trap(mir::TrapKind kind);

    [[nodiscard]] bool emit_int_binary(
        mir::BinaryOp op,
        const Val& lhs,
        const Val& rhs,
        const Val& dest,
        std::string_view failure
    );
    [[nodiscard]] bool
    emit_float_binary(mir::BinaryOp op, const Val& lhs, const Val& rhs, const Val& dest);
    [[nodiscard]] bool
    emit_compare(mir::BinaryOp op, const Val& lhs, const Val& rhs, const Val& dest);
    [[nodiscard]] bool
    emit_operator(mir::BinaryOp op, const Val& lhs, const Val& rhs, const Val& dest);
    [[nodiscard]] bool emit_number_cast(mir::CastKind kind, const Val& source, const Val& dest);
    void emit_print(const mir::Call& call);
    void emit_print_value(const Val& value);
    void emit_indirect_call(const mir::Call& call, const Val& dest);
    void emit_direct_call(const mir::Call& call, const Val& dest);
    void finish_call(const mir::Call& call, std::uint32_t target, std::string_view prefix);
    void close_call(const mir::Call& call);
    [[nodiscard]] bool emit_args(const mir::Call& call, std::uint32_t first);
    void store(const Val& dest, const Val& source);

    [[nodiscard]] Val place_val(const mir::Place& place, std::uint32_t slot, bool address = false);
    [[nodiscard]] Val operand_val(const mir::Operand& operand, std::uint32_t slot);
    [[nodiscard]] Val constant_val(mir::ConstId id, std::uint32_t slot);
    [[nodiscard]] Val item_val(const mir::Constant& constant, RType type, std::uint32_t slot);
    [[nodiscard]] Val local_val(mir::LocalId local, std::uint32_t slot);
    [[nodiscard]] std::string_view text(const Val& value) const;
    [[nodiscard]] Buffer& slot(std::uint32_t index);
    void mark_assigned(const mir::Place& place);
    void flush_moves();
    void line_fault(std::string_view code, std::string_view message);
    void int_literal(Buffer& out, sema::TypeKind kind, std::uint64_t bits) const;
    void index_text(Buffer& out, mir::LocalId local);
    [[nodiscard]] bool is_flagged(mir::LocalId local) const;

    void need_int(IntKind kind);
    [[nodiscard]] IntKind int_kind(sema::TypeKind kind) const;
    [[nodiscard]] std::string_view int_suffix(IntKind kind) const;
    [[nodiscard]] std::string_view int_name(IntKind kind, bool as_unsigned) const;
    void unsigned_cast(Buffer& out, const Val& value);
    void wide_cast(Buffer& out, const Val& value);
    [[nodiscard]] std::string eq_call(RType type, std::string_view lhs, std::string_view rhs);
    [[nodiscard]] bool is_scalar_equal(sema::TypeKind kind) const;
    void write_equality(RType type, const std::string& name);
    [[nodiscard]] std::string drop_call(RType type, std::string_view pointer);
    void write_drop_glue(RType type, const std::string& name);
    void write_user_drop(RType type, Buffer& out);
    void write_field_glue(const interp::Layout& layout, Buffer& out);

    const mir::Mir& mir_;
    const mir::Env& env_;
    const base::SourceMap& sources_;
    Options options_;
    bool tests_ = false;
    bool internal_linkage_ = false;

    interp::TypeStore types_;
    interp::Layouts layouts_;
    interp::DropShapes drops_;
    CTypes ctypes_;
    Abi abi_;

    std::vector<std::uint32_t> by_def_;
    std::vector<std::uint32_t> by_closure_;
    std::vector<std::uint32_t> first_constant_;
    std::vector<Instance> instances_;
    std::vector<SubstEntry> substs_;
    IdTable instance_table_;
    std::string names_;

    std::vector<std::uint32_t> accessor_of_;
    std::uint32_t accessors_ = 0;
    std::vector<std::uint8_t> used_globals_;
    std::vector<std::uint8_t> used_c_wrappers_;
    std::vector<std::uint32_t> string_of_;
    std::uint32_t strings_ = 0;
    struct TestCase {
        std::uint32_t instance = 0;
        std::string module;
        std::string name;
    };

    struct ModuleRange {
        std::uint32_t unit = 0;
        std::uint32_t start = 0;
        std::uint32_t end = 0;
        std::string name;
    };

    std::vector<ModuleRange> module_ranges_;
    std::vector<TestCase> test_cases_;
    std::unordered_map<std::string, std::uint32_t> symbol_bodies_;
    std::vector<SourceLoc> locations_;
    IdTable location_table_;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> equalities_;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> drop_glues_;
    std::uint32_t int_mask_ = 0;

    Frame frame_;
    std::vector<SubstEntry> call_subst_;
    std::vector<Val> vals_;
    std::deque<Buffer> slots_;
    Buffer body_;
    Buffer scratch_;
    Buffer protos_;
    Buffer export_protos_;
    Buffer data_;
    Buffer data_decls_;
    Buffer helpers_;
    Buffer globals_;
    Buffer accessor_decls_;
    Buffer functions_;
    Buffer exports_;
    Buffer state_decls_;
    Buffer state_defs_;
    interp::RType state_type_;

    std::uint32_t entry_body_ = no_body;
    Error error_;
    bool failed_ = false;
    bool blind_trap_ = false;
    bool uses_atomics_ = false;
    bool uses_concurrency_ = false;
    std::uint32_t concurrency_helpers_ = 0;
    std::unordered_map<std::uint32_t, std::string> drop_thunks_;
};

}
