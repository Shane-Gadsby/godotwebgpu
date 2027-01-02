# Engine additions (gameplay and engine classes): agent guide

For an AI coding agent building a game on this fork. These classes and methods do not exist in official Godot. Use them
instead of writing the same thing by hand: each one replaces a few dozen lines of tween, timer, pooling, or scene code.

- **Scope:** `CanvasItemMotion` (`translate_to`, `play_effect`, `burst`, `follow`, camera `shake`, `hit_stop`), `Walk2D`
  (`walk_to`), `FloatingText`, `SceneTransition`, `Spotlight`, `PlayerSettings`, `AudioOneShotSettings`
  (`play_audio_one_shot`), `DropZone2D`, the `Node2D` size, anchors, pointer input and focus, `AcousticMaterial` and
  `AcousticSurface3D` with HRTF, occlusion and reverb, `SectionStreamer`, `NamedColorSource`, `DocumentOutlineProvider`, and a
  few smaller additions. Rendering (camera, lens, exposure, tonemapper, 2D lighting, atmosphere and clouds), web export, HTML UI
  (`HtmlView`), Box3D, braced GDScript, MetaHuman, and the editor have their own guides in this folder.
- **Last checked against:** commit `283b19100ab` (editor build `661bade8a`), 2026-12-22.
  `docs/agents/tests/check_engine_guides.sh` runs the examples marked with a `res://run/` path and checks every name in the lists.
- **Human docs:** wiki [Engine Additions](https://github.com/Shane-Gadsby/godotwebgpu/wiki/Engine-Additions) (one page each:
  Moving-and-Effects, Walking, Floating-Text, Scene-Transitions, Spotlight, Player-Settings, Audio-One-Shots,
  Node2D-Size-and-Alignment, Node2D-Pointer-Input); docs site <https://shane-gadsby.github.io/estragon-docs/> (search "Moving and effects",
  "Player settings", "Spatial audio", "Node2D pointer input", "DropZone2D"); the class reference has a page for every class here.
- **Tests in the repo:** `--test --test-case="*Pointer input*,*Clicks follow z_index*,*Focus moves between*"` and `"*AudioOneShot*"`
  (engine unit tests), `webgpu_tests/audio_rays/` (spatial audio rays), and this guide's checker.

## Rules

1. **Reach for these before hand-rolling.** Flying an item to a slot, a hit flash, a damage number, a scene fade, a tutorial
   overlay, a volume slider that saves itself, a sound from a node that is about to be freed: each is one call below.
2. **Every motion call returns a handle, and you may drop it.** `translate_to()` and `play_effect()` return a
   `CanvasItemMotion`; `walk_to()` a `Walk2D`; `transition_to_scene()` a `SceneTransition`; `Spotlight.start()` a `Spotlight`.
   They go on by themselves. `await handle.finished` ends with `true` when it completed and `false` when it was cancelled,
   replaced, or its node went away. `finished` never fires in the frame it starts, so awaiting at once is safe. Check
   `is_running()` before awaiting a handle you kept: the signal fires once.
3. **Every time here takes milliseconds**, as the HTML UI does: `translate_to()`, `play_effect()`, and `burst()` (`duration`,
   `delay`, `stagger`), `FloatingText`, `transition_to_scene`, camera `shake`, and `hit_stop`. A string with a unit, such as
   `"500ms"` or `"0.5s"`, works for all of them. Passing seconds as a bare number (`0.8`) makes the motion all but instant. Easing names are CSS ones (`"ease-in-out"`, `"cubic-bezier(0.2, 0, 0, 1)"`)
   or Tween transitions (`"ease-out-back"`, `"ease-in-quad"`), a `Curve`, or a `Callable`.
4. **Less motion is honoured for you.** If the player asked the OS for less motion, things arrive in the next frame without
   flying, `FloatingText` shows nothing, `burst()` returns `null`, camera `shake()` does nothing, and `transition_to_scene`
   effects are fades. Signals still fire. Never branch on it yourself.
5. **Settings the player changes go through `PlayerSettings`**, not your own `ConfigFile`. It applies, saves, and loads them.
6. **Do not name your own class or autoload like one of ours without knowing what you lose.** See "Your own names win".
7. **A one-shot sound is a call on any node:** `play_audio_one_shot(stream, bus, position, settings)`. Do not add an
   `AudioStreamPlayer` to the scene for a sound that plays once.
8. **A fork scene that uses these opens in official Godot, which ignores the new properties,** and the scripts do not run there.

## Your own names win

A global script class or an autoload with the same name as one of the fork's classes hides the engine's class in scripts,
with one warning per name when the project loads. The names: `PlayerSettings`, `SceneTransition`, `Spotlight`, `FloatingText`,
`Walk2D`, `CanvasItemMotion`, `DropZone2D`, `SectionStreamer`, `NamedColorSource`, `AtmosphereTimeOfDay`, `AtmospherePreset`,
`AcousticSurface3D`, and `AudioOneShotSettings`. Classes official Godot has keep official Godot's rule (`class_name Node` is
still an error).

The engine's class stays in `ClassDB` (`ClassDB.class_exists`), but **only some of them can be created from your hidden name**.
Measured with `ClassDB.can_instantiate`: `PlayerSettings` (an object, and `Engine.get_singleton("PlayerSettings")` returns the
singleton), `DropZone2D`, `SectionStreamer`, `NamedColorSource`, `AtmosphereTimeOfDay`, `AtmospherePreset`, `AcousticSurface3D`,
and `AudioOneShotSettings` can. `SceneTransition`, `Spotlight`, `FloatingText`, `Walk2D`, and `CanvasItemMotion` cannot: they are
handles or static helpers. Their instances still come from `get_tree().transition_to_scene()`, `walk_to()` and
`translate_to()`, but **`FloatingText.pop()` and `Spotlight.start()` become unreachable if your project declares those
names**. The wiki says `ClassDB.instantiate("SceneTransition")` reaches the engine's class; it does not (it errors with "cannot
be instantiated"). If you need both, name your own class differently.

