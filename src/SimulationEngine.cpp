#include "flowforge/SimulationEngine.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <sstream>

namespace flowforge {
namespace {

std::string link_key(const std::string& from, const std::string& to) {
    return from + "->" + to;
}

struct RuntimeLink {
    LinkCondition condition;
    double next_available_ms = 0.0;
    double busy_ms = 0.0;
    LinkMetrics metrics;
};

struct TransmissionResult {
    bool queued = true;
    std::uint64_t delivered_ms = 0;
};

class LinkModel {
public:
    LinkModel(const NetworkConditions& conditions, const std::vector<PlannedFlow>& flows) {
        if (conditions.links.empty()) {
            LinkCondition fallback;
            fallback.id = "default";
            fallback.from_site = "*";
            fallback.to_site = "*";
            fallback.bandwidth_mbps = conditions.bandwidth_mbps;
            fallback.latency_ms = conditions.base_latency_ms;
            fallback.jitter_ms = conditions.jitter_ms;
            fallback.loss_rate = conditions.packet_loss_rate;
            fallback.queue_depth_packets = 1024;
            fallback.queue_depth_bytes = 1048576;
            add_link(fallback);
        } else {
            for (const auto& link : conditions.links) add_link(link);
        }
        for (const auto& flow : flows) {
            endpoint_sites_[flow.client.ip] = flow.client.site;
            endpoint_sites_[flow.server.ip] = flow.server.site;
        }
    }

    RuntimeLink& choose(const Endpoint& from, const Endpoint& to) {
        const auto exact = links_.find(link_key(from.site, to.site));
        if (exact != links_.end()) return exact->second;
        const auto reverse = links_.find(link_key("*", "*"));
        if (reverse != links_.end()) return reverse->second;
        throw std::runtime_error("missing_link_path");
    }

    TransmissionResult transmit(RuntimeLink& link, const PlannedPacket& packet, std::uint64_t now_ms, std::uint64_t propagation_ms) {
        link.metrics.offered_packets++;
        const double bytes_per_ms = std::max(0.001, (link.condition.bandwidth_mbps * 1000.0 * 1000.0 / 8.0) / 1000.0);
        const double backlog_ms = std::max(0.0, link.next_available_ms - static_cast<double>(now_ms));
        const double queued_bytes = backlog_ms * bytes_per_ms;
        const double queued_packets = backlog_ms > 0.0 ? std::ceil(backlog_ms) : 0.0;
        if (queued_bytes + static_cast<double>(packet.bytes) > static_cast<double>(link.condition.queue_depth_bytes)
            || queued_packets + 1.0 > static_cast<double>(link.condition.queue_depth_packets)) {
            link.metrics.queue_drops++;
            return TransmissionResult{false, now_ms};
        }
        const double serialization_ms = std::max(1.0, std::ceil(static_cast<double>(packet.bytes) / bytes_per_ms));
        const double start_ms = std::max(static_cast<double>(now_ms), link.next_available_ms);
        const double queue_delay_ms = std::max(0.0, start_ms - static_cast<double>(now_ms));
        link.metrics.max_queue_delay_ms = std::max(link.metrics.max_queue_delay_ms, queue_delay_ms);
        link.next_available_ms = start_ms + serialization_ms;
        link.busy_ms += serialization_ms;
        link.metrics.delivered_packets++;
        link.metrics.bytes_delivered += packet.bytes;
        return TransmissionResult{true, static_cast<std::uint64_t>(std::round(link.next_available_ms + propagation_ms))};
    }

    void record_random_drop(RuntimeLink& link) {
        link.metrics.random_drops++;
    }

    std::vector<LinkMetrics> finalize(double duration_ms) const {
        std::vector<LinkMetrics> out;
        for (const auto& kv : links_) {
            auto metric = kv.second.metrics;
            metric.utilization = duration_ms <= 0.0 ? 0.0 : std::min(1.0, kv.second.busy_ms / duration_ms);
            out.push_back(metric);
        }
        return out;
    }

private:
    void add_link(const LinkCondition& condition) {
        RuntimeLink link;
        link.condition = condition;
        link.metrics.id = condition.id;
        link.metrics.from_site = condition.from_site;
        link.metrics.to_site = condition.to_site;
        links_[link_key(condition.from_site, condition.to_site)] = link;
    }

