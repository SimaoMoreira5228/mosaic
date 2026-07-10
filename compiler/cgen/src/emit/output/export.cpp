#include <string>

#include "emit/generator.hpp"

namespace mosaic::cgen {

void Generator::emit_exports() {
    for (std::uint32_t index = 0; index < env_.package.defs.size() && !failed_; ++index) {
        const sema::DefId def{index};
        const sema::FnSig* sig = env_.typed.sigs.fn(def);
        if (sig == nullptr || sig->export_name.empty()) {
            continue;
        }
        emit_export(def);
    }
}

void Generator::emit_export(sema::DefId def) {
    const std::uint32_t body_index = by_def_[def.value];
    const mir::Body& body = mir_.bodies[body_index];
    const std::uint32_t id = instance(body_index, {});
    const sema::FnSig* sig = env_.typed.sigs.fn(def);

    std::vector<RType> params;
    std::vector<AbiType> lowered_params;
    params.reserve(body.arg_count);
    lowered_params.reserve(body.arg_count);

    for (std::uint32_t i = 1; i <= body.arg_count; ++i) {
        const RType type = convert(body, body.locals[i].type, {});
        const std::optional<AbiType> lowered = abi_.lower(type);
        if (!lowered) {
            fail(
                "E-CGEN-EXPORT",
                "an argument of `" + sig->export_name + "` has no C ABI lowering"
            );
            return;
        }
        params.push_back(type);
        lowered_params.push_back(*lowered);
    }

    const RType result = convert(body, body.locals[0].type, {});
    const std::optional<AbiType> ret = abi_.lower(result);
    if (!ret) {
        fail(
            "E-CGEN-EXPORT",
            "the return type of `" + sig->export_name + "` has no C ABI lowering"
        );
        return;
    }

    export_protos_ << ret->name << ' ' << sig->export_name << '(';
    for (std::size_t i = 0; i < lowered_params.size(); ++i) {
        export_protos_ << (i == 0 ? "" : ", ") << lowered_params[i].name;
    }
    export_protos_ << (lowered_params.empty() ? "void)" : ")") << ";\n";

    if (sig->noinline) {
        exports_ << "__attribute__((noinline)) ";
    }
    if (sig->used) {
        exports_ << "__attribute__((used)) ";
    }
    exports_ << ret->name << ' ' << sig->export_name << '(';
    for (std::size_t i = 0; i < lowered_params.size(); ++i) {
        exports_ << (i == 0 ? "" : ", ") << lowered_params[i].name << " a" << i + 1;
    }
    exports_ << (lowered_params.empty() ? "void)" : ")") << " {\n";

    const auto assign_payload = [&](std::string_view target,
                                    std::string_view source,
                                    const PayloadInfo& payload,
                                    int indent) {
        exports_ << std::string(static_cast<std::size_t>(indent), ' ');
        if (payload.kind == AbiKind::Scalar) {
            exports_ << target << " = " << source << ";\n";
        } else {
            exports_ << "memcpy(&" << target << ", &" << source << ", sizeof(" << target << "));\n";
        }
    };

    for (std::size_t i = 0; i < lowered_params.size(); ++i) {
        const std::string_view internal = ctypes_.name(params[i]);
        const std::string argument = "a" + std::to_string(i + 1);
        const std::string local = "mo_a" + std::to_string(i + 1);

        switch (lowered_params[i].kind) {
        case AbiKind::Scalar:
        case AbiKind::Pointer:
            exports_ << "    " << internal << ' ' << local << " = (" << internal << ')' << argument
                     << ";\n";
            break;
        case AbiKind::StringView:
        case AbiKind::ByteView:
            exports_ << "    " << internal << ' ' << local << " = (" << internal << "){ (uint8_t*)"
                     << argument << ".ptr, (uint64_t)" << argument << ".len };\n";
            break;
        case AbiKind::Slice:
            exports_ << "    " << internal << ' ' << local << " = (" << internal << "){ ("
                     << ctypes_.name(lowered_params[i].inner) << "*)" << argument
                     << ".ptr, (uint64_t)" << argument << ".len };\n";
            break;
        case AbiKind::CString:
            exports_ << "    " << internal << ' ' << local << " = (" << internal << "){ (uint8_t*)"
                     << argument << ", (uint64_t)strlen(" << argument << ") };\n";
            break;
        case AbiKind::Enum:
            exports_ << "    " << internal << ' ' << local << " = { 0 };\n";
            exports_ << "    " << local << ".tag = (" << lowered_params[i].name << ')' << argument
                     << ";\n";
            break;
        case AbiKind::EnumValue: {
            const EnumValueInfo* info = abi_.enum_value_info(params[i]);
            if (info == nullptr) {
                fail(
                    "E-CGEN-EXPORT",
                    "the enum type of `" + sig->export_name + "` has no payload description"
                );
                return;
            }

            exports_ << "    " << internal << ' ' << local << " = { 0 };\n";
            exports_ << "    " << local << ".tag = (" << info->tag_name << ')' << argument
                     << ".tag;\n";
            for (std::size_t arm_index = 0; arm_index < info->arms.size(); ++arm_index) {
                const EnumArm& arm = info->arms[arm_index];
                std::string member = "u.v";
                member += std::to_string(arm.variant);
                exports_ << "    " << (arm_index == 0 ? "if" : "else if") << " (" << local
                         << ".tag == " << arm.variant << ") {\n";
                for (std::size_t field = 0; field < arm.fields.size(); ++field) {
                    std::string path = member;
                    path += ".f";
                    path += std::to_string(field);

                    std::string target = local;
                    target += '.';
                    target += path;

                    std::string source(argument);
                    source += '.';
                    source += path;

                    assign_payload(target, source, arm.fields[field], 8);
                }
                exports_ << "    }\n";
            }
            break;
        }
        case AbiKind::Struct:
            exports_ << "    " << internal << ' ' << local << " = { 0 };\n";
            exports_ << "    memcpy(&" << local << ", &" << argument << ", sizeof(" << local
                     << "));\n";
            break;
        case AbiKind::OptionValue: {
            const OptionInfo* info = abi_.option_info(params[i]);
            if (info == nullptr) {
                fail(
                    "E-CGEN-EXPORT",
                    "`Option<T>` in `" + sig->export_name + "` has no payload description"
                );
                return;
            }

            const std::uint32_t some = abi_.option_some();
            exports_ << "    " << internal << ' ' << local << " = { 0 };\n";
            exports_ << "    " << local << ".tag = (uint32_t)" << argument << ".tag;\n";
            exports_ << "    if (" << local << ".tag == " << some << ") {\n";
            assign_payload(
                local + ".u.v" + std::to_string(some) + ".f0",
                std::string(argument) + ".value",
                info->payload,
                8
            );
            exports_ << "    }\n";
            break;
        }
        case AbiKind::ResultValue: {
            const ResultInfo* info = abi_.result_info(params[i]);
            if (info == nullptr) {
                fail(
                    "E-CGEN-EXPORT",
                    "`Result<T, E>` in `" + sig->export_name + "` has no payload description"
                );
                return;
            }

            const std::uint32_t ok = abi_.result_ok();
            const std::uint32_t err = abi_.result_err();
            exports_ << "    " << internal << ' ' << local << " = { 0 };\n";
            exports_ << "    " << local << ".tag = (uint32_t)" << argument << ".tag;\n";
            exports_ << "    if (" << local << ".tag == " << ok << ") {\n";
            assign_payload(
                local + ".u.v" + std::to_string(ok) + ".f0",
                std::string(argument) + ".ok",
                info->ok,
                8
            );
            exports_ << "    } else if (" << local << ".tag == " << err << ") {\n";
            assign_payload(
                local + ".u.v" + std::to_string(err) + ".f0",
                std::string(argument) + ".err",
                info->err,
                8
            );
            exports_ << "    }\n";
            break;
        }
        case AbiKind::OptionRef: {
            const std::uint32_t some = abi_.option_some();
            const std::uint32_t none = abi_.option_none();
            const interp::Layout layout = layouts_.of(params[i]);
            if (!layout.ok() || layouts_.field_count(layout, some) == 0) {
                fail(
                    "E-CGEN-EXPORT",
                    "`Option<&T>` in `" + sig->export_name + "` has no payload layout"
                );
                return;
            }

            const RType payload = layouts_.field(layout, some, 0).type;
            exports_ << "    " << internal << ' ' << local << " = { 0 };\n";
            exports_ << "    " << local << ".tag = " << none << ";\n";
            exports_ << "    if (" << argument << " != NULL) {\n";
            exports_ << "        " << local << ".tag = " << some << ";\n";
            exports_ << "        " << local << ".u.v" << some << ".f0 = (" << ctypes_.name(payload)
                     << ')' << argument << ";\n";
            exports_ << "    }\n";
            break;
        }
        case AbiKind::Void:
            fail("E-CGEN-EXPORT", "`void` appears as an argument of `" + sig->export_name + "`");
            return;
        }
    }

    std::string arguments;
    for (std::size_t i = 0; i < lowered_params.size(); ++i) {
        arguments += (i == 0 ? "" : ", ");
        arguments += "mo_a" + std::to_string(i + 1);
    }

    if (ret->kind == AbiKind::Void) {
        exports_ << "    " << instance_name(id) << '(' << arguments << ");\n";
        exports_ << "    return;\n";
    } else {
        exports_ << "    " << ctypes_.name(result) << " mo_ret = " << instance_name(id) << '('
                 << arguments << ");\n";
        exports_ << "    ";

        switch (ret->kind) {
        case AbiKind::Scalar:
            exports_ << "return mo_ret;\n";
            break;
        case AbiKind::Pointer:
            exports_ << "return (" << ret->name << ")mo_ret;\n";
            break;
        case AbiKind::StringView:
            exports_ << "return (mosaic_string_view){ (const uint8_t*)mo_ret.ptr, "
                        "(size_t)mo_ret.len };\n";
            break;
        case AbiKind::ByteView:
            exports_ << "return (mosaic_byte_view){ (const uint8_t*)mo_ret.ptr, "
                        "(size_t)mo_ret.len };\n";
            break;
        case AbiKind::Slice:
            exports_ << "return (" << ret->name << "){ (" << ctypes_.name(ret->inner)
                     << "*)mo_ret.ptr, (size_t)mo_ret.len };\n";
            break;
        case AbiKind::CString:
            exports_ << "return (const char*)mo_ret.ptr;\n";
            break;
        case AbiKind::Enum:
            exports_ << "return (" << ret->name << ")mo_ret.tag;\n";
            break;
        case AbiKind::EnumValue: {
            const EnumValueInfo* info = abi_.enum_value_info(result);
            if (info == nullptr) {
                fail(
                    "E-CGEN-EXPORT",
                    "the enum type of `" + sig->export_name + "` has no payload description"
                );
                return;
            }

            exports_ << "{\n";
            exports_ << "        " << ret->name << " mo_out = { 0 };\n";
            exports_ << "        mo_out.tag = (" << info->tag_name << ")mo_ret.tag;\n";
            for (std::size_t arm_index = 0; arm_index < info->arms.size(); ++arm_index) {
                const EnumArm& arm = info->arms[arm_index];
                std::string member = "u.v";
                member += std::to_string(arm.variant);
                exports_ << "        " << (arm_index == 0 ? "if" : "else if")
                         << " (mo_ret.tag == " << arm.variant << ") {\n";
                for (std::size_t field = 0; field < arm.fields.size(); ++field) {
                    std::string path = member;
                    path += ".f";
                    path += std::to_string(field);

                    std::string target = "mo_out.";
                    target += path;

                    std::string source = "mo_ret.";
                    source += path;

                    assign_payload(target, source, arm.fields[field], 12);
                }
                exports_ << "        }\n";
            }
            exports_ << "        return mo_out;\n";
            exports_ << "    }\n";
            break;
        }
        case AbiKind::Struct:
            exports_ << "{\n";
            exports_ << "        " << ret->name << " mo_out;\n";
            exports_ << "        memcpy(&mo_out, &mo_ret, sizeof(mo_out));\n";
            exports_ << "        return mo_out;\n";
            exports_ << "    }\n";
            break;
        case AbiKind::OptionValue: {
            const OptionInfo* info = abi_.option_info(result);
            if (info == nullptr) {
                fail(
                    "E-CGEN-EXPORT",
                    "`Option<T>` in `" + sig->export_name + "` has no payload description"
                );
                return;
            }

            const std::uint32_t some = abi_.option_some();
            exports_ << "{\n";
            exports_ << "        " << ret->name << " mo_out = { 0 };\n";
            exports_ << "        mo_out.tag = (uint8_t)mo_ret.tag;\n";
            exports_ << "        if (mo_ret.tag == " << some << ") {\n";
            assign_payload(
                "mo_out.value",
                "mo_ret.u.v" + std::to_string(some) + ".f0",
                info->payload,
                12
            );
            exports_ << "        }\n";
            exports_ << "        return mo_out;\n";
            exports_ << "    }\n";
            break;
        }
        case AbiKind::ResultValue: {
            const ResultInfo* info = abi_.result_info(result);
            if (info == nullptr) {
                fail(
                    "E-CGEN-EXPORT",
                    "`Result<T, E>` in `" + sig->export_name + "` has no payload description"
                );
                return;
            }

            const std::uint32_t ok = abi_.result_ok();
            const std::uint32_t err = abi_.result_err();
            exports_ << "{\n";
            exports_ << "        " << ret->name << " mo_out = { 0 };\n";
            exports_ << "        mo_out.tag = (uint8_t)mo_ret.tag;\n";
            exports_ << "        if (mo_ret.tag == " << ok << ") {\n";
            assign_payload("mo_out.ok", "mo_ret.u.v" + std::to_string(ok) + ".f0", info->ok, 12);
            exports_ << "        } else if (mo_ret.tag == " << err << ") {\n";
            assign_payload("mo_out.err", "mo_ret.u.v" + std::to_string(err) + ".f0", info->err, 12);
            exports_ << "        }\n";
            exports_ << "        return mo_out;\n";
            exports_ << "    }\n";
            break;
        }
        case AbiKind::OptionRef: {
            const std::uint32_t some = abi_.option_some();
            exports_ << "return mo_ret.tag == " << some << " ? (" << ret->name << ")mo_ret.u.v"
                     << some << ".f0 : NULL;\n";
            break;
        }
        case AbiKind::Void:
            exports_ << "return;\n";
            break;
        }
    }

    exports_ << "}\n\n";
}

}
