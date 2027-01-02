# Agent guides for the Estragon fork

Guides for coding agents that build games with this fork, or change it. Each one covers an area where the fork differs
from official Godot or adds something official Godot does not have. Each guide gives:

- the rules;
- a complete example;
- the exact API with defaults;
- what does not work;
- costs and traps.

Every name and default in them is checked against the engine by a script (see "Checking the guides").

**Read the guide for an area before writing code that uses it.** Official Godot's documentation, and what you know
about official Godot, are wrong or incomplete for everything listed here.

| Area | Guide | Read it before you |
|---|---|---|
| HTML and CSS UI | [`modules/html_ui/docs/HTML-UI-Agent-Guide.md`](../../modules/html_ui/docs/HTML-UI-Agent-Guide.md) | use `HtmlView`, `HtmlScreenStack`, `HtmlComponent`, or `.html`/`.css` files |
| Web export | [`Web-Export-Agent-Guide.md`](Web-Export-Agent-Guide.md) | export for the web, serve an export, read GPU data, test in a browser |
| 2D lighting | [`2D-Lighting-Agent-Guide.md`](2D-Lighting-Agent-Guide.md) | use `PointLight2D` shapes, soft or contact shadows, emission, `LightingEnvironment2D`, more than 15 lights, 2D global illumination |
| Water, terrain, weather, sky | [`Water-Terrain-Weather-Agent-Guide.md`](Water-Terrain-Weather-Agent-Guide.md) | use `WaterSurface3D`, `Buoyancy3D`, `HeightmapTerrain3D`, `Weather3D`, the atmosphere, `.cube` LUTs |
| Rendering differences | [`Rendering-Differences-Agent-Guide.md`](Rendering-Differences-Agent-Guide.md) | pick a renderer, use ray tracing, DLSS, FSR 3, virtual geometry or spatial audio, tune performance |
| Texture streaming | [`Texture-Streaming-Agent-Guide.md`](Texture-Streaming-Agent-Guide.md) | stream textures, lower texture memory, or set how textures import |
| Box3D physics | [`Box3D-Agent-Guide.md`](Box3D-Agent-Guide.md) | write 3D physics code (Box3D is the default 3D engine) |
| Braced GDScript | [`Braced-GDScript-Agent-Guide.md`](Braced-GDScript-Agent-Guide.md) | read or write a `.gdb` file |
| MetaHuman importer | [`MetaHuman-Agent-Guide.md`](MetaHuman-Agent-Guide.md) | import or drive a MetaHuman |
| Dialogue | [`Dialogue-Agent-Guide.md`](Dialogue-Agent-Guide.md) | write or play a `.talk` file, use `DialogueRunner` or `DialogueResource`, show a conversation in an `HtmlView`, or edit dialogue by code |
| Engine additions | [`Engine-Additions-Agent-Guide.md`](Engine-Additions-Agent-Guide.md) | use `CanvasItemMotion`, `FloatingText`, `SceneTransition`, `Spotlight`, `walk_to`, `DropZone2D`, `PlayerSettings`, audio one-shots, `SectionStreamer`, acoustics, and other fork classes |
| Editor changes | [`Editor-Changes-Agent-Guide.md`](Editor-Changes-Agent-Guide.md) | drive the editor, edit project or scene files by script, rely on editor defaults |

## For people

- The manual and class reference: https://shane-gadsby.github.io/estragon-docs/. Its "Differences from official Godot" and
  "Moving from official Godot" pages list every difference.
- The wiki, for why each thing exists and what was measured: https://github.com/Shane-Gadsby/godotwebgpu/wiki.

## Checking the guides

Run after changing a guide or the API it describes. Each takes seconds and needs a built editor.

| Command | What it checks |
|---|---|
| `docs/agents/tests/check_rendering_guides.sh [editor]` | the web, 2D lighting, water, rendering, and texture streaming guides |
| `docs/agents/tests/check_engine_guides.sh [editor]` | the Box3D, braced GDScript, MetaHuman, engine additions, editor, and dialogue guides (`--self-test` proves it can fail) |
| `modules/html_ui/tests/agent_guide/run.sh` | the HTML UI guide |

A change a game author could notice updates the guide for its area in the same commit, as well as the class XML and the
manual (the root `CLAUDE.md`, "Keep the docs current").
