#include "diagnostics/trust_report.hpp"

#include <algorithm>
#include <cstdint>
#include <variant>
#include <vector>

namespace mosaic::driver {

namespace {

std::size_t unsafe_blocks(const front::Ast& ast) {
    std::size_t count = 0;

    for (std::uint32_t i = 0; i < ast.exprs.size(); ++i) {
        const auto* block = std::get_if<front::BlockExpr>(&ast.exprs[front::ExprId{i}].data);
        if (block != nullptr && block->is_unsafe) {
            ++count;
        }
    }

    return count;
}

}

void report_trust(const sema::Package& package, const base::Interner& interner, std::ostream& out) {
    std::vector<std::size_t> counts(package.modules.size(), 0);

    for (std::uint32_t unit = 0; unit < package.units.size(); ++unit) {
        const sema::ModuleId module = package.unit_modules[unit];
        counts[module.value] += unsafe_blocks(package.ast(unit));
    }

    std::vector<sema::ModuleId> order;
    order.reserve(package.modules.size());
    for (std::uint32_t i = 0; i < package.modules.size(); ++i) {
        order.push_back(sema::ModuleId{i});
    }

    std::ranges::sort(order, [&](sema::ModuleId lhs, sema::ModuleId rhs) {
        return interner.resolve(package.modules[lhs].path) <
            interner.resolve(package.modules[rhs].path);
    });

    for (const sema::ModuleId id : order) {
        const sema::ModuleInfo& module = package.modules[id];
        out << "module " << interner.resolve(module.path) << ' '
            << (module.permissive ? "[permissive]" : "[strict]")
            << " unsafe-blocks=" << counts[id.value] << '\n';
    }
}

}
