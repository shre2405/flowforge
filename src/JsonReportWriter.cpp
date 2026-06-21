#include "flowforge/JsonReportWriter.hpp"

namespace flowforge {
namespace {

Json string_array(const std::vector<std::string>& values) {
    Json::Array array;
    for (const auto& value : values) array.emplace_back(value);
    return Json(array);
}

} // namespace

Json JsonReportWriter::to_json(const SimulationReport& report) {
    Json::Array flows;
    for (const auto& flow : report.per_flow_metrics) {
        flows.emplace_back(Json::Object{
            {"id", flow.id},
            {"kind", flow.kind},
            {"protocol", flow.protocol},
            {"source", flow.source},
            {"destination", flow.destination},
            {"source_zone", flow.source_zone},
            {"destination_zone", flow.destination_zone},
            {"sla_class", flow.sla_class},
            {"destination_port", flow.destination_port},
            {"status", flow.status},
            {"completed", flow.completed},
            {"flow_failure_reason", flow.flow_failure_reason},
            {"bytes_sent", static_cast<double>(flow.bytes_sent)},
            {"bytes_delivered", static_cast<double>(flow.bytes_delivered)},
            {"offered_packets", static_cast<double>(flow.offered_packets)},
            {"delivered_packets", static_cast<double>(flow.delivered_packets)},
            {"dropped_packets", static_cast<double>(flow.dropped_packets)},
            {"original_lost_packets", static_cast<double>(flow.original_lost_packets)},
            {"retransmit_attempts", static_cast<double>(flow.retransmit_attempts)},
            {"retransmit_successes", static_cast<double>(flow.retransmit_successes)},
            {"expected_transactions", static_cast<double>(flow.expected_transactions)},
            {"completed_transactions", static_cast<double>(flow.completed_transactions)},
            {"completion_time_ms", flow.completion_time_ms},
            {"avg_latency_ms", flow.avg_latency_ms},
            {"p95_latency_ms", flow.p95_latency_ms},
            {"jitter_ms", flow.jitter_ms},
            {"network_loss_rate", flow.network_loss_rate},
            {"attempt_loss_rate", flow.attempt_loss_rate},
            {"original_packet_loss_rate", flow.original_packet_loss_rate},
            {"application_loss_rate", flow.application_loss_rate},
            {"throughput_mbps", flow.throughput_mbps},
            {"goodput_mbps", flow.goodput_mbps},
            {"transaction_latency_avg_ms", flow.transaction_latency_avg_ms},
            {"transaction_latency_p95_ms", flow.transaction_latency_p95_ms},
            {"violations", string_array(flow.violations)}
        });
    }

    Json::Array links;
    for (const auto& link : report.link_metrics) {
        links.emplace_back(Json::Object{
            {"id", link.id},
            {"from_site", link.from_site},
            {"to_site", link.to_site},
            {"offered_packets", static_cast<double>(link.offered_packets)},
            {"delivered_packets", static_cast<double>(link.delivered_packets)},
            {"queue_drops", static_cast<double>(link.queue_drops)},
            {"random_drops", static_cast<double>(link.random_drops)},
            {"bytes_delivered", static_cast<double>(link.bytes_delivered)},
            {"utilization", link.utilization},
            {"max_queue_delay_ms", link.max_queue_delay_ms}
        });
    }

    return Json::Object{
        {"schema_version", report.schema_version},
        {"total_flows", static_cast<double>(report.total_flows)},
        {"completed_flows", static_cast<double>(report.completed_flows)},
        {"failed_flows", static_cast<double>(report.failed_flows)},
        {"total_bytes", static_cast<double>(report.total_bytes)},
        {"offered_packets", static_cast<double>(report.offered_packets)},
        {"delivered_packets", static_cast<double>(report.delivered_packets)},
        {"dropped_packets", static_cast<double>(report.dropped_packets)},
        {"original_lost_packets", static_cast<double>(report.original_lost_packets)},
        {"retransmit_attempts", static_cast<double>(report.retransmit_attempts)},
        {"retransmit_successes", static_cast<double>(report.retransmit_successes)},
        {"simulated_duration_ms", report.simulated_duration_ms},
        {"avg_latency_ms", report.avg_latency_ms},
        {"p95_latency_ms", report.p95_latency_ms},
        {"jitter_ms", report.jitter_ms},
        {"packet_loss_rate", report.packet_loss_rate},
        {"network_loss_rate", report.network_loss_rate},
        {"attempt_loss_rate", report.attempt_loss_rate},
        {"original_packet_loss_rate", report.original_packet_loss_rate},
        {"application_loss_rate", report.application_loss_rate},
        {"throughput_mbps", report.throughput_mbps},
        {"goodput_mbps", report.goodput_mbps},
        {"transaction_latency_avg_ms", report.transaction_latency_avg_ms},
        {"transaction_latency_p95_ms", report.transaction_latency_p95_ms},
        {"link_metrics", links},
        {"per_flow_metrics", flows},
        {"violations", string_array(report.violations)},
        {"recommendations", string_array(report.recommendations)}
    };
}

void JsonReportWriter::write(const SimulationReport& report, const std::string& output_path) {
    write_text_file(output_path, to_json(report).dump(2));
}

} // namespace flowforge
