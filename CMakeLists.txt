cmake_minimum_required(VERSION 3.20)
project(guard LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)   # build/compile_commands.json, which editors read

# Every warning is an error.
add_compile_options(-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror)

# The sanitizers watch each memory access and each piece of arithmetic while a program runs, and stop it with a
# report the moment something is wrong.
option(GUARD_SANITIZE "address and undefined-behaviour sanitizers" ON)
if(GUARD_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
  add_link_options(-fsanitize=address,undefined)
endif()

include_directories(${CMAKE_SOURCE_DIR})   # so that "src/..." and "src/tests/..." are found
include_directories(SYSTEM ${CMAKE_SOURCE_DIR}/src/third_party)

# The Controller, built as one library.
add_library(controller src/controller.cpp)

# The guard, built once as a library.
add_library(guard src/guard.cpp)

# The driver, built once as a library.
add_library(driver src/driver.cpp)

# The wire, built as one library.
add_library(wire src/wire.cpp)

# The serial port, built as one library
add_library(serial_port src/serial_port.cpp)

# The programs: one guard file.
# TODO Later, first the core, it waits for the loop, port, and multithreading

# The tests for the controller
add_executable(test_controller src/tests/test_controller.cpp)

# The tests for the guard 
add_executable(test_guard src/tests/test_guard.cpp)

# The tests for the driver 
add_executable(test_driver src/tests/test_driver.cpp)

# The tests for the serial port
add_executable(test_serial_port src/tests/test_serial_port.cpp)

# Linking the libraries
target_link_libraries(driver PRIVATE wire)
target_link_libraries(test_guard PRIVATE guard)
target_link_libraries(controller PRIVATE driver guard)
target_link_libraries(test_serial_port PRIVATE serial_port)
target_link_libraries(test_driver PRIVATE driver serial_port)
target_link_libraries(test_controller PRIVATE controller guard driver wire serial_port)