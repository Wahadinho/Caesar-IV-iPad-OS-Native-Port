#!/bin/sh
# The original instructions of a translated game function: asm.sh <ADDRESS> [from-line,to-line]
cd "$(dirname "$0")/.."; tools/fn.sh "$1" 100000 | grep -E '^L_|/\* 0x' | grep -v "_flag = " | sed -E 's/^.*\/\* 0x00([0-9A-F]+): (.*) \*\//\1 \2/' | sed -n "${2:-1,200}p"
