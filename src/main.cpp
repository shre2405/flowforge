#include "flowforge/FlowPlanner.hpp"
#include "flowforge/JsonReportWriter.hpp"
#include "flowforge/ProfileLoader.hpp"
#include "flowforge/RuleValidator.hpp"
#include "flowforge/SimulationEngine.hpp"

#include <exception>
#include <iostream>
#include <string>

namespace {

struct Args {
    std::string traffic = "profiles/traffic_profile.json";
    std::string network = "profiles/network_conditions.json";
    std::string endpoints = "profiles/endpoints.json";
    std::string rules = "config/rules.json";
    std::string output = "flowforge_report.json";
};

void usage() {
    std::cout << "FlowForge - offline network traffic replay and simulation\n"
              << "Usage: flowforge [--traffic path] [--network path] [--endpoints path] [--rules path] [--output path]\n";
}

Args parse_args(int argc, char** argv) {
    Args args;
    for (int i = 1; i < argc; ++i) {
        std::string key = argv[i];
        if (key == "--help" || key == "-h") {
            usage();
            std::exit(0);
        }
        if (i + 1 >= argc) throw std::runtime_error("Missing value for argument: " + key);
        std::string value = argv[++i];
        if (key == "--traffic") args.traffic = value;
        else if (key == "--network") args.network = value;
        else if (key == "--endpoints") args.endpoints = value;
        else if (key == "--rules") args.rules = value;
        else if (key == "--output") args.output = value;
        else throw std::runtime_error("Unknown argument: " + key);
    }
    return args;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const Args args = parse_args(argc, argv);
        auto config = flowforge::ProfileLoader::load(args.traffic, args.network, args.endpoints, args.rules);
        flowforge::FlowPlanner planner;
        auto flows = planner.plan(config.profile, config.endpoints);
        flowforge::SimulationEngine engine;
        auto report = engine.run(flows, config.network, config.profile.seed);
        flowforge::RuleValidator validator;
        validator.validate(config, report);
        flowforge::JsonReportWriter::write(report, args.output);

        std::cout << "FlowForge simulation complete\n"
                  << "Profile: " << config.profile.name << "\n"
                  << "Flows: " << report.completed_flows << "/" << report.total_flows << " completed\n"
                  << "Throughput: " << report.throughput_mbps << " Mbps\n"
                  << "Violations: " << report.violations.size() << "\n"
                  << "Report: " << args.output << "\n";
        return report.violations.empty() ? 0 : 2;
    } catch (const std::exception& ex) {
        std::cerr << "FlowForge error: " << ex.what() << "\n";
        return 1;
    }
}

