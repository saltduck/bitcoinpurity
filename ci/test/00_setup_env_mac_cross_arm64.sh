#!/usr/bin/env bash
#
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.

export LC_ALL=C.UTF-8

export SDK_URL=${SDK_URL:-https://bitcoincore.org/depends-sources/sdks}

export CONTAINER_NAME=ci_macos_cross_arm64
export CI_IMAGE_NAME_TAG="mirror.gcr.io/ubuntu:24.04"
export HOST=aarch64-apple-darwin
export PACKAGES="clang lld llvm zip icnsutils imagemagick librsvg2-bin"
export XCODE_VERSION=15.0
export XCODE_BUILD_ID=15A240d
export DEP_OPTS="MULTIPROCESS=1"
export RUN_UNIT_TESTS=false
export RUN_FUNCTIONAL_TESTS=false
export GOAL="deploy"
export BITCOIN_CONFIG="-DBUILD_GUI=ON -DBUILD_GUI_TESTS=ON -DBUILD_UTIL_CHAINSTATE=ON -DBUILD_SHARED_LIBS=OFF -DREDUCE_EXPORTS=ON"
