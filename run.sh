#!/usr/bin/env bash
set -euo pipefail

cmake -B build
cmake --build build
ctest --test-dir build --output-on-failure

if [ "$#" -gt 0 ]; then
  ./build/ticker_plant_app "$1"
fi
