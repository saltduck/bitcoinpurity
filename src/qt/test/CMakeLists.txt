# Copyright (c) 2024-present The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.

set(CMAKE_AUTOMOC_MOC_OPTIONS "-p${CMAKE_CURRENT_SOURCE_DIR}")

add_executable(test_bitcoin-qt
  apptests.cpp
  introtests.cpp
  optiontests.cpp
  rpcnestedtests.cpp
  testdata.qrc
  test_main.cpp
  uritests.cpp
  util.cpp
  ../../init/bitcoin-qt.cpp
)

target_link_libraries(test_bitcoin-qt PRIVATE
  core_interface
  bitcoinqt
  test_util
  bitcoin_node
  Boost::headers
  "Qt${WITH_QT_VERSION}::Test"
  "Qt${WITH_QT_VERSION}::Network"
)

if(REQUIRED_QT_VERSION VERSION_EQUAL "6.8.4")
  target_compile_definitions(test_bitcoin-qt PRIVATE EXPECT_QT5_COMPATIBLE_INI)
endif()

import_plugins(test_bitcoin-qt)

# Each feature set has its own list of test classes for moc.
set_property(TARGET test_bitcoin-qt PROPERTY AUTOGEN_BUILD_DIR
  "${CMAKE_CURRENT_BINARY_DIR}/test_bitcoin-qt_autogen/wallet-${ENABLE_WALLET}_datum-${BUILD_DATUM}_sv2-${BUILD_SV2}"
)

if(ENABLE_WALLET)
  target_sources(test_bitcoin-qt
    PRIVATE
      addressbooktests.cpp
      wallettests.cpp
      ../../wallet/test/wallet_test_fixture.cpp
  )
endif()

if(BUILD_DATUM OR BUILD_SV2)
  target_sources(test_bitcoin-qt
    PRIVATE
      miningpagetests.cpp
  )
endif()

add_test(NAME test_bitcoin-qt
  COMMAND test_bitcoin-qt
)
if(WIN32 AND VCPKG_TARGET_TRIPLET)
  target_compile_definitions(test_bitcoin-qt PRIVATE EXPECT_SCHANNEL_BACKEND)
  # On Windows, vcpkg configures Qt with `-opengl dynamic`, which makes
  # the "minimal" platform plugin unusable due to internal Qt bugs.
  set_tests_properties(test_bitcoin-qt PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=windows"
  )
endif()

install_binary_component(test_bitcoin-qt)