## A complete example

One script that runs headless and uses the main calls. The checker runs it.

```gdscript res://run/engine_basics.gd
extends SceneTree

var failures := 0


func check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


func _initialize() -> void:
	run.call_deferred()


func run() -> void:
	# PlayerSettings: ready-made settings, and your own with an apply callback.
	var changes := []
	PlayerSettings.changed.connect(func(key, value): changes.append(key))
	PlayerSettings.add("gameplay/screen_shake", 1.0)
	var applied := []
	PlayerSettings.add("video/fps_limit", 0, func(fps): applied.append(fps))
	check(PlayerSettings.has("audio/master") and PlayerSettings.has("video/fullscreen") and PlayerSettings.has("language"), "ready-made settings exist")
	check(PlayerSettings.get_value("gameplay/screen_shake") == 1.0 and not PlayerSettings.is_changed("gameplay/screen_shake"), "your own setting starts at its default")
	PlayerSettings.set_value("video/fps_limit", 60)
	check(PlayerSettings.get_value("video/fps_limit") == 60 and PlayerSettings.is_changed("video/fps_limit") and applied == [0, 60], "apply is called now and on every change")
	PlayerSettings.reset("video/fps_limit")
	check(PlayerSettings.get_value("video/fps_limit") == 0 and changes.has(&"video/fps_limit"), "reset() restores the default and emits changed")

	# CanvasItemMotion: translate_to returns a handle you can await.
	var coin := Node2D.new()
	root.add_child(coin)
	var motion: CanvasItemMotion = coin.translate_to(Vector2(200, 100), { "duration": 100 })
	var completed: bool = await motion.finished
	check(completed and coin.global_position.is_equal_approx(Vector2(200, 100)), "translate_to arrives and finished(true) is emitted (%s)" % coin.global_position)
	CanvasItemMotion.register_effect("wobble", func(t, strength, _direction): return { "rotation": sin(t * TAU * 3) * 0.2 * strength * (1 - t) })
	check("wobble" in CanvasItemMotion.get_effect_names() and "bounce" in CanvasItemMotion.get_effect_names(), "register_effect adds to get_effect_names()")
	var effect := coin.play_effect("wobble", { "duration": 100 })
	check(await effect.finished and coin.rotation == 0.0, "an effect only changes the drawing and leaves the node undisplaced")

	# Walk2D: a straight line at a speed (a grid or the navigation map when there is one).
	var walker := Node2D.new()
	root.add_child(walker)
	var walk: Walk2D = walker.walk_to(Vector2(100, 0), { "speed": 1000.0, "route": "straight" })
	var arrived: bool = await walk.finished
	check(arrived and walk.get_status() == Walk2D.STATUS_ARRIVED and walker.global_position.is_equal_approx(Vector2(100, 0)), "walk_to arrives (%s)" % walker.global_position)

	# FloatingText and one-shot sounds need no scene and no nodes of your own.
	FloatingText.set_style("damage", { "color": Color.RED, "motion": "fall" })
	FloatingText.pop("-5", Vector2(10, 10), { "style": "damage" })
	FloatingText.clear()
	var wav := AudioStreamWAV.new()
	wav.data = PackedByteArray([0, 0, 0, 0])
	var settings := AudioOneShotSettings.new()
	settings.volume_db = -6.0
	settings.random_pitch = 1.1
	var player := coin.play_audio_one_shot(wav, &"Master", null, settings)
	check(player is AudioStreamPlayer2D and is_equal_approx(player.volume_db, -6.0), "play_audio_one_shot returns the AudioStreamPlayer2D it made")
	player.stop()

	# Node2D layout: a plain Node2D is a box with a size you set.
	var panel := Node2D.new()
	root.add_child(panel)
	panel.layout_width = 120
	panel.layout_height = 40
	check(panel.get_layout_rect().size == Vector2(120, 40), "layout_width and layout_height size a plain Node2D box")
	check(panel.pointer_filter == Control.MOUSE_FILTER_IGNORE, "pointer input is off by default")

	# DropZone2D takes a shape and a check; accepts() asks both.
	var zone := DropZone2D.new()
	var shape := RectangleShape2D.new()
	shape.size = Vector2(64, 64)
	zone.shape = shape
	zone.accept_check = func(data): return data is String and data == "meal"
	root.add_child(zone)
	check(zone.accepts("meal") and not zone.accepts("junk"), "DropZone2D.accepts follows accept_check")
	quit(1 if failures else 0)
```

A second script covers the classes that need a scene change, a thread, audio, or the colour picker:

