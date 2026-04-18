#!/usr/bin/env bash
# Notification hook
# Sends a macOS system notification when Claude Code fires a Notification event.
# The most useful trigger is the permission/idle prompt — lets you step away
# during long builds and get called back when Claude needs input.

input=$(cat)
message=$(echo "$input" | jq -r '.message // "Claude Code needs your attention"')
title="SNES Synth"

# Truncate long messages so the notification banner stays readable
short_msg="${message:0:100}"

osascript -e "display notification \"$short_msg\" with title \"$title\" sound name \"Ping\"" 2>/dev/null || true
exit 0
