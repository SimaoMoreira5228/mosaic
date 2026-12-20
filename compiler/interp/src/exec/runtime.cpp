#include "exec/runtime.hpp"

#include <optional>
#include <vector>

namespace mosaic::interp {

Runtime::Runtime(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options_value,
    const Streams& streams_value
) :
    memory(
        options_value.stack_limit,
        options_value.paranoid,
        options_value.foreign_calls != nullptr
    ),
    program(mir, env, sources, memory), layouts(types, env.typed), drops(types, layouts, env),
    plans(program, types, layouts), options(options_value), streams(streams_value) {
    const_values.assign(program.body_count(), 0);
    const_done.assign(program.body_count(), 0);

    for (std::uint32_t i = 0; i < program.body_count(); ++i) {
        if (program.body(i).kind != mir::BodyKind::Const) {
            continue;
        }

        std::string error;
        const std::optional<std::uint32_t> id = plans.find_or_create(i, {}, error);
        if (!id) {
            continue;
        }

        const LocalSlot& result = plans.local(plans.plan(*id), 0);
        const std::vector<std::byte> storage(layouts.size_of(result.type));
        const std::uint64_t address = memory.add_static(storage);
        const_values[i] = address;
    }
}

}