```gdscript res://run/engine_world.gd
extends SceneTree

var failures := 0


func check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


func make_scene(label: String) -> PackedScene:
	var node := Node3D.new()
	node.name = label
	var child := Node3D.new()
	child.name = "Child"
	node.add_child(child)
	child.owner = node
	var scene := PackedScene.new()
	scene.pack(node)
	node.free()
	return scene


func _initialize() -> void:
	run.call_deferred()


func run() -> void:
	# SceneTransition: covers, swaps, uncovers.
	var first := Node.new()
	first.name = "First"
	root.add_child(first)
	current_scene = first
	var transition: SceneTransition = transition_to_scene(make_scene("Second"), { "effect": "fade", "duration": 50 })
	var changed: bool = await transition.finished
	check(changed and current_scene != null and current_scene.name == "Second", "transition_to_scene swaps the scene behind a cover")
	check(transition.get_phase() == SceneTransition.PHASE_DONE and not transition.is_running(), "the transition is over")

	# SectionStreamer: a scene loads on background threads and arrives a few nodes at a time.
	DirAccess.make_dir_recursive_absolute("user://sections")
	ResourceSaver.save(make_scene("Section"), "user://sections/section_1.scn")
	var streamer := SectionStreamer.new()
	root.add_child(streamer)
	if SectionStreamer.is_supported():
		var ready_ids := []
		streamer.section_ready.connect(func(id, node): ready_ids.append(id))
		var id := streamer.load_section("user://sections/section_1.scn", root, Transform3D(Basis(), Vector3(0, 0, -750)))
		check(id != 0 and streamer.has_section(id), "load_section returns an id and the streamer knows it")
		for i in 120:
			await process_frame
			if streamer.is_section_ready(id):
				break
		var section: Node3D = streamer.get_section_node(id)
		check(ready_ids.has(id) and section != null and section.position.z == -750.0 and section.has_node("Child"), "section_ready: the node is in the tree at its transform")
		streamer.unload_section(id)
		for i in 60:
			await process_frame
		check(not streamer.has_section(id), "unload_section removes it")
	else:
		print("skip SectionStreamer: no threads on this platform")

	# Acoustics
	var wall := AcousticMaterial.new()
	check(is_equal_approx(wall.transmission, 0.3) and is_equal_approx(wall.absorption, 0.2) and wall.cutoff_frequency == 1500.0, "AcousticMaterial defaults")
	wall.transmission = 0.03
	AudioServer.set_occlusion_layer_material(1, wall)
	check(AudioServer.get_occlusion_layer_material(1) == wall, "a physics layer's material is set on AudioServer")
	AudioServer.set_occlusion_layer_material(1, null)
	var body := StaticBody3D.new()
	var surface := AcousticSurface3D.new()
	surface.material = wall
	body.add_child(surface)
	root.add_child(body)
	check(not AudioServer.occlusion_enabled and not AudioServer.reverb_enabled and not AudioServer.hrtf_enabled, "occlusion, reverb and HRTF are off by default")

	# NamedColorSource: your own named colours in the colour picker.
	var source := TeamColors.new()
	var picker := ColorPicker.new()
	picker.add_named_color_source(source)
	check(source.get_title() == "Team colors" and source.get_groups()[0]["colors"].size() == 2, "a NamedColorSource subclass reports its groups")
	picker.free()

	# The sun and moon for a place and a time, without a node (the node form is AtmosphereTimeOfDay).
	var sky := AtmosphereTimeOfDay.calculate(45.0, 0.0, 0.0, 2026, 6, 21, 12.0, 0.0)
	check(absf(sky.sun_elevation - 68.4) < 1.0, "the June solstice sun at 45 degrees north is about 68 degrees up at noon (%.1f)" % sky.sun_elevation)
	quit(1 if failures else 0)


class TeamColors extends NamedColorSource:
	func _get_title():
		return "Team colors"

	func _get_groups():
		return [{
			"title": "Teams",
			"colors": [
				{ "name": "red", "color": Color.RED },
				{ "name": "blue", "color": Color.BLUE },
			],
		}]
```

## Moving, effects, bursts, following, shaking

On every `Node2D`, `Control`, and `HtmlElement` (they are `CanvasItem`s):

```gdscript check
extends Node2D

func _ready() -> void:
	# Fly a copy of the apple into the bag; the original stays. Then the bag hops.
	await $Apple.translate_to($HUD/Bag, { "clone": true, "arc": 60, "scale": 0.5 }).finished
	$HUD/Bag.play_effect("bounce")
	# Ten coins to the counter, one per 50 ms, each straying up to 40 px.
	$Chest.translate_to($HUD/Coins, { "count": 10, "stagger": 50, "spread": 40, "on_land": func(i): print("coin ", i) })
	$Chest.burst("coins", { "count": 40 })
	# Impact weight.
	get_tree().hit_stop()
	$Camera2D.shake(6)
	$Enemy.play_effect("flash")
```

