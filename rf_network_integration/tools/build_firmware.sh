#!/usr/bin/env bash
# Build rf_network.elf from the terminal (the Vitis GUI build does not work on CJ's G14).
#
#   tools/build_firmware.sh            # copy tracked firmware into the Vitis app, then build
#   tools/build_firmware.sh --no-sync  # build whatever is in the Vitis app's src/ as-is
#
# Env overrides: XILINX_ROOT (default ~/tools/Xilinx/2025.1), VITIS_APP
# (default <repo>/../vitis_rf_probe/rf_network).
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
tracked="$here/../firmware/src"
repo_root=$(cd "$here/../.." && pwd)
xilinx=${XILINX_ROOT:-$HOME/tools/Xilinx/2025.1}
app=${VITIS_APP:-$repo_root/../vitis_rf_probe/rf_network}
build="$app/build"
gcc_bin="$xilinx/gnu/aarch32/lin/gcc-arm-none-eabi/bin"
ninja="$xilinx/Vitis/bin/ninja"

[ -d "$build" ] || { echo "no Vitis build dir at $build (set VITIS_APP)" >&2; exit 1; }
[ -x "$ninja" ] || { echo "ninja not found at $ninja (set XILINX_ROOT)" >&2; exit 1; }

# Application sources shared by the tracked copy and the Vitis app.
files=(main.c capture_ring.c capture_ring.h app_config.h dds_control.c dds_control.h
       rf_network.c rf_network.h interrupts.c interrupts.h zmod_calibration.c zmod_calibration.h)

if [ "${1:-}" != "--no-sync" ]; then
    for f in "${files[@]}"; do
        if ! cmp -s "$tracked/$f" "$app/src/$f"; then
            cp -- "$tracked/$f" "$app/src/$f"
            echo "synced $f"
        fi
    done
fi

for f in "${files[@]}"; do
    cmp -s "$tracked/$f" "$app/src/$f" || echo "NOTE: $f differs between tracked and Vitis copies"
done

PATH="$gcc_bin:$PATH" "$ninja" -C "$build"

elf="$build/rf_network.elf"
echo
echo "ELF: $elf"
sha256sum "$elf"
missing=0
elf_strings=$("$gcc_bin/arm-none-eabi-strings" -a "$elf")
for s in 'DMA: foreground serviced pending S2MM' 'CR=0x%08x SR=0x%08x' 'DMA: packet length'; do
    if grep -qF -- "$s" <<<"$elf_strings"; then
        echo "  contains: $s"
    else
        echo "  MISSING:  $s"; missing=1
    fi
done
exit $missing
