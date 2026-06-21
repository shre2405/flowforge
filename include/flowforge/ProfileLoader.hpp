#pragma once

#include "flowforge/Json.hpp"
#include "flowforge/Model.hpp"

namespace flowforge {

class ProfileLoader {
public:
    static SimulationConfig load(const std::string& traffic_profile_path,
                                 const std::string& network_conditions_path,
                                 const std::string& endpoints_path,
                                 const std::string& rules_path);
};

} // namespace flowforge

