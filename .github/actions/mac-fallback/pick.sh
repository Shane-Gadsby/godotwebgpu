#!/usr/bin/env bash
# Prints `jobs=<JSON>` for action.yml, and the reasons to stderr.
set -euo pipefail

none() {
	echo "$1" >&2
	echo "jobs=[]"
	exit 0
}

# In a called workflow the API puts the caller's name in front: "🍎 macOS / Editor (target=editor)".
left=$(gh api --paginate "$RUN/attempts/$ATTEMPT/jobs?per_page=100" --jq '.jobs[] | select(.conclusion == "cancelled") | .name' |
	jq -R . | jq -sc --argjson jobs "$JOBS" --arg in "$PLATFORM / " '. as $ended | $jobs | map(select(.name as $n | any($ended[]; . == $n or endswith($in + $n))))')
[[ "$left" != "[]" ]] || none "GitHub's Macs took every job."
echo "GitHub's Macs did not build: $(jq -r 'map(.name) | join(", ")' <<< "$left")" >&2

[[ "$FORK" != true ]] || none "A fork's pull request: not on our Mac."
[[ -n "$MAC_RUNNER" && "$HEARTBEAT" =~ ^[0-9]+$ ]] || none "::warning::Our Mac is not running, so these are left out."
started=$(date -d "$(gh api "$RUN" --jq .run_started_at)" +%s)
age=$((started - HEARTBEAT))
((age <= 180)) || none "::warning::Our Mac was last online ${age}s before this run, so these are left out."
echo "Our Mac builds them." >&2
echo "jobs=$left"
