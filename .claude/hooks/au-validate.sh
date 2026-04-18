#!/usr/bin/env bash
# Stop hook
# Runs auval to verify the AU bundle is valid after the session ends.
# Async — does not block. Only runs if the plugin binary actually exists.

PLUGIN_BUNDLE="$HOME/Library/Audio/Plug-Ins/Components/SNES Synth.component"

if [[ ! -d "$PLUGIN_BUNDLE" ]]; then
    echo "[auval] $PLUGIN_BUNDLE not found — skipping (build first)" >&2
    exit 0
fi

echo "[auval] Validating aumu Sn01 Snes..." >&2

# auval can be slow; we tail just enough to see pass/fail
tmpfile=$(mktemp)
auval -v aumu Sn01 Snes >"$tmpfile" 2>&1 || true

# Show last 8 lines which contain the PASS/FAIL summary
tail -8 "$tmpfile" >&2
rm -f "$tmpfile"

exit 0
