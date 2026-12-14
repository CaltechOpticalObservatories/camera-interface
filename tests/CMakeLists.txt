cmake_minimum_required(VERSION 3.24)

set(PROJECT_TESTS_DIR ${PROJECT_BASE_DIR}/tests)

# Find the Google Test library
find_package(GTest)

add_executable(
        run_unit_tests utility_tests.cpp archon_config_keys_tests.cpp) # List all unit test source files here

# Link the Google Test library
target_link_libraries(run_unit_tests
        gtest
        gtest_main
        pthread
        utilities
)

if(ENABLE_ZMQ_OUTPUT)
  target_sources(run_unit_tests PRIVATE zmq_writer_tests.cpp)
  target_include_directories(run_unit_tests PRIVATE ${PROJECT_BASE_DIR}/common ${PROJECT_BASE_DIR}/utils)
  target_link_libraries(run_unit_tests zmq_writer common)
endif()
