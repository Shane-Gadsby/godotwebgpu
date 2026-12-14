"""The scratch project the language server tests run against."""

import os

PROJECT_GODOT = """config_version=5

[application]
config/name="lsp fixture"

[html_ui]
components/folder="res://ui/parts/"
"""

MAIN_HTML = """<!DOCTYPE html>
<html>
<head>
<link rel="stylesheet" href="style.css">
<style>
  .local { color: var(--brand); }
</style>
</head>
<body>
<div class="card hero" id="main">
  <h1 class="title">Hello \U0001f600 <span class="spin">world</span></h1>
  <button class="btn primary" on:click="start_game()" bind:text="label">Go</button>
  <inventory-slot></inventory-slot>
  <a href="#main">top</a>
  <a href="style.css">sheet</a>
</div>
</body>
</html>
"""

STYLE_CSS = """:root { --brand: #c00; }
.card { display: flex; color: var(--brand); frobnicate: 1; }
.btn { -godot-stylebox: none; }
.title:hover { color: red; }
@keyframes spin { from { rotate: 0deg; } to { rotate: 360deg; } }
.spin { animation: spin 1s; }
#main { margin: 0; }
"""

MAIN_GD = """extends Control

var label = "Go"

func start_game():
	pass
"""

PART_HTML = """<div class="slot card">slot</div>
"""

FILES = {
    "project.godot": PROJECT_GODOT,
    "ui/main.html": MAIN_HTML,
    "ui/style.css": STYLE_CSS,
    "ui/main.gd": MAIN_GD,
    "ui/parts/inventory-slot.html": PART_HTML,
    "ignored/.gdignore": "",
    "ignored/hidden.css": ".card { color: blue; }\n",
    ".hidden/secret.css": ".card { color: green; }\n",
    "node_modules/pkg/x.css": ".card { color: pink; }\n",
}


def write(root, files=None):
    for rel, text in (files or FILES).items():
        path = os.path.join(root, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8", newline="") as f:
            f.write(text)
