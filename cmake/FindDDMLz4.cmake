# SPDX-License-Identifier: LGPL-3.0-only

find_path(DDM_LZ4_INCLUDE lz4frame.h)
find_library(DDM_LZ4_LIBRARY NAMES lz4)
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(DDMLz4 REQUIRED_VARS DDM_LZ4_LIBRARY DDM_LZ4_INCLUDE)
if(DDMLz4_FOUND AND NOT TARGET DDM::Lz4)
    add_library(DDM::Lz4 UNKNOWN IMPORTED)
    set_target_properties(DDM::Lz4 PROPERTIES
        IMPORTED_LOCATION "${DDM_LZ4_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${DDM_LZ4_INCLUDE}")
endif()
mark_as_advanced(DDM_LZ4_INCLUDE DDM_LZ4_LIBRARY)
