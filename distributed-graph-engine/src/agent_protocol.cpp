#include "agent_protocol.hpp"

#include <sstream>

namespace pregel::master {

const char* to_string(AgentAction action) {
    switch (action) {
        case AgentAction::NO_ACTION:
            return "NO_ACTION";
        case AgentAction::REDUCE_BATCH_SIZE:
            return "REDUCE_BATCH_SIZE";
        case AgentAction::MIGRATE_BOUNDARY_NODES:
            return "MIGRATE_BOUNDARY_NODES";
        case AgentAction::TRIGGER_CHECKPOINT:
            return "TRIGGER_CHECKPOINT";
        case AgentAction::FAILOVER_WORKER:
            return "FAILOVER_WORKER";
    }
    return "UNKNOWN";
}

std::string make_audit_json(std::uint64_t timestamp_ns, std::size_t superstep, std::size_t worker_id,
                             AgentAction action, const AgentMetrics& metrics,
                             const std::string& justification, const AgentDecisionParameters& parameters) {
    std::ostringstream os;
    os << "{\"timestamp_ns\":" << timestamp_ns << ",\"superstep\":" << superstep
       << ",\"worker_id\":" << worker_id << ",\"action\":\"" << to_string(action) << "\""
       << ",\"metrics\":{"
       << "\"ewma_latency_ms\":" << metrics.ewma_latency_ms << ",\"cluster_mean_ms\":" << metrics.cluster_mean_ms
       << ",\"cluster_stddev_ms\":" << metrics.cluster_stddev_ms << ",\"loss_ratio\":" << metrics.loss_ratio
       << "}"
       << ",\"justification\":\"" << justification << "\""
       << ",\"parameters\":{\"migrated_vertex_count\":" << parameters.migrated_vertex_count
       << ",\"target_worker\":"
       << (parameters.target_worker ? std::to_string(*parameters.target_worker) : "null") << "}}";
    return os.str();
}

} // namespace pregel::master
