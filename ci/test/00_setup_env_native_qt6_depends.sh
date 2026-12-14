#!/usr/bin/env bash
#
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

export LC_ALL=C.UTF-8
export CI_IMAGE_NAME_TAG="mirror.gcr.io/ubuntu:24.04"
CONTAINER_NAME="ci_native_qt6_depends_$(uname -m)"
export CONTAINER_NAME
export PACKAGES="xz-utils bzip2 python3-zmq libfontconfig1 libxcb-cursor0"
export MAKEJOBS="${MAKEJOBS:--j4}"
export DEP_OPTS="NO_USDT=1"
export GOAL="install"
export BITCOIN_CONFIG="-DBUILD_GUI=ON -DBUILD_GUI_TESTS=ON -DREQUIRED_QT_VERSION=6.8.4"
