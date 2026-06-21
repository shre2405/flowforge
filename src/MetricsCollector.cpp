#include "flowforge/SimulationEngine.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace flowforge {
namespace {

double average(const std::vector<double>& values) {
    if (values.empty()) return 0.0;
    return std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(values.size());
}

double percentile(std::vector<double> values, double p) {
    if (values.empty()) return 0.0;
    std::sort(values.begin(), values.end());
    const auto index = static_cast<std::size_t>(std::ceil((p / 100.0) * values.size())) - 1;
    return values[std::min(index, values.size() - 1)];
}

double jitter(const std::vector<double>& values) {
    if (values.size() < 2) return 0.0;
    std::vector<double> deltas;
    for (std::size_t i = 1; i < values.size(); ++i) deltas.push_back(std::fabs(values[i] - values[i - 1]));
    return average(deltas);
}

} // namespace

MetricsCollector::MetricsCollector(const std::vector<PlannedFlow>& flows) {
    for (const auto& flow : flows) {
        FlowMetrics metric;
        metric.id = flow.definition.id;
        metric.kind = to_string(flow.definition.kind);
        metric.protocol = to_string(flow.definition.protocol);
        metric.source = flow.client.ip;
        metric.destination = flow.server.ip;
        metric.source_zone = flow.client.zone;
        metric.destination_zone = flow.server.zone;
        metric.sla_class = flow.definition.sla_class;
        metric.destination_port = flow.definition.destination_port;
        metric.expected_transactions = flow.expected_transactions;
        metrics_[metric.id] = metric;
        if (!flow.packets.empty()) first_scheduled_ms_[metric.id] = flow.packets.front().scheduled_ms;
        expected_bytes_[metric.id] = flow.expected_application_bytes;
    }
}

void MetricsCollector::record_offer(const PlannedPacket& packet) {
    auto& metric = metrics_.at(packet.flow_id);
    metric.offered_packets++;
    metric.packets_sent++;
    metric.bytes_sent += packet.bytes;
    if (packet.attempt > 0) {
        metric.retransmit_attempts++;
        metric.retransmissions++;
    }
}

void MetricsCollector::record_delivery(const PlannedPacket& packet, std::uint64_t delivered_ms, bool retransmitted) {
    auto& metric = metrics_.at(packet.flow_id);
    metric.delivered_packets++;
    if (packet.counts_as_goodput) metric.bytes_delivered += packet.bytes;
    if (retransmitted) metric.retransmit_successes++;
    latencies_[packet.flow_id].push_back(static_cast<double>(delivered_ms - packet.scheduled_ms));
    if (!first_scheduled_ms_.count(packet.flow_id)) first_scheduled_ms_[packet.flow_id] = packet.scheduled_ms;
    last_delivered_ms_[packet.flow_id] = std::max(last_delivered_ms_[packet.flow_id], delivered_ms);
}

void MetricsCollector::record_drop(const PlannedPacket& packet, bool retransmitted, bool original_loss, const std::string& reason) {
    auto& metric = metrics_.at(packet.flow_id);
    metric.dropped_packets++;
    metric.packets_dropped++;
    if (original_loss) metric.original_lost_packets++;
    (void)retransmitted;
    if (metric.flow_failure_reason.empty() && reason == "queue_overflow") metric.flow_failure_reason = "queue_overflow";
}

void MetricsCollector::record_transaction_start(const std::string& flow_id, std::uint64_t transaction_key, std::uint64_t time_ms) {
    auto& start = transaction_start_ms_[flow_id][transaction_key];
    if (start == 0) start = time_ms == 0 ? 1 : time_ms;
}

void MetricsCollector::record_transaction_complete(const std::string& flow_id, std::uint64_t transaction_key, std::uint64_t time_ms) {
    auto start_it = transaction_start_ms_[flow_id].find(transaction_key);
    if (start_it == transaction_start_ms_[flow_id].end()) return;
    const auto start = start_it->second == 1 ? 0 : start_it->second;
    transaction_latencies_[flow_id].push_back(static_cast<double>(time_ms - start));
    metrics_.at(flow_id).completed_transactions++;
}

void MetricsCollector::mark_failure(const std::string& flow_id, const std::string& reason) {
    auto& metric = metrics_.at(flow_id);
    if (metric.flow_failure_reason.empty()) metric.flow_failure_reason = reason;
}

