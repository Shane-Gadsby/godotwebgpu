# Scene shader variant guards

Native Vulkan Forward+. One scene that turns on the features whose code goes into every scene shader variant (weather,
shadow clipmaps, SDFGI) next to a `shadows_disabled` material, and fails if any variant of the scene shader does not
compile. Each feature's own tier ran with the other features off, so none of them compiled the SDFGI voxelisation pass
with weather on, or a `shadows_disabled` material with clipmaps on (`webgpu_notes/TASKS.md` §3 trap 125).

    webgpu_tests/scene_variant_guards/run.sh bin/godot.linuxbsd.editor.dev.x86_64

Against 28c2ea1b1f it fails with `'weather_mask_texture' : undeclared identifier`, `'quick_hash' : no matching
overloaded function found` and an abort. The atmosphere (shafts, a moon, stars) is in it too. Add a new feature that puts code in the scene shader to this scene.
