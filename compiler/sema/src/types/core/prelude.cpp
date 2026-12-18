#include "types/core/prelude.hpp"

#include <string_view>

namespace mosaic::sema {

namespace {

struct TypeName {
    std::string_view name;
    TypeKind kind;
};

struct InterfaceName {
    std::string_view name;
    InterfaceClass kind;
};

constexpr std::array type_names = {
    TypeName{"i8", TypeKind::I8},
    TypeName{"i16", TypeKind::I16},
    TypeName{"i32", TypeKind::I32},
    TypeName{"i64", TypeKind::I64},
    TypeName{"isize", TypeKind::Isize},
    TypeName{"u8", TypeKind::U8},
    TypeName{"u16", TypeKind::U16},
    TypeName{"u32", TypeKind::U32},
    TypeName{"u64", TypeKind::U64},
    TypeName{"usize", TypeKind::Usize},
    TypeName{"f32", TypeKind::F32},
    TypeName{"f64", TypeKind::F64},
    TypeName{"bool", TypeKind::Bool},
    TypeName{"char", TypeKind::Char},
    TypeName{"byte", TypeKind::Byte},
    TypeName{"void", TypeKind::Void},
    TypeName{"string", TypeKind::String},
    TypeName{"string_view", TypeKind::StringView},
    TypeName{"c_char", TypeKind::CChar},
    TypeName{"c_short", TypeKind::CShort},
    TypeName{"c_int", TypeKind::CInt},
    TypeName{"c_long", TypeKind::CLong},
    TypeName{"c_longlong", TypeKind::CLongLong},
    TypeName{"c_uchar", TypeKind::CUChar},
    TypeName{"c_ushort", TypeKind::CUShort},
    TypeName{"c_uint", TypeKind::CUInt},
    TypeName{"c_ulong", TypeKind::CULong},
    TypeName{"c_ulonglong", TypeKind::CULongLong},
    TypeName{"c_float", TypeKind::CFloat},
    TypeName{"c_double", TypeKind::CDouble},
    TypeName{"c_size", TypeKind::CSize},
    TypeName{"c_string_view", TypeKind::CStringView},
    TypeName{"byte_view", TypeKind::ByteView},
};

constexpr std::array interface_names = {
    InterfaceName{"Copy", InterfaceClass::Copy},
    InterfaceName{"Eq", InterfaceClass::Eq},
    InterfaceName{"Ordered", InterfaceClass::Ordered},
    InterfaceName{"Add", InterfaceClass::Arithmetic},
    InterfaceName{"Sub", InterfaceClass::Arithmetic},
    InterfaceName{"Mul", InterfaceClass::Arithmetic},
    InterfaceName{"Div", InterfaceClass::Arithmetic},
    InterfaceName{"Rem", InterfaceClass::Arithmetic},
    InterfaceName{"From", InterfaceClass::Opaque},
    InterfaceName{"Fn", InterfaceClass::Opaque},
    InterfaceName{"FnOnce", InterfaceClass::Opaque},
    InterfaceName{"Detached", InterfaceClass::Detached},
    InterfaceName{"Linear", InterfaceClass::Linear},
    InterfaceName{"Index", InterfaceClass::Opaque},
};

}

void Prelude::build(const Package& package, const base::Interner& interner) {
    kinds_.assign(package.defs.size(), TypeKind::Error);
    interfaces_.assign(package.defs.size(), InterfaceClass::None);
    primitive_defs_.fill(DefId{});

    for (const auto& [symbol, def] : package.builtins.all()) {
        const std::string_view name = interner.resolve(symbol);

        for (const TypeName& entry : type_names) {
            if (entry.name == name) {
                kinds_[def.value] = entry.kind;
                primitive_defs_[static_cast<std::size_t>(entry.kind)] = def;
            }
        }

        for (const InterfaceName& entry : interface_names) {
            if (entry.name == name) {
                interfaces_[def.value] = entry.kind;
                interface_defs_[static_cast<std::size_t>(entry.kind)].push_back(def);
            }
        }

        for (std::size_t arity = front::min_tuple_arity; arity <= front::max_tuple_arity; ++arity) {
            if (name == front::tuple_type_name(arity)) {
                tuples[arity - front::min_tuple_arity] = def;
            }
        }

        if (name == "Option") {
            option = def;
        } else if (name == "Result") {
            result = def;
        } else if (name == "slice") {
            slice = def;
        } else if (name == "slice_mut") {
            slice_mut = def;
        } else if (name == "Fn") {
            fn_interface = def;
        } else if (name == "FnOnce") {
            fn_once_interface = def;
        } else if (name == "From") {
            from_interface = def;
        }
    }
}

}
