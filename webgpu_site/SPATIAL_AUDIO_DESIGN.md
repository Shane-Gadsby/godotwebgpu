# Spatial Audio with Traced Rays: Design

**Status (2026-12-08): HRTF panning (§3.6), dynamic occlusion (§3.7), the path-traced reverb (§3.8) and its per-room zones (§3.9) are built.** This is board task 98 (HRTF panning,
dynamic occlusion and path-traced reverb for 3D sound). The dated status lives in `webgpu_notes/TASKS.md` §2.69;
this document holds the design. The measurement tool is `webgpu_tests/audio_rays/` (`run.sh`; raw results under
`results/<date>/`).

The one-paragraph version: physics rays are cheap enough. One ray through `intersect_ray_into()` costs about 1 µs on
Box3D in a furnished room, 1.2 µs in a web export (the web costs 15–35% more than native), so occlusion for
thirty sources and a coarse reverb estimate fit in well under a millisecond a frame even on a web build with no
threads. The tracer belongs in engine C++, runs between physics steps (Box3D and Jolt refuse queries while they
step), spreads its rays over the worker pool as **high-priority** group tasks when there are threads, and traces
against the physics colliders with an acoustic material per collider. HRTF panning needs no rays and came first.

---

## 1. What is being built, and the rule that shapes it

| feature | rays | what it drives |
|---|---|---|
| **HRTF panning** | none | Per-ear filtering of each 3D voice, replacing the stereo/surround pan. |
| **Dynamic occlusion** | a few per source per update, source to listener | Gain and a low-pass per voice: a wall between you and a sound muffles it. |
| **Path-traced reverb** | hundreds from the listener, a few bounces each, at a low rate | An impulse response per listener (or per zone), crossfaded as the listener moves. |

Web exports play 3D sounds as **Samples** through Web Audio, not through `AudioServer`'s mixer (`CLAUDE.md`, "Web
audio"), so every one of these must exist twice: once in `AudioServer` for native and Stream playback, once in
`GodotSampleDriver` (`library_godot_audio.js`), and the two must sound the same. That is the parity rule the web-audio
tier enforces (`webgpu_tests/web_audio/`), and it decides several choices below: the same HRTF data on both sides,
the same occlusion filter curve, the same impulse response. The tracer itself is shared (it runs in the engine, on
either platform); only what consumes its results is duplicated.

## 2. Measurements

`webgpu_tests/audio_rays/` builds a closed 20 × 6 × 20 m two-sided trimesh room (6348 triangles) with 200 rotated
boxes in it and casts 200k rays two ways: **reverb** rays (anywhere in the room, 60 m in a random direction, so every
one hits) and **occlusion** rays (a segment between two random points; about 69% blocked). Each method is the fastest
of three runs. Ryzen 9 7900X (12 cores, 24 threads); Chrome with the real GPU under Xvfb; release templates.

Microseconds a ray, one thread (`into` is `intersect_ray_into()` with one reused result object, `dict` is
`intersect_ray()` returning a `Dictionary`, `loop` is the GDScript loop that sets the parameters and calls nothing):

| engine | set | native `loop` | native `dict` | native `into` | web `dict` | web `into` |
|---|---|---|---|---|---|---|
| Box3D | reverb | 0.04 | 1.52 | **1.02** | 1.83 | **1.18** |
| Box3D | occlusion | 0.04 | 1.37 | **1.01** | 1.64 | **1.17** |
| Jolt | reverb | 0.04 | 1.13 | **0.61** | 1.47 | **0.79** |
| Jolt | occlusion | 0.04 | 0.95 | **0.57** | 1.25 | **0.76** |
| GodotPhysics3D | reverb | 0.04 | 3.87 | **3.35** | 4.76 | **4.11** |
| GodotPhysics3D | occlusion | 0.04 | 4.39 | **4.02** | 5.12 | **4.64** |

What these say:

- **The web is not the problem.** wasm costs 1.15–1.35x native for the same query. A design that fits natively fits
  on the web.
- **The Dictionary costs 0.35–0.65 µs a ray**, up to as much again as the query itself. Never use `intersect_ray()` in a tracer.
- **The GDScript loop is 4–8% of the query.** A C++ tracer does not win much on one thread; it wins on threads (below)
  and by feeding the audio side without crossing into Variants.
- **Jolt is 1.7–1.8x faster than Box3D per ray**, in the same scene. Box3D is the default engine, so that gap is worth
  closing on its own (§6).

Spread over `WorkerThreadPool` (one chunk a thread, `add_group_task(..., high_priority = true)`), Box3D reverb rays
(`AUDIO_RAYS_THREADS=<n>` sets the count):

| threads | 1 | 2 | 4 | 8 | 12 | 16 | 24 |
|---|---|---|---|---|---|---|---|
| native µs/ray | 1.01 | 0.52 | 0.26 | 0.23 | 0.21 | 0.50 | 0.74 |

