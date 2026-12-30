#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
esphome_path=$(python -c 'import esphome, pathlib; print(pathlib.Path(esphome.__file__).resolve().parents[1])')
binary=$(mktemp)
trap 'rm -f "$binary"' EXIT
g++ -std=c++17 -include cstdint -Itest -I"$esphome_path" test/main_test_climate_conversions.cpp components/samsung_ac/conversions.cpp -o "$binary"
"$binary"
