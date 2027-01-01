#!/usr/bin/env bash
# `godot --doctool` over the tree's class XML must change nothing (board task 596). CI's "Check for class reference updates"
# step does the same for upstream's matrix; this is the local one for the fork's own XML, which has lost `default="..."` to
# doctool before (a property hidden or not stored in a fresh instance, an abstract class), kept descriptions on `overrides=`
# members that doctool rewrites self-closed, and drifted from doctool's member order and `&gt;` escaping. The XML is copied to a
# scratch folder, doctool runs there (never in place), and every file that differs, or appears that the tree does not have, is
# printed and fails the run. About 5 seconds.
#
#   run.sh [path to the editor binary]        default: the editor binary in bin/ of this tree
#   MUTATE=1 run.sh                           proves the check can fail: the baseline loses Walk2D.speed's default, as if the
#                                             code had stopped providing it, so doctool's output differs from it
#
# To fix a failure: make the code give doctool the value (ADD_PROPERTY_DEFAULT), or bring the XML to doctool's shape. Never
# hand-edit the XML into something doctool will undo.
set -u
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
godot="${1:-}"
if [ -z "$godot" ]; then
	for c in "$root"/bin/godot.linuxbsd.editor.dev.x86_64 "$root"/bin/godot.linuxbsd.editor.x86_64; do
		# The newest one: a dev binary left from weeks ago does not know the classes added since.
		[ -x "$c" ] && { [ -z "$godot" ] || [ "$c" -nt "$godot" ]; } && godot="$c"
	done
fi
[ -x "$godot" ] || { echo "no editor binary: build one or pass its path"; exit 2; }
godot="$(realpath "$godot")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

mkdir -p "$work/before" "$work/after"
cd "$root" || exit 2
git ls-files -- 'doc/classes/*.xml' 'doc/classes/*/*.xml' 'modules/*/doc_classes/*.xml' 'platform/*/doc_classes/*.xml' > "$work/files.txt"
[ -s "$work/files.txt" ] || { echo "no class XML found"; exit 2; }
xml_count="$(wc -l < "$work/files.txt")"
tar -cf - -T "$work/files.txt" | tar -xf - -C "$work/before"
tar -cf - -T "$work/files.txt" | tar -xf - -C "$work/after"

if [ "${MUTATE:-0}" = 1 ]; then
	sed -i 's/ default="100.0"//' "$work/before/doc/classes/Walk2D.xml"
	cmp -s "$work/before/doc/classes/Walk2D.xml" "$root/doc/classes/Walk2D.xml" && { echo "MUTATE found nothing to change"; exit 2; }
fi

(cd "$work/after" && "$godot" --headless --doctool "$work/after" > "$work/doctool.log" 2>&1) || {
	echo "doctool failed:"; tail -5 "$work/doctool.log"; exit 2; }

if diff -ru "$work/before" "$work/after" > "$work/diff.txt"; then
	echo "OK: doctool changes none of the $xml_count class XML files"
	exit 0
fi
echo "FAIL: doctool changes the class XML (- is the tree, + is doctool):"
grep -E '^(diff|Only in)' "$work/diff.txt" | sed 's/^/  /'
echo
cut -c1-200 "$work/diff.txt" | head -80
exit 1
