#!/usr/bin/env bash
# PostToolUse: Bash
# Runs ctest when the bash command mentions "test" or "ctest".
# Prevents double-runs if Claude already explicitly ran ctest.

PROJECT_DIR="/Users/d0b01r1/Documents/code/snes-synth"

input=$(cat)
bash_cmd=$(echo "$input" | jq -r '.tool_input.command // ""')

# Skip if ctest was already the command (Claude ran it directly)
if echo "$bash_cmd" | grep -qiE "^\s*ctest\b"; then
    exit 0
fi

# Only trigger when the command string contains "test"
echo "$bash_cmd" | grep -qiE "\btest\b" || exit 0

echo "[test] Detected test-related command — running ctest..." >&2

ctest --test-dir "$PROJECT_DIR/build" \
      --verbose \
      --output-on-failure \
      -C Debug \
      >&2 || echo "[test] ✗ Some tests failed" >&2

exit 0
