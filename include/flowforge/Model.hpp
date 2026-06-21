#pragma once

#include <cstdint>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace flowforge {

enum class FlowKind { Tcp, Udp, Dns, Http, Bulk };
enum class Protocol { Tcp, Udp };
enum class Direction { Forward, Reverse };
enum class PacketPurpose { Syn, SynAck, Ack, DataRequest, DataResponse, UdpData };
enum class ExpectedPolicy { Allow, Deny, Drop };

std::string to_string(FlowKind value);
std::string to_string(Protocol value);
std::string to_string(ExpectedPolicy value);
FlowKind parse_flow_kind(const std::string& value);
Protocol parse_protocol(const std::string& value);
ExpectedPolicy parse_expected_policy(const std::string& value);

struct Endpoint {
    std::string id;
    std::string ip;
    std::string role;
    std::string site;
    std::string zone;
    std::vector<int> allowed_ports;
};

struct PayloadDistribution {
    std::string type = "fixed";
    std::uint64_t bytes = 1024;
    std::uint64_t min_bytes = 512;
    std::uint64_t max_bytes = 1500;
};

struct WorkloadModel {
    std::uint64_t sessions = 1;
    std::uint64_t transactions_per_session = 1;
    std::uint64_t bursts = 1;
    double connection_rate_per_sec = 1.0;
    double requests_per_second = 1.0;
    PayloadDistribution request_payload;
    PayloadDistribution response_payload;
    std::uint64_t idle_gap_ms = 0;
    std::uint64_t client_population = 1;
    double bidirectional_byte_ratio = 1.0;
    std::uint64_t server_think_time_ms = 5;
};

struct TcpModel {
    std::uint64_t retransmission_timeout_ms = 100;
    std::uint64_t max_retransmits = 3;
    std::uint64_t initial_cwnd_packets = 4;
    std::uint64_t max_cwnd_packets = 64;
};

struct FlowDefinition {
    std::string id;
    FlowKind kind = FlowKind::Tcp;
    Protocol protocol = Protocol::Tcp;
    std::string client;
    std::string server;
    int destination_port = 0;
    std::uint64_t start_ms = 0;
    std::uint64_t packets = 1;
    std::uint64_t payload_bytes = 0;
    std::uint64_t request_bytes = 0;
    std::uint64_t response_bytes = 0;
    double expected_latency_ms = 100.0;
    double target_mbps = 1.0;
    double max_loss_rate = 0.02;
    std::string sla_class = "default";
    ExpectedPolicy expected_policy = ExpectedPolicy::Allow;
    bool expected_ids_alert = false;
    WorkloadModel workload;
    TcpModel tcp;
};

struct TrafficProfile {
    std::string schema_version = "2.0";
    std::string name;
    bool deterministic = true;
    std::uint32_t seed = 42;
    std::vector<FlowDefinition> flows;
};

struct LinkCondition {
    std::string id;
    std::string from_site;
    std::string to_site;
    double bandwidth_mbps = 100.0;
    double latency_ms = 20.0;
    double jitter_ms = 5.0;
    double loss_rate = 0.0;
    std::uint64_t queue_depth_packets = 1024;
    std::uint64_t queue_depth_bytes = 1048576;
};

struct NetworkConditions {
    std::string schema_version = "2.0";
    double base_latency_ms = 20.0;
    double jitter_ms = 5.0;
    double packet_loss_rate = 0.0;
    double bandwidth_mbps = 100.0;
    double retransmission_timeout_ms = 80.0;
    std::vector<LinkCondition> links;
};

struct SlaClass {
    double max_avg_latency_ms = 200.0;
    double max_p95_latency_ms = 350.0;
    double max_transaction_p95_ms = 500.0;
    double max_network_loss_rate = 0.05;
    double max_application_loss_rate = 0.02;
    double min_goodput_mbps = 0.1;
};

struct ProtocolThreshold {
    double max_network_loss_rate = 0.05;
    double min_goodput_mbps = 0.1;
};

struct ZonePolicyRule {
    std::string source_zone;
    std::string destination_zone;
    Protocol protocol = Protocol::Tcp;
    int destination_port = 0;
    ExpectedPolicy action = ExpectedPolicy::Allow;
    bool ids_alert = false;
};

struct RuleSet {
    std::string schema_version = "2.0";
    double max_avg_latency_ms = 200.0;
    double max_p95_latency_ms = 350.0;
    double max_packet_loss_rate = 0.05;
    double min_throughput_mbps = 1.0;
    std::set<std::string> prohibited_destinations;
    std::map<std::string, std::set<int>> allowed_ports_by_protocol;
    std::map<std::string, SlaClass> sla_classes;
    std::map<std::string, ProtocolThreshold> protocol_thresholds;
    std::vector<ZonePolicyRule> zone_policies;
};

