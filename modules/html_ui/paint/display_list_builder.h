#pragma once

#include "display_list.h"

class Texture2D;

namespace HtmlUI {

// Everything build_display_list() needs besides the layout tree: the DOM (image sources, focus state, slots) and the base
// path relative `src`/`url()` values resolve against. Both optional: without a DOM, only boxes and text are painted.
struct DisplayListContext {
	const Dom *dom = nullptr;
	String base_path;
	Vector2 viewport_size;
};

// The full builder; the two-argument build_display_list() of display_list.h is this with an empty context.
void build_display_list(const LayoutTree &p_tree, const DisplayListContext &p_context, DisplayList &r_list);

// Loads (and caches, for the life of the process) the Texture2D a url() / src names. Relative urls resolve against
// p_base_path's folder. Returns a null Ref when it does not load.
Ref<Texture2D> html_ui_load_image(const String &p_url, const String &p_base_path);
void html_ui_clear_image_cache();

} // namespace HtmlUI
