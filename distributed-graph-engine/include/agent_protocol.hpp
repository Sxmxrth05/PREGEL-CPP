#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

// The Phase 5 deterministic AI control-plane agent's decision vocabulary
// and structured audit logging, per doc_file/technicalrequirment.md
// Section 6 (the EWMA decision matrix and the JSON audit schema in 6.3).
namespace pregel::master {

enum class AgentAction {
    NO_ACTION,
    REDUCE_BATCH_SIZE,
    MIGRATE_BOUNDARY_NODES,
    TRIGGER_CHECKPOINT,
    FAILOVER_WORKER,
};

const char* to_string(AgentAction action);

struct AgentMetrics {
    double ewma_latency_ms = 0.0;
    double cluster_mean_ms = 0.0;
    double cluster_stddev_ms = 0.0;
    double loss_ratio = 0.0;
};

struct AgentDecisionParameters {
    std::size_t migrated_vertex_count = 0;
    std::optional<std::size_t> target_worker;
};

// One line of the structured audit log -- a JSON object matching the TRD's
// AgentDecisionLog schema exactly (timestamp_ns, superstep, worker_id,
// action, metrics, justification, parameters). No external JSON library:
// every field here is either a plain number or a justification string this
// codebase itself authors, so a hand-rolled formatter is both sufficient
// and avoids a dependency for a handful of fields.
std::string make_audit_json(std::uint64_t timestamp_ns, std::size_t superstep, std::size_t worker_id,
                             AgentAction action, const AgentMetrics& metrics,
                             const std::string& justification, const AgentDecisionParameters& parameters);

} // namespace pregel::master
