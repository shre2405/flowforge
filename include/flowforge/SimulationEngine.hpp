#pragma once

#include "flowforge/Model.hpp"
#include <functional>
#include <queue>

namespace flowforge {

class SimulationClock {
public:
    std::uint64_t now_ms() const;
    void advance_to(std::uint64_t time_ms);
private:
    std::uint64_t now_ms_ = 0;
};

struct SimulationEvent {
    std::uint64_t time_ms = 0;
    std::uint64_t sequence = 0;
    PlannedPacket packet;
};

struct EventCompare {
    bool operator()(const SimulationEvent& lhs, const SimulationEvent& rhs) const;
};

class EventQueue {
public:
    void push(std::uint64_t time_ms, const PlannedPacket& packet);
    bool empty() const;
    SimulationEvent pop();
private:
    std::uint64_t next_sequence_ = 0;
    std::priority_queue<SimulationEvent, std::vector<SimulationEvent>, EventCompare> queue_;
};

class ImpairmentModel {
public:
    ImpairmentModel(NetworkConditions conditions, std::uint32_t seed);
    bool packet_lost(double loss_rate);
    std::uint64_t propagation_delay_ms(double base_latency_ms, double jitter_ms);
    double retransmission_timeout_ms() const;
private:
    NetworkConditions conditions_;
    std::mt19937 rng_;
    std::uniform_real_distribution<double> unit_;
    std::normal_distribution<double> jitter_;
};

class MetricsCollector {
public:
    explicit MetricsCollector(const std::vector<PlannedFlow>& flows);
    void record_offer(const PlannedPacket& packet);
    void record_delivery(const PlannedPacket& packet, std::uint64_t delivered_ms, bool retransmitted);
    void record_drop(const PlannedPacket& packet, bool retransmitted, bool original_loss, const std::string& reason);
    void record_transaction_start(const std::string& flow_id, std::uint64_t transaction_key, std::uint64_t time_ms);
    void record_transaction_complete(const std::string& flow_id, std::uint64_t transaction_key, std::uint64_t time_ms);
    void mark_failure(const std::string& flow_id, const std::string& reason);
    SimulationReport finalize(double simulated_duration_ms, const std::vector<LinkMetrics>& link_metrics);
private:
    std::map<std::string, FlowMetrics> metrics_;
    std::map<std::string, std::vector<double>> latencies_;
    std::map<std::string, std::vector<double>> transaction_latencies_;
    std::map<std::string, std::map<std::uint64_t, std::uint64_t>> transaction_start_ms_;
    std::map<std::string, std::uint64_t> first_scheduled_ms_;
    std::map<std::string, std::uint64_t> last_delivered_ms_;
    std::map<std::string, std::uint64_t> expected_bytes_;
};

class SimulationEngine {
public:
    SimulationReport run(const std::vector<PlannedFlow>& flows,
                         const NetworkConditions& conditions,
                         std::uint32_t seed) const;
};

} // namespace flowforge
