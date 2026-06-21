#include "flowforge/FlowPlanner.hpp"
#include "flowforge/JsonReportWriter.hpp"
#include "flowforge/ProfileLoader.hpp"
#include "flowforge/RuleValidator.hpp"
#include "flowforge/SimulationEngine.hpp"

#include <cassert>
#include <fstream>
#include <iostream>

using namespace flowforge;

namespace {

Endpoint ep(std::string id, std::string ip, std::string site, std::string zone) {
    Endpoint endpoint;
    endpoint.id = std::move(id);
    endpoint.ip = std::move(ip);
    endpoint.role = "test";
    endpoint.site = std::move(site);
    endpoint.zone = std::move(zone);
    endpoint.allowed_ports = {53, 80, 443, 514};
    return endpoint;
}

SimulationConfig base_config(double bandwidth_mbps = 10.0, double loss = 0.0, std::uint64_t queue_packets = 64, std::uint64_t queue_bytes = 65536) {
    SimulationConfig config;
    config.profile.schema_version = "2.0";
    config.profile.name = "unit-v2";
    config.profile.seed = 11;
    config.endpoints["client"] = ep("client", "10.0.0.10", "branch", "user");
    config.endpoints["server"] = ep("server", "10.0.1.10", "dc", "app");
    config.network.schema_version = "2.0";
    config.network.links.push_back(LinkCondition{"branch-dc", "branch", "dc", bandwidth_mbps, 20, 1, loss, queue_packets, queue_bytes});
    config.network.links.push_back(LinkCondition{"dc-branch", "dc", "branch", bandwidth_mbps, 20, 1, loss, queue_packets, queue_bytes});
    config.rules.schema_version = "2.0";
    config.rules.sla_classes["default"] = SlaClass{1000, 2000, 5000, 1.0, 1.0, 0.0};
    config.rules.allowed_ports_by_protocol["tcp"] = {80, 443};
    config.rules.allowed_ports_by_protocol["udp"] = {53, 514};
    config.rules.zone_policies.push_back(ZonePolicyRule{"user", "app", Protocol::Tcp, 443, ExpectedPolicy::Allow, false});
    config.rules.zone_policies.push_back(ZonePolicyRule{"user", "app", Protocol::Udp, 53, ExpectedPolicy::Allow, false});
    config.rules.zone_policies.push_back(ZonePolicyRule{"user", "app", Protocol::Udp, 514, ExpectedPolicy::Allow, false});
    return config;
}

FlowDefinition http_flow(std::string id = "http") {
    FlowDefinition flow;
    flow.id = std::move(id);
    flow.kind = FlowKind::Http;
    flow.protocol = Protocol::Tcp;
    flow.client = "client";
    flow.server = "server";
    flow.destination_port = 443;
    flow.start_ms = 0;
    flow.request_bytes = 1200;
    flow.response_bytes = 6400;
    flow.target_mbps = 0.0;
    flow.sla_class = "default";
    flow.workload.sessions = 1;
    flow.workload.transactions_per_session = 2;
    flow.workload.requests_per_second = 10;
    flow.workload.server_think_time_ms = 25;
    flow.workload.request_payload = PayloadDistribution{"fixed", 1200, 1200, 1200};
    flow.workload.response_payload = PayloadDistribution{"fixed", 6400, 6400, 6400};
    flow.tcp.retransmission_timeout_ms = 30;
    flow.tcp.max_retransmits = 2;
    return flow;
}

FlowDefinition udp_flow(std::string id = "udp") {
    FlowDefinition flow;
    flow.id = std::move(id);
    flow.kind = FlowKind::Udp;
    flow.protocol = Protocol::Udp;
    flow.client = "client";
    flow.server = "server";
    flow.destination_port = 514;
    flow.start_ms = 0;
    flow.payload_bytes = 1000;
    flow.target_mbps = 0.0;
    flow.sla_class = "default";
    flow.workload.sessions = 1;
    flow.workload.transactions_per_session = 20;
    flow.workload.requests_per_second = 1000;
    flow.workload.bidirectional_byte_ratio = 0;
    flow.workload.request_payload = PayloadDistribution{"fixed", 1000, 1000, 1000};
    return flow;
}

FlowDefinition dns_variable_response_flow(std::string id = "dns-variable") {
    FlowDefinition flow;
    flow.id = std::move(id);
    flow.kind = FlowKind::Dns;
    flow.protocol = Protocol::Udp;
    flow.client = "client";
    flow.server = "server";
    flow.destination_port = 53;
    flow.start_ms = 0;
    flow.request_bytes = 96;
    flow.response_bytes = 300;
    flow.target_mbps = 0.0;
    flow.sla_class = "default";
    flow.workload.sessions = 1;
    flow.workload.transactions_per_session = 4;
    flow.workload.requests_per_second = 10;
    flow.workload.server_think_time_ms = 5;
    flow.workload.request_payload = PayloadDistribution{"fixed", 96, 96, 96};
    flow.workload.response_payload = PayloadDistribution{"uniform", 300, 260, 420};
    return flow;
}

SimulationReport run_config(SimulationConfig& config) {
    FlowPlanner planner;
    auto planned = planner.plan(config.profile, config.endpoints);
    SimulationEngine engine;
    auto report = engine.run(planned, config.network, config.profile.seed);
    RuleValidator validator;
    validator.validate(config, report);
    return report;
}

void test_shared_link_contention() {
    auto config = base_config(1.0, 0.0, 256, 1024 * 1024);
    auto a = http_flow("http-a");
    auto b = http_flow("http-b");
    b.start_ms = 0;
    config.profile.flows = {a, b};
    auto report = run_config(config);
    assert(report.link_metrics.front().max_queue_delay_ms > 0.0);
    assert(report.link_metrics.front().utilization > 0.0);
}

void test_queue_overflow_drop() {
    auto config = base_config(0.5, 0.0, 1, 1000);
    config.profile.flows = {udp_flow("overflow")};
    auto report = run_config(config);
    assert(report.dropped_packets > 0);
    assert(report.link_metrics.front().queue_drops > 0);
}

void test_deterministic_lossy_tcp_retransmission() {
    auto config = base_config(10.0, 1.0, 64, 65536);
    auto flow = http_flow("lossy-tcp");
    flow.tcp.max_retransmits = 2;
    config.profile.flows = {flow};
    auto report = run_config(config);
    assert(report.retransmit_attempts > 0);
    assert(report.per_flow_metrics.front().flow_failure_reason == "tcp_handshake_failed"
           || report.per_flow_metrics.front().flow_failure_reason == "tcp_max_retransmits_exceeded");
}

void test_udp_application_loss() {
    auto config = base_config(10.0, 1.0, 64, 65536);
    config.profile.flows = {udp_flow("udp-loss")};
    auto report = run_config(config);
    assert(report.per_flow_metrics.front().application_loss_rate == 1.0);
    assert(report.per_flow_metrics.front().network_loss_rate == 1.0);
}

void test_http_causal_transaction() {
    auto config = base_config(100.0, 0.0, 64, 65536);
    auto flow = http_flow("causal-http");
    flow.workload.server_think_time_ms = 50;
    config.profile.flows = {flow};
    auto report = run_config(config);
    assert(report.per_flow_metrics.front().completed_transactions == flow.workload.transactions_per_session);
    assert(report.per_flow_metrics.front().transaction_latency_avg_ms >= 50.0);
}

void test_variable_response_completion_consistency() {
    auto config = base_config(100.0, 0.0, 64, 65536);
    config.profile.flows = {dns_variable_response_flow()};
    auto report = run_config(config);
    const auto& flow = report.per_flow_metrics.front();
    assert(flow.completed_transactions == flow.expected_transactions);
    assert(flow.application_loss_rate == 0.0);
    assert(flow.completed);
    assert(flow.status == "completed");
    assert(flow.flow_failure_reason.empty());
}

void test_expected_deny_delivered_policy_validation_violation() {
    auto config = base_config(100.0, 0.0, 64, 65536);
    auto flow = http_flow("expected-deny");
    flow.expected_policy = ExpectedPolicy::Deny;
    config.rules.zone_policies.clear();
    config.rules.zone_policies.push_back(ZonePolicyRule{"user", "app", Protocol::Tcp, 443, ExpectedPolicy::Deny, false});
    config.profile.flows = {flow};
    auto report = run_config(config);
    assert(report.per_flow_metrics.front().completed);
    bool found = false;
    for (const auto& violation : report.violations) {
        if (violation.find("policy_validation_violation") != std::string::npos
            && violation.find("expected_deny") != std::string::npos) {
            found = true;
        }
    }
    assert(found);
}

void test_missing_link_path_fails_without_arbitrary_fallback() {
    auto config = base_config(100.0, 0.0, 64, 65536);
    config.network.links.clear();
    config.network.links.push_back(LinkCondition{"unrelated", "other-a", "other-b", 100, 1, 0, 0, 64, 65536});
    config.profile.flows = {http_flow("missing-link")};
    auto report = run_config(config);
    const auto& flow = report.per_flow_metrics.front();
    assert(!flow.completed);
    assert(flow.flow_failure_reason == "missing_link_path");
    assert(report.link_metrics.front().offered_packets == 0);
}

void test_invalid_config_rejected() {
    const std::string base = "invalid_profile_test_";
    {
        std::ofstream out(base + "traffic.json");
        out << "{\"schema_version\":\"2.0\",\"flows\":[{\"id\":\"bad\",\"type\":\"http\",\"protocol\":\"udp\",\"client\":\"c\",\"server\":\"s\",\"destination_port\":70000}]}";
    }
    {
        std::ofstream out(base + "network.json");
        out << "{\"schema_version\":\"2.0\",\"bandwidth_mbps\":10,\"packet_loss_rate\":0}";
    }
    {
        std::ofstream out(base + "endpoints.json");
        out << "{\"schema_version\":\"2.0\",\"endpoints\":[{\"id\":\"c\",\"ip\":\"10.0.0.1\",\"site\":\"a\"},{\"id\":\"s\",\"ip\":\"10.0.0.2\",\"site\":\"b\"}]}";
    }
    {
        std::ofstream out(base + "rules.json");
        out << "{\"schema_version\":\"2.0\"}";
    }
    bool threw = false;
    try {
        (void)ProfileLoader::load(base + "traffic.json", base + "network.json", base + "endpoints.json", base + "rules.json");
    } catch (const std::exception&) {
        threw = true;
    }
    assert(threw);
}

void test_golden_report_shape() {
    auto config = base_config(100.0, 0.0, 64, 65536);
    config.profile.flows = {http_flow("shape")};
    auto report = run_config(config);
    auto json = JsonReportWriter::to_json(report);
    assert(json.at("schema_version").as_string() == "2.0");
    assert(json.contains("link_metrics"));
    assert(json.contains("goodput_mbps"));
    assert(json.contains("attempt_loss_rate"));
    assert(json.contains("original_packet_loss_rate"));
    assert(json.contains("application_loss_rate"));
    assert(json.at("per_flow_metrics").as_array().front().contains("transaction_latency_avg_ms"));
    assert(json.at("per_flow_metrics").as_array().front().contains("attempt_loss_rate"));
    assert(json.at("per_flow_metrics").as_array().front().contains("original_packet_loss_rate"));
    assert(json.at("per_flow_metrics").as_array().front().contains("application_loss_rate"));
}

} // namespace

int main() {
    test_shared_link_contention();
    test_queue_overflow_drop();
    test_deterministic_lossy_tcp_retransmission();
    test_udp_application_loss();
    test_http_causal_transaction();
    test_variable_response_completion_consistency();
    test_expected_deny_delivered_policy_validation_violation();
    test_missing_link_path_fails_without_arbitrary_fallback();
    test_invalid_config_rejected();
    test_golden_report_shape();
    std::cout << "FlowForge v2 unit tests passed\n";
    return 0;
}
