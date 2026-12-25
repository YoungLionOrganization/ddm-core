# SPDX-License-Identifier: LGPL-3.0-only

cmake_minimum_required(VERSION 3.20)
project(DDMCoreConsumer LANGUAGES CXX)
find_package(DDMCore CONFIG REQUIRED)
add_executable(ddm-consumer main.cpp)
target_link_libraries(ddm-consumer PRIVATE DDM::Core)
enable_testing()
add_test(NAME installed_core COMMAND ddm-consumer)