SimulationReport MetricsCollector::finalize(double simulated_duration_ms, const std::vector<LinkMetrics>& link_metrics) {
    SimulationReport report;
    report.simulated_duration_ms = simulated_duration_ms;
    report.link_metrics = link_metrics;
    std::vector<double> all_latencies;
    std::vector<double> all_transaction_latencies;

    for (auto& kv : metrics_) {
        auto& metric = kv.second;
        auto& lat = latencies_[metric.id];
        auto& tx_lat = transaction_latencies_[metric.id];
        metric.completed = metric.bytes_delivered >= expected_bytes_[metric.id]
            && metric.completed_transactions >= metric.expected_transactions
            && metric.flow_failure_reason.empty();
        metric.status = metric.completed ? "completed" : "failed";
        if (!metric.completed && metric.flow_failure_reason.empty()) metric.flow_failure_reason = "application_incomplete";
        metric.avg_latency_ms = average(lat);
        metric.p95_latency_ms = percentile(lat, 95.0);
        metric.jitter_ms = jitter(lat);
        metric.transaction_latency_avg_ms = average(tx_lat);
        metric.transaction_latency_p95_ms = percentile(tx_lat, 95.0);
        metric.completion_time_ms = last_delivered_ms_.count(metric.id)
            ? static_cast<double>(last_delivered_ms_[metric.id] - first_scheduled_ms_[metric.id])
            : 0.0;
        metric.throughput_mbps = metric.completion_time_ms > 0.0
            ? (static_cast<double>(metric.bytes_sent) * 8.0) / (metric.completion_time_ms * 1000.0)
            : 0.0;
        metric.goodput_mbps = metric.completion_time_ms > 0.0
            ? (static_cast<double>(metric.bytes_delivered) * 8.0) / (metric.completion_time_ms * 1000.0)
            : 0.0;
        metric.attempt_loss_rate = metric.offered_packets == 0 ? 0.0 : static_cast<double>(metric.dropped_packets) / static_cast<double>(metric.offered_packets);
        const auto original_offered = metric.offered_packets > metric.retransmit_attempts ? metric.offered_packets - metric.retransmit_attempts : metric.offered_packets;
        metric.original_packet_loss_rate = original_offered == 0 ? 0.0 : static_cast<double>(metric.original_lost_packets) / static_cast<double>(original_offered);
        metric.network_loss_rate = metric.attempt_loss_rate;
        metric.application_loss_rate = metric.expected_transactions == 0 ? 0.0
            : static_cast<double>(metric.expected_transactions - metric.completed_transactions) / static_cast<double>(metric.expected_transactions);

        report.total_bytes += metric.bytes_delivered;
        report.offered_packets += metric.offered_packets;
        report.delivered_packets += metric.delivered_packets;
        report.dropped_packets += metric.dropped_packets;
        report.original_lost_packets += metric.original_lost_packets;
        report.retransmit_attempts += metric.retransmit_attempts;
        report.retransmit_successes += metric.retransmit_successes;
        report.completed_flows += metric.completed ? 1 : 0;
        all_latencies.insert(all_latencies.end(), lat.begin(), lat.end());
        all_transaction_latencies.insert(all_transaction_latencies.end(), tx_lat.begin(), tx_lat.end());
        report.per_flow_metrics.push_back(metric);
    }

    report.total_flows = report.per_flow_metrics.size();
    report.failed_flows = report.total_flows - report.completed_flows;
    report.avg_latency_ms = average(all_latencies);
    report.p95_latency_ms = percentile(all_latencies, 95.0);
    report.jitter_ms = jitter(all_latencies);
    report.packet_loss_rate = report.offered_packets == 0 ? 0.0 : static_cast<double>(report.dropped_packets) / static_cast<double>(report.offered_packets);
    report.attempt_loss_rate = report.packet_loss_rate;
    const auto original_offered = report.offered_packets > report.retransmit_attempts ? report.offered_packets - report.retransmit_attempts : report.offered_packets;
    report.original_packet_loss_rate = original_offered == 0 ? 0.0 : static_cast<double>(report.original_lost_packets) / static_cast<double>(original_offered);
    report.network_loss_rate = report.attempt_loss_rate;
    std::uint64_t expected_transactions = 0;
    std::uint64_t completed_transactions = 0;
    for (const auto& flow : report.per_flow_metrics) {
        expected_transactions += flow.expected_transactions;
        completed_transactions += flow.completed_transactions;
    }
    report.application_loss_rate = expected_transactions == 0 ? 0.0
        : static_cast<double>(expected_transactions - completed_transactions) / static_cast<double>(expected_transactions);
    report.throughput_mbps = simulated_duration_ms > 0.0
        ? (static_cast<double>(std::accumulate(report.per_flow_metrics.begin(), report.per_flow_metrics.end(), std::uint64_t{0},
             [](std::uint64_t sum, const FlowMetrics& f) { return sum + f.bytes_sent; })) * 8.0) / (simulated_duration_ms * 1000.0)
        : 0.0;
    report.goodput_mbps = simulated_duration_ms > 0.0
        ? (static_cast<double>(report.total_bytes) * 8.0) / (simulated_duration_ms * 1000.0)
        : 0.0;
    report.transaction_latency_avg_ms = average(all_transaction_latencies);
    report.transaction_latency_p95_ms = percentile(all_transaction_latencies, 95.0);
    return report;
}

} // namespace flowforge
