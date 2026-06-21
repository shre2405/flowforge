#pragma once

#include "flowforge/Model.hpp"

namespace flowforge {

class RuleValidator {
public:
    void validate(const SimulationConfig& config, SimulationReport& report) const;
};

} // namespace flowforge

