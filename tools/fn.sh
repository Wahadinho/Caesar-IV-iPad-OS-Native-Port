#!/bin/sh
# Show a translated function: tools/fn.sh <ADDRESS> [lines]
cd "$(dirname "$0")/.."; f=$(grep -l "^void sub_$1(void) {" work/lift/gen2/recomp_0*.c work/lift/dll/*/recomp_0*.c 2>/dev/null | head -1); [ "$f" ] || { echo "no function $1" >&2; exit 1; }; awk "/^void sub_$1\\(void\\) \\{/{p=1} p{print} p&&/^}/{exit}" "$f" | head -${2:-80}
