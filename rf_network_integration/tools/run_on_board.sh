#!/usr/bin/env bash
# Load the matching bitstream + rf_network.elf onto the Eclypse Z7 over JTAG (no Vitis GUI).
#
#   tools/run_on_board.sh          # program PL, ps7_init, download and start the ELF
#   tools/run_on_board.sh --regs   # while the app runs: read S2MM CR/SR/DA/LENGTH + GIC bits
#
# The bitstream must be the one inside the platform export the ELF was built against
# (Oct 21 2026, sha256 d0a38a9d...). The old Vitis launch pointed at a Sep 29 build
# without the DMA interrupt; this script refuses any other file.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
repo_root=$(cd "$here/../.." && pwd)
xilinx=${XILINX_ROOT:-$HOME/tools/Xilinx/2025.1}
workspace=${VITIS_WORKSPACE:-$repo_root/../vitis_rf_probe}
hw="$workspace/rf_probe_platform/export/rf_probe_platform/hw"
bit=${RF_BIT:-$hw/eclypse_test_wrapper.bit}
ps7="$hw/ps7_init.tcl"
elf="$workspace/rf_network/build/rf_network.elf"
expected_bit=d0a38a9d2d632c405ed952671d5ace7eeccb6d591337980ceac309fce7e882cd
xsdb="$xilinx/Vitis/bin/xsdb"

if [ "${1:-}" = "--regs" ]; then
    exec "$xsdb" "$here/run_on_board.tcl" --regs
fi

for f in "$bit" "$ps7" "$elf"; do
    [ -f "$f" ] || { echo "missing $f" >&2; exit 1; }
done
actual=$(sha256sum "$bit" | cut -d' ' -f1)
if [ "$actual" != "$expected_bit" ]; then
    echo "refusing $bit: sha256 $actual, expected $expected_bit (Oct 21 export)" >&2
    exit 1
fi
echo "bit: $bit (Oct 21 export, verified)"
echo "elf: $elf  $(sha256sum "$elf" | cut -c1-16)"
exec "$xsdb" "$here/run_on_board.tcl" "$bit" "$ps7" "$elf"
