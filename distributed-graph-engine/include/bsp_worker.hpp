#pragma once

#include <cstdint>

#include "chaos_network.hpp"

namespace pregel::master {

// Runs on a BSP worker: connects to the master over TCP, then loops
// handling CMD_INIT_GRAPH ((re)initialize local state -- also used during
// crash recovery to reset a survivor before it's re-primed from a
// checkpoint), CMD_START_SUPERSTEP (apply incoming distance updates for
// owned vertices, relax their outgoing edges, ship every resulting
// relaxation back to the master, report the barrier), CMD_CHECKPOINT_SAVE
// (persist owned vertices' current distances to disk), and CMD_TERMINATE.
// Sends one UDP heartbeat per superstep (through chaos, if given) so the
// master's failure detector has a loss-tolerant liveness signal
// independent of the TCP barrier-reach itself.
int bsp_worker_main(std::uint16_t master_tcp_port, std::uint16_t master_udp_port,
                     const pregel::net::ChaosProfile* heartbeat_chaos = nullptr);

} // namespace pregel::master
