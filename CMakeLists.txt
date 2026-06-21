cmake_minimum_required(VERSION 3.15)
project(FlowForge VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(flowforge_lib
    src/Json.cpp
    src/ProfileLoader.cpp
    src/FlowPlanner.cpp
    src/SimulationEngine.cpp
    src/MetricsCollector.cpp
    src/RuleValidator.cpp
    src/JsonReportWriter.cpp
)

target_include_directories(flowforge_lib PUBLIC include)

if(MSVC)
    target_compile_options(flowforge_lib PRIVATE /W4)
else()
    target_compile_options(flowforge_lib PRIVATE -Wall -Wextra -pedantic)
endif()

add_executable(flowforge src/main.cpp)
target_link_libraries(flowforge PRIVATE flowforge_lib)

enable_testing()
add_executable(flowforge_tests tests/test_flowforge.cpp)
target_link_libraries(flowforge_tests PRIVATE flowforge_lib)
add_test(NAME flowforge_unit_tests COMMAND flowforge_tests)
add_test(NAME flowforge_cli_integration
    COMMAND flowforge
        --traffic ${CMAKE_SOURCE_DIR}/tests/fixtures/traffic_profile.json
        --network ${CMAKE_SOURCE_DIR}/tests/fixtures/network_conditions.json
        --endpoints ${CMAKE_SOURCE_DIR}/tests/fixtures/endpoints.json
        --rules ${CMAKE_SOURCE_DIR}/tests/fixtures/rules.json
        --output ${CMAKE_BINARY_DIR}/cli_report.json
)
