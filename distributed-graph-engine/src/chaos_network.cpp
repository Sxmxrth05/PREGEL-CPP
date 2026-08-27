#include "chaos_network.hpp"

namespace pregel::net {

ChaosNetwork::ChaosNetwork(std::uint32_t seed) : rng_(seed) {}

bool ChaosNetwork::should_send(std::uint32_t& delay_ms_out) {
    if (loss_dist_(rng_) < profile_.packet_loss_ratio) {
        ++stats_.dropped;
        delay_ms_out = 0;
        return false;
    }

    ++stats_.sent;
    if (profile_.max_jitter_ms > 0) {
        std::uniform_int_distribution<std::uint32_t> jitter_dist(profile_.min_jitter_ms,
                                                                   profile_.max_jitter_ms);
        delay_ms_out = jitter_dist(rng_);
    } else {
        delay_ms_out = 0;
    }
    return true;
}

} // namespace pregel::net
