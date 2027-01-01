# MetaHuman importer

`modules/metahuman/` imports a MetaHuman export: `head.dna` imports the whole character.
- **Rig:** OpenRigLogic (`thirdparty/openriglogic`, MIT) evaluates the face and the body correctives in
  `MetaHumanRig`, a `SkeletonModifier3D`.
- **Clothing:** the FBX is rebound to the DNA skeleton.
- **Grooms:** the Alembic grooms become strands, a baked shell, and a guide simulation (`MetaHumanHairSimulator`).

`webgpu_notes/TASKS.md` §2.33 has the formats, the measured numbers and why each choice was made. Test with
`webgpu_tests/metahuman/run.sh <export.zip> [--shots] [--export]`; no export ships in the repo.

Rules that cost time:
- Match DNA meshes to materials by mesh name: the manifest's per-mesh list is wrong past LOD 2 (§3 trap 48).
- DNA is Y-up centimetres; grooms are (x, z, y) centimetres.
- Hair shaders branch on `IN_SHADOW_PASS` and `abs(PROJECTION_MATRIX[1][1])` (traps 50, 51).
- The shadows-only hair shell is drawn `HAIR_SHADOW_OFFSET` further from the light (its `shadow_offset` uniform): the closed
  volume lies on the skin at the roots, and shaded the face wherever the light's depth bias was small (short shadow distance,
  PCSS, task 1129). `webgpu_tests/shadow_penumbra/run.sh` checks it.
- Strands must receive shadows: unshadowed, a sun behind the head lights lashes as white sparks that look like the
  eyes glowing (the tear line was suspected and is not the source, task 1069), and fuzz sparkles all over a shaded
  face (task 1065).
- Fuzz takes the skin's normal, not the hair volume's outward one, which is as good as random on it (median 92 degrees
  off the skin).
- Rays against head geometry (`TriangleMesh`) are cast in millimetres: in metres the ray test takes small triangles for
  parallel and passes through them.
- Strand shaders clamp `v_coverage` before `pow()`: lash tips have width 0 and interpolate to -1e-9 (NaN on NVIDIA,
  which the bokeh DOF used to spread into a black hexagon, trap 70). The importer's strand variants are `#define`
  lines in front of `HAIR_STRANDS`; the hair lighting model (`HAIR_BSDF`) replaces `//HAIR_BSDF`.
- Do not draw strands with alpha to coverage: in the RD renderers it is an alpha pass material that also blends with
  the same alpha, and the hair comes out see-through (tried 2026-12-27, alpha-to-one too).
- `head.dna` never changes, so an importer or shader fix reaches existing projects only when you **raise
  `EditorSceneFormatImporterMetaHuman::IMPORT_VERSION` in the same commit**: their characters are then imported again by
  themselves (user's decision, 31 December 2026). While developing, without a raise, use Reimport (trap 71).
- The skin's `SSS_STRENGTH` is a radius in metres (`sss_world_radius`), weighted by the Scatter map: a few millimetres,
  never the map's raw value (task 1040).
- The skin's pore normal tiles in UV space, and body UVs are 3.4x coarser than the face's: scale the tiling from the
  mesh (`metahuman/materials/skin_detail_size`), never with a constant (§2.33). Normal maps sample blue as 0 (trap 72).
- Head LOD vertex colors: occlusion in R, tangent space bent normal XY in GB, A 0 (`_bake_skin_occlusion`, checked against
  Unreal's `T_MH_BentNormal_AO`: correlation 0.94). Interpolated 0 comes out a hair negative, so clamp before `pow()`: the NaN
  spreads through the scatter blur as black blocks.
- Clamp a dot product of unit vectors to 1 as well as to 0 before `pow(1.0 - x, ...)`: it can round over 1, the `pow()` of
  the negative is NaN, and in the diffuse light the scatter pass spreads one pixel into a black rectangle (the eye under
  an area light, task 1176). `eye_check.gd` forces the rounding with normals a little over unit length.
- Skinning only turns normals with the bones, and the face moves by joint translation: an unfolding lid ends up with
  normals pointing inwards (a dark red band, task 1087). Head meshes carry `ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS` (a second
  pass after skinning, task 1091, compute or in Compatibility transform feedback, 1135; it replaced 1087's corrective blend shapes). It was not the 8-influence cut: 0.11 mm
  on the closed lid. Some DNA normals in the fold's crease are over 90 degrees from their own triangles: the pass goes
  over to the triangles' normal there, or they show as dark and bright hexagons on the closed lid.
- Godot skins with 8 influences and head vertices have up to 12. Keeping the strongest 8 left neighbours up to 2.2 mm apart
  around an open mouth (a crumpled surface once the normals were right). Head LOD 0 and 1 weights are fitted over every
  face control's RigLogic pose (`editor/metahuman_weight_fit.cpp`: 1.1 mm at worst). Every DNA mesh's weights are also
  quantized so the stored 16-bit integers sum to 65535: the server rounds down, the lost sum moved vertices up to 0.2 mm
  and tilted eyelid triangles.
- The eye shader's `light()` repeats the built-in clear coat, Burley and GGX terms so the white lights as before: a change to
  `light_compute()` in `scene_forward_lights_inc.glsl` may need copying, and `eye_check.gd` compares the two. On the eyeball
  BINORMAL points against UV.y (the old parallax had its vertical offset backwards).
- The hair solver (`metahuman_hair_simulator.cpp`) runs four guides side by side and must stay bit for bit the plain
  solver: change `PlainSolver` in `tests/test_metahuman_hair_solver.h` with it.
- Hair shadows (§1115) come from two `MetaHumanHairDensity` grids kept on the head by `MetaHumanHairShadow`. It sets the
  maps as server parameters and looks for replaced materials every update: `MetaHumanHairSimulator` copies the hair's.
  Shaders read a grid only while the node sets the instance uniform `hair_head_followed` (default 0), so a grid left where
  the head was is never marched: anything new that reads `HAIR_GRID` needs the same check (task 1202).
