# FlowForge

FlowForge is a C++17 offline network traffic replay and simulation platform for lab validation, firewall and IDS rule testing, traffic engineering, and performance benchmarking preparation.

Version 2.1 is an abstract offline simulation engine with shared links, directional queues, TCP-like connection behavior, causal DNS/HTTP transactions, strict schema validation, expectation-based policy validation, and engineering-oriented JSON reports.

FlowForge is intentionally offline. It does not open raw sockets, inject packets, require administrator privileges, run a dashboard, or store data in a database.

## What FlowForge Is For

- Validate whether simulated traffic matched expected allow, deny, drop, or IDS-alert outcomes.
- Compare offered traffic with simulated delivery under latency, jitter, loss, queue depth, and bandwidth limits.
- Estimate contention effects across simultaneous flows sharing directional links.
- Generate repeatable lab reports for NOC, SOC, firewall, IDS, and network performance teams.
- Explore "what if" impairment scenarios before running live tools in a lab.

## What FlowForge Is Not

FlowForge is not a replacement for `iperf`, TRex, tcpreplay, packet captures, hardware traffic generators, or real firewall validation. It is an offline approximation designed for deterministic scenario analysis and report generation. Use it to reason about expected behavior, not to certify line-rate forwarding or vendor dataplane performance.

FlowForge v2.1 uses expectation checking for policy validation. It does not enforce firewall actions, block flows, or simulate a real firewall dataplane. If a profile says `expected_policy: "deny"` and traffic is delivered in the offline simulation, the report marks that as a `policy_validation_violation` so engineers can compare expected security outcomes against observed simulated traffic.

## V2 Simulation Model

### Link Model

FlowForge models per-direction links between endpoint sites:

- Shared bandwidth queues across simultaneous flows.
- Serialization backlog based on configured Mbps.
- Queue depth in packets and bytes.
- Queue overflow drops.
- Independent forward and reverse links.
- Link utilization and maximum queue delay metrics.

Each packet reserves serialization time on its selected directional link. When packets arrive faster than the link can serialize them, later packets wait behind the backlog. If no exact directional link and no explicit `*` to `*` default link exists, the affected flow fails with `missing_link_path`.

### Workload Model

Traffic profiles support `sessions`, `transactions_per_session`, `bursts`, `connection_rate_per_sec`, `requests_per_second`, fixed and uniform payload distributions, `idle_gap_ms`, `client_population`, and `bidirectional_byte_ratio`.

The planner expands this workload into deterministic request events. TCP-like flows are gated behind an abstract connection handshake. UDP-like flows are sent as datagrams.

### TCP Abstraction

FlowForge does not implement a full TCP stack. It models SYN / SYN-ACK / ACK handshake events, RTT-shaped control packet timing through directional links, retransmission timeout, repeated retransmission attempts, max retransmit failure, initial congestion-window-style request pacing, and connection failure reasons.

This is enough to distinguish transport recovery from application-visible failure, but it is not congestion-control-accurate TCP.

### DNS and HTTP Causality

DNS and HTTP are transaction-shaped:

- Requests must be delivered before responses are scheduled.
- Responses use the same deterministic payload size computed by the planner.
- Responses wait for configured server think time.
- Transaction latency is tracked separately from per-packet latency.
- Reports include completed transaction counts and application loss rate.

## Inputs

FlowForge v2 requires `schema_version: "2.0"` in every input:

- `profiles/traffic_profile.json`
- `profiles/network_conditions.json`
- `profiles/endpoints.json`
- `config/rules.json`

Invalid profiles are rejected with clear errors for missing schema versions, invalid ports, negative latency/jitter/loss/bandwidth, loss outside `0.0` to `1.0`, unsupported protocol/type combinations, duplicate endpoint IDs, and duplicate flow IDs.

## Build and Test

```powershell
cmake -S . -B build-debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build-debug --config Debug
ctest --test-dir build-debug --output-on-failure -C Debug

cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --config Release
ctest --test-dir build-release --output-on-failure -C Release
```

## Run

```powershell
.\build-release\flowforge.exe --output outputs\flowforge_report.json
```

For Visual Studio-style multi-config generators, the executable may be under `build-release\Release\flowforge.exe`.

Custom paths:

```powershell
flowforge --traffic profiles/traffic_profile.json --network profiles/network_conditions.json --endpoints profiles/endpoints.json --rules config/rules.json --output report.json
```

