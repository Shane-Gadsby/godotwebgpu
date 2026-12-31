# MetaHuman importer tests

Checks for `modules/metahuman` (the `.dna` scene importer and `MetaHumanRig`, `webgpu_notes/TASKS.md` §2.33) against a
real MetaHuman export. None ships here: MetaHumans are not ours to redistribute, so pass your own.

```bash
./run.sh ~/Downloads/Ava.zip            # import + verify.gd (headless) + the render checks (lavapipe, Xvfb)
./run.sh ~/Downloads/Ava.zip --shots    # also render work/shots/*.png (lavapipe under Xvfb, no window)
./run.sh ~/Downloads/Ava.zip --export   # also export bench.tscn for the web (needs the WebGPU template)
node ../perf_guard/gpu_time.mjs --dir work/export --uncapped
```

`verify.gd` checks the structure (one `Skeleton3D`, one `Skin` shared by every mesh, LOD visibility ranges), bind
sanity (the eye meshes sit on their eye joints), that the face rig moves the jaw for `CTRL_expressions.jawOpen`, and
that bending the left elbow moves the body rig's corrective joints, and that the scalp hair simulator keeps idle hair
on its groomed shape, moves it on a head turn and brings it to rest.

`hair_shadow_check.gd` (always run): lit from one side the far side of the hair is under 40% of the near one, the same
with the head turned; a tight shadow bias changes the hair by under 5%; the forehead under the hairline is at least 25%
darker for the hair above it and a cheek away from hair is unchanged; the scalp mask's dense part is under 40% of bare skin.

`hair_colour_check.gd` (always run): lit from behind, blond hair with 4 to 10 hairs towards the light is over 3 times
as bright as with the light through other hairs taken out, and fuller in colour; black hair changes by under 2%.
`hair_model_check.gd` (always run, needs no export) integrates the shared hair model
(`modules/metahuman/shaders/metahuman_hair_model_inc.glsl`) over the sphere: no colour, angle or depth gives back more
light than arrives.

`strand_check.gd` (always run, on a copy imported with the strand pass on) compares the strand hair pass with the
ribbons, and checks its shadows, fog and ambient light, area lights (as bright as an omni light in a small one's place)
and reflection probes (their ambient light inside, the sky's outside), and the switch between strands and ribbons by size. `strand_web.mjs --project work/strands` (not run by
`run.sh`: it needs a dlink web template and a real card, under `xvfb-run`) exports that project with the pass on and off,
and checks that the game compiles no strand shader and that the export without holds none.

`ribbons_check.gd` (always run) imports that copy again with `metahuman/hair/scalp_ribbons` at Far Step Only and at
None, and checks which scalp meshes there are, that the strand pass still takes the near step's width and root shade,
and that the stand-in comes back on the Ribbons tier. On Ava (all scalp strands, 16 points) the whole character's vertex
and index data is 451 MB with All Steps, 70 MB with Far Step Only and 27 MB with None (17 MB of it the fuzz's
ribbons), and the imported head scene 177, 68 and 55 MB.

`strand_shadow_check.gd` (always run) checks that brows, lashes and fuzz take shadows and that fuzz hardly changes the
face, and that lit from behind at 0.35 m the fuzz shows past the cheek's outline (task 1120).

`eye_check.gd` (always run, offscreen like `nan_check.gd`) renders one eyeball alone: lit from one side the iris is
brighter on the other (the caustic), the limbal ring darkens its edge, the pupil refracts under the cornea at 30 degrees,
and the eye's `light()` draws the white, and an area light's catch light, as the built-in lighting does. A hard
shadow edge across the white, seen at 0.5 m, spreads over more pixels than with the eye's `subsurface_radius` at 0
(it scatters light, task 1117), while the iris keeps its contrast.

`nan_check.gd` (always run, offscreen on lavapipe under Xvfb) renders the brows and lashes with every strand's coverage
forced to -1e-9 and counts non-finite pixels in the scene colour with a read-only `CompositorEffect` (`nan_probe.gd`):
there must be none. Ava's lashes taper to a width of exactly 0, so their coverage really does interpolate to about
-1e-9 beside the tips; `pow()` of that was NaN, and the bokeh DOF spread it into a black hexagon over the face. A
control copy with the old unclamped `pow()` must produce NaN, or the check prints SKIP instead of passing.

`bench.gd` frames the head and torso (every rig and mesh at LOD 0), animates 40 expressions and both arms every frame,
sways the head so the hair simulation runs, and prints `MHBENCH` lines every 4 s, alternating the rig on and off, with
frame, process and render times.

The editor defaults to `bin/godot.linuxbsd.editor.dev.x86_64` (`GODOT_EDITOR_BIN`), the template to the nothreads
WebGPU release one (`GODOT_TEMPLATE_ZIP`). Build both from the same commit, or no baked shader matches.
