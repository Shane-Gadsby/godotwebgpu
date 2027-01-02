<p align="center">
  <img src="misc/logo/estragon_logo.svg" width="460" alt="Estragon">
</p>

<p align="center">
  <b>Godot 4.8 with the extras built in.</b><br>
  Forward+ in the browser, game UI in HTML and CSS, a dialogue system, Box3D physics, water, weather, and a real camera.
</p>

<p align="center">
  <a href="https://github.com/Shane-Gadsby/godotwebgpu/releases/latest"><b>Download</b></a> ·
  <a href="https://shane-gadsby.github.io/estragon-docs/">Manual</a> ·
  <a href="https://github.com/Shane-Gadsby/godotwebgpu/wiki">Wiki</a> ·
  <a href="https://shane-gadsby.github.io/estragon-docs/about/differences_from_official_godot.html">Every difference from Godot</a>
</p>

Estragon is a fork of [Godot Engine](https://godotengine.org). It's the editor you know, with the same nodes, the same
GDScript, and the same project files, plus a set of systems you'd otherwise build yourself or piece together from add-ons.

It started as **Godot WebGPU**, a fork that brought Godot's desktop renderer to the browser. It still does that, but most of
what's in it now has nothing to do with the web, so it has a new name. In the play, Estragon is one of the two friends who
wait for Godot. (It's also French for tarragon, hence the sprig in the hat.)

> The repository, the downloads, and some pages still say `godotwebgpu`. It's the same project.

## What you get over stock Godot

| | Stock Godot 4.8 | Estragon |
| --- | --- | --- |
| **3D on the web** | Compatibility renderer, on WebGL 2 | Forward+ or Mobile on WebGPU, with WebGL 2 as an optional fallback |
| **Game UI** | Control nodes | Control nodes, or pages in HTML and CSS |
| **Dialogue** | Add-ons | Built in: a text format, a graph editor, voice-over, translation, and testing |
| **3D physics** | Jolt in new projects | Box3D in new projects; Jolt and Godot Physics are still there |
| **GDScript** | Indentation | Indentation, or `{ }` blocks in `.gdb` files. Mix them freely |
| **Water, terrain, weather** | Add-ons | Nodes for all three |
| **Camera** | Exposure and depth of field | Lens, film grain, LUTs, white balance, motion blur, metering, and more |
| **Updates** | Download by hand | **Update and Restart** swaps the editor and its export templates together |

## The systems

### Forward+ in the browser

Stock Godot can only use its simplest renderer on the web. Estragon has a WebGPU driver, so a web export runs the same
renderer as your desktop build: SDFGI, VoxelGI, volumetric fog, screen-space reflections, TAA, GPU particles, and compute
shaders. Shaders are converted when you export, so players don't wait for them at the first start.

It runs in Chrome and Edge on the desktop, Chrome on Android, and Firefox on the desktop. Safari is untested. An export can
carry a WebGL 2 build too, for browsers without WebGPU.

[Exporting for the web](https://shane-gadsby.github.io/estragon-docs/tutorials/export/exporting_for_web.html) ·
[How it works, and why](https://github.com/Shane-Gadsby/godotwebgpu/wiki/WebGPU-Renderer) ·
[Feature by feature comparison, browser support, and performance](webgpu_site/FEATURE_COMPARISON.md)

### Game UI in HTML and CSS

An `HtmlView` node draws a page with flexbox, grid, transitions, forms, and gamepad focus. There's no browser inside: the
engine does the layout and the drawing, so it works the same on the desktop and on the web. The editor has a **UI** screen
with a live preview, and you script pages from GDScript.

[HTML UI in the manual](https://shane-gadsby.github.io/estragon-docs/tutorials/ui/html_ui/index.html) ·
[Why it exists, and how fast it is](https://github.com/Shane-Gadsby/godotwebgpu/wiki/HTML-CSS-UI)

### Dialogue

Write conversations as text, or build them in a node graph that follows the text:

```text
node start {
    marra (hopeful): Will you carry it?
    - I will. {
        set Quest.lantern = "carried"
        marra: Then take it, and mind the wick.
        -> END
    }
    - I can buy oil.  [if Player.coins >= 3] {
        set Player.coins -= 3
        -> start
    }
}
```

It comes with six UI templates, translation and voice-over, lip sync, one-off barks, and a tester that plays a conversation
many times and tells you which lines nobody can reach. It imports Dialogic, Yarn Spinner, Ink, and articy:draft.

[Dialogue in the manual](https://shane-gadsby.github.io/estragon-docs/tutorials/dialogue/index.html) ·
[How it was designed](https://github.com/Shane-Gadsby/godotwebgpu/wiki/Dialogue)

### Box3D physics

[Box3D](https://github.com/erincatto/box3d) is the 3D engine by the author of Box2D. Your bodies, areas, and joints use it
without changes. It has no soft bodies or 6DOF joint, and it warns you when a project asks for something it can't do. You
can switch back to Jolt in **Project Settings > Physics > 3D**.

[Using Box3D physics](https://shane-gadsby.github.io/estragon-docs/tutorials/physics/using_box3d_physics.html) ·
[Why Box3D](https://github.com/Shane-Gadsby/godotwebgpu/wiki/Box3D-Physics)

### GDScript with braces

The same language with blocks in `{ }`, in `.gdb` files. It also takes `//` comments, `c ? a : b` and short lambdas:

```gdscript
func chase(delta: float) -> float {
    var to_mouse := get_global_mouse_position() - global_position
    if to_mouse.length() < 4.0 {
        return 0.0
    }
    velocity = to_mouse.normalized() * (Input.is_action_pressed("walk") ? 150.0 : 300.0)
    move_and_slide()
    return to_mouse.length()
}
```

The editor converts scripts both ways. There are plugins for Rider and VS Code.

[Braced GDScript in the manual](https://shane-gadsby.github.io/estragon-docs/tutorials/scripting/gdscript/braced_gdscript.html) ·
[Why braces](https://github.com/Shane-Gadsby/godotwebgpu/wiki/Braced-GDScript)

### Worlds, light, and people

- **Water, terrain, weather, and sky:** water surfaces with buoyancy, heightmap terrain, and rain that leaves things wet.
- **2D lighting:** light shapes, soft shadows, emission, global illumination, and more than 15 lights on one object.
- **The camera:** it behaves like a real one, from sensor size and bokeh shape to film grain, LUTs, and white balance.
- **Materials:** sheen, iridescence, tinted volume, and layered clear coat.
- **Sound:** 3D sound that finds its way round corners and through doorways.
- **MetaHumans** (experimental): import one with its face rig, clothing, and hair.

### Small things you'd miss

- Drop several files or nodes onto an array at once.
- Give new scripts, scenes, and materials default folders, per project.
- Floating damage numbers, scene transitions, tutorial spotlights, and click-to-walk, in one call each.
- Player settings (volumes, full screen, language) that save themselves.
- Hover, click, and drag on any `Node2D`.

The full list: [every difference from Godot](https://shane-gadsby.github.io/estragon-docs/about/differences_from_official_godot.html).
The reasons behind them, and what they cost: [the wiki](https://github.com/Shane-Gadsby/godotwebgpu/wiki).

## Getting started

1. Download the editor for Linux, Windows, or macOS from the
   **[latest release](https://github.com/Shane-Gadsby/godotwebgpu/releases/latest)**, and unpack it.
2. Open your project. **Make a copy first**, or commit it: some defaults differ, and
   [moving from official Godot](https://shane-gadsby.github.io/estragon-docs/tutorials/migrating/moving_from_official_godot.html) says which.
3. To export, get the templates from **Editor > Manage Export Templates**. Use the ones from the same release as your editor:
   stock Godot's don't have what Estragon adds.

On macOS the editor isn't notarised, so the first start is blocked. Allow it in **System Settings > Privacy & Security >
Open Anyway**.

## Good to know

- **It follows Godot.** Changes from upstream are merged in, and [Godot's documentation](https://docs.godotengine.org)
  applies to everything that isn't listed as different.
- **You can go back.** A project that doesn't use the extras opens in stock Godot again. One that uses them needs those
  parts replaced first.
- **It's a small project.** Linux with an NVIDIA card gets the most testing. macOS, Windows, and Safari get less, so please
  [report what breaks](https://github.com/Shane-Gadsby/godotwebgpu/issues).

## Building it yourself

`./build-linux.sh` builds the editor and every Linux and web template. macOS and Windows have `build-macos.sh` and
`build-windows.ps1`. For just the editor:

```bash
scons platform=linuxbsd target=editor
```

Web templates need Emscripten 6.0.12. The details are in the manual, under
[Using the build scripts](https://shane-gadsby.github.io/estragon-docs/engine_details/development/compiling/using_the_build_scripts.html). If you want to know how the WebGPU
driver works, start with [Architecture and design](webgpu_site/ARCHITECTURE_AND_DESIGN.md).

## Thanks and licence

Estragon is [Godot Engine](https://godotengine.org) and the work of its contributors, with additions. The WebGPU driver was
started by [David Walter](https://github.com/dwalter/godotwebgpu), the shader conversion uses
[Ludicon's SPIRV-Cross](https://github.com/Ludicon/spirv-cross-wgsl), and Box3D is by
[Erin Catto](https://github.com/erincatto/box3d).

It's under the [MIT licence](LICENSE.txt), like Godot, and the parts made by others are in [COPYRIGHT.txt](COPYRIGHT.txt).
Godot's own README is [GODOT_README.md](GODOT_README.md).

Estragon is not affiliated with or endorsed by the Godot Foundation. It uses the GODOT® name under a permissive licence
granted by the Godot Foundation.
