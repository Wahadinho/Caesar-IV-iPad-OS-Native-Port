#!/bin/sh
# Play: no time limit, sound on. The log goes to work/port/play.log.
cd "$(dirname "$0")/.."; exec work/port/caesar4 "$@" > work/port/play.log 2>&1
