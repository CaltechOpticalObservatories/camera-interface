cmake_minimum_required(VERSION 3.24)

set(PROJECT_TESTS_DIR ${PROJECT_BASE_DIR}/tests)

# Find the Google Test library
find_package(GTest)

add_executable(
        run_unit_tests utility_tests.cpp archon_config_keys_tests.cpp logentry_tests.cpp
        fits_writer_tests.cpp) # List all unit test source files here

# Link the Google Test library
target_link_libraries(run_unit_tests
        gtest
        gtest_main
        pthread
        utilities
        logentry
        fits_writer
)
