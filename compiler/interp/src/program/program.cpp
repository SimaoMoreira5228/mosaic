#include "program/program.hpp"

#include <cstring>
#include <span>
#include <vector>

namespace mosaic::interp {

Program::Program(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    Memory& memory
) : mir_(mir), env_(env), sources_(sources), by_def_(env.package.defs.size(), no_body) {
    for (std::uint32_t index = 0; index < mir.bodies.size(); ++index) {
        const mir::Body& body = mir.bodies[index];

        if (body.kind == mir::BodyKind::Closure) {
            if (body.closure >= by_closure_.size()) {
                by_closure_.resize(body.closure + 1, no_body);
            }
            by_closure_[body.closure] = index;
        } else if (body.kind != mir::BodyKind::Test && body.def.valid()) {
            by_def_[body.def.value] = index;
        }

        first_constant_.push_back(static_cast<std::uint32_t>(strings_.size()));
        for (const mir::Constant& constant : body.constants) {
            if (constant.kind != mir::ConstKind::Str) {
                strings_.push_back(0);
                continue;
            }

            const std::string_view text = body.text_of(constant.text);
            std::vector<std::byte> bytes(text.size() + 1);
            std::memcpy(bytes.data(), text.data(), text.size());
            strings_.push_back(memory.add_static(bytes));
        }
    }
}

std::optional<std::uint32_t> Program::find_main() const {
    const auto main = env_.interner.find("main");
    if (!main) {
        return std::nullopt;
    }

    for (std::uint32_t index = 0; index < mir_.bodies.size(); ++index) {
        const mir::Body& body = mir_.bodies[index];
        const bool top_level = body.kind == mir::BodyKind::Function && body.def.valid() &&
            !env_.package.defs[body.def].parent.valid() &&
            env_.package.defs[body.def].kind == sema::DefKind::Fn;

        if (top_level && body.name == *main) {
            return index;
        }
    }
    return std::nullopt;
}

}
