# SPDX-License-Identifier: GPL-3.0-only

cmake_minimum_required(VERSION 3.20)
project(ddm-core LANGUAGES CXX)

add_library(ddm-core STATIC src/binary.cpp src/document.cpp src/writer.cpp src/profile_writer.cpp src/storage.cpp src/transform.cpp)
target_compile_features(ddm-core PUBLIC cxx_std_20)
target_include_directories(ddm-core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
set_target_properties(ddm-core PROPERTIES CXX_EXTENSIONS OFF)

option(DDM_WITH_ZSTD "Enable the Zstd frame provider" OFF)
option(DDM_WITH_OPENSSL "Enable the OpenSSL AES-256-GCM provider" OFF)
if(DDM_WITH_ZSTD)
    find_path(DDM_ZSTD_INCLUDE zstd.h REQUIRED)
    find_library(DDM_ZSTD_LIBRARY NAMES zstd REQUIRED)
    target_compile_definitions(ddm-core PRIVATE DDM_WITH_ZSTD)
    target_include_directories(ddm-core PRIVATE "${DDM_ZSTD_INCLUDE}")
    target_link_libraries(ddm-core PRIVATE "${DDM_ZSTD_LIBRARY}")
endif()
if(DDM_WITH_OPENSSL)
    find_package(OpenSSL REQUIRED COMPONENTS Crypto)
    target_compile_definitions(ddm-core PRIVATE DDM_WITH_OPENSSL)
    target_link_libraries(ddm-core PRIVATE OpenSSL::Crypto)
endif()

add_executable(ddm-inspect tools/ddm-inspect.cpp)
target_link_libraries(ddm-inspect PRIVATE ddm-core)

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_executable(ddm-test-binary tests/binary.cpp)
    target_link_libraries(ddm-test-binary PRIVATE ddm-core)
    add_test(NAME binary COMMAND ddm-test-binary)

    add_executable(ddm-test-document tests/document.cpp)
    target_link_libraries(ddm-test-document PRIVATE ddm-core)
    add_test(NAME document COMMAND ddm-test-document "${CMAKE_CURRENT_BINARY_DIR}/test-standard.ddm")
    add_executable(ddm-test-transform tests/transform.cpp)
    target_link_libraries(ddm-test-transform PRIVATE ddm-core)
    add_test(NAME transform COMMAND ddm-test-transform)
    add_test(NAME inspect COMMAND "${Python3_EXECUTABLE}"
             "${CMAKE_CURRENT_SOURCE_DIR}/tests/inspect.py" "$<TARGET_FILE:ddm-inspect>")
endif()
