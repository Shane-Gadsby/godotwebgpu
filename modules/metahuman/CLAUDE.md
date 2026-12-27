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
- Lash strands must receive shadows: unshadowed, a sun behind the head lights them as white sparks that look like the
  eyes glowing. The tear line was suspected and is not the source (task 1069).
- Rays against head geometry (`TriangleMesh`) are cast in millimetres: in metres the ray test takes small triangles for
  parallel and passes through them.
- Strand shaders clamp `v_coverage` before `pow()`: lash tips have width 0 and interpolate to -1e-9 (NaN on NVIDIA,
  which the bokeh DOF used to spread into a black hexagon, trap 70). The importer's strand variants replace
  `HAIR_STRANDS_ALPHA_LINE`; change the line and the constant together.
- The shaders are baked into the imported scene, and `head.dna` never changes, so an importer or shader fix reaches an
  existing project only after a Reimport (trap 71).
- The skin's `SSS_STRENGTH` is a radius in metres (`sss_world_radius`), weighted by the Scatter map: a few millimetres,
  never the map's raw value (task 1040).
- The skin's pore normal tiles in UV space, and body UVs are 3.4x coarser than the face's: scale the tiling from the
  mesh (`metahuman/materials/skin_detail_size`), never with a constant (§2.33). Normal maps sample blue as 0 (trap 72).
- Head LOD vertex colors: occlusion in R, tangent space bent normal XY in GB, A 0 (`_bake_skin_occlusion`, checked against
  Unreal's `T_MH_BentNormal_AO`: correlation 0.94). Interpolated 0 comes out a hair negative, so clamp before `pow()`: the NaN
  spreads through the scatter blur as black blocks.
- Skinning only turns normals with the bones, and the face moves by joint translation: an unfolding lid ends up with
  normals pointing inwards (a dark red band, task 1087). Head LODs 0 and 1 carry corrective normal blend shapes
  (`editor/metahuman_corrective_normals.cpp`, `normals_<control>`, normalized mode: relative mode drops a normal's
  length), which `MetaHumanRig` drives. It was not the 8-influence cut: 0.11 mm on the closed lid.
- The eye shader's `light()` repeats the built-in clear coat, Burley and GGX terms so the white lights as before: a change to
  `light_compute()` in `scene_forward_lights_inc.glsl` may need copying, and `eye_check.gd` compares the two. On the eyeball
  BINORMAL points against UV.y (the old parallax had its vertical offset backwards).
