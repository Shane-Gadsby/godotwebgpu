# 1102 capture scripts

Order: `gen.py <data>`, Godot `--headless -s dump_torture.gd -- <data>`, `sky_hdr.py <data>/sky.hdr`, `unreal_cmd.sh unreal_setup.py <log>` (headless), `unreal_render.sh <tag> <jobs>`, `godot_run.sh <tag> dof mb`, `post.py <scratch> aa|dof|mb`, `aa_look.py`, `regions.py`.

The paths at the top of the shell scripts and in `post.py`, `aa_look.py` and `regions.py` point at the session's scratch folder and at the earlier `aa_bench.gd` output: edit them before reuse. The Unreal project needs only the Python, Movie Render Pipeline and Sequencer Scripting plugins, with `r.DynamicGlobalIlluminationMethod=0`, `r.ReflectionMethod=0` and SM6 in its `DefaultEngine.ini`.
