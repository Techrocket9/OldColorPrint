#!/bin/bash
# End-to-end tests. No printer needed: the output is checked by the simulator.
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=out/test
mkdir -p "$OUT"
fail=0

echo "== encoder/simulator bit-exact round trip"
./build/test_roundtrip || fail=1

echo "== colour chart through iw2tool (every dither)"
python3 tests/make_chart.py "$OUT/chart.png"
for d in diffusion mbvq bayer spiral spiral45 spiral30; do
    ./build/iw2tool -d "$d" "$OUT/chart.png" -o "$OUT/chart-$d.iw2" -s "$OUT/chart-$d.png" | tee "$OUT/sim.txt"
    grep -q WARNING "$OUT/sim.txt" && fail=1
done
./build/iw2tool -r 72 -g "$OUT/chart.png" -o "$OUT/chart-grey72.iw2" -s "$OUT/chart-grey72.png" | tee "$OUT/sim.txt"
grep -q WARNING "$OUT/sim.txt" && fail=1

echo "== CUPS path: PDF -> cgpdftoraster (with our PPD) -> rastertoiw2"
if command -v cupsfilter >/dev/null; then
    sips -s dpiWidth 144 -s dpiHeight 144 "$OUT/chart.png" --out "$OUT/chart144.png" >/dev/null
    sips -s format pdf "$OUT/chart144.png" --out "$OUT/chart.pdf" >/dev/null 2>&1
    for opts in "ColorModel=RGB" "ColorModel=Gray IWRibbon=Black Resolution=144x72dpi"; do
        args=(); for o in $opts; do args+=(-o "$o"); done
        cupsfilter -p ppd/ImageWriterIIColor.ppd "${args[@]}" -m application/vnd.cups-raster \
            "$OUT/chart.pdf" > "$OUT/page.ras" 2>/dev/null
        PPD=ppd/ImageWriterIIColor.ppd ./build/rastertoiw2 1 test chart 1 "$opts" "$OUT/page.ras" \
            > "$OUT/page.iw2" 2> "$OUT/filter.log" || { cat "$OUT/filter.log"; fail=1; }
        ./build/iw2tool --simulate "$OUT/page.iw2" "$OUT/page.png" | tee "$OUT/sim.txt"
        grep -q WARNING "$OUT/sim.txt" && fail=1
    done
else
    echo "   (cupsfilter not found - skipped)"
fi

if [ $fail -ne 0 ]; then echo "TESTS FAILED"; exit 1; fi
echo "ALL TESTS PASSED (previews in $OUT/)"
