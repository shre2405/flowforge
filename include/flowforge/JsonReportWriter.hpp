#pragma once

#include "flowforge/Json.hpp"
#include "flowforge/Model.hpp"

namespace flowforge {

class JsonReportWriter {
public:
    static Json to_json(const SimulationReport& report);
    static void write(const SimulationReport& report, const std::string& output_path);
};

} // namespace flowforge

