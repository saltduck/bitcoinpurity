# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.

# ML-DSA-65 from the unmodified mldsa-native sources in src/mldsa-native,
# built as their single compilation unit and configured by
# src/crypto/mldsa65_config.h.

enable_language(C)
# The flags a user appends go after all others for C, as they do for C++.
string(APPEND CMAKE_C_COMPILE_OBJECT " ${APPEND_CPPFLAGS} ${APPEND_CFLAGS}")

add_library(mldsa65 STATIC EXCLUDE_FROM_ALL
  ${PROJECT_SOURCE_DIR}/src/mldsa-native/mldsa/mldsa_native.c
)
target_compile_definitions(mldsa65 PRIVATE
  MLD_CONFIG_FILE="crypto/mldsa65_config.h"
)
target_include_directories(mldsa65 PRIVATE
  ${PROJECT_SOURCE_DIR}/src
)
# Like libsecp256k1, the C library does not take the project's warning flags,
# which are only checked against the C++ compiler.
target_link_libraries(mldsa65 PRIVATE
  sanitize_interface
  $<TARGET_NAME_IF_EXISTS:hardening_interface>
)
set_target_properties(mldsa65 PROPERTIES EXPORT_COMPILE_COMMANDS OFF)
