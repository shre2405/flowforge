#include "flowforge/ProfileLoader.hpp"

#include <set>
#include <sstream>

namespace flowforge {
namespace {

std::string required_string(const Json& obj, const std::string& key) {
    if (!obj.contains(key) || !obj.at(key).is_string()) throw std::runtime_error("Missing required string field: " + key);
    return obj.at(key).as_string();
}

double number_or(const Json& obj, const std::string& key, double fallback) {
    return obj.contains(key) ? obj.at(key).as_number(fallback) : fallback;
}

std::uint64_t uint_or(const Json& obj, const std::string& key, std::uint64_t fallback) {
    if (!obj.contains(key)) return fallback;
    const auto value = obj.at(key).as_int(static_cast<std::int64_t>(fallback));
    if (value < 0) throw std::runtime_error("Negative value is invalid for field: " + key);
    return static_cast<std::uint64_t>(value);
}

void require_schema(const Json& obj, const std::string& name) {
    if (!obj.contains("schema_version")) throw std::runtime_error(name + " missing schema_version");
    if (obj.at("schema_version").as_string() != "2.0") throw std::runtime_error(name + " must use schema_version 2.0");
}

void validate_port(int port, const std::string& context) {
    if (port < 1 || port > 65535) throw std::runtime_error("Invalid port in " + context + ": " + std::to_string(port));
}

void validate_non_negative(double value, const std::string& field) {
    if (value < 0.0) throw std::runtime_error("Negative value is invalid for field: " + field);
}

void validate_loss(double value, const std::string& field) {
    if (value < 0.0 || value > 1.0) throw std::runtime_error("Loss must be between 0.0 and 1.0 for field: " + field);
}

PayloadDistribution parse_distribution(const Json& obj, std::uint64_t fallback) {
    PayloadDistribution dist;
    dist.bytes = fallback;
    dist.min_bytes = fallback;
    dist.max_bytes = fallback;
    if (!obj.is_object()) return dist;
    dist.type = obj["type"].is_string() ? obj["type"].as_string() : "fixed";
    dist.bytes = uint_or(obj, "bytes", fallback);
    dist.min_bytes = uint_or(obj, "min_bytes", dist.bytes);
    dist.max_bytes = uint_or(obj, "max_bytes", dist.bytes);
    if (dist.type != "fixed" && dist.type != "uniform") throw std::runtime_error("Unsupported payload distribution: " + dist.type);
    if (dist.min_bytes > dist.max_bytes) throw std::runtime_error("payload distribution min_bytes exceeds max_bytes");
    return dist;
}

std::vector<int> parse_ports(const Json& value) {
    std::vector<int> ports;
    for (const auto& port : value.as_array()) {
        const int parsed = static_cast<int>(port.as_int());
        validate_port(parsed, "allowed_ports");
        ports.push_back(parsed);
    }
    return ports;
}

void validate_type_protocol(FlowKind kind, Protocol protocol, const std::string& id) {
    if (kind == FlowKind::Dns && protocol != Protocol::Udp) throw std::runtime_error("DNS flow must use udp: " + id);
    if ((kind == FlowKind::Http || kind == FlowKind::Bulk) && protocol != Protocol::Tcp) throw std::runtime_error("HTTP and bulk flows must use tcp: " + id);
}

} // namespace

std::string to_string(FlowKind value) {
    switch (value) {
        case FlowKind::Tcp: return "tcp";
        case FlowKind::Udp: return "udp";
        case FlowKind::Dns: return "dns";
        case FlowKind::Http: return "http";
        case FlowKind::Bulk: return "bulk";
    }
    return "unknown";
}

std::string to_string(Protocol value) {
    return value == Protocol::Tcp ? "tcp" : "udp";
}

std::string to_string(ExpectedPolicy value) {
    switch (value) {
        case ExpectedPolicy::Allow: return "allow";
        case ExpectedPolicy::Deny: return "deny";
        case ExpectedPolicy::Drop: return "drop";
    }
    return "allow";
}

FlowKind parse_flow_kind(const std::string& value) {
    if (value == "tcp") return FlowKind::Tcp;
    if (value == "udp") return FlowKind::Udp;
    if (value == "dns") return FlowKind::Dns;
    if (value == "http") return FlowKind::Http;
    if (value == "bulk") return FlowKind::Bulk;
    throw std::runtime_error("Unsupported flow type: " + value);
}

Protocol parse_protocol(const std::string& value) {
    if (value == "tcp") return Protocol::Tcp;
    if (value == "udp") return Protocol::Udp;
    throw std::runtime_error("Unsupported protocol: " + value);
}

ExpectedPolicy parse_expected_policy(const std::string& value) {
    if (value == "allow") return ExpectedPolicy::Allow;
    if (value == "deny") return ExpectedPolicy::Deny;
    if (value == "drop") return ExpectedPolicy::Drop;
    throw std::runtime_error("Unsupported expected policy: " + value);
}

SimulationConfig ProfileLoader::load(const std::string& traffic_profile_path,
                                     const std::string& network_conditions_path,
                                     const std::string& endpoints_path,
                                     const std::string& rules_path) {
    SimulationConfig config;
    Json traffic = Json::parse_file(traffic_profile_path);
    require_schema(traffic, "traffic_profile.json");
    config.profile.schema_version = traffic.at("schema_version").as_string();
    config.profile.name = traffic["name"].is_string() ? traffic["name"].as_string() : "unnamed-profile";
    config.profile.deterministic = traffic["deterministic"].as_bool(true);
    config.profile.seed = static_cast<std::uint32_t>(traffic["seed"].as_int(42));
    if (!traffic.contains("flows") || !traffic.at("flows").is_array()) throw std::runtime_error("traffic_profile.json must contain flows array");

    std::set<std::string> flow_ids;
    for (const auto& flow_json : traffic.at("flows").as_array()) {
        FlowDefinition flow;
        flow.id = required_string(flow_json, "id");
        if (!flow_ids.insert(flow.id).second) throw std::runtime_error("Duplicate flow id: " + flow.id);
        flow.kind = parse_flow_kind(required_string(flow_json, "type"));
        flow.protocol = parse_protocol(flow_json["protocol"].is_string() ? flow_json["protocol"].as_string() : (flow.kind == FlowKind::Udp || flow.kind == FlowKind::Dns ? "udp" : "tcp"));
        validate_type_protocol(flow.kind, flow.protocol, flow.id);
        flow.client = required_string(flow_json, "client");
        flow.server = required_string(flow_json, "server");
        flow.destination_port = static_cast<int>(flow_json.at("destination_port").as_int());
        validate_port(flow.destination_port, flow.id);
        flow.start_ms = uint_or(flow_json, "start_ms", 0);
        flow.packets = uint_or(flow_json, "packets", 1);
        flow.payload_bytes = uint_or(flow_json, "payload_bytes", 1024);
        flow.request_bytes = uint_or(flow_json, "request_bytes", flow.payload_bytes);
        flow.response_bytes = uint_or(flow_json, "response_bytes", flow.payload_bytes);
        flow.expected_latency_ms = number_or(flow_json, "expected_latency_ms", 100.0);
        flow.target_mbps = number_or(flow_json, "target_mbps", 1.0);
        flow.max_loss_rate = number_or(flow_json, "max_loss_rate", 0.02);
        validate_non_negative(flow.expected_latency_ms, "expected_latency_ms");
        validate_non_negative(flow.target_mbps, "target_mbps");
        validate_loss(flow.max_loss_rate, "max_loss_rate");
        flow.sla_class = flow_json["sla_class"].is_string() ? flow_json["sla_class"].as_string() : "default";
        flow.expected_policy = parse_expected_policy(flow_json["expected_policy"].is_string() ? flow_json["expected_policy"].as_string() : "allow");
        flow.expected_ids_alert = flow_json["expected_ids_alert"].as_bool(false);

        if (flow_json.contains("workload")) {
            const auto& workload = flow_json.at("workload");
            flow.workload.sessions = uint_or(workload, "sessions", 1);
            flow.workload.transactions_per_session = uint_or(workload, "transactions_per_session", 1);
            flow.workload.bursts = uint_or(workload, "bursts", 1);
            flow.workload.connection_rate_per_sec = number_or(workload, "connection_rate_per_sec", 1.0);
            flow.workload.requests_per_second = number_or(workload, "requests_per_second", 1.0);
            flow.workload.idle_gap_ms = uint_or(workload, "idle_gap_ms", 0);
            flow.workload.client_population = uint_or(workload, "client_population", 1);
            flow.workload.bidirectional_byte_ratio = number_or(workload, "bidirectional_byte_ratio", 1.0);
            flow.workload.server_think_time_ms = uint_or(workload, "server_think_time_ms", 5);
            if (workload.contains("request_payload")) flow.workload.request_payload = parse_distribution(workload.at("request_payload"), flow.request_bytes);
            else flow.workload.request_payload.bytes = flow.request_bytes;
            if (workload.contains("response_payload")) flow.workload.response_payload = parse_distribution(workload.at("response_payload"), flow.response_bytes);
            else flow.workload.response_payload.bytes = flow.response_bytes;
            validate_non_negative(flow.workload.connection_rate_per_sec, "connection_rate_per_sec");
            validate_non_negative(flow.workload.requests_per_second, "requests_per_second");
            validate_non_negative(flow.workload.bidirectional_byte_ratio, "bidirectional_byte_ratio");
        }
        if (flow_json.contains("tcp")) {
            const auto& tcp = flow_json.at("tcp");
            flow.tcp.retransmission_timeout_ms = uint_or(tcp, "retransmission_timeout_ms", 100);
            flow.tcp.max_retransmits = uint_or(tcp, "max_retransmits", 3);
            flow.tcp.initial_cwnd_packets = uint_or(tcp, "initial_cwnd_packets", 4);
            flow.tcp.max_cwnd_packets = uint_or(tcp, "max_cwnd_packets", 64);
        }
        if (flow.packets == 0 || flow.workload.sessions == 0 || flow.workload.transactions_per_session == 0) {
            throw std::runtime_error("Flow workload counts must be greater than zero: " + flow.id);
        }
        config.profile.flows.push_back(flow);
    }

    Json network = Json::parse_file(network_conditions_path);
    require_schema(network, "network_conditions.json");
    config.network.schema_version = network.at("schema_version").as_string();
    config.network.base_latency_ms = number_or(network, "base_latency_ms", 20.0);
    config.network.jitter_ms = number_or(network, "jitter_ms", 5.0);
    config.network.packet_loss_rate = number_or(network, "packet_loss_rate", 0.0);
    config.network.bandwidth_mbps = number_or(network, "bandwidth_mbps", 100.0);
    config.network.retransmission_timeout_ms = number_or(network, "retransmission_timeout_ms", 80.0);
    validate_non_negative(config.network.base_latency_ms, "base_latency_ms");
    validate_non_negative(config.network.jitter_ms, "jitter_ms");
    validate_loss(config.network.packet_loss_rate, "packet_loss_rate");
    if (config.network.bandwidth_mbps <= 0.0) throw std::runtime_error("bandwidth_mbps must be positive");
    if (network.contains("links")) {
        for (const auto& link_json : network.at("links").as_array()) {
            LinkCondition link;
            link.id = required_string(link_json, "id");
            link.from_site = required_string(link_json, "from_site");
            link.to_site = required_string(link_json, "to_site");
            link.bandwidth_mbps = number_or(link_json, "bandwidth_mbps", config.network.bandwidth_mbps);
            link.latency_ms = number_or(link_json, "latency_ms", config.network.base_latency_ms);
            link.jitter_ms = number_or(link_json, "jitter_ms", config.network.jitter_ms);
            link.loss_rate = number_or(link_json, "loss_rate", config.network.packet_loss_rate);
            link.queue_depth_packets = uint_or(link_json, "queue_depth_packets", 1024);
            link.queue_depth_bytes = uint_or(link_json, "queue_depth_bytes", 1048576);
            if (link.bandwidth_mbps <= 0.0) throw std::runtime_error("link bandwidth_mbps must be positive: " + link.id);
            validate_non_negative(link.latency_ms, "link.latency_ms");
            validate_non_negative(link.jitter_ms, "link.jitter_ms");
            validate_loss(link.loss_rate, "link.loss_rate");
            config.network.links.push_back(link);
        }
    }

    Json endpoints = Json::parse_file(endpoints_path);
    require_schema(endpoints, "endpoints.json");
    std::set<std::string> endpoint_ids;
    for (const auto& endpoint_json : endpoints.at("endpoints").as_array()) {
        Endpoint endpoint;
        endpoint.id = required_string(endpoint_json, "id");
        if (!endpoint_ids.insert(endpoint.id).second) throw std::runtime_error("Duplicate endpoint id: " + endpoint.id);
        endpoint.ip = required_string(endpoint_json, "ip");
        endpoint.role = endpoint_json["role"].is_string() ? endpoint_json["role"].as_string() : "unknown";
        endpoint.site = endpoint_json["site"].is_string() ? endpoint_json["site"].as_string() : "unknown";
        endpoint.zone = endpoint_json["zone"].is_string() ? endpoint_json["zone"].as_string() : endpoint.site;
        if (endpoint_json.contains("allowed_ports")) endpoint.allowed_ports = parse_ports(endpoint_json.at("allowed_ports"));
        config.endpoints[endpoint.id] = endpoint;
    }

    Json rules = Json::parse_file(rules_path);
    require_schema(rules, "rules.json");
    config.rules.schema_version = rules.at("schema_version").as_string();
    config.rules.max_avg_latency_ms = number_or(rules, "max_avg_latency_ms", 200.0);
    config.rules.max_p95_latency_ms = number_or(rules, "max_p95_latency_ms", 350.0);
    config.rules.max_packet_loss_rate = number_or(rules, "max_packet_loss_rate", 0.05);
    config.rules.min_throughput_mbps = number_or(rules, "min_throughput_mbps", 1.0);
    validate_loss(config.rules.max_packet_loss_rate, "max_packet_loss_rate");
    if (rules.contains("prohibited_destinations")) {
        for (const auto& destination : rules.at("prohibited_destinations").as_array()) config.rules.prohibited_destinations.insert(destination.as_string());
    }
    if (rules.contains("allowed_protocol_ports")) {
        for (const auto& kv : rules.at("allowed_protocol_ports").as_object()) {
            for (const auto& port : kv.second.as_array()) {
                const int parsed = static_cast<int>(port.as_int());
                validate_port(parsed, "allowed_protocol_ports");
                config.rules.allowed_ports_by_protocol[kv.first].insert(parsed);
            }
        }
    }
    if (rules.contains("sla_classes")) {
        for (const auto& kv : rules.at("sla_classes").as_object()) {
            SlaClass sla;
            const auto& obj = kv.second;
            sla.max_avg_latency_ms = number_or(obj, "max_avg_latency_ms", sla.max_avg_latency_ms);
            sla.max_p95_latency_ms = number_or(obj, "max_p95_latency_ms", sla.max_p95_latency_ms);
            sla.max_transaction_p95_ms = number_or(obj, "max_transaction_p95_ms", sla.max_transaction_p95_ms);
            sla.max_network_loss_rate = number_or(obj, "max_network_loss_rate", sla.max_network_loss_rate);
            sla.max_application_loss_rate = number_or(obj, "max_application_loss_rate", sla.max_application_loss_rate);
            sla.min_goodput_mbps = number_or(obj, "min_goodput_mbps", sla.min_goodput_mbps);
            validate_loss(sla.max_network_loss_rate, "sla.max_network_loss_rate");
            validate_loss(sla.max_application_loss_rate, "sla.max_application_loss_rate");
            config.rules.sla_classes[kv.first] = sla;
        }
    }
    if (rules.contains("protocol_thresholds")) {
        for (const auto& kv : rules.at("protocol_thresholds").as_object()) {
            ProtocolThreshold threshold;
            const auto& obj = kv.second;
            threshold.max_network_loss_rate = number_or(obj, "max_network_loss_rate", threshold.max_network_loss_rate);
            threshold.min_goodput_mbps = number_or(obj, "min_goodput_mbps", threshold.min_goodput_mbps);
            validate_loss(threshold.max_network_loss_rate, "protocol.max_network_loss_rate");
            config.rules.protocol_thresholds[kv.first] = threshold;
        }
    }
    if (rules.contains("zone_policies")) {
        for (const auto& rule_json : rules.at("zone_policies").as_array()) {
            ZonePolicyRule rule;
            rule.source_zone = required_string(rule_json, "source_zone");
            rule.destination_zone = required_string(rule_json, "destination_zone");
            rule.protocol = parse_protocol(required_string(rule_json, "protocol"));
            rule.destination_port = static_cast<int>(rule_json.at("destination_port").as_int());
            validate_port(rule.destination_port, "zone_policies");
            rule.action = parse_expected_policy(required_string(rule_json, "action"));
            rule.ids_alert = rule_json["ids_alert"].as_bool(false);
            config.rules.zone_policies.push_back(rule);
        }
    }
    return config;
}

} // namespace flowforge
