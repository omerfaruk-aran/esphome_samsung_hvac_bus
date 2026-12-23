#!/bin/sh
echo ==== TESTING Non NASA alt mode ====
cd "$(dirname "$0")/.." || exit 1
./test/build_and_run.sh test/main_test_non_nasa_altmode.cpp
