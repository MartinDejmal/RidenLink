cmake_minimum_required(VERSION 3.13)
project(riden-network-sim LANGUAGES CXX)
enable_testing()
add_executable(network-sim test_network.cpp)
target_include_directories(network-sim PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../firmware/include"
)
set_target_properties(network-sim PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(network-sim PRIVATE /UNDEBUG /W4 /WX)
else()
    target_compile_options(network-sim PRIVATE -UNDEBUG -Wall -Wextra -Werror)
endif()
foreach(scenario migration change timeout setup outage damaged corrupt failed-save clock protocols)
    add_test(NAME "network-${scenario}" COMMAND network-sim "${scenario}")
endforeach()
