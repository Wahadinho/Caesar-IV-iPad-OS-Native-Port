#!/bin/sh
# Run the port with a time limit: T=seconds port/run.sh [game arguments]. TRACE, SHOT, SIZE and QUIT_AFTER pass through.
cd "$(dirname "$0")/.."; exec perl -e 'alarm shift; exec @ARGV' "${T:-60}" work/port/caesar4 "$@"
