#!/usr/bin/env bash
# Control vs HtmlView benchmark: the same screens built from Control nodes and from HTML and CSS, measured side by side.
#   ./run.sh                          native, Forward+, Vulkan on the real GPU under a hidden Xvfb display
#   ./run.sh --renderer mobile        (or gl_compatibility)
#   ./run.sh --web                    a web export in headed Chrome on the real GPU (needs the web template, see README.md)
#   ./run.sh --check                  exit 1 when HtmlView regressed against baseline.json (ratios to Control, counts, memory)
#   ./run.sh --update-baseline        store this run as the baseline
#   ./run.sh --only hud,list --runs 3 --out <dir>
# Run `pb proc gpu-preflight` first (the card must be free) and read README.md for what the numbers mean.
# Environment: EDITOR_BIN, TEMPLATE_ZIP, SCRATCH (work folder, default a fresh /tmp one), PB.
exec python3 "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/run.py" "$@"
