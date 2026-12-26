# Uses the library ../exporter installs, through its exported targets, for
# cmake/test/run_cmake_tests.sh.

cmake_minimum_required(VERSION 3.16...3.28)
project(road_user LANGUAGES CXX)

find_package(road CONFIG REQUIRED)

add_executable(road_user main.cpp)
target_link_libraries(road_user PRIVATE road::road)

enable_testing()
add_test(NAME road_user COMMAND road_user)
