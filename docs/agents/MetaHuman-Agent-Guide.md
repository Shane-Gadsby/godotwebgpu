# MetaHuman importer: agent guide

For an AI coding agent that imports an Epic MetaHuman export into an Estragon project, drives its face and body, or tunes its hair.

- **Scope:** the importer (`modules/metahuman/`), its import options, and its four runtime classes. How to light or render the
  character is in the rendering guide. The licence of the character is Epic's, not ours: tell the user to read it before they ship one.
- **Last checked against:** commit `283b19100ab` (editor build `661bade8a`), 2026-12-22. No MetaHuman export ships in the repo, so the
  checker proves the class API, the option names, and the examples that need no export; the importer's output itself is
  checked only by `webgpu_tests/metahuman/run.sh <export.zip>` against a real export.
- **Human docs:** [Importing MetaHumans](https://shane-gadsby.github.io/estragon-docs/tutorials/assets_pipeline/importing_3d_scenes/importing_metahumans.html);
  background: wiki [MetaHumans](https://github.com/Shane-Gadsby/godotwebgpu/wiki/MetaHumans); `webgpu_notes/TASKS.md` section 2.33 holds the
  formats, the measured numbers and why each choice was made.
- **Tests in the repo:** `webgpu_tests/metahuman/run.sh <export.zip> [--shots] [--export]` (`verify.gd`, `nan_check.gd`).

## Rules

1. **Import `head.dna` for the whole character, `body.dna` for the body alone.** The importer is a scene importer
   (`EditorSceneFormatImporterMetaHuman`): put the export folder in `res://` and Godot imports the `.dna` file into a
   `PackedScene`. `load("res://ava/head.dna")` returns it; you instance it like any scene.
2. **Keep the export's folder structure.** The importer reads `CharacterAssemblyManifest.json` (clothing, textures, which skin
   triangles the clothing hides), `Clothing/*.fbx`, `Grooms/*.abc`, and the textures from beside the DNA file. Without the manifest
   the rigs and meshes import with untextured materials.
3. **Animate the main joints as usual, and the face through controls.** The importer adds one `Skeleton3D` and a `MetaHumanRig`
   (a `SkeletonModifier3D`) that runs after animation and before skinning. The body rig adds the corrective joints for you. The
   face is driven by `rig.set_control("CTRL_expressions.jawOpen", 0.5)` or by animation tracks on `expressions/...` and
   `face_board/...` properties.
4. **A newer MetaHuman importer imports existing characters again by itself**, when the project is opened in the editor or
   with `godot --headless --path <project> --import`. The importer's version is `scene_importer_version` in the `metadata` line
   of `head.dna.import` and `body.dna.import`: commit the changed files. Your import options are kept, the look may change, and
   that first start takes longer. Only `.dna` files are affected, not other 3D scenes. An editor from before this (30 December
   2026 or older) keeps the old character: select `head.dna` in the FileSystem dock and press **Reimport**. The **shaders** are not baked into each character: every
   imported MetaHuman references one file per shader in `res://metahuman_shaders/`, so reimporting any one of them brings them all up to date. Commit that folder with the
   project. A file you edit there is kept (and warned about once it differs from the editor's); delete it to get the editor's
   back.
5. **Only Alembic files in the Ogawa format are read** (not HDF5), and the importer has been tested with a single MetaHuman.
   Do not promise another export imports.
6. **Match DNA meshes to materials by mesh name** if you touch the importer. The manifest's per-mesh list is wrong from LOD 3 down.
7. **Units and axes:** DNA is Y-up in centimetres, grooms are `(x, z, y)` in centimetres. The importer converts; scripts that
   read raw DNA data must too.

## Working with the imported scene

```gdscript check
extends Node3D

var rig: MetaHumanRig
var hair: Array[MetaHumanHairSimulator] = []


func _ready() -> void:
	var scene: PackedScene = load("res://ava/head.dna")
	var character: Node3D = scene.instantiate()
	add_child(character)
	rig = character.find_children("*", "MetaHumanRig", true, false)[0]
	for node in character.find_children("*", "MetaHumanHairSimulator", true, false):
		hair.append(node as MetaHumanHairSimulator)


func smile_and_open(amount: float) -> void:
	# Raw expression controls drive the face by default (control_mode = CONTROL_MODE_EXPRESSIONS).
	rig.set_control("CTRL_expressions.jawOpen", amount)
	print(rig.get_control("CTRL_expressions.jawOpen"), " of ", rig.get_control_names().size(), " controls")


func use_face_board() -> void:
	rig.control_mode = MetaHumanRig.CONTROL_MODE_FACE_BOARD
	rig.reset_controls()


func after_teleport() -> void:
	# A jump of more than teleport_distance (0.3 m) or a turn past teleport_angle carries the hair by
	# itself; this is for smaller ones that should not swing it.
	for simulator in hair:
		simulator.teleport()
```

The rig and the hair classes also work on a skeleton you build yourself. This script runs headless and needs no export:

```gdscript res://run/metahuman_api.gd
extends SceneTree

var failures := 0


func check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


func _initialize() -> void:
	run.call_deferred()


func run() -> void:
	var skeleton := Skeleton3D.new()
	skeleton.add_bone("root")
	skeleton.add_bone("head")
	skeleton.set_bone_parent(1, 0)
	root.add_child(skeleton)

	# The rig is a SkeletonModifier3D: it must be a child of the Skeleton3D it poses.
	var rig := MetaHumanRig.new()
	skeleton.add_child(rig)
	check(rig is SkeletonModifier3D, "MetaHumanRig is a SkeletonModifier3D")
	check(rig.control_mode == MetaHumanRig.CONTROL_MODE_EXPRESSIONS, "the default control mode is the raw expressions")
	check(rig.body_lod == -1 and rig.face_lod == -1, "LOD -1 means: pick by camera distance")
	check(rig.get_current_face_lod() == -1, "no LOD is evaluated before the first frame with a DNA")
	var dna := MetaHumanDNA.new()
	check(not dna.is_valid() and dna.get_joint_count() == 0, "an empty MetaHumanDNA is not valid")

	# A groom's guide curves: 4 points per guide, rest shape in skeleton space, the root skinned to bone 1.
	var simulation := MetaHumanHairSimulation.new()
	simulation.point_count = 4
	simulation.rest_points = PackedVector3Array([Vector3(0, 1, 0), Vector3(0, 0.9, 0), Vector3(0, 0.8, 0), Vector3(0, 0.7, 0)])
	simulation.root_bones = PackedInt32Array([1, 0, 0, 0])
	simulation.root_weights = PackedFloat32Array([1, 0, 0, 0])
	check(simulation.get_guide_count() == 1, "four rest points of a four-point guide make one guide")
	var hair := MetaHumanHairSimulator.new()
	hair.simulation = simulation
	skeleton.add_child(hair)
	for i in 30:
		await process_frame
	check(hair.simulating and hair.get_max_offset() < 0.001, "idle hair keeps exactly its groomed shape")
	check(hair.substeps == 2 and hair.iterations == 3 and is_equal_approx(hair.damping, 0.1), "solver defaults: 2 substeps, 3 iterations, damping 0.1")
	check(hair.gravity == Vector3(0, -9.8, 0) and hair.wind == Vector3.ZERO, "gravity is world space, wind is an extra acceleration")
	hair.reset()
	quit(1 if failures else 0)
```

## Import options

Set in the **Import** dock (or the `.import` file's `[params]`) for `head.dna` and press **Reimport**.

| Option | Type, range | Default | Effect |
|---|---|---|---|
| `metahuman/include_body` | bool | `true` | Body with the head |
| `metahuman/include_clothing` | bool | `true` | Imports `Clothing/*.fbx` and binds it to the DNA skeleton |
| `metahuman/hide_skin_under_clothing` | bool | `true` | Removes the skin triangles the manifest says are hidden |
| `metahuman/lods/face_lod_count` | int 1-8 | `8` | Head LODs, switched by visibility ranges |
| `metahuman/lods/body_lod_count` | int 1-4 | `4` | Body LODs |
| `metahuman/lods/distance_scale` | float 0.1-10 | `1.0` | Scales the LOD switch distances |
| `metahuman/materials/subsurface_scattering` | bool | `true` | Subsurface scattering in the skin material. The radius is in metres (the skin shader's `subsurface_radius`, 0.016, weighted by the Scatter map), the same at every distance whatever the project settings; Forward+ only. The blur is of the light only: the base colour is applied afterwards, so freckles and lip edges stay sharp. Light also comes through thin parts (`transmittance_color`, `transmittance_amount`; the light behind needs shadows). Highlights use two specular lobes (`specular_lobe_roughness`, `specular_lobe_mix`: Unreal's MetaHuman profile). Teeth, gums, and tongue scatter too (the teeth shader's `subsurface_radius`, 0.002) |
| `metahuman/materials/eye_scatter` | bool | `true` | The white of the eye scatters light (the eye shader's `subsurface_radius`, 0.0015) in the skin's mode, so lid skin and white blend at the lid margin; the iris stays sharp. Needs `subsurface_scattering` and Forward+ |
| `metahuman/materials/skin_detail_size` | float 0.002-0.05 m | `0.012` | Skin one repeat of the pore normal map covers; scaled to each mesh's UV density |
| `metahuman/materials/wrinkle_masks` | folder | `res://metahuman_wrinkle_masks` | Unreal's ten wrinkle region masks. With them the face's LOD 0 creases and flushes as the rig moves; without them it does not (see "Wrinkle maps") |
| `metahuman/materials/region_pores` | bool | `true` | With Unreal's pore maps in the `wrinkle_masks` folder, the head shows different pores by region and glossier lips (see "Pores and lips") |
| `metahuman/hair/scalp` | None, Shell, Strands | Strands | Strands up close in up to three distance steps, then a baked opaque shell; Shell is the shell alone |
| `metahuman/hair/scalp_strand_fraction` | float 0.02-1 | `0.4` | Fraction of scalp strands kept up close (half of it from 1.5 m, a quarter from 3 m) |
| `metahuman/hair/scalp_strand_points` | int 4-64 | `10` | Average points per scalp strand: curly strands get more, straight ones fewer |
| `metahuman/hair/scalp_strand_distance` | float 0.5-20 m | `6.0` | Distance at which the shell takes over from the strands (it appears lock by lock from 0.9 of it, and the strands are gone by 1.15 of it). Before 1.5 m and 3 m the strands thin, one by one, to half as many of twice the width. Nothing fades, so hair stays in the depth prepass at every distance. All as for a 1080 line view at 75 degrees: a narrower lens or a taller picture pushes them out (`MetaHumanRig.lod_by_screen_size`). A character imported before this needs a Reimport |
| `metahuman/hair/scalp_strand_coverage` | Solid, Hashed (needs TAA) | Solid | How strand coverage is drawn |
| `metahuman/hair/dynamic` | bool | `true` | Adds a `MetaHumanHairSimulator` for the scalp hair, unless the export's manifest says Unreal does not simulate that groom |
| `metahuman/hair/guide_points` | int 4-64 | `16` | Points per simulated guide |
| `metahuman/hair/strand_pass` | bool | `false` | Also draws the scalp hair strand by strand at its true width in a running Forward+ game (below) |
| `metahuman/hair/density_shadow` | bool | `true` | The hair shadows itself from each light, from a grid of how much hair is where ([Hair shadows](#hair-shadows)); off, one baked number per strand point |
| `metahuman/hair/skin_occlusion` | bool | `true` | Skin and eye shells are darker near hair, brows, and lashes |
| `metahuman/hair/skin_occlusion_density` | float 0-10 | `3.0` | How fast that darkening grows with the hair above |
| `metahuman/hair/skin_occlusion_light` | float 0-1 | `0.7` | How much of it direct light takes too |
| `metahuman/hair/scalp_mask` | bool | `true` | The head's skin is darker and less glossy where scalp and brow strands grow |
| `metahuman/hair/eyebrows` | None, Strands | Strands | Eyebrow groom |
| `metahuman/hair/eyelashes` | DNA Cards, Strands | Strands | The groom, or the DNA's cards |
| `metahuman/hair/fuzz` | None, Strands | None | Fine facial hair groom: lit as the skin under it, so it shows mostly against the light. About 178,000 triangles a character, faded out from 0.6 to 0.9 m (for a 75 degree lens at 1080 lines: 1.3 to 1.9 m at 40 degrees) |
| `metahuman/hair/beard` | None, Strands | Strands | Beards, moustaches, and grooms of other names |
| `metahuman/hair/strand_fraction` | float 0.05-1 | `1.0` | Fraction of eyebrow, eyelash, and fuzz strands kept |
| `metahuman/hair/shell_voxel_size_mm` | float 1-10 | `3.0` | Voxel size of the hair shell |
| `metahuman/hair/shell_triangles` | int 500-100000 | `8000` | Triangles the shell is simplified to |
| `metahuman/textures/configure_import` | bool | `true` | First use only: VRAM compressed, size limited, normal maps flagged and converted from DirectX. Your later changes are kept. |
| `metahuman/textures/max_size` | No Limit, 512 to 8192 | `2048` | The size limit `configure_import` applies |
| `metahuman/textures/high_quality_color` | bool | `true` | `configure_import` compresses color and wrinkle maps as BC7 (ASTC on mobile), about twice the size of BC1 and without its colored blocks. A project imported by an older version gets it on the next Reimport |

A separate option on an **FBX** (for clothing you instance yourself under the character's `Skeleton3D`): `metahuman/bind_to_dna`,
a path to the character's `head.dna`, empty by default. The import then matches every skin bind to the DNA bones: equal names
match, names differing only in case are renamed to the DNA's spelling (`Root` becomes `root`), a bind with no bone and no
weights is dropped, and one with weighted vertices is kept with a warning (those vertices follow the first bone). Attach the
mesh by setting its `MeshInstance3D.skeleton` to the character's `Skeleton3D`. A clothing mesh copied into a scene before the
reimport keeps its old `Skin`: copy it again.

<!-- check:source -->
`modules/metahuman/editor/editor_scene_importer_metahuman.cpp` `metahuman/include_body` `metahuman/include_clothing` `metahuman/hide_skin_under_clothing` `metahuman/lods/face_lod_count` `metahuman/lods/body_lod_count` `metahuman/lods/distance_scale` `metahuman/materials/subsurface_scattering` `metahuman/materials/skin_detail_size` `metahuman/materials/wrinkle_masks` `metahuman/materials/region_pores` `metahuman/hair/scalp` `metahuman/hair/scalp_strand_fraction` `metahuman/hair/scalp_strand_points` `metahuman/hair/scalp_strand_distance` `metahuman/hair/scalp_strand_coverage` `metahuman/hair/dynamic` `metahuman/hair/guide_points` `metahuman/hair/strand_pass` `metahuman/hair/density_shadow` `metahuman/hair/skin_occlusion` `metahuman/hair/skin_occlusion_density` `metahuman/hair/skin_occlusion_light` `metahuman/hair/scalp_mask` `metahuman/hair/eyebrows` `metahuman/hair/eyelashes` `metahuman/hair/fuzz` `metahuman/hair/beard` `metahuman/hair/strand_fraction` `metahuman/hair/shell_voxel_size_mm` `metahuman/hair/shell_triangles` `metahuman/textures/configure_import` `metahuman/textures/max_size` `metahuman/textures/high_quality_color` `metahuman/materials/eye_scatter`
`modules/metahuman/editor/metahuman_clothing_binds.cpp` `metahuman/bind_to_dna`

## The runtime classes

| Class | Purpose and key API |
|---|---|
| `MetaHumanRig` (`SkeletonModifier3D`) | Evaluates both rigs with RigLogic after animation. `body_dna`, `face_dna` (`MetaHumanDNA`), `control_mode` (`CONTROL_MODE_EXPRESSIONS` = 0 raw `expressions/*`, `CONTROL_MODE_FACE_BOARD` = 1 `face_board/*`), `set_control(name, value)` (expressions 0 to 1), `get_control(name)`, `get_control_names()`, `reset_controls()`, `body_lod` / `face_lod` (-1 = by camera distance, else fixed), `body_lod_distances`, `face_lod_distances`, `lod_by_screen_size` (default true: the distances are for a 75 degree lens at 1080 lines; the rig rescales the meshes' visibility ranges for other lenses and resolutions, with 10% hysteresis, using its own viewport's camera), `get_current_body_lod()`, `get_current_face_lod()`. Face controls are also properties (`expressions/CTRL_expressions.*`, `face_board/*`) that animation tracks can key. Names of driver inputs such as `head.qx` are not in `get_control_names()`: the rig reads them from the skeleton. |
| `MetaHumanDNA` (`Resource`) | The rig data without geometry. `data` (bytes from `strip_geometry()`), `is_valid()`, `get_joint_count()`, `get_joint_name(i)`, `get_lod_count()`, `get_gui_control_names()`, `get_raw_control_names()`, `get_animated_map_names()` (wrinkle and blood flow channels, in the order of `MetaHumanRig.get_animated_map_weights()`), static `strip_geometry(full_dna)`. RigLogic compiles when `data` is set, so while the resource loads (off the main thread with `ResourceLoader.load_threaded_request`), and every rig using the resource shares it. |
| `MetaHumanHairSimulator` (`SkeletonModifier3D`) | Position-based guide simulation at a fixed 60 x `substeps` steps per second. `simulation`, `hair_meshes` (NodePaths of `MeshInstance3D`), `simulating` (false holds the rest shape and follows the head rigidly), `gravity` (0, -9.8, 0; the groom already includes gravity along the head's own down, so only the difference moves hair: upright idle hair is exactly the groom, tilted hair swings toward world down), `wind`, `damping` 0.1, `root_stiffness` 0.6, `tip_stiffness` 0.02, `substeps` 2, `iterations` 3, `simulation_distance` 3.5, `lod_distance` 2.5 (past it, as seen through a 75° lens in a 1080 line view, one guide in four is stepped at half the substeps and the rest move with the most similar one; blended over 0.5 s; 0 is full detail everywhere), `cull_off_screen` true, `teleport_distance` 0.3 and `teleport_angle` 60°, `teleport()`, `reset()` (groomed shape, free), `rebind_materials()`, `get_max_offset()`, `get_mean_offset()` in metres, `get_guide_offsets()` (what the shaders draw, skeleton space). Each hair mesh gets its own material copy, so several characters move independently. |
| `MetaHumanHairSimulation` (`Resource`) | The guides: `point_count` 16, `rest_points` (guide `g`, point `p` at `g * point_count + p`; point 0 is the root), `root_bones` (four per guide), `root_weights`, `collider_bones`, `collider_offsets`, `collider_radii`, `get_guide_count()`. The importer builds it. |

| `MetaHumanHairShadow` (`SkeletonModifier3D`) | Keeps the hair's density grids on the head. `head_bone`, `hair_density`, `skin_density` (`MetaHumanHairDensity`), `hair_meshes`, `skin_meshes` (NodePaths). The importer adds it; you set nothing |

<!-- check:api -->
`MetaHumanHairShadow` `head_bone` `hair_density` `skin_density` `hair_meshes` `skin_meshes`
`MetaHumanRig` `body_dna` `face_dna` `control_mode` `body_lod` `face_lod` `body_lod_distances` `face_lod_distances` `lod_by_screen_size` `set_control` `get_control` `get_control_names` `reset_controls` `get_current_body_lod` `get_current_face_lod` `CONTROL_MODE_EXPRESSIONS` `CONTROL_MODE_FACE_BOARD`
`MetaHumanDNA` `data` `is_valid` `get_joint_count` `get_joint_name` `get_lod_count` `get_gui_control_names` `get_raw_control_names` `get_animated_map_names` `strip_geometry`
`MetaHumanHairSimulator` `simulation` `hair_meshes` `simulating` `gravity` `wind` `damping` `root_stiffness` `tip_stiffness` `substeps` `iterations` `simulation_distance` `lod_distance` `cull_off_screen` `teleport_distance` `teleport_angle` `reset` `teleport` `rebind_materials` `get_max_offset` `get_mean_offset` `get_guide_offsets` `get_steps_run` `get_uploads`
`MetaHumanHairSimulation` `point_count` `rest_points` `root_bones` `root_weights` `collider_bones` `collider_offsets` `collider_radii` `get_guide_count`
`SkeletonModifier3D`
`EditorSceneFormatImporterMetaHuman`

## Gaze, blinks, and expressions

`MetaHumanRig` turns the eyes to a target, blinks, and adds named poses itself. Do not compute the eye look controls or time
blinks in game code. None of it writes the controls, so it mixes with an `AnimationPlayer`; the face is built in this order:

1. The controls, as your code and then animation left them.
2. Weighted presets are added (never above 1).
3. The gaze replaces the `eyeLook*` controls by `look_weight`.
4. A blink closes the lids the rest of the way, then gives them back.

```gdscript res://run/metahuman_face.gd
extends SceneTree

func _initialize() -> void:
	var rig := MetaHumanRig.new()
	rig.look_target = NodePath("../Camera")  # Any Node3D. Or look_position with look_position_enabled.
	rig.auto_blink = true
	rig.blink_seed = 3  # 0 (the default) is random.
	rig.blink()
	rig.set_preset("smile", 0.6)
	rig.set_preset("viseme_aa", 1.0)
	rig.set_preset("viseme_aa", 0.0)
	var failures := 0
	if not is_equal_approx(rig.get_preset("smile"), 0.6) or not rig.get_preset_names().has("viseme_PP"):
		failures += 1
		printerr("FAIL presets")
	if not is_equal_approx(rig.blink_duration, 0.15) or rig.look_weight != 1.0:
		failures += 1
		printerr("FAIL defaults")
	rig.clear_presets()
	rig.free()
	quit(failures)
```

- Built-in presets: `smile`, `frown`, `surprise`, `anger`, `sadness`, and 14 visemes `viseme_PP` FF TH DD kk CH SS nn RR aa E I O U
  (Oculus Lipsync's names). Key them in an `AnimationPlayer` as `preset_weights/<name>`. For your own, edit
  `MetaHumanFacePresets.create_default()` and assign it to `face_presets`.
- The upper lids already follow the eyes: the DNA's eye look controls move them. Do not add lid controls for gaze. A target far
  below nearly closes the eyes as seen from in front.
- The rig turns eyes only. Turn the head yourself for targets more than about 30 degrees off.
- `get_control()` is the control alone; `get_final_control(name)` is what the face was evaluated with.
- CPU per character at head LOD 0 (desktop, editor build): about 20 µs a frame while nothing changes, gaze on a still target
  the same; about 80 µs while the target moves and 170 µs in a frame of a blink (RigLogic evaluates again, as for any control).

<!-- check:api -->
`MetaHumanRig` `look_target` `look_position` `look_position_enabled` `look_weight` `blink` `is_blinking` `get_blink_amount` `blink_duration` `auto_blink` `auto_blink_interval_min` `auto_blink_interval_max` `blink_seed` `face_presets` `set_preset` `get_preset` `get_preset_names` `clear_presets` `get_final_control`
`MetaHumanFacePresets` `presets` `get_preset_names` `create_default`

## Hair shadows

On by default, all from the import options above; reimport to bring an older project up to date. They work in every
renderer and need no light or shadow settings.

The grids are kept on the head by the `HairShadow` node. While it is inactive, out of the tree or freed, hair and skin are
shaded as if there were no grid (hair by its baked occlusion, skin with no darkening from the hair), and switching it on
brings the grids back. You do not need to switch it off to hide a character. Reimport a character imported before this.

- **On the hair** (`density_shadow`): scalp strands and the shell march a 3 mm grid of the groom and the head towards each
  light (10 texture reads a light a pixel). `self_shadow_density` (1.0) on the hair's `ShaderMaterial` makes it deeper or
  lighter. The shadows-only shell still casts the hair's shadow on the skin and the room; strands look shadow maps up
  `shadow_receive_offset` (0.01 m) outside themselves so it doesn't black them out.
- **Light scattered in the hair**: the same count drives dual scattering (Zinke et al. 2008): what comes through the hairs
  in front keeps each one's colour, and the hairs behind send some back, so blond, red, and grey hair get depth of colour
  and glow when lit from behind. `scatter` (0.35) on the hair's material scales the light sent back. With less than one
  hair in the way the older stand-in term is used. Ribbons, shell, and strand pass share one model
  (`modules/metahuman/shaders/metahuman_hair_model_inc.glsl`), which never gives back more light than it receives. Reimport
  the character to get it (the strand pass changes with the engine alone). Area lights light ribbons, shell, and strands
  with the same model (round highlight whatever the shape); reimport an older character.
- **On the skin** (`skin_occlusion`): the same march from the skin along its bent normal, through a grid of every groom
  without the head. `hair_occlusion_density` and `hair_occlusion_light` are uniforms of the skin and eye shell materials.
  Fuzz takes it too, three times as dense, and where its skin faces the camera it fades out under hair, or it would
  sparkle there; at the face's outline it stays, so a light from behind catches it.
- **On the scalp** (`scalp_mask`): a mask of the strand roots in the head's UVs. `scalp_darkening` (0.7), `scalp_tint` and
  `scalp_brow_share` (0.2, the brows' part of it) on the head's skin material.

The grids are rigid with the head bone, so long hair lying on the shoulders is shadowed as if it moved with the head. A
material you put on a hair or skin mesh gets the grid by itself if its shader declares `hair_density`,
`hair_grid_origin`, and `hair_grid_extent`.

## The strand hair pass

Off by default, twice: the import option writes the strands, and the project setting `rendering/hair/strand_pass`
draws them. With the option on, the importer adds a `MetaHumanStrandHair` node per scalp groom under the skeleton,
holding a `MetaHumanStrandData` resource (every strand and a density grid, `MetaHumanHairDensity`). Brows, lashes,
beard, moustache, and fuzz get one each (`rendering/hair/strand_face_hair`, on; reimport an older character; at true width
brows and lashes look paler than the ribbons, which make their coverage up. The importer widens a groom to the
manifest's Hair Width, the widest strand in Unreal, when the file's strands are narrower, which Ava's brows are). `rendering/hair/strand_quality` is Ribbons (0, default on phones), Reduced
(1: half resolution, half the strands) or Full (2, default). `rendering/hair/strand_shadows` (on) draws the sun's shadow of
the scalp hair from the strands; other lights and shadow clipmaps keep the ribbon caster. It is cheap even for a crowd
(twelve heads, four cascades, 1080p, RTX 4080 SUPER: 0.3 ms of card time and about 0.1 ms of render CPU), so it is not the
thing to turn off for speed. GTX 1080, 1080p, MSAA 2x, whole
frame, ribbons / Reduced / Full: head at 1 m 6.1 / 10.5 / 15.2 ms, at 3 m 4.7 / 4.8 / 6.4, close up 10.3 / 39.9 / 50.7
(the newer figures; the tables below were measured before the face hair joined). Web screens too large for WebGPU's 128 MiB
binding draw the hair at a lower resolution. Not run on a phone. In a running game with
the setting on, under Forward+ with a perspective camera, the node has the renderer draw the groom strand by strand and
leaves the ribbons casting shadows only. With the setting off, in the editor, under Mobile or Compatibility, in XR, or
with the node hidden, the ribbons draw as before. Nothing has to be added to the scene.

The strands are drawn after the opaque pass and the sky, before anything transparent, with motion vectors and, where they
cover more than half a pixel, depth: depth of field, TAA, FSR 2, DLSS, and materials that read the screen see them.

Lights: the frame's directional, omni, spot, and area lights with the scene's shadows (an area light's texture tints it),
ambient light from the environment (sky included) or from the reflection probes around the hair, and depth, height, and
volumetric fog. A probe's ambient mode counts, so hair indoors is not lit by the outdoor sky. An area light is taken as
one direction with a size: its highlight is round whatever the light's shape (a tube does not stretch it), and the
hair's own shadow is as sharp as a small light's. Scalp hair with `metahuman/hair/dynamic` sways with its
`MetaHumanHairSimulator` (`MetaHumanStrandHair.simulator_path`, set by the importer; grooms imported before need a
reimport). Limits: no sharp reflections from probes (their ambient light only), no light cull masks or probe layer
masks, no SDFGI or VoxelGI, perspective cameras only and no XR.

**Switching by size.** `rendering/hair/strand_switch` (Never 0, Ribbons When Far 1, the default, Strands When Far 2) and
`rendering/hair/strand_switch_screen_size` (default 0.03: a head, 25 cm times its scale, as a share of the viewport's
height; about 5 m at a 75 degree field of view). The choice has a band of a tenth either side of the limit, and the change
takes 0.5 s: the ribbons dither in under solid strands, then the strands fade, so the head never shows through. Shadows
are the ribbons' throughout and the simulation does not notice. Every viewport showing the same `World3D` draws the same
choice, decided by the largest the head is on any of them. Read `MetaHumanStrandHair.get_strand_fade()` (1 strands,
0 ribbons). For crowds of far heads set Never: strands are the cheaper there.

Whole viewport GPU time on a GTX 1080 at 1080p, 25 degree lens (strands / ribbons): one head at 5 m 5.8 / 5.3 ms, at 8 m
5.5 / 3.8, at 12 m 5.4 / 3.0, at 20 m 5.2 / 3.0; twelve heads at 5 m 12.3 / 26.0, at 8 m 9.7 / 17.4, at 12 m 8.1 / 9.1,
at 20 m 7.3 / 8.5.

Cost on an RTX 4080 SUPER at 1080p, GPU time of the whole viewport:

| View | Strand pass | Ribbons | No hair |
|---|---|---|---|
| One head at 3 m | 1.1 ms | 1.7 ms | 0.5 ms |
| Twelve characters | 4.2 ms | 7.5 ms | 0.9 ms |
| One head at 1 m | 2.4 ms | 1.7 ms | 0.4 ms |
| One head at 0.6 m | 3.8 ms | 2.4 ms | 0.5 ms |
| Head filling the screen | 5.0 ms | 3.1 ms | 0.5 ms |

The strand pass is cheaper while hair is small on screen (crowds, mid distance) and dearer than ribbons for a near head,
where its thin strands and edges are worth the time.

A web export with `rendering/hair/strand_pass` on (and the Forward+ renderer) bakes the pass's shaders with the shader
baker, so none compiles in the running game. With the setting off the export holds none of them.

## Costs

- One character at the highest LOD with an animated face, arms, and head and dynamic hair renders in about 1.5 ms a frame on an
  RTX 4080 SUPER in a WebGPU export. Nothing is measured on weaker hardware.
- Hair is simulated on worker threads, in less detail past `lod_distance` (2.5 m), and not at all beyond
  `simulation_distance` (3.5 m; the importer sets about 7 m), outside the current camera's view (`cull_off_screen`), or once
  at rest on a still character. A head costs about 1.3 ms of worker time a frame in full detail and 0.35 ms past
  `lod_distance` (desktop x86_64, native build). It runs a frame behind the head. Only the viewport's current camera counts: set `cull_off_screen = false` if a mirror or a second view needs it.
- After changing a parameter on a hair material already in use, call `rebind_materials()`; a material you put on a hair mesh
  is picked up by itself (its shader needs `guide_offsets` and `guide_point_count`).
- The hair simulation costs that of its guides (about 20 000 particles for a MetaHuman), however dense the strands are drawn.
  Lower `metahuman/hair/guide_points` or turn off `metahuman/hair/dynamic` to save it.
- `metahuman/lods/face_lod_count` and `body_lod_count` of 8 and 4 import every LOD; fewer shrinks the scene.
- Garment materials (`cloth.gdshader`) follow Unreal's default MetaHuman T-shirt and shorts: the knit normal
  (`micro_scale`), roughness from the AO map's green channel, specular by the knit's height, a faint heather from the
  export's `macro_variation` map (`heather_strength`), and `fuzz_amount`/`fuzz_power`/`fuzz_exponent`, which lift the
  color where the cloth turns away. Unreal's wrinkle, wear, and pilling maps are not in an export.
- Textures come in at 2048 pixels, VRAM compressed, on first use. Maps no material binds (veins, the animated wrinkle maps,
  masks) are still imported by the editor: leave `Maps/` files you do not use out of the export preset's filter.
- The DNA's head and body meshes are authored LODs, so the importer turns Godot's automatic mesh LODs off for them
  (a per-mesh `generate/lods = Enable` in Advanced Import Settings turns them back on). Clothing keeps automatic LODs.
- Peach fuzz (`metahuman/hair/fuzz`, off by default) has a GPU cost of its own while it is in range: see
  `webgpu_notes/TASKS.md` §4.663 for the measured figures (1920x1080, MSAA 2x, fov 40, native Vulkan).

## The first frame a character is drawn

Its strand pass hair is copied to the card that frame: that character's own, once, whatever else is on screen. The
copy is shared by every viewport and stays while a `MetaHumanStrandHair` is in the tree and the groom's resource is
loaded, so hiding a character, or freeing one whose scene is still loaded, costs nothing later. When the last strand haired
node leaves the tree, or `rendering/hair/strand_pass` is turned off, everything is freed. To warm a character, draw it
once behind a loading screen, keep its `PackedScene` loaded, and keep at least one strand haired node in the tree (it may
be hidden). The very first strand hair of a run also compiles the pass's shaders.
`RENDERING_INFO_PIPELINE_COMPILATIONS_PENDING` shows neither.

## Hidden characters

While every mesh under a character's skeleton is hidden (`visible`, its own or an ancestor's), `MetaHumanRig` does not
evaluate and the skeleton sends no bones to the renderer, so a game need not switch `MetaHumanRig.active` off. Showing a
mesh poses and uploads the character before that frame is drawn. A character off screen, or with shadows-only meshes,
still moves. Face and helper joints (and anything attached to them) keep their last pose while hidden; main bones posed
by animation or script are up to date. Posing a hidden character still costs the script or `AnimationPlayer` itself and the
skeleton's bone transforms: stop animations you do not need. Calling `get_skin_reference().get_skeleton()` keeps that
skin uploading for good.

## What does not work, and traps

- **Expression shading.** The face is moved by joints only, and a skinned normal only turns with its bones, so the head
  meshes carry `Mesh.ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS`: their normals and tangents are turned after skinning to follow
  the posed triangles (Forward+, Mobile, and Compatibility).
  Keep the flag on a head mesh you rebuild or replace. A scene imported before this needs a Reimport of `head.dna`.
- **Skin weights.** Head vertices have up to 12 joint influences and Godot keeps 8. The importer picks the head's LOD 0
  and 1 weights to follow all of them over the rig's face controls. Reimport `head.dna` to get this in an older project.
- **Pores and lips** need Unreal's pore mask and four pore maps, which the same script writes into the same folder.
  With them the head (not the body, whose UVs the masks do not fit) shows neutral pores on most of the face, vertical
  lines on the lips, horizontal creases on the upper lids and larger pores on the nose, as Unreal's Scalable Normals
  material does, and the lips' roughness is multiplied by `lip_roughness_scale` (1.0, as in Unreal; lower it for glossier lips) and their specular by
  `lip_specular_scale` (1.0), both on the head's `ShaderMaterial`. Without them one pore map covers head and body,
  lips included.
- **Wrinkle maps** (creases and blood flow, face LOD 0) need Unreal's ten region masks, which no export carries. Run
  `modules/metahuman/misc/export_wrinkle_masks.py` in your Unreal install (its head comment has the command) to
  write them to `res://metahuman_wrinkle_masks`, then reimport. `MetaHumanRig.get_animated_map_weights()` reads the
  weights.
- **Not done:** the lips get pores (no lip mask exported), so the pore detail also covers the lips; no ARKit or Live Link input mapping (you drive the controls); HDF5 Alembic files.
- **Scalp strands are opaque.** Use MSAA or TAA; `scalp_strand_coverage` Hashed needs TAA. Do not draw them with alpha to
  coverage: the material goes to the alpha pass and comes out see-through.
- **Brows, lashes, and fuzz receive shadows** (they cast none), so they go dark with the skin they lie on. Fuzz also takes
  its normals from that skin (`surface_light` 1), has its true coverage (`coverage_exponent` 1) and no highlight
  (`specular` 0). Reimport to bring an older project up to date.
- **Eyes** (`eye_ball` materials): the iris is refracted under the cornea (`cornea_ior` 1.41, `iris_depth` 2.5 mm), with a
  limbal ring (`limbus_darkness`, `limbus_width`, `limbus_tint`), a dished iris normal (`iris_dish`) and the cornea's caustic
  from each light (`caustic_strength`, 0 turns it off; it follows `cornea_ior`). The white scatters light
  (`subsurface_radius`, 1.5 mm, fading out over the limbus; import option `metahuman/materials/eye_scatter`). For a soft catchlight from omni and spot lights set their
  `light_specular_size` (metres; 0.45 is about a 0.42 m softbox); at 0 the catchlight is a small point. Reimport a project
  imported before this to get it. The eye shader has its own `light()`: a replacement material gets
  Godot's lighting and no caustic. The eyeball's vertex colors green and blue hold its axis in tangent space, and
  `uv_per_meter` is measured from the mesh at import, so keep both if you edit the mesh.
- **Vertex colors hold baked occlusion.** Red is the share of the surroundings a vertex sees: on the face (every head LOD),
  the eyeball, and the tear line (what the lids leave open) and the teeth mesh (the lips' shade). On the face,
  green and blue are the tangent space XY of the bent normal (0.5 is none) and alpha 0 says so: a mesh without vertex colors
  reads as white and gets no bend. A replacement material should read them. The skin shader's `occlusion_power` (1.0),
  `occlusion_floor` (0.2), and `occlusion_light_affect` (0.1) tune the face's.
- **Hair shaders** share one source with `#define` variants; scalp strands and the shell are lit by a `light()` function
  (after Marschner et al. 2003, Karis 2016, and Zinke et al. 2008), so `ALBEDO` there is only for ambient light. They branch on `IN_SHADOW_PASS` and
  `abs(PROJECTION_MATRIX[1][1])` (the projection may flip Y), and clamp `v_coverage` before `pow()`: lash tips have width 0
  and interpolate to -1e-9, which was NaN on NVIDIA and, spread by the bokeh DOF, a black hexagon over the face.
- **Old `.import` files keep the old hair options.** Delete the `metahuman/hair/*` lines (or set them in the Import dock)
  and reimport to get the current defaults.
- **A software adapter** (swiftshader, lavapipe) runs Forward Mobile, not Forward+; judge looks on a real GPU.
- **Expect a new import after an engine update** that raised the importer's version (rule 4): run `--import` before a timing.
- **Skin pores** tile in UV space and body UVs are 3.4 times coarser than the face's: scale from the mesh
  (`metahuman/materials/skin_detail_size`), never with a constant.
- **Web:** textures and shaders are large; export with the shader baking path (see the web guide) and test a real export with
  `webgpu_tests/metahuman/run.sh <export.zip> --export`.
- Read `modules/metahuman/CLAUDE.md` before changing the module.
