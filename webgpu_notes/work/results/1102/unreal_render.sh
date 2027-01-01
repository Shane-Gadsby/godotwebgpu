#!/bin/bash
# usage: unreal_render.sh <tag> <jobs,comma> [timeout_s]   one Unreal run under one GPU lock hold
export PB_SESSION=w1102-unreal
P=/mnt/109313D2109313D2/applications/project-boards/pb
export W=/tmp/claude-1000/s/850480888627/scratchpad/w1102
cd /mnt/109313D2109313D2/godot-editors/wt-4
$P lock gpu --name w1102-unreal-$1 --wait --ttl 12m --timeout 28m "1102 Unreal captures $1" || exit 1
trap "$P unlock gpu --name w1102-unreal-$1" EXIT
date +"locked %T"
rm -f $W/unreal/proj/Saved/Logs/T.log
JOBS="$2" PULSE_SINK=claude_silent timeout ${3:-570} nice xvfb-run -a -s "-screen 0 1920x1080x24" /mnt/slow-storage-1/unreal-editors/5.9.0/Engine/Binaries/Linux/UnrealEditor $W/unreal/proj/T.uproject -RenderOffscreen -unattended -nosplash -nosound -NoLiveCoding -ExecCmds="py $W/scripts/unreal_render.py" > $W/unreal/render_$1.log 2>&1
echo rc=$?
date +"done %T"
cp $W/unreal/proj/Saved/Logs/T.log $W/unreal/$1.editor.log
grep -a "CAP\|Traceback\|LogPython: Error\|Failed to compile\|Fatal" $W/unreal/$1.editor.log | cut -c1-250 | head -30
ls $W/out/unreal/ 2>/dev/null; for d in $W/out/unreal/*; do echo "$d $(ls $d | wc -l)"; done
