#include <cstdint>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "module/imports.hpp"
#include "package/package.hpp"
#include "report/report.hpp"

namespace mosaic::sema {

namespace {

enum class Visit : std::uint8_t {
    Unvisited,
    Active,
    Done,
};

struct Frame {
    std::uint32_t module = 0;
    std::size_t next = 0;
};

class CycleFinder {
  public:
    CycleFinder(
        const Package& package,
        std::span<const ModuleEdge> edges,
        const base::Interner& interner,
        base::Diagnostics& diagnostics
    ) :
        package_(package), edges_(edges), interner_(interner), diagnostics_(diagnostics),
        outgoing_(package.modules.size()),
        state_(std::make_unique<Visit[]>(package.modules.size())) {
        for (std::uint32_t i = 0; i < edges.size(); ++i) {
            outgoing_[edges[i].from.value].push_back(i);
        }
    }

    void run() {
        const std::size_t count = package_.modules.size();
        for (std::uint32_t module = 0; module < count; ++module) {
            if (state_[module] == Visit::Unvisited) {
                search(module);
            }
        }
    }

  private:
    void search(std::uint32_t root) {
        std::vector<Frame> stack;
        stack.push_back(Frame{.module = root});
        state_[root] = Visit::Active;

        while (!stack.empty()) {
            Frame& frame = stack.back();
            const std::vector<std::uint32_t>& out = outgoing_[frame.module];

            if (frame.next == out.size()) {
                state_[frame.module] = Visit::Done;
                stack.pop_back();
                continue;
            }

            const ModuleEdge& edge = edges_[out[frame.next++]];
            const std::uint32_t target = edge.to.value;

            if (state_[target] == Visit::Active) {
                report(stack, edge);
            } else if (state_[target] == Visit::Unvisited) {
                state_[target] = Visit::Active;
                stack.push_back(Frame{.module = target});
            }
        }
    }

    void report(const std::vector<Frame>& stack, const ModuleEdge& closing) {
        std::string route;
        bool inside = false;

        for (const Frame& frame : stack) {
            inside = inside || frame.module == closing.to.value;
            if (inside) {
                route += name(frame.module);
                route += " -> ";
            }
        }
        route += name(closing.to.value);

        diagnostics_.error(
            resolve_error::cycle,
            package_.units[closing.unit].file,
            closing.span,
            std::format("import cycle: {}", route)
        );
    }

    [[nodiscard]] std::string_view name(std::uint32_t module) const {
        return interner_.resolve(package_.modules[ModuleId{module}].path);
    }

    const Package& package_;
    std::span<const ModuleEdge> edges_;
    const base::Interner& interner_;
    base::Diagnostics& diagnostics_;
    std::vector<std::vector<std::uint32_t>> outgoing_;
    std::unique_ptr<Visit[]> state_;
};

}

void reject_cycles(
    const Package& package,
    std::span<const ModuleEdge> edges,
    const base::Interner& interner,
    base::Diagnostics& diagnostics
) {
    CycleFinder finder(package, edges, interner, diagnostics);
    finder.run();
}

}
