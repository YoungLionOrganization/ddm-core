# SPDX-License-Identifier: LGPL-3.0-only

cmake_minimum_required(VERSION 3.20)
project(DDMCoreConsumer LANGUAGES CXX)
find_package(DDMCore CONFIG REQUIRED)
add_executable(ddm-consumer main.cpp)
target_link_libraries(ddm-consumer PRIVATE DDM::Core)
enable_testing()
add_test(NAME installed_core COMMAND ddm-consumer)

add_executable(ddm-type-merge-consumer ../type_merge.cpp)
target_link_libraries(ddm-type-merge-consumer PRIVATE DDM::Core)
add_test(NAME installed_type_merge COMMAND ddm-type-merge-consumer)

add_executable(ddm-type-declaration-consumer ../type_declaration.cpp)
target_link_libraries(ddm-type-declaration-consumer PRIVATE DDM::Core)
add_test(NAME installed_type_declaration COMMAND ddm-type-declaration-consumer)

add_executable(ddm-registry-removal-consumer ../registry_removal.cpp)
target_link_libraries(ddm-registry-removal-consumer PRIVATE DDM::Core)
add_test(NAME installed_registry_removal COMMAND ddm-registry-removal-consumer)

add_executable(ddm-registry-edit-consumer ../registry_edit.cpp)
target_link_libraries(ddm-registry-edit-consumer PRIVATE DDM::Core)
add_test(NAME installed_registry_edit COMMAND ddm-registry-edit-consumer)

add_executable(ddm-field-binding-consumer ../field_binding.cpp)
target_link_libraries(ddm-field-binding-consumer PRIVATE DDM::Core)
add_test(NAME installed_field_binding COMMAND ddm-field-binding-consumer)

add_executable(ddm-typed-path-consumer ../typed_path.cpp)
target_link_libraries(ddm-typed-path-consumer PRIVATE DDM::Core)
add_test(NAME installed_typed_path COMMAND ddm-typed-path-consumer)

add_executable(ddm-nested-arithmetic-consumer ../nested_arithmetic.cpp)
target_link_libraries(ddm-nested-arithmetic-consumer PRIVATE DDM::Core)
add_test(NAME installed_nested_arithmetic COMMAND ddm-nested-arithmetic-consumer)

add_executable(ddm-ordered-delta-consumer ../ordered_delta.cpp)
target_link_libraries(ddm-ordered-delta-consumer PRIVATE DDM::Core)
add_test(NAME installed_ordered_delta COMMAND ddm-ordered-delta-consumer "${CMAKE_CURRENT_BINARY_DIR}/ordered-delta-files")

# Run the same file transactions with only the installed public headers.
add_executable(ddm-migration-consumer ../schema_migration.cpp)
target_link_libraries(ddm-migration-consumer PRIVATE DDM::Core)
add_test(NAME installed_migration COMMAND ddm-migration-consumer "${CMAKE_CURRENT_BINARY_DIR}/migration")

add_executable(ddm-extraction-consumer ../extraction.cpp)
target_link_libraries(ddm-extraction-consumer PRIVATE DDM::Core)
add_test(NAME installed_extraction COMMAND ddm-extraction-consumer "${CMAKE_CURRENT_BINARY_DIR}/extraction")

add_executable(ddm-merge-consumer ../merge.cpp)
target_link_libraries(ddm-merge-consumer PRIVATE DDM::Core)
add_test(NAME installed_merge COMMAND ddm-merge-consumer "${CMAKE_CURRENT_BINARY_DIR}/merge")

add_executable(ddm-relocation-consumer ../relocation.cpp)
target_link_libraries(ddm-relocation-consumer PRIVATE DDM::Core)
add_test(NAME installed_relocation COMMAND ddm-relocation-consumer "${CMAKE_CURRENT_BINARY_DIR}/relocation")

add_executable(ddm-scalar-stream-consumer ../scalar_stream.cpp)
target_link_libraries(ddm-scalar-stream-consumer PRIVATE DDM::Core)
add_test(NAME installed_scalar_stream COMMAND ddm-scalar-stream-consumer "${CMAKE_CURRENT_BINARY_DIR}/scalar-stream")

add_executable(ddm-nested-stream-consumer ../nested_stream.cpp)
target_link_libraries(ddm-nested-stream-consumer PRIVATE DDM::Core)
add_test(NAME installed_nested_stream COMMAND ddm-nested-stream-consumer "${CMAKE_CURRENT_BINARY_DIR}/nested-stream")

add_executable(ddm-width-table-consumer ../width_table.cpp)
target_link_libraries(ddm-width-table-consumer PRIVATE DDM::Core)
add_test(NAME installed_width_table COMMAND ddm-width-table-consumer)
add_executable(ddm-encoding-registry-consumer ../encoding_registry.cpp)
target_link_libraries(ddm-encoding-registry-consumer PRIVATE DDM::Core)
add_test(NAME installed_encoding_registry COMMAND ddm-encoding-registry-consumer)
add_executable(ddm-memory-source-consumer ../memory_source.cpp)
target_link_libraries(ddm-memory-source-consumer PRIVATE DDM::Core)
add_test(NAME installed_memory_source COMMAND ddm-memory-source-consumer)
add_executable(ddm-file-source-consumer ../file_source.cpp)
target_link_libraries(ddm-file-source-consumer PRIVATE DDM::Core)
add_test(NAME installed_file_source COMMAND ddm-file-source-consumer "${CMAKE_CURRENT_BINARY_DIR}/file-source.bin")
add_executable(ddm-field-transaction-consumer ../field_transaction.cpp)
target_link_libraries(ddm-field-transaction-consumer PRIVATE DDM::Core)
add_test(NAME installed_field_transaction COMMAND ddm-field-transaction-consumer "${CMAKE_CURRENT_BINARY_DIR}/field-transaction-dir")
add_executable(ddm-stream-adapter-consumer ../stream_adapter.cpp)
target_link_libraries(ddm-stream-adapter-consumer PRIVATE DDM::Core)
add_test(NAME installed_stream_adapter COMMAND ddm-stream-adapter-consumer)
add_executable(ddm-storage-integration-consumer ../storage_integration.cpp)
target_link_libraries(ddm-storage-integration-consumer PRIVATE DDM::Core)
add_test(NAME installed_storage_integration COMMAND ddm-storage-integration-consumer)

add_executable(ddm-overflow-consumer ../overflow_store.cpp)
target_link_libraries(ddm-overflow-consumer PRIVATE DDM::Core)
add_test(NAME installed_overflow_store COMMAND ddm-overflow-consumer)
