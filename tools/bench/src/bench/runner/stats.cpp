#include "bench/runner/stats.hpp"

#include <format>
#include <string>
#include <variant>

namespace mosaic::bench {

MirStats collect_mir_stats(const mir::Mir& mir) {
    MirStats stats;

    for (const mir::Body& body : mir.bodies) {
        ++stats.bodies;
        stats.blocks += body.blocks.size();

        for (const mir::BasicBlock& block : body.blocks) {
            for (const mir::Statement& statement : body.statements_of(block)) {
                ++stats.statements;
                stats.storage_dead += std::holds_alternative<mir::StorageDead>(statement.data);
                stats.drops += std::holds_alternative<mir::DropIfAvailable>(statement.data);
                stats.obligation_events +=
                    std::holds_alternative<mir::ObligationEvent>(statement.data);
            }
        }
    }
    return stats;
}

std::string render_mir_stats(const MirStats& stats) {
    return std::format(
        "mir: {} bodies, {} blocks, {} statements ({} storage-dead, {} drops, {} obligation "
        "events)\n",
        stats.bodies,
        stats.blocks,
        stats.statements,
        stats.storage_dead,
        stats.drops,
        stats.obligation_events
    );
}

}