    std::map<std::string, RuntimeLink> links_;
    std::map<std::string, std::string> endpoint_sites_;
};

struct FlowRuntime {
    PlannedFlow flow;
    bool handshake_done = false;
    bool handshake_failed = false;
    std::uint64_t handshake_complete_ms = 0;
    std::map<std::uint64_t, std::uint64_t> transaction_request_bytes;
    std::map<std::uint64_t, std::uint64_t> transaction_response_bytes;
};

PlannedPacket control_packet(const std::string& flow_id, Protocol protocol, PacketPurpose purpose, Direction direction,
                             std::uint64_t time_ms, std::uint64_t session_id, std::uint64_t sequence_id, std::uint64_t attempt) {
    PlannedPacket packet;
    packet.flow_id = flow_id;
    packet.protocol = protocol;
    packet.direction = direction;
    packet.purpose = purpose;
    packet.scheduled_ms = time_ms;
    packet.bytes = 64;
    packet.is_control = true;
    packet.counts_as_goodput = false;
    packet.session_id = session_id;
    packet.sequence_id = sequence_id;
    packet.attempt = attempt;
    return packet;
}

PlannedPacket response_packet(const PlannedPacket& request, std::uint64_t time_ms, std::uint64_t bytes) {
    PlannedPacket packet = request;
    packet.direction = Direction::Reverse;
    packet.purpose = request.protocol == Protocol::Udp ? PacketPurpose::UdpData : PacketPurpose::DataResponse;
    packet.scheduled_ms = time_ms;
    packet.bytes = bytes;
    packet.is_response = true;
    packet.is_control = false;
    packet.counts_as_goodput = true;
    packet.attempt = 0;
    return packet;
}

} // namespace

std::uint64_t SimulationClock::now_ms() const { return now_ms_; }
void SimulationClock::advance_to(std::uint64_t time_ms) { now_ms_ = std::max(now_ms_, time_ms); }

bool EventCompare::operator()(const SimulationEvent& lhs, const SimulationEvent& rhs) const {
    if (lhs.time_ms != rhs.time_ms) return lhs.time_ms > rhs.time_ms;
    return lhs.sequence > rhs.sequence;
}

void EventQueue::push(std::uint64_t time_ms, const PlannedPacket& packet) {
    queue_.push(SimulationEvent{time_ms, next_sequence_++, packet});
}

bool EventQueue::empty() const { return queue_.empty(); }

SimulationEvent EventQueue::pop() {
    auto event = queue_.top();
    queue_.pop();
    return event;
}

ImpairmentModel::ImpairmentModel(NetworkConditions conditions, std::uint32_t seed)
    : conditions_(conditions),
      rng_(seed),
      unit_(0.0, 1.0),
      jitter_(0.0, std::max(0.001, conditions.jitter_ms / 2.0)) {}

bool ImpairmentModel::packet_lost(double loss_rate) {
    return unit_(rng_) < std::max(0.0, std::min(1.0, loss_rate));
}

std::uint64_t ImpairmentModel::propagation_delay_ms(double base_latency_ms, double jitter_ms) {
    std::normal_distribution<double> sampled_jitter(0.0, std::max(0.001, jitter_ms / 2.0));
    const double sampled = base_latency_ms + sampled_jitter(rng_);
    return static_cast<std::uint64_t>(std::max(1.0, std::round(sampled)));
}

double ImpairmentModel::retransmission_timeout_ms() const { return conditions_.retransmission_timeout_ms; }

SimulationReport SimulationEngine::run(const std::vector<PlannedFlow>& flows,
                                       const NetworkConditions& conditions,
                                       std::uint32_t seed) const {
    SimulationClock clock;
    EventQueue events;
    MetricsCollector collector(flows);
    ImpairmentModel impairment(conditions, seed);
    LinkModel links(conditions, flows);
    std::map<std::string, FlowRuntime> runtime;
    double simulated_end = 0.0;

    for (const auto& flow : flows) {
        FlowRuntime state;
        state.flow = flow;
        for (const auto& packet : flow.packets) {
            state.transaction_request_bytes[packet.transaction_id] += packet.bytes;
        }
        state.transaction_response_bytes = flow.expected_response_bytes_by_transaction;
        runtime[flow.definition.id] = state;

        if (flow.definition.protocol == Protocol::Tcp) {
            const auto syn = control_packet(flow.definition.id, Protocol::Tcp, PacketPurpose::Syn, Direction::Forward,
                                            flow.definition.start_ms, 0, 0, 0);
            events.push(syn.scheduled_ms, syn);
        } else {
            for (const auto& packet : flow.packets) events.push(packet.scheduled_ms, packet);
        }
    }

    while (!events.empty()) {
        const auto event = events.pop();
        clock.advance_to(event.time_ms);
        auto& state = runtime.at(event.packet.flow_id);
        const auto& from = event.packet.direction == Direction::Forward ? state.flow.client : state.flow.server;
        const auto& to = event.packet.direction == Direction::Forward ? state.flow.server : state.flow.client;
        RuntimeLink* link = nullptr;
        try {
            link = &links.choose(from, to);
        } catch (const std::runtime_error&) {
            collector.record_offer(event.packet);
            collector.record_drop(event.packet, false, event.packet.attempt == 0, "missing_link_path");
            collector.mark_failure(event.packet.flow_id, "missing_link_path");
            simulated_end = std::max(simulated_end, static_cast<double>(clock.now_ms()));
            continue;
        }

        collector.record_offer(event.packet);
        const bool retransmitted = event.packet.attempt > 0;
        const bool original_loss = event.packet.attempt == 0;

        if (impairment.packet_lost(link->condition.loss_rate)) {
            links.record_random_drop(*link);
            collector.record_drop(event.packet, retransmitted, original_loss, "random_loss");
            if (event.packet.protocol == Protocol::Tcp && event.packet.attempt < state.flow.definition.tcp.max_retransmits) {
                auto retry = event.packet;
                retry.attempt++;
                events.push(event.time_ms + state.flow.definition.tcp.retransmission_timeout_ms, retry);
            } else if (event.packet.protocol == Protocol::Tcp) {
                state.handshake_failed = event.packet.is_control;
                collector.mark_failure(event.packet.flow_id, event.packet.is_control ? "tcp_handshake_failed" : "tcp_max_retransmits_exceeded");
            }
            simulated_end = std::max(simulated_end, static_cast<double>(clock.now_ms()));
            continue;
        }

        const auto propagation = impairment.propagation_delay_ms(link->condition.latency_ms, link->condition.jitter_ms);
        auto tx = links.transmit(*link, event.packet, clock.now_ms(), propagation);
        if (!tx.queued) {
            collector.record_drop(event.packet, retransmitted, original_loss, "queue_overflow");
            if (event.packet.protocol == Protocol::Tcp && event.packet.attempt < state.flow.definition.tcp.max_retransmits) {
                auto retry = event.packet;
                retry.attempt++;
                events.push(event.time_ms + state.flow.definition.tcp.retransmission_timeout_ms, retry);
            } else if (event.packet.protocol == Protocol::Tcp) {
                collector.mark_failure(event.packet.flow_id, event.packet.is_control ? "tcp_handshake_queue_drop" : "tcp_max_retransmits_exceeded");
            }
            simulated_end = std::max(simulated_end, static_cast<double>(clock.now_ms()));
            continue;
        }

        collector.record_delivery(event.packet, tx.delivered_ms, retransmitted);
        simulated_end = std::max(simulated_end, static_cast<double>(tx.delivered_ms));

        if (event.packet.purpose == PacketPurpose::Syn) {
            auto synack = control_packet(event.packet.flow_id, Protocol::Tcp, PacketPurpose::SynAck, Direction::Reverse,
                                         tx.delivered_ms, event.packet.session_id, 1, 0);
            events.push(synack.scheduled_ms, synack);
        } else if (event.packet.purpose == PacketPurpose::SynAck) {
            auto ack = control_packet(event.packet.flow_id, Protocol::Tcp, PacketPurpose::Ack, Direction::Forward,
                                      tx.delivered_ms, event.packet.session_id, 2, 0);
            events.push(ack.scheduled_ms, ack);
        } else if (event.packet.purpose == PacketPurpose::Ack && event.packet.is_control && !state.handshake_done) {
            state.handshake_done = true;
            state.handshake_complete_ms = tx.delivered_ms;
            for (auto packet : state.flow.packets) {
                packet.scheduled_ms = std::max(packet.scheduled_ms, state.handshake_complete_ms);
                events.push(packet.scheduled_ms, packet);
            }
        } else if (!event.packet.is_response && !event.packet.is_control) {
            collector.record_transaction_start(event.packet.flow_id, event.packet.transaction_id, event.packet.scheduled_ms);
            const auto response_bytes = state.transaction_response_bytes[event.packet.transaction_id];
            state.transaction_request_bytes[event.packet.transaction_id] -= std::min(state.transaction_request_bytes[event.packet.transaction_id], event.packet.bytes);
            if (state.transaction_request_bytes[event.packet.transaction_id] == 0 && response_bytes > 0) {
                auto response = response_packet(event.packet, tx.delivered_ms + state.flow.definition.workload.server_think_time_ms, response_bytes);
                events.push(response.scheduled_ms, response);
            } else if (state.transaction_request_bytes[event.packet.transaction_id] == 0 && response_bytes == 0) {
                collector.record_transaction_complete(event.packet.flow_id, event.packet.transaction_id, tx.delivered_ms);
            }
        } else if (event.packet.is_response && !event.packet.is_control) {
            collector.record_transaction_complete(event.packet.flow_id, event.packet.transaction_id, tx.delivered_ms);
        }
    }

    return collector.finalize(simulated_end, links.finalize(simulated_end));
}

} // namespace flowforge
