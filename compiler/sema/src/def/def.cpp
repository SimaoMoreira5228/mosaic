#include "def/def.hpp"

namespace mosaic::sema {

std::string_view def_kind_name(DefKind kind) {
    switch (kind) {
    case DefKind::Fn:
        return "function";
    case DefKind::Struct:
        return "struct";
    case DefKind::Enum:
        return "enum";
    case DefKind::Variant:
        return "enum variant";
    case DefKind::Interface:
        return "interface";
    case DefKind::Const:
        return "constant";
    case DefKind::TypeAlias:
        return "type alias";
    case DefKind::Extend:
        return "extension";
    case DefKind::Method:
        return "method";
    case DefKind::CNamespace:
        return "C namespace";
    case DefKind::Builtin:
        return "builtin";
    }
    return "item";
}

}
