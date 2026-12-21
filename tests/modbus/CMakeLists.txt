cmake_minimum_required(VERSION 3.12)
project(RidenModbusTests LANGUAGES CXX)

enable_testing()
set(LIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/lib/RidenModbus/src")
add_executable(riden-modbus-tests
    test_modbus.cpp
    "${LIB_DIR}/RidenModbus.cpp"
    "${LIB_DIR}/RidenSimulator.cpp")
target_include_directories(riden-modbus-tests PRIVATE "${LIB_DIR}")
set_target_properties(riden-modbus-tests PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(riden-modbus-tests PRIVATE /UNDEBUG /W4)
else()
    target_compile_options(riden-modbus-tests PRIVATE -UNDEBUG -Wall -Wextra -Werror -pedantic)
endif()
add_test(NAME riden-modbus COMMAND riden-modbus-tests)

add_executable(riden-write-tests
    test_write.cpp
    "${LIB_DIR}/RidenModbus.cpp"
    "${LIB_DIR}/RidenSimulator.cpp"
    "${LIB_DIR}/RidenWriteSession.cpp")
target_include_directories(riden-write-tests PRIVATE "${LIB_DIR}")
target_compile_definitions(riden-write-tests PRIVATE RIDEN_WRITE_TEST)
set_target_properties(riden-write-tests PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(riden-write-tests PRIVATE /UNDEBUG /W4 /WX)
else()
    target_compile_options(riden-write-tests PRIVATE -UNDEBUG -Wall -Wextra -Werror -pedantic)
endif()
add_test(NAME riden-write COMMAND riden-write-tests)

foreach(mode read set off full settings)
    add_executable(riden-gate-${mode} test_write_gate.cpp
        "${LIB_DIR}/RidenModbus.cpp"
        "${LIB_DIR}/RidenWriteSession.cpp")
    target_include_directories(riden-gate-${mode} PRIVATE "${LIB_DIR}")
    set_target_properties(riden-gate-${mode} PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
    if(mode STREQUAL "set" OR mode STREQUAL "full")
        target_compile_definitions(riden-gate-${mode} PRIVATE RIDEN_WRITE_SETPOINTS)
    endif()
    if(mode STREQUAL "off" OR mode STREQUAL "full")
        target_compile_definitions(riden-gate-${mode} PRIVATE RIDEN_WRITE_OUTPUT)
    endif()
    if(mode STREQUAL "settings")
        target_compile_definitions(riden-gate-${mode} PRIVATE RIDEN_WRITE_SETTINGS)
    endif()
    if(MSVC)
        target_compile_options(riden-gate-${mode} PRIVATE /UNDEBUG /W4 /WX)
    else()
        target_compile_options(riden-gate-${mode} PRIVATE -UNDEBUG -Wall -Wextra -Werror -pedantic)
    endif()
    add_test(NAME riden-gate-${mode} COMMAND riden-gate-${mode})
endforeach()

add_executable(riden-memory-tests
    test_memories.cpp
    "${LIB_DIR}/RidenModbus.cpp"
    "${LIB_DIR}/RidenMemories.cpp"
    "${LIB_DIR}/RidenWriteSession.cpp"
    "${LIB_DIR}/RidenSimulator.cpp")
target_include_directories(riden-memory-tests PRIVATE "${LIB_DIR}")
set_target_properties(riden-memory-tests PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(riden-memory-tests PRIVATE /UNDEBUG /W4 /WX)
else()
    target_compile_options(riden-memory-tests PRIVATE -UNDEBUG -Wall -Wextra -Werror -pedantic)
endif()
add_test(NAME riden-memory COMMAND riden-memory-tests)

add_executable(riden-startup-tests test_startup.cpp)
target_include_directories(riden-startup-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/src")
target_compile_features(riden-startup-tests PRIVATE cxx_std_11)
if(MSVC)
    target_compile_options(riden-startup-tests PRIVATE /UNDEBUG)
else()
    target_compile_options(riden-startup-tests PRIVATE -UNDEBUG -Wall -Wextra -Werror)
endif()
add_test(NAME riden-startup COMMAND riden-startup-tests)

add_executable(riden-settings-tests test_settings.cpp
    "${LIB_DIR}/RidenModbus.cpp"
    "${LIB_DIR}/RidenMemories.cpp"
    "${LIB_DIR}/RidenWriteSession.cpp")
target_include_directories(riden-settings-tests PRIVATE "${LIB_DIR}")
target_compile_definitions(riden-settings-tests PRIVATE RIDEN_WRITE_SETTINGS)
set_target_properties(riden-settings-tests PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(riden-settings-tests PRIVATE /UNDEBUG /W4 /WX)
else()
    target_compile_options(riden-settings-tests PRIVATE -UNDEBUG -Wall -Wextra -Werror -pedantic)
endif()
add_test(NAME riden-settings COMMAND riden-settings-tests)