struct SimulationConfig {
    TrafficProfile profile;
    NetworkConditions network;
    std::map<std::string, Endpoint> endpoints;
    RuleSet rules;
};

struct PlannedPacket {
    std::string flow_id;
    Protocol protocol = Protocol::Tcp;
    Direction direction = Direction::Forward;
    PacketPurpose purpose = PacketPurpose::DataRequest;
    std::uint64_t scheduled_ms = 0;
    std::uint64_t bytes = 0;
    bool is_response = false;
    bool is_control = false;
    bool counts_as_goodput = true;
    std::uint64_t session_id = 0;
    std::uint64_t transaction_id = 0;
    std::uint64_t sequence_id = 0;
    std::uint64_t attempt = 0;
};

struct PlannedFlow {
    FlowDefinition definition;
    Endpoint client;
    Endpoint server;
    std::vector<PlannedPacket> packets;
    std::uint64_t expected_application_bytes = 0;
    std::uint64_t expected_transactions = 0;
    std::map<std::uint64_t, std::uint64_t> expected_response_bytes_by_transaction;
};

struct PacketObservation {
    std::uint64_t scheduled_ms = 0;
    std::uint64_t delivered_ms = 0;
    std::uint64_t bytes = 0;
    bool dropped = false;
    bool retransmitted = false;
};

struct LinkMetrics {
    std::string id;
    std::string from_site;
    std::string to_site;
    std::uint64_t offered_packets = 0;
    std::uint64_t delivered_packets = 0;
    std::uint64_t queue_drops = 0;
    std::uint64_t random_drops = 0;
    std::uint64_t bytes_delivered = 0;
    double utilization = 0.0;
    double max_queue_delay_ms = 0.0;
};

struct FlowMetrics {
    std::string id;
    std::string kind;
    std::string protocol;
    std::string source;
    std::string destination;
    std::string source_zone;
    std::string destination_zone;
    std::string sla_class;
    int destination_port = 0;
    bool completed = false;
    std::string status = "pending";
    std::string flow_failure_reason;
    std::uint64_t bytes_sent = 0;
    std::uint64_t bytes_delivered = 0;
    std::uint64_t packets_sent = 0;
    std::uint64_t packets_dropped = 0;
    std::uint64_t retransmissions = 0;
    std::uint64_t offered_packets = 0;
    std::uint64_t delivered_packets = 0;
    std::uint64_t dropped_packets = 0;
    std::uint64_t original_lost_packets = 0;
    std::uint64_t retransmit_attempts = 0;
    std::uint64_t retransmit_successes = 0;
    std::uint64_t expected_transactions = 0;
    std::uint64_t completed_transactions = 0;
    double completion_time_ms = 0.0;
    double avg_latency_ms = 0.0;
    double p95_latency_ms = 0.0;
    double jitter_ms = 0.0;
    double network_loss_rate = 0.0;
    double attempt_loss_rate = 0.0;
    double original_packet_loss_rate = 0.0;
    double application_loss_rate = 0.0;
    double throughput_mbps = 0.0;
    double goodput_mbps = 0.0;
    double transaction_latency_avg_ms = 0.0;
    double transaction_latency_p95_ms = 0.0;
    std::vector<std::string> violations;
};

struct SimulationReport {
    std::string schema_version = "2.0";
    std::uint64_t total_flows = 0;
    std::uint64_t completed_flows = 0;
    std::uint64_t failed_flows = 0;
    std::uint64_t total_bytes = 0;
    std::uint64_t offered_packets = 0;
    std::uint64_t delivered_packets = 0;
    std::uint64_t dropped_packets = 0;
    std::uint64_t original_lost_packets = 0;
    std::uint64_t retransmit_attempts = 0;
    std::uint64_t retransmit_successes = 0;
    double simulated_duration_ms = 0.0;
    double avg_latency_ms = 0.0;
    double p95_latency_ms = 0.0;
    double jitter_ms = 0.0;
    double packet_loss_rate = 0.0;
    double network_loss_rate = 0.0;
    double attempt_loss_rate = 0.0;
    double original_packet_loss_rate = 0.0;
    double application_loss_rate = 0.0;
    double throughput_mbps = 0.0;
    double goodput_mbps = 0.0;
    double transaction_latency_avg_ms = 0.0;
    double transaction_latency_p95_ms = 0.0;
    std::vector<FlowMetrics> per_flow_metrics;
    std::vector<LinkMetrics> link_metrics;
    std::vector<std::string> violations;
    std::vector<std::string> recommendations;
};

} // namespace flowforge
