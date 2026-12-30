#!/bin/sh
set -e
cd "$(dirname "$0")/.." || exit 1
./test/test_nasa.sh
./test/build_and_run.sh test/main_test_nasa_frame_bounds.cpp
./test/build_and_run.sh test/main_test_nasa_display.cpp
./test/build_and_run.sh test/main_test_nasa_diagnostics.cpp
./test/test_non_nasa.sh
./test/test_non_nasa_queue.sh
./test/test_non_nasa_error_code.sh
./test/test_non_nasa_temperatures.sh
./test/test_non_nasa_altmode.sh
./test/test_non_nasa_power.sh
./test/test_non_nasa_units.sh
