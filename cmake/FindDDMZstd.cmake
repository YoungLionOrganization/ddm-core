# SPDX-License-Identifier: LGPL-3.0-only

find_path(DDM_ZSTD_INCLUDE zstd.h)
find_library(DDM_ZSTD_LIBRARY NAMES zstd)
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(DDMZstd REQUIRED_VARS DDM_ZSTD_LIBRARY DDM_ZSTD_INCLUDE)
if(DDMZstd_FOUND AND NOT TARGET DDM::Zstd)
    add_library(DDM::Zstd UNKNOWN IMPORTED)
    set_target_properties(DDM::Zstd PROPERTIES
        IMPORTED_LOCATION "${DDM_ZSTD_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${DDM_ZSTD_INCLUDE}")
endif()
mark_as_advanced(DDM_ZSTD_INCLUDE DDM_ZSTD_LIBRARY)
