#!/bin/sh

DOSBOX=""
SLED="${SLED:-$(pwd)}"

for candidate in dosbox dosbox-x dosbox-staging; do
    if command -v "$candidate" >/dev/null 2>&1; then
        DOSBOX="$candidate"
        break
    fi
done

if [ -z "$DOSBOX" ]; then
    echo "Error: No DOSBox found (dosbox, dosbox-x, or dosbox-staging)" >&2
    exit 1
fi

$DOSBOX -c "config -set cpu cycles=50000" -c "mount q $SLED" -c "mount r $(pwd)" -c "r:" -c "q:\SLED $@" -c "exit"
