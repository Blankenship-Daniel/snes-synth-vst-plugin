#!/usr/bin/env bash
# PostToolUse: Edit | Write
# Runs clang-format -i on any C++ file just written inside source/.
# Non-blocking — always exits 0.

set -euo pipefail

input=$(cat)
cwd=$(echo "$input" | jq -r '.cwd // ""')
file_path=$(echo "$input" | jq -r '.tool_input.file_path // .tool_input.path // ""')

[[ -z "$file_path" ]] && exit 0

# Resolve to absolute
[[ "$file_path" != /* ]] && file_path="$cwd/$file_path"

# Only act on C++ source files inside source/
[[ "$file_path" =~ /source/.*\.(cpp|h|hpp|cc)$ ]] || exit 0
[[ -f "$file_path" ]] || exit 0

# Prefer PATH, fall back to Xcode toolchain
CLANG_FORMAT=$(command -v clang-format 2>/dev/null \
    || echo "/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin/clang-format")

if [[ ! -x "$CLANG_FORMAT" ]]; then
    echo "[clang-format] not found — skipping" >&2
    exit 0
fi

"$CLANG_FORMAT" -i "$file_path" && echo "[clang-format] formatted $file_path" >&2
exit 0
