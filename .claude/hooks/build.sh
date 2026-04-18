#!/usr/bin/env bash
# PostToolUse: Edit | Write
# Incremental AU build whenever a C++ source file is modified.
# Prints the last 25 lines of build output so errors surface immediately.
# Exits 0 even on build failure — informs but does not block.

PROJECT_DIR="/Users/d0b01r1/Documents/code/snes-synth"

input=$(cat)
cwd=$(echo "$input" | jq -r '.cwd // ""')
file_path=$(echo "$input" | jq -r '.tool_input.file_path // .tool_input.path // ""')

[[ -z "$file_path" ]] && exit 0
[[ "$file_path" != /* ]] && file_path="$cwd/$file_path"

# Only trigger on source/ C++ files
[[ "$file_path" =~ /source/.*\.(cpp|h|hpp|cc)$ ]] || exit 0

echo "[build] $file_path changed — building SnesSynth_AU..." >&2

tmpfile=$(mktemp)
cmake --build "$PROJECT_DIR/build" \
    --config Debug \
    --target SnesSynth_AU \
    -- -jobs "$(sysctl -n hw.logicalcpu)" >"$tmpfile" 2>&1
build_status=$?

tail -25 "$tmpfile" >&2
rm -f "$tmpfile"

if [[ $build_status -eq 0 ]]; then
    echo "[build] ✓ succeeded" >&2
else
    echo "[build] ✗ failed (exit $build_status)" >&2
fi

exit 0
