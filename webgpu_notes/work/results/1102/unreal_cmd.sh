#!/bin/bash
# usage: unreal_cmd.sh script.py log   (null RHI, no GPU)
export W=/tmp/claude-1000/s/850480888627/scratchpad/w1102
exec timeout 1800 nice /mnt/slow-storage-1/unreal-editors/5.9.0/Engine/Binaries/Linux/UnrealEditor-Cmd $W/unreal/proj/T.uproject -nullrhi -unattended -nosplash -nosound -run=pythonscript -script="$1" > "$2" 2>&1
