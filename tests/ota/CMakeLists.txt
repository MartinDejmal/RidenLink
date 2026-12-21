cmake_minimum_required(VERSION 3.13)
project(riden-ota-tests LANGUAGES CXX)
enable_testing()
foreach(name trailer transport)
    add_executable("ota-${name}" "test_${name}.cpp")
    target_include_directories("ota-${name}" PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/include"
    )
    set_target_properties("ota-${name}" PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
    if(MSVC)
        target_compile_options("ota-${name}" PRIVATE /UNDEBUG /W4 /WX)
    else()
        target_compile_options("ota-${name}" PRIVATE -UNDEBUG -Wall -Wextra -Werror)
    endif()
    add_test(NAME "ota-${name}" COMMAND "ota-${name}")
endforeach()
