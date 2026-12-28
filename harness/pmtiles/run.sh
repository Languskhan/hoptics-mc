#!/bin/sh
# Builds and runs the PMTiles reader's tests: every tile out of two archives, then the fuzzer.
# Needs the reference writer once:  pip install pmtiles
set -e
cd "$(dirname "$0")"
M=../../hoptics/ui/map
S="-fsanitize=address,undefined -fno-sanitize-recover=all"

[ -f test.pmtiles ] && [ -f big.pmtiles ] || python3 make_pmtiles.py

gcc -std=c99 -O1 -g $S -Wall -Wextra -c $M/puff/puff.c -o /tmp/hx_puff.o
g++ -std=c++17 -O1 -g $S -Wall -Wextra -o /tmp/hx_pmtiles_test \
    pmtiles_test.cpp $M/hx_pmtiles.cpp $M/hx_gunzip.cpp /tmp/hx_puff.o
g++ -std=c++17 -O1 -g $S -Wall -Wextra -o /tmp/hx_pmtiles_fuzz \
    ../fuzz/fuzz_pmtiles.cpp $M/hx_pmtiles.cpp $M/hx_gunzip.cpp /tmp/hx_puff.o

echo "--- one directory, every tile unique ---"
/tmp/hx_pmtiles_test test.pmtiles
echo "--- leaf directories and deduped runs ---"
/tmp/hx_pmtiles_test big.pmtiles
echo "--- damaged archives ---"
/tmp/hx_pmtiles_fuzz big.pmtiles "${FUZZ_PASSES:-5000}"
