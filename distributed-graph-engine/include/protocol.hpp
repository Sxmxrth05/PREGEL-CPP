#pragma once

#include <arpa/inet.h>
#include <endian.h>

#include <cstdint>
#include <cstring>

// Binary wire protocol per doc_file/technicalrequirment.md Section 4.
// Network-byte-order (big-endian) framing for every value that crosses a
// real socket -- this is what Phase 2's ipc_protocol.hpp deliberately did
// NOT do, since that channel never left the local machine.
namespace pregel::net {

constexpr std::uint16_t PROTOCOL_MAGIC = 0x5047; // "PG"

enum class MsgType : std::uint16_t {
    // Control plane (TCP)
    CMD_INIT_GRAPH = 0x0001,
    CMD_START_SUPERSTEP = 0x0002,
    NOTIFY_BARRIER_REACH = 0x0003,
    MSG_VERTEX_DATA_BULK = 0x0004,
    CMD_CHECKPOINT_SAVE = 0x0005,
    NOTIFY_CHECKPOINT_ACK = 0x0006,
    CMD_REBALANCE_SHARDS = 0x0007,
    CMD_TERMINATE = 0x0008,

    // Telemetry plane (UDP)
    TELEMETRY_HEARTBEAT = 0x0101,
};

#pragma pack(push, 1)
struct WireHeader {
    std::uint16_t magic{PROTOCOL_MAGIC};
    std::uint16_t msg_type{0};
    std::uint32_t payload_len{0};
    std::uint32_t seq_num{0};

    void encode() {
        magic = htons(magic);
        msg_type = htons(msg_type);
        payload_len = htonl(payload_len);
        seq_num = htonl(seq_num);
    }

    void decode() {
        magic = ntohs(magic);
        msg_type = ntohs(msg_type);
        payload_len = ntohl(payload_len);
        seq_num = ntohl(seq_num);
    }
};

struct VertexWireMessage {
    std::uint64_t target_vertex_id;
    double distance;
    std::uint64_t sender_vertex_id;

    void encode() {
        target_vertex_id = htobe64(target_vertex_id);
        sender_vertex_id = htobe64(sender_vertex_id);
        std::uint64_t dist_bits;
        std::memcpy(&dist_bits, &distance, sizeof(double));
        dist_bits = htobe64(dist_bits);
        std::memcpy(&distance, &dist_bits, sizeof(double));
    }

    void decode() {
        target_vertex_id = be64toh(target_vertex_id);
        sender_vertex_id = be64toh(sender_vertex_id);
        std::uint64_t dist_bits;
        std::memcpy(&dist_bits, &distance, sizeof(double));
        dist_bits = be64toh(dist_bits);
        std::memcpy(&distance, &dist_bits, sizeof(double));
    }
};

struct UDPTelemetryPacket {
    std::uint32_t worker_id;
    std::uint32_t superstep_id;
    std::uint64_t timestamp_ns;
    std::uint32_t active_threads;
    std::uint32_t message_queue_depth;
    float p95_latency_ms;
    float packet_loss_ratio;

    void encode() {
        worker_id = htonl(worker_id);
        superstep_id = htonl(superstep_id);
        timestamp_ns = htobe64(timestamp_ns);
        active_threads = htonl(active_threads);
        message_queue_depth = htonl(message_queue_depth);
        p95_latency_ms = encode_float(p95_latency_ms);
        packet_loss_ratio = encode_float(packet_loss_ratio);
    }

    void decode() {
        worker_id = ntohl(worker_id);
        superstep_id = ntohl(superstep_id);
        timestamp_ns = be64toh(timestamp_ns);
        active_threads = ntohl(active_threads);
        message_queue_depth = ntohl(message_queue_depth);
        p95_latency_ms = decode_float(p95_latency_ms);
        packet_loss_ratio = decode_float(packet_loss_ratio);
    }

private:
    // encode()/decode() are their own inverse for a float the same way
    // htonl/ntohl are for a uint32_t: byte-swap the bit pattern, since
    // there's no standard htonf. IEEE-754 float and uint32_t are always
    // the same width, so this is a lossless bit reinterpretation.
    static float encode_float(float v) {
        std::uint32_t bits;
        std::memcpy(&bits, &v, sizeof(bits));
        bits = htonl(bits);
        std::memcpy(&v, &bits, sizeof(bits));
        return v;
    }
    static float decode_float(float v) {
        std::uint32_t bits;
        std::memcpy(&bits, &v, sizeof(bits));
        bits = ntohl(bits);
        std::memcpy(&v, &bits, sizeof(bits));
        return v;
    }
};
#pragma pack(pop)

} // namespace pregel::net
