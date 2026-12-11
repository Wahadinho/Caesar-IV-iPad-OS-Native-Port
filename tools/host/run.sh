#!/bin/sh
# Run the host with a time limit, so a loop in lifted code cannot hang the caller.
cd "$(dirname "$0")/../.."; perl -e 'alarm shift; exec @ARGV' ${T:-20} work/host/boot work/lift/C4l.exe
