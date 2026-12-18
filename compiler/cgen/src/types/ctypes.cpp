#include "types/ctypes.hpp"

#include <algorithm>
#include <format>

namespace mosaic::cgen {

namespace {

constexpr std::string_view unit_name = "mo_unit";
constexpr std::string_view text_name = "mo_str";
constexpr std::string_view bytes_name = "mo_bytes";

}

std::string_view CTypes::view(RType type) const {
    const Entry& entry = entries_[type.value];
    return std::string_view(pool_).substr(entry.offset, entry.length);
}

void CTypes::assign(RType type, std::string_view text, State state) {
    Entry& entry = entries_[type.value];
    entry.offset = static_cast<std::uint32_t>(pool_.size());
    entry.length = static_cast<std::uint32_t>(text.size());
    entry.state = state;
    pool_ += text;
}

std::string CTypes::record_attribute(RType type) {
    if (store_.kind(type) != sema::TypeKind::Adt) {
        return {};
    }

    const sema::AdtInfo* info = env_.typed.adts.find(sema::DefId{store_.node(type).a});
    if (info == nullptr || !info->packed) {
        return {};
    }

    if (profile_ != CProfile::Extensions) {
        profile_error_ = "packed layouts require the extensions C profile";
        return {};
    }

    if (info->align <= 1) {
        return " __attribute__((packed))";
    }

    const interp::Layout layout = layouts_.of(type);
    if (!layout.ok()) {
        return {};
    }

    return std::format(" __attribute__((packed, aligned({})))", layout.align);
}

std::string CTypes::align_prefix(RType type) {
    if (store_.kind(type) != sema::TypeKind::Adt) {
        return {};
    }

    const sema::AdtInfo* info = env_.typed.adts.find(sema::DefId{store_.node(type).a});
    if (info == nullptr || info->packed || info->align == 0) {
        return {};
    }

    const interp::Layout layout = layouts_.of(type);
    if (!layout.ok() || layout.align <= 1) {
        return {};
    }

    return std::format("alignas({}) ", layout.align);
}

std::string_view CTypes::scalar_name(sema::TypeKind kind) const {
    using sema::TypeKind;

    switch (kind) {
    case TypeKind::Bool:
        return "uint8_t";
    case TypeKind::Char:
        return "uint32_t";
    case TypeKind::F32:
        return "float";
    case TypeKind::F64:
        return "double";
    case TypeKind::CChar:
        return "char";
    case TypeKind::CShort:
        return "short";
    case TypeKind::CInt:
        return "int";
    case TypeKind::CLong:
        return "long";
    case TypeKind::CLongLong:
        return "long long";
    case TypeKind::CUChar:
        return "unsigned char";
    case TypeKind::CUShort:
        return "unsigned short";
    case TypeKind::CUInt:
        return "unsigned int";
    case TypeKind::CULong:
        return "unsigned long";
    case TypeKind::CULongLong:
        return "unsigned long long";
    case TypeKind::CFloat:
        return "float";
    case TypeKind::CDouble:
        return "double";
    case TypeKind::CSize:
        return "size_t";
    default:
        break;
    }

    if (!sema::is_integer(kind)) {
        return {};
    }

    constexpr std::string_view signed_names[] = {"int8_t", "int16_t", "int32_t", "int64_t"};
    constexpr std::string_view unsigned_names[] = {"uint8_t", "uint16_t", "uint32_t", "uint64_t"};

    const unsigned bits = sema::integer_bits(kind);
    const std::size_t index = bits == 8 ? 0 : bits == 16 ? 1 : bits == 32 ? 2 : 3;
    return sema::is_signed(kind) ? signed_names[index] : unsigned_names[index];
}

std::string_view CTypes::name(RType type) {
    if (!type.valid()) {
        failed_ = true;
        return {};
    }

    if (entries_.size() < store_.size()) {
        entries_.resize(store_.size());
    }

    if (entries_[type.value].state != State::Unnamed) {
        return view(type);
    }

    const sema::TypeKind kind = store_.kind(type);

    switch (kind) {
    case sema::TypeKind::Void:
    case sema::TypeKind::Never:
        assign(type, unit_name, State::Defined);
        return view(type);
    case sema::TypeKind::String:
    case sema::TypeKind::StringView:
    case sema::TypeKind::CStringView:
        assign(type, text_name, State::Defined);
        return view(type);
    case sema::TypeKind::ByteView:
        assign(type, bytes_name, State::Defined);
        return view(type);
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Raw:
        return name_pointer(type);
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut:
        return name_slice(type);
    case sema::TypeKind::Array:
    case sema::TypeKind::Adt:
    case sema::TypeKind::Closure:
    case sema::TypeKind::Fn:
    case sema::TypeKind::FnOnce:
        return name_struct(type, kind);
    default:
        break;
    }

    const std::string_view scalar = scalar_name(kind);
    if (scalar.empty()) {
        failed_ = true;
        return {};
    }

    assign(type, scalar, State::Defined);
    return view(type);
}

std::string_view CTypes::name_pointer(RType type) {
    const RType inner = store_.inner(type);
    const sema::TypeKind kind = store_.kind(inner);

    std::string text = kind == sema::TypeKind::Void || kind == sema::TypeKind::Never
        ? std::string("void")
        : std::string(name(inner));
    text += '*';

    assign(type, text, State::Defined);
    return view(type);
}

std::string_view CTypes::name_slice(RType type) {
    const RType inner = store_.inner(type);
    const RType shared = store_.make(sema::TypeKind::Slice, inner.value, {});

    if (entries_.size() < store_.size()) {
        entries_.resize(store_.size());
    }

    if (shared != type) {
        const std::string_view text = name(shared);
        std::string copy(text);

        assign(type, copy, State::Defined);
        return view(type);
    }

    return name_struct(type, sema::TypeKind::Slice);
}

std::string_view CTypes::name_struct(RType type, sema::TypeKind kind) {
    std::string text = "mo_t" + std::to_string(structs_++);

    bool is_union = false;
    if (kind == sema::TypeKind::Adt) {
        const sema::DefId def{store_.node(type).a};
        text += '_';
        for (const char byte : env_.interner.resolve(env_.package.defs[def].name)) {
            const bool word = (byte >= '0' && byte <= '9') || (byte >= 'a' && byte <= 'z') ||
                (byte >= 'A' && byte <= 'Z') || byte == '_';
            text += word ? byte : '_';
        }

        const sema::AdtInfo* info = env_.typed.adts.find(def);
        is_union = info != nullptr && info->is_union;
    }

    if (!sema::is_fn_signature(kind)) {
        assign(type, text, State::Named);
        forwards_ << "typedef " << (is_union ? "union " : "struct ") << text << ' ' << text
                  << ";\n";
        pending_.push_back(type);
        return view(type);
    }

    std::string line = "typedef ";
    const RType result{store_.node(type).a};
    line +=
        store_.kind(result) == sema::TypeKind::Void || store_.kind(result) == sema::TypeKind::Never
        ? "void"
        : name(result);
    line += " (*" + text + ")(";

    const std::span<const std::uint32_t> params = store_.words(type);
    for (std::size_t i = 0; i < params.size(); ++i) {
        line += i == 0 ? "" : ", ";
        line += name(RType{params[i]});
    }
    line += params.empty() ? "void);\n" : ");\n";

    assign(type, text, State::Defined);
    forwards_ << line;
    return view(type);
}

void CTypes::define_all() {
    for (std::size_t i = 0; i < pending_.size(); ++i) {
        define(pending_[i]);
    }
}

void CTypes::define(RType type) {
    if (store_.kind(type) == sema::TypeKind::SliceMut) {
        define(store_.make(sema::TypeKind::Slice, store_.inner(type).value, {}));
        return;
    }

    Entry& entry = entries_[type.value];

    if (entry.state == State::Defined) {
        return;
    }

    if (entry.state == State::Defining) {
        failed_ = true;
        return;
    }

    entry.state = State::Defining;

    switch (store_.kind(type)) {
    case sema::TypeKind::Slice:
        define_slice(type);
        break;
    case sema::TypeKind::Array:
        define_array(type);
        break;
    default:
        define_record(type);
        break;
    }

    entries_[type.value].state = State::Defined;
}

void CTypes::define_slice(RType type) {
    const std::string element(name(store_.inner(type)));
    const std::string self(view(type));

    definitions_ << "struct " << self << " {\n    " << element << "* ptr;\n    uint64_t len;\n};\n";
}

void CTypes::define_array(RType type) {
    const RType element = store_.inner(type);
    const std::string element_name(name(element));
    const std::string self(view(type));

    define(element);

    const std::uint64_t length = std::max<std::uint64_t>(store_.array_length(type), 1);
    definitions_ << "struct " << self << " {\n    " << element_name << " v[" << length
                 << "];\n};\n";
}

void CTypes::define_record(RType type) {
    const interp::Layout layout = layouts_.of(type);
    if (!layout.ok()) {
        failed_ = true;
        return;
    }

    const std::string self(view(type));
    const std::string attribute = record_attribute(type);
    const std::string align = align_prefix(type);
    Buffer body;
    bool payload = false;

    for (std::uint32_t variant = 0; variant < layout.variants; ++variant) {
        const std::uint32_t count = layouts_.field_count(layout, variant);
        if (count == 0) {
            continue;
        }

        payload = true;
        body << "        struct {\n";
        for (std::uint32_t i = 0; i < count; ++i) {
            const RType member = layouts_.field(layout, variant, i).type;
            const std::string member_name(name(member));

            define(RType{member});
            body << "            " << member_name << " f" << i << ";\n";
        }
        body << "        } v" << variant << ";\n";
    }

    definitions_ << (layout.is_union ? "union " : "struct ") << self << " {\n";
    if (layout.is_enum) {
        definitions_ << "    " << tag_name(layout.tag) << " tag;\n";
        if (payload) {
            definitions_ << "    union {\n" << body.view() << "    } u;\n";
        }
    } else if (!payload) {
        definitions_ << "    " << align << "uint8_t pad;\n";
    } else {
        for (std::uint32_t i = 0; i < layouts_.field_count(layout, 0); ++i) {
            const RType member = layouts_.field(layout, 0, i).type;
            definitions_ << "    ";
            if (i == 0) {
                definitions_ << align;
            }
            definitions_ << name(member) << " f" << i << ";\n";
        }
    }
    definitions_ << "}" << attribute << ";\n";
}

}
