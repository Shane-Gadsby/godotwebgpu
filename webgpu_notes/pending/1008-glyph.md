## Section
§2, under the HtmlView against Control work (task 1008): a new §4 entry.

## Text
HtmlView keeps a glyph quad table (`modules/html_ui/paint/glyph_quad_cache.cpp`) for plain bitmap text instead of going through
`TextServer::shaped_text_draw()`. New engine virtuals in `TextServer` (`font_get_glyph_quads_generation()`,
`font_get_glyph_quad_shifts()`, `font_get_glyph_quad()`), implemented by the advanced text server only; the fallback server, text
server extensions and the GDExtension build keep the old path. **Any new function in `text_server_adv.cpp` that changes or drops a
font's glyphs must call `_glyph_quads_changed()`**, or HtmlView draws from a stale atlas. Do not call it from freeing a shaped text
(that happens every frame). Measured on chi under load 11: the text draw call 564 ns before, 188 ns after, 200 calls a frame,
about 75 us of a 2700 us update (2.8%). A whole-update A/B at that load was too noisy to show it; a queued timing is still owed.
`GODOT_HTML_UI_GLYPH_QUADS=0` turns it off.

## Closes
Idea U2 of the 1008 report.
