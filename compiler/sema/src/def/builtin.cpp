#include "def/builtin.hpp"

#include <array>
#include <string_view>

#include "ast/tuple.hpp"

namespace mosaic::sema {

namespace {

struct BuiltinSpec {
    std::string_view name;
    BuiltinKind kind;
};

constexpr std::array builtins = {
    BuiltinSpec{"i8", BuiltinKind::Primitive},
    BuiltinSpec{"i16", BuiltinKind::Primitive},
    BuiltinSpec{"i32", BuiltinKind::Primitive},
    BuiltinSpec{"i64", BuiltinKind::Primitive},
    BuiltinSpec{"isize", BuiltinKind::Primitive},
    BuiltinSpec{"u8", BuiltinKind::Primitive},
    BuiltinSpec{"u16", BuiltinKind::Primitive},
    BuiltinSpec{"u32", BuiltinKind::Primitive},
    BuiltinSpec{"u64", BuiltinKind::Primitive},
    BuiltinSpec{"usize", BuiltinKind::Primitive},
    BuiltinSpec{"f32", BuiltinKind::Primitive},
    BuiltinSpec{"f64", BuiltinKind::Primitive},
    BuiltinSpec{"bool", BuiltinKind::Primitive},
    BuiltinSpec{"char", BuiltinKind::Primitive},
    BuiltinSpec{"byte", BuiltinKind::Primitive},
    BuiltinSpec{"void", BuiltinKind::Primitive},
    BuiltinSpec{"string_view", BuiltinKind::Primitive},
    BuiltinSpec{"c_char", BuiltinKind::Primitive},
    BuiltinSpec{"c_short", BuiltinKind::Primitive},
    BuiltinSpec{"c_int", BuiltinKind::Primitive},
    BuiltinSpec{"c_long", BuiltinKind::Primitive},
    BuiltinSpec{"c_longlong", BuiltinKind::Primitive},
    BuiltinSpec{"c_uchar", BuiltinKind::Primitive},
    BuiltinSpec{"c_ushort", BuiltinKind::Primitive},
    BuiltinSpec{"c_uint", BuiltinKind::Primitive},
    BuiltinSpec{"c_ulong", BuiltinKind::Primitive},
    BuiltinSpec{"c_ulonglong", BuiltinKind::Primitive},
    BuiltinSpec{"c_float", BuiltinKind::Primitive},
    BuiltinSpec{"c_double", BuiltinKind::Primitive},
    BuiltinSpec{"c_size", BuiltinKind::Primitive},
    BuiltinSpec{"c_string_view", BuiltinKind::Primitive},
    BuiltinSpec{"byte_view", BuiltinKind::Primitive},
    BuiltinSpec{"string", BuiltinKind::Type},
    BuiltinSpec{"slice", BuiltinKind::Type},
    BuiltinSpec{"slice_mut", BuiltinKind::Type},
    BuiltinSpec{"Option", BuiltinKind::Type},
    BuiltinSpec{"Result", BuiltinKind::Type},
    BuiltinSpec{"Unique", BuiltinKind::Type},
    BuiltinSpec{"Vec", BuiltinKind::Type},
    BuiltinSpec{"Map", BuiltinKind::Type},
    BuiltinSpec{"Global", BuiltinKind::Type},
    BuiltinSpec{"SlotPool", BuiltinKind::Type},
    BuiltinSpec{"Handle", BuiltinKind::Type},
    BuiltinSpec{"(,)", BuiltinKind::Type},
    BuiltinSpec{"(,,)", BuiltinKind::Type},
    BuiltinSpec{"(,,,)", BuiltinKind::Type},
    BuiltinSpec{"(,,,,)", BuiltinKind::Type},
    BuiltinSpec{"(,,,,,)", BuiltinKind::Type},
    BuiltinSpec{"(,,,,,,)", BuiltinKind::Type},
    BuiltinSpec{"(,,,,,,,)", BuiltinKind::Type},
    BuiltinSpec{"Copy", BuiltinKind::Interface},
    BuiltinSpec{"Eq", BuiltinKind::Interface},
    BuiltinSpec{"Ordered", BuiltinKind::Interface},
    BuiltinSpec{"From", BuiltinKind::Interface},
    BuiltinSpec{"Fn", BuiltinKind::Interface},
    BuiltinSpec{"FnOnce", BuiltinKind::Interface},
    BuiltinSpec{"Detached", BuiltinKind::Interface},
    BuiltinSpec{"Linear", BuiltinKind::Interface},
    BuiltinSpec{"Add", BuiltinKind::Interface},
    BuiltinSpec{"Sub", BuiltinKind::Interface},
    BuiltinSpec{"Mul", BuiltinKind::Interface},
    BuiltinSpec{"Div", BuiltinKind::Interface},
    BuiltinSpec{"Rem", BuiltinKind::Interface},
    BuiltinSpec{"Index", BuiltinKind::Interface},
    BuiltinSpec{"Some", BuiltinKind::Variant},
    BuiltinSpec{"None", BuiltinKind::Variant},
    BuiltinSpec{"Ok", BuiltinKind::Variant},
    BuiltinSpec{"Err", BuiltinKind::Variant},
    BuiltinSpec{"move", BuiltinKind::Function},
    BuiltinSpec{"abandon_unchecked", BuiltinKind::Function},
    BuiltinSpec{"assert", BuiltinKind::Function},
    BuiltinSpec{"unreachable", BuiltinKind::Function},
    BuiltinSpec{"src_file", BuiltinKind::Function},
    BuiltinSpec{"src_line", BuiltinKind::Function},
    BuiltinSpec{"target_os", BuiltinKind::Function},
    BuiltinSpec{"target_arch", BuiltinKind::Function},
    BuiltinSpec{"target_libc", BuiltinKind::Function},
    BuiltinSpec{"target_triple", BuiltinKind::Function},
    BuiltinSpec{"src_func", BuiltinKind::Function},
    BuiltinSpec{"print", BuiltinKind::Function},
    BuiltinSpec{"format", BuiltinKind::Function},
    BuiltinSpec{"write_fmt", BuiltinKind::Function},
    BuiltinSpec{"wrapping_add", BuiltinKind::Function},
    BuiltinSpec{"wrapping_sub", BuiltinKind::Function},
    BuiltinSpec{"wrapping_mul", BuiltinKind::Function},
    BuiltinSpec{"size_of", BuiltinKind::Function},
    BuiltinSpec{"align_of", BuiltinKind::Function},
    BuiltinSpec{"sqrt_f64", BuiltinKind::Function},
    BuiltinSpec{"string_view_from_parts", BuiltinKind::Function},
    BuiltinSpec{"byte_view_from_parts", BuiltinKind::Function},
    BuiltinSpec{"slice_from_parts", BuiltinKind::Function},
    BuiltinSpec{"slice_mut_from_parts", BuiltinKind::Function},
    BuiltinSpec{"c_string_view_from_raw", BuiltinKind::Function},
    BuiltinSpec{"c_string_view_as_raw", BuiltinKind::Function},
    BuiltinSpec{"ptr_read", BuiltinKind::Function},
    BuiltinSpec{"ptr_write", BuiltinKind::Function},
    BuiltinSpec{"ptr_copy", BuiltinKind::Function},
    BuiltinSpec{"ptr_drop_in_place", BuiltinKind::Function},
    BuiltinSpec{"atomic_load", BuiltinKind::Function},
    BuiltinSpec{"atomic_store", BuiltinKind::Function},
    BuiltinSpec{"atomic_swap", BuiltinKind::Function},
    BuiltinSpec{"atomic_compare_exchange", BuiltinKind::Function},
    BuiltinSpec{"atomic_fetch_add", BuiltinKind::Function},
    BuiltinSpec{"atomic_fetch_sub", BuiltinKind::Function},
    BuiltinSpec{"atomic_fetch_and", BuiltinKind::Function},
    BuiltinSpec{"atomic_fetch_or", BuiltinKind::Function},
    BuiltinSpec{"atomic_fetch_xor", BuiltinKind::Function},
    BuiltinSpec{"trap_set_handler", BuiltinKind::Function},
    BuiltinSpec{"thread_spawn", BuiltinKind::Function},
    BuiltinSpec{"thread_join", BuiltinKind::Function},
    BuiltinSpec{"thread_detach", BuiltinKind::Function},
    BuiltinSpec{"channel_create", BuiltinKind::Function},
    BuiltinSpec{"channel_send", BuiltinKind::Function},
    BuiltinSpec{"channel_recv", BuiltinKind::Function},
    BuiltinSpec{"channel_close_sender", BuiltinKind::Function},
    BuiltinSpec{"channel_close_receiver", BuiltinKind::Function},
    BuiltinSpec{"channel_clone_sender", BuiltinKind::Function},
};

}

void BuiltinTable::declare(DefTable& defs, base::Interner& interner, MemberTable& members) {
    defs.reserve(defs.size() + builtins.size() + 8);
    map_.reserve(builtins.size());

    for (const BuiltinSpec& spec : builtins) {
        const base::Symbol name = interner.intern(spec.name);
        const DefId id = defs.add(
            Def{
                .kind = DefKind::Builtin,
                .is_pub = true,
                .name = name,
                .index = static_cast<std::uint32_t>(spec.kind),
            }
        );
        map_.emplace(name, id);
    }

    for (std::size_t index = 0; index < front::max_tuple_arity; ++index) {
        static_cast<void>(interner.intern(front::tuple_field_name(index)));
    }

    struct OperatorMethod {
        std::string_view interface_name;
        std::string_view method_name;
    };

    constexpr OperatorMethod operators[] = {
        {"Add", "add"},
        {"Sub", "sub"},
        {"Mul", "mul"},
        {"Div", "div"},
        {"Rem", "rem"},
        {"Ordered", "lt"},
        {"Ordered", "le"},
    };

    for (const OperatorMethod& spec : operators) {
        const DefId interface = find(interner.intern(spec.interface_name));
        if (!interface.valid()) {
            continue;
        }

        const base::Symbol name = interner.intern(spec.method_name);
        const DefId method = defs.add(
            Def{
                .kind = DefKind::Method,
                .is_pub = true,
                .name = name,
                .unit = 0,
                .parent = interface,
            }
        );
        members.insert(interface, name, method);
    }
}

}
