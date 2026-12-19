#!/bin/sh
# Build, test, validate and install the Zero-Latency De-Esser (VST3 + AU).
set -e
cd "$(dirname "$0")"

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSMTG_ENABLE_AUV2_BUILDS=ON
cmake --build build --target deesser_dsp_test DeEsser DeEsser_AU -j4

echo
echo "=== DSP tests ==="
./build/deesser_dsp_test

echo
echo "=== Install VST3 ==="
cmake --install build

echo
echo "=== Validate AU (auval) ==="
auval -v aufx dees ZDES | tail -5
