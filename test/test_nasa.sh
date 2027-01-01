#!/bin/sh
set -e
echo ==== TESTING NASA ====
cd "$(dirname "$0")/.." || exit 1
./test/build_and_run.sh test/main_test_nasa.cpp
./test/build_and_run.sh test/main_test_nasa_units.cpp
