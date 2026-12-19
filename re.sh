#!/bin/sh
cd "$(dirname "$0")"; mkdir -p gen.new; python3 -I tools/recomp.py disc/SLUS_204.59 gen.new 2>&1 | grep -v 'unsupported: {}' | grep -v liveness
for f in gen.new/*; do cmp -s $f gen/$(basename $f) || cp $f gen/; done; ./mk.sh host 2>&1 | grep -E 'error|FAIL|undefined'
