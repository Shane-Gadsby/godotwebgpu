#!/usr/bin/env bash
# Prints `jobs=<JSON>` for action.yml, and the reasons to stderr.
set -euo pipefail

none() {
	echo "$1" >&2
	echo "jobs=[]"
	exit 0
}

[[ "$FORK" != true ]] || none "A fork's pull request: not on our Mac."
[[ -n "$MAC_RUNNER" && "$HEARTBEAT" =~ ^[0-9]+$ ]] || none "::warning::Our Mac is not running: these wait for GitHub's."
started=$(date -d "$(gh api "$RUN" --jq .run_started_at)" +%s)
age=$((started - HEARTBEAT))
((age <= 180)) || none "::warning::Our Mac was last online ${age}s before this run: these wait for GitHub's."

# The jobs no GitHub Mac has taken: still waiting, or already given up on. In a called workflow the API puts the caller's name in front:
# "🍎 macOS / Editor (target=editor)".
waiting() {
	gh api --paginate "$RUN/attempts/$ATTEMPT/jobs?per_page=100" \
		--jq '.jobs[] | select(.status == "in_progress" or (.status == "completed" and .conclusion != "cancelled")) | .name' |
		jq -R . | jq -sc --argjson jobs "$JOBS" --arg in "$PLATFORM / " \
		'. as $taken | $jobs | map(select(.name as $n | any($taken[]; . == $n or endswith($in + $n)) | not))'
}

end=$((SECONDS + MINUTES * 60))
while true; do
	# One failed look at the API is not an answer: the next one is half a minute away.
	left=$(waiting) || left=""
	[[ "$left" != "[]" ]] || none "GitHub's Macs took every job."
	((SECONDS < end)) || break
	sleep "${POLL:-30}"
done
[[ -n "$left" ]] || none "::warning::GitHub did not say which jobs have started: these wait for its Macs."

echo "Not started by GitHub after $MINUTES minutes: $(jq -r 'map(.name) | join(", ")' <<< "$left"). Our Mac builds them." >&2
echo "jobs=$left"
