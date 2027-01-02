# Texture streaming: agent guide

Mip streaming: only the mipmap levels a 3D material needs are in video memory, and a thread loads or drops the rest. It
is not virtual texturing, and it is experimental. The manual page is `tutorials/rendering/texture_streaming.rst`.

## 1. The rules

- **It saves memory only on large textures.** A scene of 2K textures with most of its memory in render targets gains
  little (one indoor level with 212 textures saved about 70 to 110 MiB of 1,258). Measure before adopting it.
- **Two settings, both off by default.** `rendering/textures/streaming/enabled` runs the streaming.
  `rendering/textures/streaming/import_3d_textures_as_streamed` imports the textures used in 3D so they can be streamed.
  Both need a restart, and textures are reimported when the project is next opened or imported (`--import`).
- **Only 3D materials ask for mipmaps.** A streamed texture used in 2D, the UI, a `Decal`, a light projector, or a sky
  gets no requests and stays at the coarsest allowed level. Set `streaming/never_stream` on such a file.
- Forward+ and Mobile only. The Compatibility renderer ignores it.
- A streamed texture is a `StreamedTexture2D`, not a `CompressedTexture2D`. Type a variable or an export as `Texture2D`.

## 2. Turning it on for a whole project

In `project.godot`:

```ini
[rendering]

textures/streaming/enabled=true
textures/streaming/import_3d_textures_as_streamed=true
```

Then import once:

```sh
godot --headless --path <project> --import
```

The project switch takes every file the `Texture2D` importer makes **VRAM Compressed with mipmaps**, which is what the
editor does to a texture once it is used in 3D. No `.import` file changes importer: its `[remap]` section points at a
`.stex` file and its `metadata` says `streamed_by_setting`. Turn the setting off, import again, and they are back.

A file is left alone when it is HDR or SVG, has `streaming/never_stream`, or uses an option the streamed importer lacks
(`process/size_limit`, `mipmaps/limit`, premultiplied alpha, inverted normal Y, a channel remap, alpha test coverage,
the HDR, and editor options).

Per-file opt out, in the file's `.import` (or the Import dock):

```ini
[params]

streaming/never_stream=true
```

Single files can still be switched by hand with **Import > Importer > Texture2D Streamed**, without the project setting.

## 3. Defaults

```defaults
rendering/textures/streaming/enabled = false
rendering/textures/streaming/import_3d_textures_as_streamed = false
rendering/textures/streaming/min_lod = 0
rendering/textures/streaming/max_lod = 3
rendering/textures/streaming/memory_budget_enabled = false
rendering/textures/streaming/memory_budget_mb = 512
rendering/textures/streaming/max_ops_per_second = 200
rendering/textures/streaming/inactivity_decay_rate_ms = 5000
```

Level 0 is the full image and each level halves it. `min_lod` is the best a texture may reach, `max_lod` the worst it
falls to and the level it loads at.

## 4. From a script

```gdscript check
extends Node


func _ready() -> void:
	if not TextureStreaming.is_enabled():
		return
	# A texture quality option: nothing above a quarter of its size, at most 256 MB in all.
	TextureStreaming.min_lod_override = 2
	TextureStreaming.memory_budget_mb_override = 256
	# Behind a loading screen: finish every pending load, ignoring the throttle.
	TextureStreaming.flush_texture_streaming()
	print(TextureStreaming.get_memory_budget_bytes_used())
```

`TextureStreaming.is_supported()` is false on the Compatibility renderer. `flush_completed` is emitted when the flush
ends. An override of `-1` returns to the project setting.

## 5. Custom shaders

Feedback comes from `UV`. A shader that samples by world position or triplanar gets none and its textures fall to
`max_lod`: write `STREAMING_LOD` in `fragment()` (the level for a 4096 texture, so add 12 to `log2` of the UV
derivative). Depth-only passes give no feedback, and the request is per material, so maps of one material with very
different UV scales follow one decision.

## 6. Costs and traps

- The first frames after a level load are soft until the loads arrive, unless you flush.
- Levels are read from disk while playing: slow disks sharpen slowly.
- `textureSize()` in a shader returns the loaded size, not the image's.
- Texture arrays, cubemaps, 3D textures, DDS, and KTX files are not streamed.
