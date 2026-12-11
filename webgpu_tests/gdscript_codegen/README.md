# GDScript codegen generators and benchmark

The three differential tests in `modules/gdscript/tests/scripts/runtime/features/` are generated, so changing the
grammar or the codegen they cover means regenerating them here (`webgpu_notes/TASKS.md` §4.131):

```bash
python3 gen_cond_test.py  ../../modules/gdscript/tests/scripts/runtime/features/cond_codegen_differential.gd
python3 gen_cmp_test.py   ../../modules/gdscript/tests/scripts/runtime/features/compare_jump_differential.gd
python3 gen_match_test.py ../../modules/gdscript/tests/scripts/runtime/features/match_codegen_differential.gd
```

`bench.gd` is the micro-benchmark behind the
tables in §4.131: copy it into an empty project and run `godot --headless --path <project> -s bench.gd` on an optimised
editor (not `dev_build`), interleaving the two builds being compared.
