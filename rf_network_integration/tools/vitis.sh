#!/usr/bin/env bash
# Start Vitis 2025.1 so that it works on Linux distributions newer than the ones
# AMD supports (e.g. Ubuntu 26.04). Without this, platform creation/build fails with
#   "package require sdtgen FAILED ... libtinfo.so.5: cannot open shared object file"
# and the IDE then reports "The Platform 'rf_probe_platform' does not exist in the repository".
# Vitis ships its own libtinfo.so.5; this exposes only that one library to it.
#
#   tools/vitis.sh                                  # open the Vitis IDE
#   tools/vitis.sh -w vitis_workspace               # open a workspace
#   tools/vitis.sh -s vitis/create_workspace.py     # create the workspace from the repo
#
# Env override: XILINX_ROOT (default ~/tools/Xilinx/2025.1).
set -euo pipefail
xilinx=${XILINX_ROOT:-$HOME/tools/Xilinx/2025.1}
vitis="$xilinx/Vitis/bin/vitis"
[ -x "$vitis" ] || { echo "Vitis not found at $vitis (set XILINX_ROOT)" >&2; exit 1; }

if ! ldconfig -p 2>/dev/null | grep -q 'libtinfo\.so\.5 '; then
    bundled="$xilinx/Vitis/lib/lnx64.o/Rhel/9/libtinfo.so.5"
    [ -f "$bundled" ] || { echo "missing $bundled; install libtinfo5 instead" >&2; exit 1; }
    compat="${XDG_CACHE_HOME:-$HOME/.cache}/rf_vitis_compat"
    mkdir -p "$compat"
    ln -sfn "$bundled" "$compat/libtinfo.so.5"
    export LD_LIBRARY_PATH="$compat${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi
exec "$vitis" "$@"
