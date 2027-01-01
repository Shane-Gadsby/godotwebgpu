#!/bin/bash
# usage: godot_run.sh <tag> <dof|mb> ...   one GPU lock hold
export PB_SESSION=w1102-gd
P=/mnt/109313D2109313D2/applications/project-boards/pb
W=/tmp/claude-1000/s/850480888627/scratchpad/w1102
cd /mnt/109313D2109313D2/godot-editors/wt-4
$P lock gpu --name w1102-gd-$1 --wait --ttl 12m --timeout 55m "1102 Godot captures $1" || exit 1
trap "$P unlock gpu --name w1102-gd-$1" EXIT
tag=$1; shift
date +"locked %T"
for s in "$@"; do
  st=$(mktemp -d -p $W st.XXXX)
  XDG_CONFIG_HOME=$st/c XDG_DATA_HOME=$st/d XDG_CACHE_HOME=$st/k PULSE_SINK=claude_silent nice xvfb-run -a -s "-screen 0 1920x1080x24" timeout 500 $W/bin/godot --path $W/gd --resolution 1920x1080 --disable-vsync --fixed-fps 60 --audio-driver Dummy -s capture.gd -- $W/data $W/out/gd_$s $s 2>&1 | grep -E "ADAPTER|DONE|FOV|ERROR|WARNING" | cut -c1-260
done
date +"done %T"