Exit codes:

- `0`: simulation completed without validation violations.
- `2`: simulation completed and violations were found.
- `1`: invalid input or runtime error.

## Report Fields

Top-level reports include:

- `schema_version`
- `total_flows`, `completed_flows`, `failed_flows`
- `total_bytes`
- `offered_packets`, `delivered_packets`, `dropped_packets`
- `original_lost_packets`
- `retransmit_attempts`, `retransmit_successes`
- `simulated_duration_ms`
- `avg_latency_ms`, `p95_latency_ms`, `jitter_ms`
- `attempt_loss_rate`, `original_packet_loss_rate`, `application_loss_rate`
- `throughput_mbps`, `goodput_mbps`
- `transaction_latency_avg_ms`, `transaction_latency_p95_ms`
- `link_metrics`
- `per_flow_metrics`
- `violations`
- `recommendations`

Sample shape:

```json
{
  "schema_version": "2.0",
  "total_flows": 5,
  "completed_flows": 4,
  "failed_flows": 1,
  "offered_packets": 1420,
  "delivered_packets": 1390,
  "dropped_packets": 30,
  "attempt_loss_rate": 0.021,
  "original_packet_loss_rate": 0.018,
  "application_loss_rate": 0.040,
  "goodput_mbps": 18.42,
  "transaction_latency_p95_ms": 410,
  "link_metrics": [
    {
      "id": "branch-a-to-dc1",
      "utilization": 0.77,
      "queue_drops": 4,
      "max_queue_delay_ms": 118
    }
  ],
  "per_flow_metrics": [
    {
      "id": "https-crm-session",
      "status": "completed",
      "goodput_mbps": 2.1,
      "transaction_latency_p95_ms": 355,
      "flow_failure_reason": ""
    }
  ],
  "violations": [],
  "recommendations": []
}
```

Actual output depends on the profile, impairment model, and deterministic seed.

## Policy and SLA Validation

Rules support `expected_policy` (`allow`, `deny`, or `drop`), `expected_ids_alert`, zone/source/destination policy expectations, per-flow SLA classes, per-protocol thresholds, allowed protocol/port lists, and prohibited destinations.

FlowForge separates transport attempts from application outcome. A TCP flow may show nonzero `attempt_loss_rate` while still completing all transactions, whereas a UDP telemetry stream may show application loss immediately when datagrams drop. `expected_policy` and `expected_ids_alert` are validation expectations only; offline mode does not enforce firewall allow/deny/drop actions.

## Interpretation Guidance

Start with `link_metrics`. High utilization plus high `max_queue_delay_ms` means contention is driving latency. Queue drops indicate offered load exceeds configured buffering or bandwidth.

Compare `attempt_loss_rate`, `original_packet_loss_rate`, and `application_loss_rate`. Attempt loss counts all failed transmission attempts, including retransmits. Original packet loss focuses on first-send failures. Application loss shows user-visible transaction failure.

Use `goodput_mbps` for delivered application payload and `throughput_mbps` for total offered bytes including retransmission/control overhead.

Read `transaction_latency_p95_ms` for DNS/HTTP user experience. Packet latency alone is not enough for request/response services.

Treat policy validation separately from performance validation. FlowForge reports whether simulated delivery matched `expected_allow`, `expected_deny`, `expected_drop`, and `expected_ids_alert`; it does not block traffic on behalf of those expectations.

## Model Accuracy Limitations

- TCP is abstract and does not model full congestion control, SACK, delayed ACKs, receive windows, or packet reordering.
- Link queues are deterministic approximations, not hardware ASIC buffer models.
- Jitter and random loss are statistical impairments, not packet-capture-derived distributions.
- HTTP and DNS are transaction-shaped workloads, not full protocol parsers.
- Client population affects scheduling fan-out, not unique TCP socket state per virtual client.
- IDS alert validation checks configured expectations, not packet signatures.

## Roadmap

- PCAP import and profile synthesis.
- Burst-loss and Gilbert-Elliott impairment models.
- Per-application templates for DNS, HTTP, database, backup, telemetry, and VoIP.
- Topology graphs with multi-hop path selection.
- More detailed TCP congestion behavior and per-session handshakes.
- Prometheus and OpenTelemetry export.
- Optional live replay adapter with explicit privileged operator opt-in.