- `translate_to(target, options)`: `target` is a `CanvasItem` (middle of a `Control`, origin of a `Node2D`), a `Node3D` as the
  camera sees it, an `HtmlElement`, or a `Vector2`. Options: `duration` (500 ms), `delay`, `easing` (`"ease-in-out"`), `arc` (pixels,
  positive bends up), `scale`, `rotation`, `opacity` (what it changed to on arrival, relative), `from`, `clone` (a picture
  flies above everything and takes no input), `count` (up to 256), `stagger`, `spread`, `on_land` (called with each copy's number).
  A moving target is followed; a freed one is where it last was. A `Control` in a `Container` moves by its offset transform.
- `play_effect(name, options)`: `"bounce"`, `"pop"`, `"shake"`, `"pulse"`, `"flash"` or your own through
  `CanvasItemMotion.register_effect(name, callable)` (the callable gets `t` 0 to 1, `strength`, `direction` and returns a
  dictionary with any of `position`, `rotation`, `scale`, `modulate`, added to how it is drawn). Options `duration`, `delay`,
  `strength` (1.0), `direction`, `repeat` (0 = until cancelled). Only the drawing changes, so the node is never left displaced.
  The same effect again restarts it, different effects add up.
- `burst(look, options)`: `"sparkle"`, `"confetti"`, `"puff"`, `"coins"` or a `PackedScene` of particles; options `count`,
  `colors`, `texture`, `duration`, `strength`, `size`, `direction`, `spread`. Returns the node or `null`.
- `HtmlElement.follow(target, options)` keeps a page element on a node (name tags, health bars): `offset`, `anchor`
  (default `"bottom"`), `edge` (`"hide"` or `"stay"`), `margin` (8), and in 3D `full_size_distance` and `hidden_by`. CSS can read
  `data-follow` (`shown`, `edge`, `hidden`) and `--follow-angle`. Details are in the HTML UI guide.
- `Camera2D.shake(strength = 8.0, duration = 400)` pixels; `Camera3D.shake(strength = 1.0, duration = 400)` degrees, the duration in
  milliseconds (or `"0.4s"`). Knocks add up
  to at most twice the strongest, and no camera property changes. The player scales it with `PlayerSettings` `video/camera_shake`.
- `get_tree().hit_stop(duration = 80, time_scale = 0.05)`: real milliseconds (or `"0.08s"`). `Engine.time_scale` is untouched; sound, HTML pages,
  and timers or tweens that ignore the time scale go on.
- A motion stands still while its node cannot process (a paused game). Control it with `pause()`, `resume()`, `finish()`
  (jumps to the end, `finished(true)`), `cancel()` (puts it back, `finished(false)`), `get_progress()`.

## Walking

`Node2D.walk_to(target, options)` moves the node directly (no collisions) along a route and returns a `Walk2D`.
Options: `speed` (100 px/s), `route` (an `AStarGrid2D` in global coordinates, a `PackedVector2Array`, or `"straight"`; without it
the navigation map when the scene has a `NavigationRegion2D`, else a straight line), `stop_distance`, `partial` (go as near as
possible when there is no way), `navigation_layers`. A moving target is followed, a new walk replaces the old one.

```gdscript check
extends Node2D

func serve(customer: Node2D, register: Node2D, grid: AStarGrid2D) -> void:
	var walk := customer.walk_to(register, { "speed": 60, "route": grid })
	walk.direction_changed.connect(func(direction: Vector2):
		$Sprite.flip_h = direction.x < 0
		$Sprite.play("walk" if direction else "idle"))
	if await walk.finished:
		print("arrived with ", walk.get_remaining_distance(), " px left")
	elif walk.get_status() == Walk2D.STATUS_NO_ROUTE:
		print("no way there")
```

`Walk2D`: `finished(arrived)`, `direction_changed(direction)` (zero when it stops), `speed` (changeable on the way),
`get_status()` (`STATUS_WALKING`, `STATUS_ARRIVED`, `STATUS_NO_ROUTE`, `STATUS_CANCELLED`), `get_direction()`, `get_route()`
(empty until the first frame), `get_remaining_distance()`, `is_walking()`, `cancel()`. For crowds and avoidance use
`NavigationAgent2D` with a `CharacterBody2D`.

## Floating text

`FloatingText.pop(text, at, options)`: `at` is a `Vector2` or `Vector3` in the world, a `CanvasItem`, a `Node3D`, or an
`HtmlElement`. Options: `style`, `color`, `font`, `font_size` (24), `outline_color`, `outline_size` (6), `motion`
(`"rise"` default, `"pop"`, `"fall"`, `"still"`), `duration` (900 ms), `distance` (48 px), `offset`. `set_style(name, options)` keeps a set
under a name; `clear()` removes everything showing. Words at the same place stack. One node above the UI draws all of them.

## Scene transitions

`get_tree().transition_to_scene(scene, options)`: `scene` is a path or a `PackedScene`. Options: `effect` (`"fade"`, `"wipe"`,
`"circle"`), `duration` (300 ms), `uncover_duration`, `easing`, `color` (black), `direction` (wipe), `center` (a window position or a
node, for the circle), `shader` (a `Shader` or `ShaderMaterial` with a `progress` uniform from 0 to 1), `show_progress`,
`unpause`. A path loads in the background while the screen is covered; input is blocked until uncovered; it runs in real time
while paused. If loading fails the old scene is uncovered and `finished(false)`. The handle has `covered`, `uncovering`,
`finished(changed)`, `load_progress_changed(progress)`, `get_phase()` (`PHASE_COVERING`, `PHASE_LOADING`, `PHASE_UNCOVERING`,
`PHASE_DONE`), `get_load_progress()`, `is_running()`. On the web a custom shader can hitch the first time while it compiles;
the built-in effects do not.

## Spotlight (first-time help)

```gdscript check
extends Control

func _ready() -> void:
	await Spotlight.start([
		{ "target": $Apple, "text": "Drag the apple to the customer.", "drag_to": $Customer, "until": $Customer.served },
		{ "target": $Money, "text": "This is what you have earned." },
	], { "id": "first_day" }).finished
	print("tutorial over, or seen before")

func replay() -> void:
	Spotlight.forget("first_day")
	print(Spotlight.was_seen("first_day"))
```

A step has `target` (`HtmlElement`, `CanvasItem`, or `Node3D`; none darkens everything), `text`, `until` (a `Signal` or a
`Callable` returning true; without it the bubble has a Next button), `drag_to`, `shape` (`"rect"`, `"circle"`), `margin` (8),
`block`. Options: `id` (shown once per player, remembered through `PlayerSettings`; when seen before nothing shows but
`finished` still fires), `skip` (false removes the Skip button), `color`, `theme`, `next_text`, `skip_text`. `ui_cancel` skips.
Signals `finished(completed)` (false if skipped) and `step_changed(step)`; methods `next()`, `skip()`, `get_step()`,
`get_step_count()`, `is_running()`, static `forget(id)`, and `was_seen(id)`.

## PlayerSettings

An autoload-like singleton (`Engine.get_singleton("PlayerSettings")`) for what the player chooses. A change is applied at once,
saved to `user://player_settings.cfg` half a second later and applied again at the next start before the first scene. Only
values that differ from their default are saved, so changing a default in an update reaches everyone who never touched it.
From the editor, your own saved value for a default you changed is dropped with a message.

| Key | Value |
|---|---|
| `audio/<bus>` | 0.0 to 1.0 linear, one per bus, snake_case (`audio/master`, `audio/sound_effects`); default is the bus layout's volume |
| `video/window_mode` | `"windowed"`, `"maximized"`, `"fullscreen"`, `"exclusive_fullscreen"` |
| `video/fullscreen` | bool |
| `video/vsync` | bool |
| `video/camera_shake` | 0.0 to 1.0, how much `shake()` shakes |
| `language` | a locale such as `"fr"`, or `""` for the system's |

API: `add(key, default, apply = Callable())` (your own keys; for a ready-made key it changes the default), `get_value`, `set_value`,
`get_default`, `has`, `is_changed`, `reset`, `reset_all`, `get_keys`, `save`, signal `changed(key, value)`, and
`bind_control(control, key)` (a `Range`, `CheckBox` or other toggle button, `OptionButton`, or `LineEdit`; a volume fills the whole
slider range). In an `HtmlView`: `bind:value="PlayerSettings.audio_music"`, `bind:checked="PlayerSettings.video_fullscreen"`
(`_` in place of `/`). On the web full screen is not applied at start: browsers need a click first. A game that never touches
`PlayerSettings` writes no file.

## Audio one-shots

`play_audio_one_shot(stream, bus = &"Master", position = null, settings = null)` on any `CanvasItem` (returns an
`AudioStreamPlayer2D`) and `Node3D` (an `AudioStreamPlayer3D`). `position` is a `Vector2` or `Vector3` in world coordinates or
`null` for the node's own (for a HUD item in a `CanvasLayer` it is the world point under it). The player goes under the node's
`Viewport`, so an enemy's death sound outlives the enemy, unless `settings.follow` is true. It frees itself at the end; a
looping clip never ends, so keep the returned player and stop it. It runs while paused if the node does. Keep one
`AudioOneShotSettings` per kind of sound (or save a `.tres`).

| `AudioOneShotSettings` | Default | |
|---|---|---|
| `volume_db`, `random_volume_offset_db` | 0, 0 | `random_volume_offset_db` is up to that many dB louder or quieter |
| `pitch_scale`, `random_pitch` | 1, 1 | `random_pitch` up to that many times higher or lower, in octaves; must be 1 or more |
| `from_position` | 0 | start in seconds |
| `follow` | false | player under the node |
| `playback_type` | 0 | stream or sample |
| `max_distance` | 0 | 0 keeps the player's default (2000 px in 2D, none in 3D) |
| `attenuation`, `panning_strength`, `area_mask` | 1, 1, 1 | 2D: `attenuation` |
| `unit_size`, `max_db`, `attenuation_model` | 10, 3, 0 | 3D only |

## DropZone2D

A place in the 2D world that takes Godot drag and drop from a `Control`, a `Node2D` with `_get_drag_data`, or a `draggable="true"` element
of an `HtmlView` (then `data` is an `HtmlDataTransfer`). Give it a `shape` (not physics), an `accept_check` callable (or override
`_can_drop(data)`), connect `dropped(data, position)`. Also `drag_started`, `drag_entered`, `drag_exited`, `drag_ended`,
`highlight` (a node shown while a fitting drag is on) with `highlight_when` (`HIGHLIGHT_WHEN_DRAGGING` or `HIGHLIGHT_WHEN_OVER`), `disabled`,
`accepts(data)`, `is_drag_over()`, `is_drag_possible()`. It follows the camera, works by touch and gamepad, and is in the way
only while something it takes is dragged. What is drawn in front of it (a panel) gets the drop first. No checks means it takes everything.

## Node2D size, anchors, pointer input, and focus

Every `Node2D` has a layout size and the pointer events of a `Control`. All of it is off or inert until you set it.

- **Size:** `layout_width`, `layout_height`, `layout_size`, `layout_origin` (0 to 1 point of the box at the node's position),
  `layout_box_size`, `get_layout_rect()`. A `Sprite2D`, `Polygon2D`, `Line2D`, and similar already have the size of what they draw
  (changing it scales the node); a plain `Node2D` is a box with no size until you set one. `layout_fit_children` makes the box the
  extent of its children (`layout_fit_pixel_perfect` for visible pixels only). A `Control` child of a `Node2D` anchors to the
  node's layout rectangle, not the viewport (different from official Godot).
- **Align and anchor:** `align_in_parent(horizontal, vertical, margin)` with `LAYOUT_ALIGN_KEEP`, `LAYOUT_ALIGN_BEGIN`,
  `LAYOUT_ALIGN_CENTER`, `LAYOUT_ALIGN_END` (constants of `CanvasItem`, so `Node2D.LAYOUT_ALIGN_END` works), and
  `get_aligned_position()` for a tween. `set_layout_anchors_and_offsets_preset(Control.PRESET_FULL_RECT, margin)` makes the node
  follow its closest ancestor with a size, or the viewport (not a `Camera2D`: use a `CanvasLayer` for screen-fixed things).
  `layout_mode` is `LAYOUT_MODE_POSITION` or `LAYOUT_MODE_ANCHORS`. `layout_aspect` (`LAYOUT_ASPECT_STRETCH`, `_FIT`, `_COVER`,
  `_WIDTH_CONTROLS_HEIGHT`, `_HEIGHT_CONTROLS_WIDTH`) keeps a ratio; `Control` has it too.
- **Pointer input:** set `pointer_filter` to `Control.MOUSE_FILTER_STOP` or `MOUSE_FILTER_PASS` (default `IGNORE`: no cost). Then
  `_pointer_input(event)` / signal `pointer_input`, `pointer_entered`, `pointer_exited`, `is_pointer_hovered()`,
  `pointer_cursor_shape`, `pointer_tooltip_text`, or `_get_pointer_tooltip(at)`, `_pointer_has_point(point)` for another shape,
  `pointer_pixel_perfect` on `Sprite2D`, and `AnimatedSprite2D`. The hit area is the layout rectangle (a plain `Node2D` needs a
  size). It competes with `Control` nodes by draw order; **Stop** keeps the event from `_unhandled_input` and physics picking.
  Drag and drop is the same three methods as a `Control` (`_get_drag_data`, `_can_drop_data`, `_drop_data`).
  `gui/common/input_follows_z_index` (editor-created projects have it on; a project from official Godot keeps tree order until
  you turn it on) makes Controls follow `z_index` too: a `ColorRect` or `Panel` with a z_index drawn over buttons then takes their
  clicks unless its mouse filter is Ignore.
- **Focus:** `input_focus_mode` (click or all), `grab_input_focus()`, `release_input_focus()`, `has_input_focus()`,
  `focused_input` signal or `_focused_input(event)`, `input_focus_entered` and `_exited`, and `input_focus_neighbor_*`,
  `input_focus_next`, and `_previous`. The `ui_*` actions stay on one canvas unless you set a neighbour on purpose.
- **A scene that uses these opens in official Godot, which ignores them,** so anchored nodes stay where they were saved.

```gdscript check
extends Sprite2D

func _ready() -> void:
	pointer_filter = Control.MOUSE_FILTER_STOP
	pointer_cursor_shape = Control.CURSOR_POINTING_HAND
	pointer_entered.connect(func(): modulate = Color(1.2, 1.2, 1.2))
	pointer_exited.connect(func(): modulate = Color.WHITE)
	layout_width = 96
	align_in_parent(Node2D.LAYOUT_ALIGN_END, Node2D.LAYOUT_ALIGN_END, Vector2(16, 16))

func _pointer_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT:
		print("Clicked at ", event.position)

func _get_drag_data(_at_position: Vector2) -> Variant:
	return self
```

## Spatial audio and acoustics

Opt in per project or per run; all of it is off by default and free while off. Settings `audio/general/3d_hrtf` (false),
`3d_hrtf_quality` (1), `3d_occlusion` (false), `3d_occlusion_quality` (1), `3d_reverb` (false), `3d_reverb_quality` (1),
`3d_reverb_bus` (`Master`), `3d_reverb_level_db` (0.0), `3d_reverb_per_room` (true), `3d_early_reflections` (false; first
echoes, one bounce, nearest `audio/acoustics/early_reflections_max_sounds` sounds: 16, web 8; `early_reflections_enabled`,
`use_early_reflections` per player). `AcousticMaterial` has three bands: `low_frequency_transmission` and
`mid_frequency_absorption`, -1 by default for "same as the other". At run time the same names are properties of
`AudioServer`: `hrtf_enabled`, `hrtf_quality`, `occlusion_enabled`, `occlusion_quality` (`OCCLUSION_QUALITY_LOW` one ray 15 times a
second, `MEDIUM` five rays 30 times a second, `HIGH` nine rays 60 times a second), `occlusion_default_material`,
`reverb_enabled`, `reverb_quality`, `reverb_bus`, `reverb_level_db`, `reverb_per_room`. Ask `is_hrtf_supported()`,
`is_occlusion_supported()`, `is_reverb_supported()`, and the `_active()` forms before showing an option; `get_occlusion_stats()` and
`get_reverb_stats()` report the tracer's work.

- **HRTF** pans every `AudioStreamPlayer3D` per ear (headphones; stereo output only). A player opts out with `use_hrtf`. The same
  built-in filters on every platform, web included (needs `AudioWorklet`).
- **Occlusion** makes sounds quieter and duller behind colliders. A ray from the listener to the sound multiplies the
  `AcousticMaterial.transmission` of everything it crosses (two walls of 0.3 give 0.09) and cascades the cutoffs. A collider takes
  its material from an `AcousticSurface3D` child, else from its physics layer's entry in the table
  (`AudioServer.set_occlusion_layer_material(layer, material)` or settings `audio/acoustics/layer_materials/layer_N`), else
  `occlusion_default_material`.
- **Reverb** traces paths from the listener through the same colliders (`absorption` for lows and mids,
  `high_frequency_absorption` above about 2 kHz) and builds an impulse response; with `reverb_per_room` a sound the listener
  cannot see rings with its own room's tail. Quality `LOW`, `MEDIUM`, `HIGH` update once, twice, and four times a second.
- `AcousticMaterial` defaults: `transmission` 0.3 (amplitude, not power: 0.1 is -20 dB), `cutoff_frequency` 1500 Hz, `absorption`
  0.2, `high_frequency_absorption` 0.3. Starting points: curtain 0.8 / 6000 / 0.35 / 0.6, glass 0.5 / 4000 / 0.05 / 0.03, wooden door
  0.35 / 2500 / 0.1 / 0.1, brick 0.1 / 800 / 0.03 / 0.05, concrete 0.03 / 400 / 0.01 / 0.03, vault door 0.0 / 100 / 0.02 / 0.02.
- It needs a 3D physics server and the audio driver able to filter; cost is measured at 58 to a few hundred microseconds a
  frame for the occlusion rays of 33 sources (Box3D), design in `webgpu_site/SPATIAL_AUDIO_DESIGN.md`.

## Streaming a big world: SectionStreamer

`SectionStreamer.load_section(path, parent, transform)` loads a scene on background threads, instantiates it on a worker and adds
it to the tree a few nodes at a time within `attach_budget_ms` per frame (negative follows the project setting
`rendering/streaming/section_attach_budget_ms`, 1.0 ms). It returns an id (0 on failure) and the streamer must be in the tree.
Signals `section_ready(id, node)`, `section_failed(id, path)`, `section_unloaded(id)`; `unload_section(id)` removes and frees over
the next frames; `get_section_state(id)` (`SECTION_STATE_*`), `is_section_ready`, `get_section_node`, `get_section_ids`,
`get_pending_count`. **The root is added empty and its children follow:** a script on the root cannot find its children in
`_ready()`; define `_section_ready()` on the root and it runs once after every child is in. Children that reach each other
by path in `_ready()` find only siblings that come before them. It needs threads: check `SectionStreamer.is_supported()` (false on a
web export without threads) and fall back to `PackedScene.instantiate()`.

## NamedColorSource and DocumentOutlineProvider

`NamedColorSource` (extend it) gives a `ColorPicker` named colours: override `_get_title()` and `_get_groups()` (a list of
`{ "title", "colors": [{ "name", "color", "label"?, "tooltip"?, "actions"?, "metadata"? }] }`), add it with
`ColorPicker.add_named_color_source(source)` (one picker) or `ColorPicker.add_global_named_color_source(source)` (all), call
`notify_changed()` when entries change, handle `_perform_action(action, entry)`. A pick emits `ColorPicker.named_color_picked`.
It is for editor plugins. `DocumentOutlineProvider` is editor-internal (the script editor's outline for `.html` and `.css`);
do not use it from a game.

## Sun and moon

`AtmosphereTimeOfDay` (node) places two `DirectionalLight3D`s (`sun_path`, `moon_path`) and turns the stars of its `environment`
for `latitude`, `longitude`, `utc_offset`, `year`, `month`, `day`, `hour`, `north_angle`; `day_length` seconds a day with
`playing`, `time_scale`, `moon_light_energy`. The static `AtmosphereTimeOfDay.calculate(latitude, longitude, utc_offset, year,
month, day, hour, north_angle)` returns `sun_direction`, `moon_direction`, `sun_elevation`, `sun_azimuth`, `moon_phase`,
`moon_illumination`, `stars_basis`, `local_sidereal_time`. `AtmospherePreset` (`load_preset(PRESET_EARTH | PRESET_MARS_DUST |
PRESET_ALIEN_GREEN)`, `apply_to(environment)`) holds a planet's air; only Forward+ draws the atmosphere (see the rendering guide).

## Knowing when a scene's pipelines are ready

On Forward+ with Vulkan, Metal or Direct3D 12, loading a mesh starts its pipelines compiling on worker threads, which takes
seconds on a machine that has never run the game. A frame that draws something whose pipeline is not ready waits for it. Keep
the loading screen up until the count of compilations still running is zero:

```gdscript
# Under the loading screen: add the scene, let it draw twice, then wait.
add_child(level)
var quiet := 0
var frames := 0
while quiet < 3:
	await get_tree().process_frame
	frames += 1
	var pending := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_PENDING)
	quiet = quiet + 1 if frames > 2 and pending == 0 else 0
```

- Loading the scene does not draw it: what the camera has not seen yet may still need a pipeline the first time it does.
- The count covers material and canvas pipelines only. Effects switched on by a setting, particle shaders and shaders that
  were not baked into the export are not in it. For features a setting turns on later, call
  `RenderingServer.precompile_pipelines(features)` (`is_pipeline_precompile_supported()` says whether it does anything).
- Time the machine (an automatic quality choice, a benchmark) only after the count is zero.
- On the web and on the Compatibility renderer the count stays at zero.

## Smaller additions

- `Geometry2D.is_point_in_polygon(point, polygon)`.
- `Expression` accepts `a if condition else b`.
- `TextEdit.caret_multiple_modifier` (`MULTIPLE_CARETS_MODIFIER_ALT` or `_CMD_OR_CTRL`).
- Tooltip delay `gui/timers/tooltip_delay_sec` is read each time a tooltip starts.

## Traps

- `FloatingText`, `Spotlight`, `Walk2D`, `SceneTransition`, and `CanvasItemMotion` cannot be created with `.new()`; get them from
  the call that returns them.
- `await handle.finished` returns the `bool`. `if await walk.finished:` is the arrival test.
- `walk_to()` ignores collisions. A walk on a grid needs the grid in global coordinates.
- `translate_to(..., { "clone": true })` leaves the original in place; without `clone` the node itself moves and stays there.
- `PlayerSettings.add()` for a ready-made key changes its default and adds your `apply` on top of what it does.
- A looping clip played by `play_audio_one_shot()` is never freed.
- A `SectionStreamer` section's children are not there in the root's `_ready()`; use `_section_ready()`.
- A project that already has its own `PlayerSettings` or `SceneTransition` keeps working, but see "Your own names win".

## The names this guide relies on

<!-- check:api -->
`CanvasItem` `translate_to` `play_effect` `burst` `play_audio_one_shot` `LAYOUT_ASPECT_STRETCH` `LAYOUT_ASPECT_FIT` `LAYOUT_ASPECT_COVER` `LAYOUT_ASPECT_WIDTH_CONTROLS_HEIGHT` `LAYOUT_ASPECT_HEIGHT_CONTROLS_WIDTH` `LAYOUT_ALIGN_END` `LAYOUT_ALIGN_BEGIN` `LAYOUT_ALIGN_CENTER` `LAYOUT_ALIGN_KEEP`
`CanvasItemMotion` `finished` `landed` `cancel` `finish` `pause` `resume` `get_progress` `is_running` `is_paused` `register_effect` `unregister_effect` `get_effect_names`
`Walk2D` `finished` `direction_changed` `speed` `get_status` `get_direction` `get_route` `get_remaining_distance` `is_walking` `cancel` `STATUS_WALKING` `STATUS_ARRIVED` `STATUS_NO_ROUTE` `STATUS_CANCELLED`
`FloatingText` `pop` `set_style` `clear`
`SceneTree` `transition_to_scene` `hit_stop`
`SceneTransition` `covered` `uncovering` `finished` `load_progress_changed` `get_phase` `get_load_progress` `is_running` `PHASE_COVERING` `PHASE_LOADING` `PHASE_UNCOVERING` `PHASE_DONE`
`Camera2D` `shake`
`Camera3D` `shake`
`Node3D` `play_audio_one_shot`
`Spotlight` `start` `next` `skip` `get_step` `get_step_count` `is_running` `forget` `was_seen` `finished` `step_changed`
`PlayerSettings` `add` `bind_control` `get_default` `get_keys` `get_value` `has` `is_changed` `reset` `reset_all` `save` `set_value` `changed`
`AudioOneShotSettings` `volume_db` `random_volume_offset_db` `pitch_scale` `random_pitch` `from_position` `follow` `playback_type` `max_distance` `attenuation` `unit_size` `max_db` `attenuation_model` `panning_strength` `area_mask`
`DropZone2D` `shape` `accept_check` `_can_drop` `accepts` `is_drag_over` `is_drag_possible` `disabled` `highlight` `highlight_when` `dropped` `drag_started` `drag_entered` `drag_exited` `drag_ended` `HIGHLIGHT_WHEN_DRAGGING` `HIGHLIGHT_WHEN_OVER`
`Node2D` `walk_to` `layout_width` `layout_height` `layout_size` `layout_origin` `layout_box_size` `layout_fit_children` `layout_fit_pixel_perfect` `layout_mode` `layout_aspect` `get_layout_rect` `align_in_parent` `get_aligned_position` `set_layout_anchors_and_offsets_preset` `update_layout_anchors` `LAYOUT_MODE_ANCHORS` `LAYOUT_MODE_POSITION` `pointer_filter` `pointer_cursor_shape` `pointer_tooltip_text` `pointer_entered` `pointer_exited` `pointer_input` `_pointer_input` `_pointer_has_point` `_get_pointer_tooltip` `is_pointer_hovered` `input_focus_mode` `input_focus_next` `input_focus_previous` `input_focus_neighbor_left` `grab_input_focus` `release_input_focus` `has_input_focus` `focused_input` `_focused_input` `input_focus_entered` `input_focus_exited`
`Control` `align_in_parent` `get_aligned_position` `layout_aspect` `layout_aspect_ratio` `layout_aspect_alignment`
`Sprite2D` `pointer_pixel_perfect`
`AnimatedSprite2D` `pointer_pixel_perfect`
`RenderingServer` `get_rendering_info` `RENDERING_INFO_PIPELINE_COMPILATIONS_PENDING` `precompile_pipelines` `is_pipeline_precompile_supported`
`AudioServer` `hrtf_enabled` `hrtf_quality` `occlusion_enabled` `occlusion_quality` `occlusion_default_material` `reverb_enabled` `reverb_quality` `reverb_bus` `reverb_level_db` `reverb_per_room` `is_hrtf_supported` `is_hrtf_active` `is_occlusion_supported` `is_occlusion_active` `is_reverb_supported` `is_reverb_active` `get_occlusion_stats` `get_reverb_stats` `set_occlusion_layer_material` `get_occlusion_layer_material` `OCCLUSION_QUALITY_LOW` `OCCLUSION_QUALITY_MEDIUM` `OCCLUSION_QUALITY_HIGH` `REVERB_QUALITY_LOW` `REVERB_QUALITY_MEDIUM` `REVERB_QUALITY_HIGH`
`AudioStreamPlayer3D` `use_hrtf`
`AcousticMaterial` `transmission` `cutoff_frequency` `absorption` `high_frequency_absorption`
`AcousticSurface3D` `material`
`SectionStreamer` `load_section` `unload_section` `is_supported` `has_section` `is_section_ready` `get_section_node` `get_section_state` `get_section_ids` `get_pending_count` `attach_budget_ms` `section_ready` `section_failed` `section_unloaded` `SECTION_STATE_UNKNOWN` `SECTION_STATE_LOADING` `SECTION_STATE_INSTANTIATING` `SECTION_STATE_ATTACHING` `SECTION_STATE_READY` `SECTION_STATE_DETACHING`
`NamedColorSource` `_get_title` `_get_groups` `_perform_action` `get_title` `get_groups` `notify_changed` `perform_action` `changed`
`ColorPicker` `add_named_color_source` `add_global_named_color_source` `named_color_picked`
`DocumentOutlineProvider`
`AtmosphereTimeOfDay` `calculate` `get_sky` `latitude` `longitude` `utc_offset` `year` `month` `day` `hour` `north_angle` `day_length` `playing` `time_scale` `moon_light_energy` `sun_path` `moon_path` `environment`
`AtmospherePreset` `load_preset` `apply_to` `PRESET_EARTH` `PRESET_MARS_DUST` `PRESET_ALIEN_GREEN` `PRESET_CUSTOM`
`Geometry2D` `is_point_in_polygon`
`TextEdit` `caret_multiple_modifier` `MULTIPLE_CARETS_MODIFIER_ALT` `MULTIPLE_CARETS_MODIFIER_CMD_OR_CTRL`
`HtmlElement` `follow` `translate_to` `play_effect`

<!-- check:settings -->
`audio/general/3d_hrtf` = `false`
`audio/general/3d_hrtf_quality` = `1`
`audio/general/3d_occlusion` = `false`
`audio/general/3d_occlusion_quality` = `1`
`audio/general/3d_reverb` = `false`
`audio/general/3d_reverb_quality` = `1`
`audio/general/3d_reverb_bus` = `Master`
`audio/general/3d_reverb_level_db` = `0.0`
`audio/general/3d_reverb_per_room` = `true`
`rendering/streaming/section_attach_budget_ms` = `1.0`
`gui/common/input_follows_z_index` = `false`
