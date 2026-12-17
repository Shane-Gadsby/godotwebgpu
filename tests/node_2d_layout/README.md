# Node2D layout in the editor

`run.sh` drives the **Align in parent** popup of the 2D editor's toolbar and the **Layout** group of the inspector in a
windowed editor under Xvfb, with real clicks and a real handle drag, on a scratch copy of `project/`. It prints one
`[LAYOUT-TEST] <check> PASS|FAIL` line per check and exits with the number of failures. `SHOTS=<dir>` saves screenshots.

The engine side (sizes, origin, alignment maths, what a scene stores) is covered by the unit tests:
`bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[Node2D]*"`.