and on the web, 4 pool threads (the export's default `threads/godot_pool_size`): Box3D 0.33–0.37, Jolt 0.24–0.34 µs a
ray, against 1.16–1.17 and 0.77–0.82 on one thread in the same export, so 2.4–3.5x.

- **Linear to 4 threads, flat to 12, then worse.** Past the 12 physical cores, 24 threads are three times slower
  than 12. That is contention, not SMT alone; the cause is not profiled (perf is not permitted on this machine). The
  tracer caps its threads (§3.3).
- **Group tasks must be high priority.** A low-priority group task is limited to `low_priority_thread_ratio` of the
  pool: on the web 4 × 0.3, i.e. **one** thread, so the first threaded web run was no faster than one thread. Natively
  it was 7 of 24 threads.
- **GodotPhysics3D's queries are not thread-safe.** Threaded runs lose hits (136036 of 137067, run to run) and are no
  faster. On GodotPhysics3D the tracer runs on one thread.
- Box3D and Jolt return identical hits threaded and unthreaded.

Native and web agree with each other, and (since the fix in `TASKS.md` §4.118) all three engines agree on every hit
count. Before that fix Box3D counted a ray that starts inside a box as blocked at distance 0, which would have made
every sound whose source sits inside a collider (a speaker in a crate, a voice inside a trigger box with a solid
shape) silent behind its own collider.

## 3. Decisions

### 3.1 The tracer is engine C++

Not GDScript and not a GDExtension: its results are per-voice parameters (`AudioServer`'s playback state, and the
integer playback handles the JS driver already uses, see `CLAUDE.md`), it must run threaded, and GDScript calls are
where the threaded contention shows. It calls `PhysicsDirectSpaceState3D::intersect_ray(const RayParameters &,
RayResult &)` directly, one `RayParameters` per worker, so nothing is allocated per ray.

Where it lives: a module (proposed name `modules/acoustics`), registering a server-side singleton that owns the
listener's state and is ticked from the physics frame, plus the nodes that configure it (§3.4). It must build and work
with the module disabled, like Box3D's module does for physics.

### 3.2 It runs between physics steps

Box3D and Jolt both refuse queries while their space steps (`ERR_FAIL_COND_V_MSG(space->is_stepping(), ...)`). So the
tracer dispatches its rays after a physics step and waits for them before the next one. With
`physics/common/physics_ticks_per_second` at 60 that is one budget a tick; occlusion updates every tick, reverb every
few. A tracer that kept its own copy of the geometry (a BVH snapshot) could run any time, but it would duplicate what
the physics engine already keeps current, including moving doors. Not worth it until §5 step 6.

`physics/3d/run_on_separate_thread` moves the step to its own thread; the tracer must then sync to that thread's
step, not the main loop's. Check this when the tracer exists; it is not measured here.

### 3.3 Threads

When the build has threads: one high-priority group task a tick, chunks of rays, at most `min(pool size, 8)` workers
(the flat part of the native curve, and above the web's default pool of 4). Without threads (the default web export)
everything runs on one thread, so the budgets below are set for that case. GodotPhysics3D always gets one thread.

### 3.4 Geometry is the physics colliders, with an acoustic material per collider

Colliders are what is already in the physics world and they are coarse, which suits sound: wavelengths at speech
frequencies are 0.1–3 m, so a collider's level of detail is the right one. Each collider needs an acoustic material:
absorption in a few frequency bands, and transmission (how much passes through, for occlusion). How a collider gets one
is decided (§7): a table per physics layer, plus an optional node that overrides it for one collider. A collider with
neither uses a project-wide default.

### 3.5 Budget

One thread, web, Box3D, 1.2 µs a ray:

| use | rays a second | ms each second | ms a frame at 60 fps |
|---|---|---|---|
| occlusion: 32 sources × 9 rays (one direct, eight around the edges), 30 Hz | 8.6k | 10 | 0.17 |
| reverb: 512 rays × 3 bounces, 10 Hz | 15.4k | 18 | 0.31 |

Half a millisecond a frame with no threads, about a sixth of that with four. Room to grow before step 6 (GPU tracing)
is worth its cost.

### 3.6 HRTF panning (built)

What it is: each 3D voice becomes a left and a right signal that carry the cues of its direction, replacing the
stereo pan, on stereo output only. Switchable at run time (`AudioServer.hrtf_enabled`, `hrtf_quality`), with the
project settings `audio/general/3d_hrtf` and `3d_hrtf_quality` as the start values and `AudioStreamPlayer3D.use_hrtf`
as a per-node opt-out.

- **Data (decided 2026-12-06).** SADIE II V2-2, subject D1 (Neumann KU100), Apache 2.0. The 8802 measured
  responses (256 taps, 48 kHz) become 412 directions on 10 degree rings: each response is split into a minimum-phase
  filter (same magnitude) and a pure delay (the slope of the excess phase between 100 Hz and 1.5 kHz), the delays are
  reduced to the interaural difference (0 for the nearer ear, 0.70 ms at most), the rings are interpolated linearly,
  the filters cut to 128 taps and quantised to 16 bits. 215 KB in the binary. `misc/scripts/build_hrtf_table.py` does
  every step and says so. The notice and the "modified" statement are in `thirdparty/README.md`, `COPYRIGHT.txt` and
  `thirdparty/sadie_ii/`. Other mix rates are resampled when the engine starts (`AudioHRTFSet::create_builtin(rate)`),
  and the web gets the resampled table from C++ so both halves filter with the same numbers.
- **Algorithm** (`AudioHRTFVoice`, per 512 frame block): mono downmix; each ear reads the input delay line at its
  interaural delay (linear interpolation, the delay ramping across the block when it changed); a direct-form FIR of
  48, 96 or 128 taps (Low, Medium, High; Low takes the nearest grid direction, the others blend the four around the
  direction); when the direction or quality changed, the old and the new filters both run and crossfade over the
  block, which also fades the voice in and out of HRTF. Direct convolution won over partitioned FFT: at these lengths
  it costs a few microseconds a block and has no latency.
- **Why not `PannerNode`.** Its HRTF is the browser's own set and differs per browser. The web runs the same voice in
  an `AudioWorklet`, from the same table, and `webgpu_tests/web_audio` shows it matching the C++ voice to 1.2e-6.
- **Cost.** Native 8 to 22 us per voice per block (0.1 to 0.2% of a core), double while a voice crossfades; the web
  worklet 0.7 to 1.5% of a core a voice. Both measured on a loaded machine, so upper bounds; see `TASKS.md` §2.69.
- **Not covered.** The reverb send is not filtered. Surround output keeps its own panning. A SOFA import for a
  project's own set goes through `AudioHRTFSet::create_from_grid()`.

### 3.7 Dynamic occlusion (built)

What it is: a wall between a 3D sound and the listener makes the sound quieter and duller. Switchable at run time
(`AudioServer.occlusion_enabled`, `occlusion_quality`), with the project settings `audio/general/3d_occlusion` and
`3d_occlusion_quality` as the start values and `AudioStreamPlayer3D.use_occlusion` as a per-node opt-out.

- **Where it lives (differs from 3.1's proposal).** Not a module: the tracer is `scene/3d/audio_occlusion_tracer.{h,cpp}`
  (a plain C++ singleton made in `register_scene_types()`, compiled out with `PHYSICS_3D_DISABLED`), because it
  asks the players where they and their listener are and tells them what it found, and a module would have needed a hook
  for each. `AcousticMaterial` (a resource) and the DSP are in `servers/audio/` (`acoustic_material`, `audio_occlusion`),
  so `AudioServer` can hold the material table and the two platforms' filters can share one set of constants.
- **Materials (the user's decision, 2026-12-06).** An `AcousticMaterial` is two numbers: `transmission` (how much of the
  level, as an amplitude, gets through; 0.3 is about -10 dB) and `cutoff_frequency` (the low-pass a sound that has been
  through it gets). A collider gets its material from an `AcousticSurface3D` child if it has one, else from the table
  with one material per physics layer (`AudioServer.set_occlusion_layer_material()`, the settings
  `audio/acoustics/layer_materials/layer_N`; the most blocking one when it is on several layers with entries), else from
  `occlusion_default_material` (built in: 0.3 and 1500 Hz). `audio/acoustics/collision_mask` says which layers block
  sound at all, so characters and pickups need not.
- **The tracer.** Once per physics frame, from `SceneTree.physics_frame` (so between the step and the nodes' physics
  processing, where Box3D and Jolt accept queries), for each sound that is playing and within the listener's reach:
  `rays` rays from the nearest listener to the source (the first through the middle, the rest on a 0.3 m circle round
  it, so a sound half behind a corner is half as quiet). A ray goes through up to `max_hits` colliders: each hit adds
  the material's transmission (multiplied) and 1/cutoff^2 (added, which is what cascaded low-passes do), and the next
  starts 1 cm past it. A hit that leaves a collider the ray just entered costs nothing, so a closed volume counts once.
  The sound's own body and the listener's body (the nearest `CollisionObject3D` above each node) are excluded, and
  `hit_from_inside` is off, so a camera inside a character's capsule hears the world.
- **Quality.** Low: 1 ray at 15 Hz. Medium: 5 rays at 30 Hz (centre, then up, down, left, right). High: 9 rays at 60
  Hz. A source is due when its own timer says so, and the first traces of different sources are staggered, so the rays do
  not all land in one frame. The rate is in physics time, so it holds when the game runs slowly.
- **Threads.** The sources due in a frame become jobs of a high-priority `WorkerThreadPool` group task (`min(pool, 8)`
  workers, trap 119), run when a frame has 48 rays or more; GodotPhysics3D traces on the main thread, because it loses
  hits under concurrent queries (`webgpu_tests/audio_rays`). A threadless export runs the jobs inline.
- **Smoothing and rounding.** The result of a trace is smoothed in time (gain linearly, the cutoff in octaves; it falls
  with a 60 ms time constant and recovers with 150 ms, the first result is taken as it is), then rounded: the gain to
  1/128, the cutoff to 1/16 octave. So a settled sound's numbers stop changing, which is what lets the web driver
  cross into JS only when something did.
- **Applying it.** `AudioServer.set_playback_occlusion(playback, gain, cutoff)` (cutoff 0 means the sound takes no part
  and costs nothing). Native: `AudioOcclusionFilter` in `_mix_step()`, a Butterworth biquad low-pass and a gain whose
  parameters settle exponentially with a time constant of a quarter of a mix block, per sample, and whose coefficients
  follow the cutoff every sample (Chrome's `BiquadFilterNode` does; a coarser step differed by a few percent of a
  transition). Web: a `BiquadFilterNode` (lowpass, Q of -3.01 dB, which is a Butterworth in every browser) and a
  `GainNode` after the playback's fader, made when the sound first asks, with `setTargetAtTime()` at the same time
  constant. A sound that stops taking part settles back to open and gain 1 and keeps its nodes until it ends, so both
  sides stay equal.
- **Parity.** `occlusion_reference.bin` is a run of `AudioOcclusionFilter` on noise (unit test `[AudioOcclusion] The
  reference run for the web driver`, `occlusion_reference.sh`): the web driver matches it to 7e-5 over the run, where
  the targets change every few blocks, and to 3e-8 once settled. Controls (a cutoff 1.3 times too high, a gain 0.8
  times too low, no occlusion) differ by 0.16, 0.08 and 0.79.
- **Not covered.** Sound round corners is §3.10's; a collider's thickness does not matter (a wall costs the same
  whatever it is made of, so thick and thin walls differ only through their materials); an `Area3D` reverb send is
  occluded with the dry sound, though it carries the room more than the line to the source.

**Three bands (task 1169).** A material's \`low_frequency_transmission\` adds a band below 500 Hz: a low shelf (RBJ, slope 1,
the same filter as Web Audio's \`lowshelf\`) at its ratio to \`transmission\`, ahead of the low-pass, held within a factor of
16. So the bands are: below 500 Hz, from there to the cut-off, and above it. It is -1 (the same as \`transmission\`) unless
set, and then no shelf runs and no node is made. Diffraction's fit (§3.10) chooses the shelf along with the cut-off, since
a way round bends the bass more than the treble.

### 3.8 Path-traced reverb (built)

What it is: a 3D sound gets the reverb of the room the listener is in, found by tracing the colliders, so a tiled bathroom,
a hall and open ground sound different without anyone setting reverb zones. Switchable at run time
(`AudioServer.reverb_enabled`, `reverb_quality`, `reverb_level_db`, `reverb_bus`), with the project settings
`audio/general/3d_reverb`, `3d_reverb_quality`, `3d_reverb_level_db` and `3d_reverb_bus` as the start values,
`AudioStreamPlayer3D.use_reverb` as a per-node opt-out and `AudioStreamPlayer3D.reverb_send` (0 to 1) as a per-node amount.

- **Why an impulse response.** The tracer already finds where the energy goes, and a convolution keeps what comes out of
  it: the early reflections, the slap from a far wall, a lows-and-highs decay that differs. A parametric reverb would need a
  dozen numbers made up from the same rays, and the web side would need its own reverb in a worklet. Convolution is one
  `ConvolverNode` there, which the browser does natively. The cost is a convolver per platform and a crossfade when the room
  changes, both small (below).
- **The estimate (`servers/audio/audio_reverb.h`, `scene/3d/audio_reverb_tracer.cpp`).** Listener centred: one impulse
  response for the room the listener is in, not one per source. `paths` rays leave the listener on a Fibonacci sphere (the
  same every time, so a listener who stands still gets the same answer) and bounce `bounces` times. Each hit has a material
  (the occlusion tracer's lookup, which now also holds an absorption for the low and the high band: `AcousticMaterial.absorption`
  and `high_frequency_absorption`, defaults 0.2 and 0.3), takes that fraction of the energy off the path, and sends one
  more ray at the listener. If that ray is not blocked, the energy that a Lambertian surface sends that way is added to a
  histogram at the time it takes the sound (path length over 343 m/s), in 4 ms bins and two bands (split at 2 kHz, the high
  band with a little air absorption on top). The next direction is a mix of the mirror direction and a cosine-weighted
  diffuse one (0.7 diffuse), from a generator seeded by the path's number, so it is repeatable too.
- **The level is physical.** A path carries 1/N of a source's energy, and a reflection at distance r that sees the listener
  at an angle theta to the surface normal contributes `4 e (1 - a) cos(theta) / r^2` to the bin it falls in: the energy the
  listener (as a small sphere) catches, relative to what the same sphere catches of the same source heard direct from 1 m
  away. In a closed room that sums to `16 pi / (S (-ln(1 - a)))` (Eyring's reverberant level at 1 m), and the unit tests check
  it: 1.65 against 1.79 for a 6 x 5 x 3 m room of 0.2 absorption, and the decay 23 against 26.8 per second. A nearer hit than
  0.5 m counts as 0.5 m, so a wall at arm's length does not make a spike. So `reverb_level_db = 0` means "as reverberant as the
  room is", and the sounds' own volumes carry through.
- **Why a tail.** A hall at 15 m between walls needs 70 bounces to ring for 3 s, which costs as many rays as a path trace
  of that length. Instead a path is followed for only 3, 6 or 10 bounces, and what is still alive at the end is continued as
  an exponential: its energy decays at the rate the later half of the bounces measured (energy lost to the surface, the air
  and escapes through openings, per metre of path, an escape counting as a segment of average length), and it returns energy
  to the listener at the rate the same bounces returned it per unit of energy still travelling. A room with an open door
  therefore decays faster than the same room closed (the unit test: 15.5 against 11.5 per second), and a long hall rings
  for its own time at the cost of a short one.
- **The impulse response.** Per band the histogram's envelope (amplitude from energy per sample, interpolated between bins)
  scales white noise, one noise per ear, and the low band takes a Butterworth low-pass of the noise at 2 kHz and the high band
  the rest, so equal energy in both is white. It ends where the energy has fallen 50 dB below its peak (at least 0.1 s, at
  most the quality's `max_seconds`) with a cosine fade over its last tenth. It is made at the mix rate, because a
  `ConvolverNode` resamples a buffer of any other rate and would then no longer match the native convolution.
- **Time slicing, and not doing it twice.** An update is a state machine that does a bounded amount each physics frame:
  about 320 rays per thread (the worker pool takes the same job as high-priority group tasks), then the synthesis in
  blocks of 16k samples, then the spectra of the partitions in blocks of 24 if the mixer will convolve. An estimate whose
  energy in four time windows and decay rate per band are within 0.75 dB and 10% of the one in use is dropped, so a listener
  who stands still costs the trace and nothing else, and the browser never re-prepares a convolver for the same room. A
  new estimate starts every `1 / update_hz` seconds from where the listener is then.
- **The send.** Each playing 3D sound makes a mono mix of its signal (0.5 (L + R)) after HRTF and occlusion and before the
  3D distance filter and the volumes. It is scaled by `volume_db` times the node's `reverb_send` and by the sound's bus
  chain (below), with no distance attenuation (a diffuse field does
  not depend on distance, so a far sound in a hall is mostly hall), faded out towards `max_distance`, and quantised to 1/128
  so a settled send stops changing. Behind a wall it sends less, through the occlusion gain and low-pass. The sum is convolved
  and added to the reverb bus before its effects. A sound that is not in range of a listener sends nothing.
- **The sound's bus (board task 1072).** The send is taken per sound, before any bus, so the bus's volume, mute and solo
  were at first left out (the sum of the sends goes to the reverb bus, whose own controls then act on the whole wet
  signal); a muted or turned-down effects bus therefore kept ringing, and a game had to multiply `reverb_send` by its
  bus chain itself. Now both halves scale each send by the sound's bus (the player's, or an `Area3D` override): the
  volume times 0 for a mute (or, while any bus is soloed, for not being soloed) of that bus and of each bus it sends
  to, **up to the first bus the reverb bus itself goes through**, whose volume and mute already act on the wet signal
  there (with the reverb on `Master`, Master's volume counts once). The gain goes into the send's per-sample settling,
  so a change ramps over about a block, and a tail already ringing is left to die away: nothing is cut. A sound that
  starts on a muted bus rises from 0 when unmuted. Code: `AudioServer::_update_reverb_bus_gains()` (once a mix block,
  one pass over the buses) and `getReverbBusGain()` in the web driver (when a bus changes).
- **Bus effects do not colour the reverb.** A sound's bus effects run on the bus's sum, after the point where the sends
  are taken, and the send cannot be tapped after them because the sum has lost each sound's `reverb_send`, zone and
  distance-free level. Doing it takes, for every bus with effects that 3D sounds play on, a second sum (the sends, per
  zone) run through a second set of effect instances, then down the chain into the zone mixes: a whole second run of
  those effects for each such bus and zone (not per sound), plus their memory. Effects that listen or record
  (`AudioEffectCapture`, `Record`, `SpectrumAnalyzer`, a side-chained `Compressor`) must not be duplicated, and time
  effects (delay, chorus, reverb) would be heard twice over. The web's Sample playback runs no bus effects at all, so it
  could not match. Not built.
- **Native (`AudioReverbConvolver`).** Uniform partitioned FFT convolution: blocks of 512, FFT size 1024, the left and right
  ears packed into one transform in each direction, the input's spectrum kept for as many blocks as the response has
  partitions, silence skipped once the history is empty. It only gets impulse responses (and their spectra, taken off the
  mixer thread) once a Stream playback has sent something. A new response starts a second convolver, its history empty,
  that fades in linearly over 0.5 s while the first fades out; one that arrives during a fade waits for it.
- **Web (`GodotSampleDriver`).** The same, with Web Audio nodes: a `GainNode` per playback that downmixes to one channel,
  tapped before the shelf and the volumes, into a shared mono input; a `ConvolverNode` (`normalize = false`, set before the
  buffer) per impulse response, with a gain that ramps 0 to 1 over 0.5 s as the old one ramps 1 to 0; and the sum into the
  reverb bus's input. A timer finds the end of a fade in a live context. Stereo from a mono input and a two channel buffer
  is what Chrome's `ConvolverNode` does without being asked.
- **Parity.** `webgpu_tests/web_audio/reverb_reference.bin` is a run of the engine's `AudioReverbSend` and
  `AudioReverbConvolver` on stereo noise (a send gain that changes four times, an impulse response of 0.5 s and one of 0.75 s
  fading in at a block, the level 0.7): the web driver matches it to 3.8e-6 over a run with a peak of 2.3, and the controls
  (level x1.25, the ears swapped, the send x0.8, no send) differ by 0.46 to 3.3.
- **Not covered.** One room for the listener (3.9 gives a sound in another room the tail of its own room); no early
  reflections that depend on the source's position; no diffraction through an open door beyond what
  the paths that escape cost the decay; surround output gets the reverb in
  the front pair; two bands only.
- **A half-open porch (board task 1072).** The library game's porch (floor, roof, one wall, three sides of colliders that
  absorb everything) measured a T20-based RT60 of 0.62 s low and 0.70 s high, and an early decay of about 7 s. The
  estimator is right: rebuilt as the unit test "A porch open on three sides hardly rings..." it gives 0.15 s with the
  doors shut (Sabine 0.16 s, Eyring 0.11 s, openings absorbing fully; 0.55 s walled in), and 0.85 s with its double doors
  open into the hall, as the game has them: the tail is the hall's, heard through the doors. The 7 s was the measuring
  script, not the engine: it cut the recording into bands with a brick-wall FFT filter, whose ringing starts the decay
  curve 0.23 s before the sound; from the sound's onset the same recording's early decay is 0.12 s.
- **The reverb bus.** `AudioServer.reverb_bus` (project setting `audio/general/3d_reverb_bus`, `Master` by default) names the
  bus the wet signal is added to, so a game can put effects, a volume or a mute on the reverb alone. The mixer looks the
  name up at every block and uses Master for a name no bus has. The web driver is told the bus's index and gets it again
  after every change to the buses (an index moves when a bus is added, removed or moved, a name can start or stop matching
  one), and the convolvers' output follows it. Bus effects do not reach a Sample playback's reverb in a web export, as they
  do not reach anything else a Sample playback plays.

**Three bands (task 1169).** The estimate keeps energy below 500 Hz, from 500 Hz to 2 kHz, and above, with a
\`mid_frequency_absorption\` of its own (-1: the same as \`absorption\`, which is what an older resource gives). The impulse
response cuts one noise with fourth-order Linkwitz-Riley crossovers (24 dB an octave, level across the join): the second-order
subtraction used for two bands let a slow high band fill a quickly dying middle one. Synthesis costs about twice as much
(2 s stereo: 2.0 ms to 4.1 ms, native -O2), spread over frames as before.

### 3.9 Per-room reverb (built)

What it is: §3.8 gives every sound the reverb of the room the listener is in. A sound in another room (a voice behind
a wall, a machine in the hall next door) rang with the listener's closet, which is wrong twice: the hall's long tail was
missing, and the closet's was added to something that never excited it. Now a sound that cannot see the listener rings
with the tail of the room it is in, heard through the wall. Switchable at run time (`AudioServer.reverb_per_room`, the
project setting `audio/general/3d_reverb_per_room`, on by default); `AudioStreamPlayer3D.get_reverb_zone()` says where a
sound was put.

- **Zones.** Zone 0 is the listener's room, as before. Up to `extra_zones` more (1, 2 and 3 at Low, Medium and High, and
  never more than `AudioReverb::MAX_ZONES - 1`) are rooms that hold a sound the listener cannot see. Each zone has its own send
  mix, convolver and impulse response, on both platforms. The count is a budget: every zone is one more partitioned
  convolution natively and one more `ConvolverNode` in the browser.
- **Which room a sound is in.** Once per estimate (every `1 / update_hz` seconds) the tracer asks, for every 3D sound that
  can send (playing or not, so that its room is known before it starts), one ray: can it see the listener? A sound nearer than
  1.5 m, or one that can (unless it sees it through a door, below), is in zone 0. The ones that cannot are grouped: a sound joins the first group whose anchor (the
  first sound of the group) is within 6 m and has a clear ray to it, or starts a new group, and past 12 groups it joins
  the nearest; which groups get the zones is below ("More rooms than zones"). The colliders a sound or the listener is part of (a character's capsule) do not count as
  walls. A group keeps its zone from one estimate to the next (the zone whose anchor is nearest to it within 6 m), so its impulse
  response is not thrown away and the sounds in it do not move.
- **The estimate is traced from the sound.** A zone's impulse response is the same estimator as the listener's, with the
  anchor sound's position where the listener's would be: the tail the room would give a listener standing there, which is
  what the sound excites. (The seed of the synthesis noise is the zone's number, so two rooms do not share noise.) An update is
  now one trace per zone, one after the other, under the same per-frame ray budget, so a scene with two rooms takes twice
  as many frames to settle and costs the same each frame.
- **Rooms that sound alike are one room.** A group whose estimate is within 3 dB in every time window and 35% in decay
  rate of the listener's is folded into zone 0 (a crate between a sound and the listener, two corners of a hall): it
  costs the trace and no impulse response, convolver or crossfade. The ordinary test (0.75 dB, 10%) still decides whether
  a zone's own impulse response changes.
- **How it reaches the listener.** The send is the sound after its occlusion gain and low-pass, so the hall's tail arrives
  as quiet and as dull as the wall makes the sound itself: the coupling between the two rooms is the occlusion path
  that §3.7 already measures. There is no separate transmission model for the reverberant field, and none is needed to get the
  main effect (a long hall tail, muffled and low, from behind a wall).
- **Doorways.** A sound the listener can see may still be in another room, seen through a door. The listener probe tells:
  32 rays from the listener, kept while the listener stands still, whose hits (10 cm off the walls) are the listener's room. A
  sound further than 1.5 m that can see under half of those points is in another room and joins a zone as a blocked sound
  does. The share it sees is about the door's share of the listener's view, which is the share of the other room's diffuse
  field that reaches the listener through it, so its send to that zone is scaled by its square root (at least `sqrt(1/32)`, the
  probe's resolution). A false call costs a trace, and the fold test puts it back in zone 0. A sound across the listener's own
  room sees 0.94 of it; the hall through a 1.2 m door, from 2 m back in a 4 m room, 0.22.
- **The listener's room rings too.** What reaches the listener from a sound in another room (through the wall, or through the
  door) excites the listener's room, so a sound in zone k also sends to zone 0: its send times its distance attenuation (as the
  panner computes it, at most 1) times its aperture. That is an equivalent source giving the same direct level at the listener;
  the occlusion is already in the signal, since the send is tapped after it. In the next-room clip this makes the whole clip
  3.6 dB louder, the closet's short ring under the hall's long one. `AudioReverbZoneSend` and the web driver's
  `setReverbSend(send, when, zone, listenerSend)` share one rule (`get_target()`): the zone gets the send, zone 0 the listener
  send while the zone is not 0, every other zone 0.
- **A room that holds no sound** gets no zone, on purpose. The listener's own estimate already sends its paths through an open
  door into an empty hall and counts what returns, so the hall's tail is in zone 0's impulse response, weighted by how much of
  it comes back through the door (the unit test: a small room with the door open decays slower and its last window is louder
  than with it shut). Through a wall, an empty room's field is two transmissions down, below hearing. A zone would cost a trace
  and a convolver and change nothing anyone could hear.
- **More rooms than zones.** Groups are capped at 12 a update. With more groups than `extra_zones`, the loudest get zones: the
  sum of their playing sounds' sends squared, a group that held a zone last time counted double so zones do not change hands on
  every note. Each of the others shares the zone, or the listener's room, that sounds most like its own: a 12-ray probe from the
  group's first sound gives the mean distance to the walls (about the mean free path) and their mean absorption, a miss counting
  as an opening (0.95), and Eyring's decay rate per band follows. The difference is the sum of the bands' |ln| rate ratios plus
  half the size's. A group sharing the listener's room goes there whole. Before, a group past the cap took the nearest zone,
  and the first groups registered took the zones whatever they held: a quiet closet could keep the hall's sound out.
- **Probe budget.** At most 256 probe rays an update (32 for the listener probe, 32 for each visible sound's view, 12 for each
  group's signature when there are more groups than zones); a sound past them keeps its last verdict or stays in the listener's
  room until the next update. A probe is kept until its sound or the listener moves 0.5 m, so a still scene casts none. The
  update that probed starts its trace on the next frame, so probes and trace never share one.
- **A sound that moves to another zone.** Its send in the old zone settles to 0 over a block as its send in the new one
  settles to its value (`AudioReverbZoneSend`): the old room's tail rings out of its convolver, nothing new goes in. The web
  does the same with one `GainNode` per zone a playback has ever sent to, all but the current one aimed at 0.
- **Parity.** `reverb_zones_reference.bin` is a run of `AudioReverbZoneSend` and two `AudioReverbConvolver`s: two zones with
  an impulse response each, a sound that stays in zone 0 and one that moves to zone 1 mid run, all the sends changing. The web
  driver matches it to 6e-5 in Chrome and 1.4e-6 in Firefox over a run with a peak of 3.6, and the controls (a sound that never moves,
  one sent to a zone with no room, a move 20 blocks late, a silent second room) differ by 1.2 to 3.7. A mutation of the driver that ignores the zone fails
  the comparison, as it should.
- **Cost.** 24 sounds in three rooms (8 in each, the listener in the first), main thread time in the tracer a frame averaged over 6 s,
  with one room for every sound and with a zone for each room. Native (threaded): Low 0.002 and 0.005 ms, Medium 0.008 and 0.018 ms,
  High 0.04 and 0.12 ms. Web export without threads: Low 0.002 and 0.004, Medium 0.024 and 0.058, High 0.09 and 0.09 (the update
  then takes a second and a quarter, 0.8 a second against 2.5, so the average does not grow). Web export with threads: Low 0.003 and
  0.005, Medium 0.010 and 0.030, High 0.064 and 0.16. A frame is still capped at 320 rays a thread (about 0.4 ms on the web), whatever the number of zones; what
  zones cost is the number of frames an update takes (twice as many for two rooms, three times for three) and
  the convolvers: every extra zone with an impulse response is one more partitioned convolution natively
  (0.09 to 0.28 ms a block, §3.8) and one more `ConvolverNode` in the browser. Finding each sound's room is 10 to 40 µs natively for 24 sounds (one
  ray each, and a ray between sounds that cannot see the listener), under the web's 100 µs clock there. At Medium, the design's
  half millisecond a frame (§3.5) takes the reverb's 0.31 ms and gives the zones' average of about 0.03 ms.
- **Follow-up cost.** The probes are 44 to 97 µs natively on the frame that casts them (256 rays at most) and nothing while
  the scene stands still; what the doorways add is the zones the doorway sounds now get. With 24 sounds behind a door and the
  listener moving every second (optimised editor, an idle machine, median of three rounds; `webgpu_tests/web_audio/reverb_rooms_cost.mjs`):
  one room against per-room, natively Low 0.018 and 0.027 ms a frame, Medium 0.025 and 0.040, High 0.060 and 0.187 (four zones).
  Web without threads: Low 0.060 and 0.057, Medium 0.085 and 0.131, High 0.166 and 0.215; with threads 0.054 and 0.062, 0.076
  and 0.106, 0.137 and 0.238. The half millisecond holds at Medium everywhere, even counting the reverb's 0.31 on top. High
  in this scene is over it read that way on the web (0.24 plus 0.31). A first measurement on a machine with a load average of
  30 had threads at Medium at 0.44, three or four times these; that was the load, not the tracer.
- **Not covered.** No crossfade of a sound's send between the two rooms' tails as it walks through the door (a block of fade,
  then the new room's tail swells in over the impulse response's own fade of half a second); a room seen through two doors
  gets the share of the view it has, not each door's; at most three rooms besides the listener's.

### 3.10 Diffraction (built, task 1168)

What it is: a sound that occlusion finds something in the way of also gets to the listener round it, over a shelf, past a
wall's end or through a doorway, and is panned from where it comes round. Switchable at run time
(`AudioServer.diffraction_enabled`, project setting `audio/general/3d_diffraction`); the search reaches
`audio/acoustics/diffraction_max_distance` (8 m) from the straight line. It is on by default: it only runs where occlusion
is on (which is opt-in), costs nothing for sounds in sight, and about 0.13 ms a frame natively (0.29 ms in a web export) for 25 muffled ones with a walking
listener (bq jobs 4282 and 4283, GTX 1080 machine).

- **The search** (`servers/audio/audio_diffraction.h`, a template over any scene that can say what a segment hits first, so
  the tests run it on boxes without physics). The straight line is cast from both ends; the two hits give a near and a far
  face. From a point 5 cm off each, out along the face to each side, up and down, offsets growing from 0.25 m, a point is
  tried on the near face, on the far face, then both at the same offset; the first offset that works is bisected. If
  none of the four ways off the face gives a way, the points that saw only one end are paired across directions (the
  doorway to the side, then over a screen). A way is kept only when every segment of it is clear, so a sealed room gives
  none. At most two bends.
- **The loss** of each way, per octave band from 125 Hz to 8 kHz: Kurze and Anderson's fit (Applied Acoustics 4, 1971) to
  Maekawa's barrier measurements (Applied Acoustics 1, 1968), `5 + 20 log10(sqrt(2 pi N) / tanh(sqrt(2 pi N)))` dB with
  `N = 2 delta / wavelength`; ISO 9613-2:1996's C3 for two edges and its 20 and 25 dB limits; and the longer way's inverse
  distance.
- **Applying it.** Occlusion has one gain and one Butterworth low-pass for a sound. The energy of the ways is added, times
  the share of the sound's rays that were blocked, to what the wall lets through, and the pair nearest that spectrum is
  chosen (least squares in dB over the bands for the cutoff from a quarter octave grid, then the gain that keeps the summed
  energy). Nothing added gives back the wall's own pair exactly. The direction heard is the unit vectors to the first edges
  and to the source weighted by the energy each brings; its difference from the true direction is smoothed (0.12 s) and the
  player pans with it (stereo, surround and HRTF). It is all worked out in C++, so Stream and Sample playback get the same
  numbers and the web's driver is unchanged.
- **Scheduling.** Inside the occlusion jobs, on the same threads. A sound is searched at most 10 times a second while it or
  the listener moves, twice a second while both stand still, and four sounds a physics frame, the longest waiting first.
  A search casts 100 to 250 rays.
- **Not covered.** Three or more bends (the library game's radio behind a glass counter and its head rail, heard from the
  porch); reflections (§3.8 has the reverb, §3.11 the early reflections); a way whose face points stick out further than
  the straight line's two faces; a doorway narrower than the step between offsets (0.75 m at most).

### 3.11 Early reflections (built, task 1169)

First-order image sources: a sound mirrored in a surface is where its echo off that surface seems to come from
(J. B. Allen and D. A. Berkeley, "Image method for efficiently simulating small-room acoustics", JASA 65, 1979, 943-950,
for a box; J. Borish, "Extension of the image model to arbitrary polyhedra", JASA 75, 1984, 1827-1836, for any
surfaces). Borish's two tests make an image count: the point the echo bounces at lies on the surface, and both legs are
clear. Each is one physics ray.

- **Surfaces** are planes found by 48 rays from the listener (at most 24, shared by all its sounds). A sound also tries
  the planes it already has echoes on, so one the probe misses for a moment is kept.
- **Taps**: the six loudest, at most 100 ms after the direct sound. A tap keeps its surface; one that loses it is silent
  for an update before another takes it, so a delay never jumps while it can be heard.
- **Level**, next to the sound itself: `sqrt(1 - absorption)` of the middle band, times direct distance over path
  length. Each tap is one level: no filter per tap.
- **Direction**: the image, panned by volume (also when the sound itself goes through HRTF, a choice made for cost).
- **Delay line**: the sound's mono mix before occlusion (after HRTF), a read position per tap that follows the delay
  with a 50 ms time constant (a little Doppler). `AudioReflectionDelayLine` natively; DelayNodes in the web Sample
  driver, held together by `webgpu_tests/web_audio/reflections_reference.bin`.
- **Cost**: at 15 Hz, 48 probe rays and up to about 2 rays per plane per sound, on the main thread between physics
  steps. A six-wall room with one sound is 60 rays and about 10 us natively. Sounds beyond
  `audio/acoustics/early_reflections_max_sounds` (16, web 8, nearest first) get none.
- **Off by default** (`audio/general/3d_early_reflections`), like occlusion and reverb.
- **Limits**: one bounce only; no diffraction of an echo; small surfaces can be missed by the probe; the traced
  reverb's impulse response also holds early energy, so with both on the first 100 ms are counted twice; a Stream
  sound's echoes stop when the stream does.

## 4. The two halves of each feature

| feature | native (`AudioServer`) | web (`GodotSampleDriver`) |
|---|---|---|
| HRTF (built) | `AudioHRTFVoice` in `AudioServer::_mix_step()` | The same voice in an `AudioWorklet`, from the same table (§3.6): `PannerNode`'s own set differs per browser. |
| occlusion (built) | `AudioOcclusionFilter` in `AudioServer::_mix_step()`: a per-voice gain and Butterworth low-pass whose parameters settle over a mix block (§3.7) | `GainNode` and `BiquadFilterNode` per voice, the same curve and settling |
| reverb (built) | Partitioned FFT convolution of the sends of the Stream playbacks, added to the reverb bus, Master by default (`AudioReverbConvolver`, §3.8) | `GainNode` sends into `ConvolverNode`s into the reverb bus's input; two crossfade when the impulse response changes |
| reverb zones (built) | A convolver, send mix and impulse response per zone (`AudioReverbZoneSend`, §3.9) | A `GainNode` per zone a playback has sent to, and a `ConvolverNode` pair per zone's impulse response |

The occlusion parameters cross into JS only when they change, as every other per-frame Sample update does
(`CLAUDE.md`, web audio rules).

## 5. Order (from the 2026-11-10 hand-off, step 1 and 2 done)

1. ~~Box3D two-sided trimeshes~~ (`TASKS.md` §4.114).
2. ~~Design and measurements~~ (this document; the Box3D ray-start fix, §4.118).
3. ~~HRTF panning~~ (§3.6; `TASKS.md` §2.69).
4. ~~Dynamic occlusion~~ (§3.7; `TASKS.md` §2.69).
5. ~~Path-traced reverb~~ (§3.8; `TASKS.md` §2.69).
5b. ~~Per-room reverb~~ (§3.9; `TASKS.md` §2.69).
6. Only if the CPU budget runs out: trace on the GPU with the BVH from `RAY_TRACING_DESIGN.md`.

## 6. Follow-ups found on the way

- **Box3D rays cost 1.7–1.8x Jolt's.** `b3World_CastRay` walks three trees (static, kinematic, dynamic) and our
  callback looks up the shape's instance and runs the Godot filter on every candidate. Profile before guessing.
- **The web reports two processors** whatever the machine has (`godot_js_os_hw_concurrency_get()` in
  `library_godot_os.js`, an upstream TODO about spawning too many threads). Code sizing work by
  `OS.get_processor_count()` gets two chunks on the web.
- **Threaded scaling past 12 threads** (§2): profile when the C++ tracer exists, since GDScript's calls may be the
  whole cause.

## 7. Open questions for the user

Decided:

- **Which HRIR set (2026-12-06):** SADIE II subject D1 (§3.6).
- **How a collider gets its acoustic material (2026-12-06):** from a **table per physics layer**, plus an **optional node
  that overrides it for one collider**. Built in step 4 (§3.7).
