#include <algorithm>
#include <atomic>
#include <cstddef>
#include <memory>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "check/body/checker.hpp"
#include "check/check.hpp"
#include "check/expr/conform.hpp"
#include "check/type_paths.hpp"
#include "types/collect/collect.hpp"

namespace mosaic::sema {

namespace {

enum class TaskKind : std::uint8_t {
    Function,
    Const,
    Test,
};

struct Task {
    std::uint32_t unit = 0;
    front::ItemId item;
    TaskKind kind = TaskKind::Function;
    bool uses_closures = false;
    base::Diagnostics diagnostics;
    std::unique_ptr<CheckContext> context;
    std::unique_ptr<BodyChecker> checker;
};

bool unit_uses_closures(const front::Ast& ast) {
    for (const front::Expr& expr : ast.exprs.storage()) {
        if (std::holds_alternative<front::ClosureExpr>(expr.data)) {
            return true;
        }
    }
    return false;
}

void add_function_task(
    std::vector<Task>& tasks,
    const Resolved& resolved,
    const Typed& typed,
    std::uint32_t unit,
    front::ItemId item,
    bool closures
) {
    const DefId def = resolved.package.item_def(unit, item);
    const FnSig* sig = typed.sigs.fn(def);
    if (sig == nullptr) {
        return;
    }
    if (!sig->has_body) {
        const front::Ast& ast = resolved.package.ast(unit);
        const auto& fn = std::get<front::FnItem>(ast.items[item].data);
        const bool has_defaults =
            std::ranges::any_of(ast.params[fn.params], [](const front::Param& param) {
                return param.default_value.valid();
            });
        if (!has_defaults) {
            return;
        }
    }
    tasks.push_back(
        Task{
            .unit = unit,
            .item = item,
            .kind = TaskKind::Function,
            .uses_closures = closures,
            .diagnostics = {},
            .context = {},
            .checker = {},
        }
    );
}

void add_method_tasks(
    std::vector<Task>& tasks,
    const Resolved& resolved,
    const Typed& typed,
    std::uint32_t unit,
    front::List<front::ItemId> methods,
    bool closures
) {
    const front::Ast& ast = resolved.package.ast(unit);
    for (const front::ItemId method : ast.item_lists[methods]) {
        add_function_task(tasks, resolved, typed, unit, method, closures);
    }
}

std::vector<Task> collect_tasks(const Resolved& resolved, const Typed& typed) {
    std::vector<Task> tasks;
    for (std::uint32_t unit = 0; unit < resolved.package.units.size(); ++unit) {
        const front::Ast& ast = resolved.package.ast(unit);
        const bool closures = unit_uses_closures(ast);

        for (const front::ItemId item : ast.item_lists[ast.module.items]) {
            const front::ItemData& data = ast.items[item].data;
            if (const auto* fn = std::get_if<front::FnItem>(&data)) {
                if (!fn->is_generator) {
                    add_function_task(tasks, resolved, typed, unit, item, closures);
                }
            } else if (const auto* decl = std::get_if<front::StructItem>(&data)) {
                add_method_tasks(tasks, resolved, typed, unit, decl->methods, closures);
            } else if (const auto* extend = std::get_if<front::ExtendItem>(&data)) {
                add_method_tasks(tasks, resolved, typed, unit, extend->methods, closures);
            } else if (std::holds_alternative<front::ConstItem>(data)) {
                const DefId def = resolved.package.item_def(unit, item);
                if (def.valid()) {
                    tasks.push_back(
                        Task{
                            .unit = unit,
                            .item = item,
                            .kind = TaskKind::Const,
                            .uses_closures = closures,
                            .diagnostics = {},
                            .context = {},
                            .checker = {},
                        }
                    );
                }
            } else if (std::holds_alternative<front::TestItem>(data)) {
                tasks.push_back(
                    Task{
                        .unit = unit,
                        .item = item,
                        .kind = TaskKind::Test,
                        .uses_closures = closures,
                        .diagnostics = {},
                        .context = {},
                        .checker = {},
                    }
                );
            }
        }
    }
    return tasks;
}

void run_task(Task& task, const CheckContext& prototype, bool isolated) {
    task.context = std::make_unique<CheckContext>(CheckContext{
        .resolved = prototype.resolved,
        .interner = prototype.interner,
        .diagnostics = task.diagnostics,
        .typed = prototype.typed,
        .lowerer = prototype.lowerer,
    });
    auto checker = std::make_unique<BodyChecker>(*task.context, task.unit, isolated);

    switch (task.kind) {
    case TaskKind::Function: {
        const DefId def = prototype.resolved.package.item_def(task.unit, task.item);
        const FnSig* sig = prototype.typed.sigs.fn(def);
        if (sig != nullptr && sig->has_body) {
            checker->check_fn(task.item, *sig);
        }
        break;
    }
    case TaskKind::Const: {
        const DefId def = prototype.resolved.package.item_def(task.unit, task.item);
        if (def.valid()) {
            checker->check_const(task.item, def);
        }
        break;
    }
    case TaskKind::Test:
        checker->check_test(task.item);
        break;
    }

    if (isolated) {
        task.checker = std::move(checker);
    }
}

std::size_t worker_count(int jobs, std::size_t work) {
    std::size_t requested = jobs > 0 ? static_cast<std::size_t>(jobs) : 0;
    if (requested == 0) {
        const unsigned hardware = std::thread::hardware_concurrency();
        requested = hardware == 0 ? 1 : static_cast<std::size_t>(hardware);
    }
    return std::max<std::size_t>(1, std::min(requested, work));
}

}

Typed check_package(
    const Resolved& resolved,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    int jobs,
    bool aggregate_abi_conformant
) {
    Typed typed;
    collect_types(resolved, interner, diagnostics, typed, aggregate_abi_conformant);

    const TypeLowerer lowerer(resolved, interner, diagnostics, typed);
    CheckContext prototype{
        .resolved = resolved,
        .interner = interner,
        .diagnostics = diagnostics,
        .typed = typed,
        .lowerer = lowerer,
    };

    check_conformance(prototype);
    check_type_path_bounds(resolved, typed, interner, diagnostics, lowerer);

    std::vector<Task> tasks = collect_tasks(resolved, typed);
    // NOTE: closure-bearing units stay sequential because ClosureTable allocates shared ids.
    std::vector<std::size_t> parallel;
    for (std::size_t index = 0; index < tasks.size(); ++index) {
        if (tasks[index].uses_closures) {
            run_task(tasks[index], prototype, false);
        } else {
            parallel.push_back(index);
        }
    }

    if (!parallel.empty()) {
        const std::size_t workers = worker_count(jobs, parallel.size());
        if (workers <= 1) {
            for (const std::size_t index : parallel) {
                run_task(tasks[index], prototype, true);
            }
        } else {
            std::atomic<std::size_t> next{0};
            std::vector<std::thread> pool;
            pool.reserve(workers - 1);
            const auto worker = [&]() {
                for (;;) {
                    const std::size_t position = next.fetch_add(1, std::memory_order_relaxed);
                    if (position >= parallel.size()) {
                        return;
                    }
                    run_task(tasks[parallel[position]], prototype, true);
                }
            };
            for (std::size_t i = 1; i < workers; ++i) {
                pool.emplace_back(worker);
            }
            worker();
            for (std::thread& thread : pool) {
                thread.join();
            }
        }
    }

    for (Task& task : tasks) {
        for (const base::Diagnostic& diagnostic : task.diagnostics.all()) {
            diagnostics.append(diagnostic);
        }
        if (task.checker) {
            task.checker->merge_isolated_types(typed.types);
        }
        task.checker.reset();
        task.context.reset();
    }

    return typed;
}

}
