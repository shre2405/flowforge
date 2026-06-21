#include "flowforge/RuleValidator.hpp"

namespace flowforge {
namespace {

void add_violation(SimulationReport& report, FlowMetrics& flow, const std::string& message) {
    flow.violations.push_back(message);
    report.violations.push_back("flow " + flow.id + ": " + message);
}

const ZonePolicyRule* find_zone_policy(const RuleSet& rules, const Endpoint& source, const Endpoint& destination,
                                       Protocol protocol, int port) {
    for (const auto& rule : rules.zone_policies) {
        if (rule.source_zone == source.zone && rule.destination_zone == destination.zone
            && rule.protocol == protocol && rule.destination_port == port) {
            return &rule;
        }
    }
    return nullptr;
}

} // namespace

void RuleValidator::validate(const SimulationConfig& config, SimulationReport& report) const {
    std::map<std::string, const FlowDefinition*> definitions;
    for (const auto& flow : config.profile.flows) definitions[flow.id] = &flow;

    for (auto& flow : report.per_flow_metrics) {
        const auto* def = definitions[flow.id];
        const auto source = config.endpoints.at(def->client);
        const auto destination = config.endpoints.at(def->server);

        if (flow.avg_latency_ms > def->expected_latency_ms) {
            add_violation(report, flow, "flow exceeded expected latency");
        }
        if (flow.network_loss_rate > def->max_loss_rate || flow.network_loss_rate > config.rules.max_packet_loss_rate) {
            add_violation(report, flow, "network loss exceeded threshold");
        }
        if (flow.goodput_mbps + 1e-9 < def->target_mbps && def->target_mbps > 0.0) {
            add_violation(report, flow, "goodput below target");
        }
        if (config.rules.prohibited_destinations.count(flow.destination) > 0 || config.rules.prohibited_destinations.count(def->server) > 0) {
            add_violation(report, flow, "prohibited destination reached");
        }

        const auto protocol = to_string(def->protocol);
        auto allowed = config.rules.allowed_ports_by_protocol.find(protocol);
        if (allowed != config.rules.allowed_ports_by_protocol.end() && allowed->second.count(def->destination_port) == 0) {
            add_violation(report, flow, "unexpected port/protocol observed");
        }

        const auto* policy = find_zone_policy(config.rules, source, destination, def->protocol, def->destination_port);
        const auto effective_action = policy ? policy->action : ExpectedPolicy::Allow;
        const auto effective_alert = policy ? policy->ids_alert : false;
        if (effective_action != def->expected_policy) {
            add_violation(report, flow, "policy_validation_violation: configured zone expectation did not match expected_" + to_string(def->expected_policy));
        }
        if (def->expected_policy == ExpectedPolicy::Deny && flow.delivered_packets > 0) {
            add_violation(report, flow, "policy_validation_violation: expected_deny traffic was delivered in offline simulation");
        }
        if (def->expected_policy == ExpectedPolicy::Drop && flow.dropped_packets == 0) {
            add_violation(report, flow, "policy_validation_violation: expected_drop traffic had no simulated drops");
        }
        if (def->expected_policy == ExpectedPolicy::Allow && !flow.completed) {
            add_violation(report, flow, "policy_validation_violation: expected_allow flow failed to complete");
        }
        if (def->expected_ids_alert != effective_alert) {
            add_violation(report, flow, "policy_validation_violation: expected_ids_alert state not matched by policy");
        }

        auto sla_it = config.rules.sla_classes.find(def->sla_class);
        const SlaClass sla = sla_it == config.rules.sla_classes.end() ? SlaClass{} : sla_it->second;
        if (flow.avg_latency_ms > sla.max_avg_latency_ms
            || flow.p95_latency_ms > sla.max_p95_latency_ms
            || flow.transaction_latency_p95_ms > sla.max_transaction_p95_ms
            || flow.network_loss_rate > sla.max_network_loss_rate
            || flow.application_loss_rate > sla.max_application_loss_rate
            || flow.goodput_mbps + 1e-9 < sla.min_goodput_mbps) {
            add_violation(report, flow, "SLA class violation");
        }

        auto proto_it = config.rules.protocol_thresholds.find(protocol);
        if (proto_it != config.rules.protocol_thresholds.end()) {
            if (flow.network_loss_rate > proto_it->second.max_network_loss_rate) {
                add_violation(report, flow, "per-protocol network loss threshold exceeded");
            }
            if (flow.goodput_mbps + 1e-9 < proto_it->second.min_goodput_mbps) {
                add_violation(report, flow, "per-protocol goodput threshold missed");
            }
        }
    }

    if (report.violations.empty()) {
        report.recommendations.push_back("Profile met configured v2 policy, SLA, and protocol thresholds.");
    } else {
        report.recommendations.push_back("Check congested links and queue overflow counters before tuning application workloads.");
        report.recommendations.push_back("Review expected_allow, expected_deny, expected_drop, and expected_ids_alert validation mismatches.");
        report.recommendations.push_back("Compare goodput and application loss with network loss to separate transport recovery from user-visible failure.");
    }
}

} // namespace flowforge
