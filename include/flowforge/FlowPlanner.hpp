#pragma once

#include "flowforge/Model.hpp"

namespace flowforge {

class FlowPlanner {
public:
    std::vector<PlannedFlow> plan(const TrafficProfile& profile,
                                  const std::map<std::string, Endpoint>& endpoints) const;
};

} // namespace flowforge

