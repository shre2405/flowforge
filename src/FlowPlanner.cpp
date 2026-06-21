#include "flowforge/FlowPlanner.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace flowforge {
namespace {

std::uint64_t payload_for(const PayloadDistribution& dist, std::uint64_t ordinal) {
    if (dist.type == "uniform" && dist.max_bytes > dist.min_bytes) {
        const auto span = dist.max_bytes - dist.min_bytes + 1;
        return dist.min_bytes + ((ordinal * 2654435761ULL) % span);
    }
    return dist.bytes;
}

std::uint64_t packet_count_for(const FlowDefinition& definition, std::uint64_t bytes) {
    if (definition.kind == FlowKind::Dns) return 1;
    const std::uint64_t mtu_payload = definition.kind == FlowKind::Bulk ? 1200 : 1400;
    return std::max<std::uint64_t>(1, static_cast<std::uint64_t>(std::ceil(static_cast<double>(bytes) / static_cast<double>(mtu_payload))));
}

} // namespace

std::vector<PlannedFlow> FlowPlanner::plan(const TrafficProfile& profile,
                                           const std::map<std::string, Endpoint>& endpoints) const {
    std::vector<PlannedFlow> planned;
    for (const auto& definition : profile.flows) {
        auto client = endpoints.find(definition.client);
        auto server = endpoints.find(definition.server);
        if (client == endpoints.end()) throw std::runtime_error("Unknown client endpoint: " + definition.client);
        if (server == endpoints.end()) throw std::runtime_error("Unknown server endpoint: " + definition.server);

        PlannedFlow flow;
        flow.definition = definition;
        flow.client = client->second;
        flow.server = server->second;
        flow.expected_transactions = definition.workload.sessions * definition.workload.transactions_per_session * definition.workload.bursts;

        const double connection_spacing_ms = definition.workload.connection_rate_per_sec > 0.0
            ? 1000.0 / definition.workload.connection_rate_per_sec
            : 0.0;
        const double request_spacing_ms = definition.workload.requests_per_second > 0.0
            ? 1000.0 / definition.workload.requests_per_second
            : 0.0;

        std::uint64_t sequence = 1;
        for (std::uint64_t burst = 0; burst < definition.workload.bursts; ++burst) {
            const auto burst_offset = burst * definition.workload.idle_gap_ms;
            for (std::uint64_t session = 0; session < definition.workload.sessions; ++session) {
                const auto population_offset = definition.workload.client_population == 0 ? 0 : session % definition.workload.client_population;
                const auto session_start = definition.start_ms + burst_offset
                    + static_cast<std::uint64_t>(std::round(session * connection_spacing_ms))
                    + population_offset;
                for (std::uint64_t tx = 0; tx < definition.workload.transactions_per_session; ++tx) {
                    const auto tx_key = burst * 100000000ULL + session * 100000ULL + tx;
                    const auto tx_start = session_start + static_cast<std::uint64_t>(std::round(tx * request_spacing_ms));
                    std::uint64_t request_bytes = definition.request_bytes;
                    std::uint64_t response_bytes = definition.response_bytes;
                    if (definition.kind == FlowKind::Bulk) {
                        request_bytes = payload_for(definition.workload.request_payload, tx_key);
                        response_bytes = 0;
                    } else if (definition.kind == FlowKind::Tcp || definition.kind == FlowKind::Udp) {
                        request_bytes = payload_for(definition.workload.request_payload, tx_key);
                        response_bytes = static_cast<std::uint64_t>(std::round(request_bytes * definition.workload.bidirectional_byte_ratio));
                    } else {
                        request_bytes = payload_for(definition.workload.request_payload, tx_key);
                        response_bytes = payload_for(definition.workload.response_payload, tx_key);
                    }
                    if (definition.payload_bytes > 0 && (definition.kind == FlowKind::Bulk || definition.kind == FlowKind::Tcp || definition.kind == FlowKind::Udp)) {
                        request_bytes = definition.payload_bytes;
                    }

                    flow.expected_response_bytes_by_transaction[tx_key] = response_bytes;
                    const auto request_packets = packet_count_for(definition, request_bytes);
                    const auto bytes_per_packet = std::max<std::uint64_t>(1, request_bytes / request_packets);
                    const auto cwnd = std::max<std::uint64_t>(1, definition.tcp.initial_cwnd_packets);
                    for (std::uint64_t p = 0; p < request_packets; ++p) {
                        PlannedPacket packet;
                        packet.flow_id = definition.id;
                        packet.protocol = definition.protocol;
                        packet.direction = Direction::Forward;
                        packet.purpose = definition.protocol == Protocol::Udp ? PacketPurpose::UdpData : PacketPurpose::DataRequest;
                        packet.scheduled_ms = tx_start + (definition.protocol == Protocol::Tcp ? (p / cwnd) : p);
                        packet.bytes = (p + 1 == request_packets) ? request_bytes - bytes_per_packet * (request_packets - 1) : bytes_per_packet;
                        packet.is_response = false;
                        packet.is_control = false;
                        packet.counts_as_goodput = true;
                        packet.session_id = session;
                        packet.transaction_id = tx_key;
                        packet.sequence_id = sequence++;
                        flow.packets.push_back(packet);
                    }
                    flow.expected_application_bytes += request_bytes + response_bytes;
                }
            }
        }
        planned.push_back(flow);
    }
    return planned;
}

} // namespace flowforge
