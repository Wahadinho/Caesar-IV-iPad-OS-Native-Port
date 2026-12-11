#!/bin/sh
# Build, then run: port/go.sh, with the same variables as run.sh.
cd "$(dirname "$0")/.."; make -f port/Makefile ${DLLS:+DLLS="$DLLS"} -j8 2>&1 | grep -E "error|undefined|Undefined|Error|referenced|duplicate" && exit 1; exec port/run.sh "$@"
