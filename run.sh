#!/bin/sh
[ -f "$(dirname "$0")/local.env" ] && . "$(dirname "$0")/local.env"     # untracked: VITASDK, SHINOBI_ISO (see README)
cd "$(dirname "$0")"; exec timeout 100 ./build/shinobi-host "${SHINOBI_ISO:?set SHINOBI_ISO in local.env}" disc/SLUS_204.59
