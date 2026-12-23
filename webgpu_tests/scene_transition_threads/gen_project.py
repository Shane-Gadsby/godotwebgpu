#!/usr/bin/env python3
"""Writes the project the tier runs: a menu that asks for transition_to_scene() while the main thread loads a script that preloads
the same prefab the new scene's script preloads (the shape of Dark Escape's menu -> game change, board tasks 600, 604 and 608).
Usage: gen_project.py <folder>"""

import os
import sys

root = sys.argv[1]
SUBS = 60  # sub-resources per scene, a third of them shared through an external .tres


def write(path, text):
    full = os.path.join(root, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "w") as f:
        f.write(text)


def sub_resources(prefix, count):
    out = []
    for i in range(count):
        out.append(
            f'[sub_resource type="Gradient" id="{prefix}{i}"]\noffsets = PackedFloat32Array(0, 1)\n'
            f"colors = PackedColorArray({i % 2}, 0, 0, 1, 0, 0, {(i + 1) % 2}, 1)\n"
        )
    return "\n".join(out)


def nodes(prefix, count, script_id):
    out = [f'[node name="Root" type="Node2D"]\nscript = ExtResource("{script_id}")\n']
    for i in range(count):
        out.append(
            f'[node name="N{i}" type="Sprite2D" parent="."]\nself_modulate = Color(1, 1, 1, 1)\n'
            f'metadata/grad = SubResource("{prefix}{i}")\n'
        )
    return "\n".join(out)


write(
    "project.godot",
    'config_version=5\n[application]\nconfig/name="scene_transition_threads"\nrun/main_scene="res://menu.tscn"\n',
)
write(
    "menu.tscn",
    '[gd_scene load_steps=2 format=3]\n[ext_resource type="Script" path="res://menu.gd" id="1"]\n[node name="Menu" type="Control"]\nscript = ExtResource("1")\n',
)
write(
    "menu.gd",
    """extends Control
# The change starts, and meanwhile the main thread loads the prefab the new scene's script preloads (MAIN_LOAD: scene, request, script, 0).
func _ready() -> void:
	var watcher := Node.new()
	watcher.set_script(load("res://watcher.gd"))
	get_tree().root.add_child.call_deferred(watcher)
	watcher.start.call_deferred(get_tree().transition_to_scene("res://scenes/game.tscn", {"effect": "fade", "duration": 0.1, "unpause": true}))
	var jitter := int(OS.get_environment("JITTER_MS"))
	if jitter > 0:
		OS.delay_msec(jitter)
	match OS.get_environment("MAIN_LOAD"):
		"script":
			load("res://scripts/hud.gd")
		"0":
			pass
		"request": # the main thread goes on to its frames while a pool thread loads the prefab
			ResourceLoader.load_threaded_request("res://prefabs/player.tscn")
		_:
			load("res://prefabs/player.tscn") # the prefab game.gd preloads, and its script is the last thing it asks for
""",
)
# The tree is paused while the cover is up, and this scene goes: a node of the root that keeps running does the waiting.
write(
    "watcher.gd",
    """extends Node
var started := 0
var tr
func start(p_transition) -> void:
	process_mode = Node.PROCESS_MODE_ALWAYS
	started = Time.get_ticks_msec()
	tr = p_transition
	tr.finished.connect(_finished)
func _finished(changed: bool) -> void:
	var cs := get_tree().current_scene
	if changed and cs != null and cs.name == "Game":
		print("RESULT ok ", Time.get_ticks_msec() - started, " ms")
		get_tree().quit(0)
	else:
		print("RESULT wrong: the change finished but the scene is ", cs)
		get_tree().quit(2)
func _process(_delta: float) -> void:
	if Time.get_ticks_msec() - started > 20000:
		print("RESULT hung: the change did not finish in 20 s, phase ", tr.get_phase(), " status ", ResourceLoader.load_threaded_get_status("res://scenes/game.tscn"))
		get_tree().quit(1)
""",
)
write(
    "scripts/state.gd",
    'extends Node2D\nconst Shock = preload("res://prefabs/shockwave.tscn")\nfunc shock() -> Node:\n\treturn Shock.instantiate()\n',
)
write("scripts/floors.gd", 'extends "res://scripts/state.gd"\nfunc floors() -> int:\n\treturn 3\n')
write(
    "scripts/game.gd",
    'extends "res://scripts/floors.gd"\nconst Player = preload("res://prefabs/player.tscn")\nfunc spawn() -> Node:\n\treturn Player.instantiate()\n',
)
write(
    "scripts/player.gd",
    'extends Node2D\nconst Shock = preload("res://prefabs/shockwave.tscn")\nfunc hit() -> Node:\n\treturn Shock.instantiate()\n',
)
write("scripts/shock.gd", "extends Node2D\nfunc go() -> void:\n\tpass\n")
write(
    "scripts/hud.gd",
    'extends Control\nconst Player = preload("res://prefabs/player.tscn")\nconst Shock = preload("res://prefabs/shockwave.tscn")\nstatic func addDefaultKeys() -> int:\n\treturn 1\n',
)
write(
    "resources/frames.tres",
    '[gd_resource type="Resource" format=3]\n' + sub_resources("f", SUBS // 3) + "\n[resource]\n",
)
EXTS = 120  # small resources a prefab asks for before its script, so the script is asked for late
for i in range(EXTS):
    write(
        f"resources/e{i}.tres",
        '[gd_resource type="Gradient" format=3]\n[resource]\noffsets = PackedFloat32Array(0, 1)\ncolors = PackedColorArray(0, 0, 0, 1, 1, 1, 1, 1)\n',
    )


def ext(script):
    return (
        "".join(f'[ext_resource type="Gradient" path="res://resources/e{i}.tres" id="e{i}"]\n' for i in range(EXTS))
        + '[ext_resource type="Resource" path="res://resources/frames.tres" id="2"]\n'
        + f'[ext_resource type="Script" path="res://scripts/{script}.gd" id="1"]\n'
    )


for prefab, script in (("player", "player"), ("shockwave", "shock")):
    write(
        f"prefabs/{prefab}.tscn",
        f"[gd_scene load_steps={SUBS + EXTS + 4} format=3]\n"
        + ext(script)
        + sub_resources("g", SUBS)
        + "\n"
        + nodes("g", SUBS, "1"),
    )
write(
    "scenes/game.tscn",
    f"[gd_scene load_steps={SUBS + 6} format=3]\n"
    + '[ext_resource type="Script" path="res://scripts/game.gd" id="1"]\n[ext_resource type="Resource" path="res://resources/frames.tres" id="2"]\n[ext_resource type="PackedScene" path="res://prefabs/player.tscn" id="3"]\n'
    + sub_resources("g", SUBS)
    + "\n"
    + nodes("g", SUBS, "1").replace('[node name="Root" type="Node2D"]', '[node name="Game" type="Node2D"]')
    + '\n[node name="Player" parent="." instance=ExtResource("3")]\n',
)
