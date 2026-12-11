#!/bin/zsh
# Exception comparison: translated game + our runtime (native arm64) against the original bytes + Microsoft's own
# handler (emulated), on the same inputs. Nine input sets; EHODD=1 also feeds small odd numbers.
cd "$(dirname $0)/.."; export PYTHONPATH=tools:third_party/pcrecomp/tools/lift
work/venv/bin/python tools/ehdiff_prep.py && tools/host/build.sh ehdiff || exit 1
for set in 0: 100000: 200000: 300000: 400000: 0:1 500000:1 600000:1 700000:1; do
  export EHSEED=${set%%:*}; [[ -n ${set##*:} ]] && export EHODD=1 || unset EHODD
  work/host/ehdiff work/lift/C4l.exe 2>&1 | grep "^native"
  perl -e 'alarm 200; exec @ARGV' work/venv/bin/python tools/ehdiff_ref.py 2>&1 | cut -c1-400
done
