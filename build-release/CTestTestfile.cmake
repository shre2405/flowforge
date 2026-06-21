# CMake generated Testfile for 
# Source directory: C:/Users/shrey/Documents/Codex/2026-06-21/build-a-c-17-project-called
# Build directory: C:/Users/shrey/Documents/Codex/2026-06-21/build-a-c-17-project-called/build-release
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(flowforge_unit_tests "C:/Users/shrey/Documents/Codex/2026-06-21/build-a-c-17-project-called/build-release/flowforge_tests.exe")
set_tests_properties(flowforge_unit_tests PROPERTIES  _BACKTRACE_TRIPLES "C:/Users/shrey/Documents/Codex/2026-06-21/build-a-c-17-project-called/CMakeLists.txt;32;add_test;C:/Users/shrey/Documents/Codex/2026-06-21/build-a-c-17-project-called/CMakeLists.txt;0;")
add_test(flowforge_cli_integration "C:/Users/shrey/Documents/Codex/2026-06-21/build-a-c-17-project-called/build-release/flowforge.exe" "--traffic" "C:/Users/shrey/Documents/Codex/2026-06-21/build-a-c-17-project-called/tests/fixtures/traffic_profile.json" "--network" "C:/Users/shrey/Documents/Codex/2026-06-21/build-a-c-17-project-called/tests/fixtures/network_conditions.json" "--endpoints" "C:/Users/shrey/Documents/Codex/2026-06-21/build-a-c-17-project-called/tests/fixtures/endpoints.json" "--rules" "C:/Users/shrey/Documents/Codex/2026-06-21/build-a-c-17-project-called/tests/fixtures/rules.json" "--output" "C:/Users/shrey/Documents/Codex/2026-06-21/build-a-c-17-project-called/build-release/cli_report.json")
set_tests_properties(flowforge_cli_integration PROPERTIES  _BACKTRACE_TRIPLES "C:/Users/shrey/Documents/Codex/2026-06-21/build-a-c-17-project-called/CMakeLists.txt;33;add_test;C:/Users/shrey/Documents/Codex/2026-06-21/build-a-c-17-project-called/CMakeLists.txt;0;")
