#!/bin/sh
# Play: no time limit, sound on. The log goes to work/port/play.log.
# Runs the THREADS=1 build, which samples big cities' skeletons on all cores; BIN=work/port/caesar4 plays the one-thread build.
cd "$(dirname "$0")/.."; exec "${BIN:-work/port/caesar4-mt}" "$@" > work/port/play.log 2>&1
