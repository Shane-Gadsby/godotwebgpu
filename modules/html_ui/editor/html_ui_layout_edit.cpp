/**************************************************************************/
/*  html_ui_layout_edit.cpp                                               */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

// The UI screen's Layout pane (task 282, DESIGN.md "Layout pane"): the grid and flex containers of the page, the overlays of the
// ones the user switched on (geometry from layout_model.h, read off the live preview), and the box model's edits as text patches.

#include "../view/html_element.h"
#include "cdp/html_ui_cdp.h"
#include "html_ui_changes_pane.h"
#include "html_ui_editor_plugin.h"
#include "html_ui_layout_pane.h"
#include "html_ui_tools.h"
#include "layout_model.h"
#include "style_files.h"
#include "style_tools.h"

#include "scene/gui/tab_container.h"

using namespace HtmlUI;

namespace {

String _style_of(Object *p_element, const String &p_property) {
	return p_element ? String(p_element->call("get_computed_style", p_property)) : String();
}

bool _border_box(Object *p_element, Rect2 &r_rect) {
	const Variant rect = p_element ? p_element->call("get_bounding_rect") : Variant();
	if (rect.get_type() != Variant::RECT2) {
		return false;
	}
	r_rect = rect;
	return r_rect.size.x > 0 || r_rect.size.y > 0;
}

// The content box: the border box less the border and the padding.
bool _content_box(Object *p_element, Rect2 &r_content) {
	Rect2 border;
	if (!_border_box(p_element, border)) {
		return false;
	}
	const char *sides[4] = { "top", "right", "bottom", "left" };
	float inset[4] = {};
	for (int i = 0; i < 4; i++) {
		inset[i] = _style_of(p_element, vformat("border-%s-width", sides[i])).to_float() + _style_of(p_element, vformat("padding-%s", sides[i])).to_float();
	}
	r_content = border.grow_individual(-inset[3], -inset[0], -inset[1], -inset[2]);
	r_content.size.x = MAX(r_content.size.x, 0.0f);
	r_content.size.y = MAX(r_content.size.y, 0.0f);
	return true;
}

// What the strongest declaration of a property says as written (`1fr 2fr`, `repeat(3, 1fr)`), as the Styles pane lists it; empty
// when nothing declares it.
String _declared_of(Object *p_view, Object *p_element, const String &p_property) {
	if (!p_view || !p_element) {
		return String();
	}
	HtmlElement *element = Object::cast_to<HtmlElement>(p_element);
	const Array declarations = element ? Array(element->get_matched_declarations()) : Array();
	for (int i = 0; i < declarations.size(); i++) {
		const Dictionary d = declarations[i];
		if (String(d.get("property", String())) == p_property && !bool(d.get("overridden", false)) && !bool(d.get("disabled", false)) && !bool(d.get("invalid", false))) {
			return String(d.get("value", String())).strip_edges();
		}
	}
	return String();
}

LayoutGridGeometry _grid_of(Object *p_view, Object *p_element) {
	Rect2 content;
	if (!_content_box(p_element, content)) {
		return LayoutGridGeometry();
	}
	return LayoutModel::grid_geometry(content, _style_of(p_element, "grid-template-columns"), _style_of(p_element, "grid-template-rows"), _style_of(p_element, "grid-template-areas"), _style_of(p_element, "column-gap").to_float(), _style_of(p_element, "row-gap").to_float(), _style_of(p_element, "justify-content"), _style_of(p_element, "align-content"), _style_of(p_element, "direction") == "rtl", _declared_of(p_view, p_element, "grid-template-columns"), _declared_of(p_view, p_element, "grid-template-rows"));
}

// A flex item's base size as a border-box size along the main axis: flex-basis, else the width or height, in px or as a share of the
// container; -1 for one that comes from the content.
float _flex_base_main(Object *p_item, bool p_column, float p_container_main) {
	String basis = _style_of(p_item, "flex-basis");
	if (basis == "auto") {
		basis = _style_of(p_item, p_column ? "height" : "width");
	}
	float size = 0.0f;
	if (basis.ends_with("px")) {
		size = basis.to_float();
	} else if (basis.ends_with("%")) {
		size = basis.to_float() / 100.0f * p_container_main;
	} else {
		return -1;
	}
	if (_style_of(p_item, "box-sizing") != "border-box") {
		const char *sides[2][2] = { { "left", "right" }, { "top", "bottom" } };
		for (int i = 0; i < 2; i++) {
			size += _style_of(p_item, vformat("padding-%s", sides[p_column][i])).to_float() + _style_of(p_item, vformat("border-%s-width", sides[p_column][i])).to_float();
		}
	}
	return size;
}

LayoutFlexGeometry _flex_of(Object *p_element) {
	Rect2 content;
	if (!_content_box(p_element, content)) {
		return LayoutFlexGeometry();
	}
	Vector<LayoutFlexItem> items;
	const bool column = _style_of(p_element, "flex-direction").begins_with("column");
	const Array children = p_element->call("get_children");
	for (int i = 0; i < children.size(); i++) {
		Object *c = children[i];
		if (!c) {
			continue;
		}
		const String display = _style_of(c, "display");
		const String position = _style_of(c, "position");
		if (display == "none" || display == "contents" || position == "absolute" || position == "fixed") {
			continue; // Not a flex item.
		}
		LayoutFlexItem item;
		if (!_border_box(c, item.border)) {
			continue;
		}
		item.order = _style_of(c, "order").to_int();
		item.base_main = _flex_base_main(c, column, column ? content.size.y : content.size.x);
		const char *sides[4] = { "top", "right", "bottom", "left" };
		for (int s = 0; s < 4; s++) {
			item.margin[s] = _style_of(c, vformat("margin-%s", sides[s])).to_float();
		}
		items.push_back(item);
	}
	return LayoutModel::flex_geometry(content, _style_of(p_element, "flex-direction"), _style_of(p_element, "flex-wrap"), _style_of(p_element, "justify-content"), items, _style_of(p_element, "direction") == "rtl");
}

} // namespace

LayoutGridGeometry HtmlUILayoutOverlay::read_grid(Object *p_view, Object *p_element) {
	return _grid_of(p_view, p_element);
}

LayoutFlexGeometry HtmlUILayoutOverlay::read_flex(Object *p_element) {
	return _flex_of(p_element);
}

void HtmlUIEditor::_refresh_layout(bool p_force) {
	if (!layout_pane || !layout_overlay) {
		return;
	}
	HtmlUICdp::LayoutRequest requested; // What Chrome DevTools asked to be outlined, besides what the pane has ticked.
	if (cdp) {
		cdp->get_layout_request(requested);
	}
	HtmlUILayoutOverlay::Settings settings = layout_pane->get_settings();
	if (requested.has_settings) {
		// A client's own settings for the line labels and the rest, while it has grids showing: the pane's boxes and the saved settings are
		// not touched, so they are what they were once it lets go.
		settings.line_labels = requested.line_labels;
		settings.track_sizes = requested.track_sizes;
		settings.area_names = requested.area_names;
		settings.extend_lines = requested.extend_lines;
	}
	layout_overlay->set_settings(settings);
	if (!view) {
		layout_overlay->set_overlays(Vector<HtmlUILayoutOverlay::Grid>(), Vector<HtmlUILayoutOverlay::Flex>());
		return;
	}
	// The list of containers is what the pane shows, so it is made only while the pane is.
	if (p_force || layout_pane->is_visible_in_tree()) {
		Array containers;
		const Array elements = view->call("query_selector_all", "[data-hu-n]");
		for (int i = 0; i < elements.size(); i++) {
			Object *o = elements[i];
			if (!o) {
				continue;
			}
			const String display = _style_of(o, "display");
			const bool grid = display.contains("grid");
			if (!grid && !display.contains("flex")) {
				continue;
			}
			String label = String(o->call("get_tag_name")).to_lower();
			const String id = o->call("get_id");
			if (!id.is_empty()) {
				label += "#" + id;
			}
			const Vector<String> classes = String(o->call("get_attribute", "class")).split(" ", false);
			for (const String &c : classes) {
				label += "." + c;
			}
			Dictionary d;
			d["node"] = String(o->call("get_attribute", "data-hu-n")).to_int();
			d["label"] = label;
			d["kind"] = grid ? "grid" : "flex";
			containers.push_back(d);
		}
		layout_pane->set_containers(containers);
	}
	Vector<HtmlUILayoutOverlay::Grid> grids;
	Vector<HtmlUILayoutOverlay::Flex> flexes;
	// The pane's, then the client's, each element once. An element is a container of the kind it was asked for only while its display says so.
	struct Wanted {
		int node = 0;
		bool has_color = false;
		Color color;
	};
	Vector<Wanted> grid_nodes, flex_nodes;
	HashSet<int> grid_seen, flex_seen;
	for (const int node : layout_pane->get_on_grids()) {
		grid_nodes.push_back({ node, false, Color() });
		grid_seen.insert(node);
	}
	for (const int node : layout_pane->get_on_flex()) {
		flex_nodes.push_back({ node, false, Color() });
		flex_seen.insert(node);
	}
	for (const HtmlUICdp::LayoutItem &item : requested.grids) {
		if (!grid_seen.has(item.node)) {
			grid_nodes.push_back({ item.node, item.has_color, item.color });
			grid_seen.insert(item.node);
		}
	}
	for (const HtmlUICdp::LayoutItem &item : requested.flexes) {
		if (!flex_seen.has(item.node)) {
			flex_nodes.push_back({ item.node, item.has_color, item.color });
			flex_seen.insert(item.node);
		}
	}
	for (const Wanted &w : grid_nodes) {
		const int node = w.node;
		const Variant handle = _element_for_node(node); // Keeps the element alive.
		Object *o = handle;
		if (!o || !_style_of(o, "display").contains("grid")) {
			continue;
		}
		HtmlUILayoutOverlay::Grid g;
		g.node = node;
		g.color = w.has_color ? w.color : HtmlUILayoutPane::color_for_node(node);
		g.geometry = _grid_of(view, o);
		if (g.geometry.valid) {
			grids.push_back(g);
		}
	}
	for (const Wanted &w : flex_nodes) {
		const int node = w.node;
		const Variant handle = _element_for_node(node); // Keeps the element alive.
		Object *o = handle;
		if (!o || !_style_of(o, "display").contains("flex")) {
			continue;
		}
		HtmlUILayoutOverlay::Flex f;
		f.node = node;
		f.color = w.has_color ? w.color : HtmlUILayoutPane::color_for_node(node);
		f.geometry = _flex_of(o);
		if (f.geometry.valid) {
			flexes.push_back(f);
		}
	}
	layout_overlay->set_overlays(grids, flexes);
}

bool HtmlUIEditor::test_layout_toggle(int p_node, bool p_on) {
	_refresh_layout(true); // The pane lists the containers while it is shown: a test has it listed.
	return layout_pane->test_toggle(p_node, p_on);
}

void HtmlUIEditor::_layout_overlays_changed() {
	_refresh_layout();
}

void HtmlUIEditor::_layout_reveal(int p_node) {
	_select_node(p_node);
}

void HtmlUIEditor::_box_edit(const String &p_property, const String &p_text) {
	if (selected_node < 0 || !view) {
		return;
	}
	const Variant handle = _element_for_node(selected_node);
	Object *el = handle;
	if (!el) {
		return;
	}
	LayoutBoxContext ctx;
	ctx.border_box_sizing = _style_of(el, "box-sizing") == "border-box";
	const char *sides[4] = { "top", "right", "bottom", "left" };
	for (int i = 0; i < 4; i++) {
		ctx.padding[i] = _style_of(el, vformat("padding-%s", sides[i])).to_float();
		ctx.border[i] = _style_of(el, vformat("border-%s-width", sides[i])).to_float();
		ctx.border_style[i] = _style_of(el, vformat("border-%s-style", sides[i]));
	}
	const LayoutBoxEdit edit = LayoutModel::box_edit(p_property, p_text, ctx);
	if (!edit.ok) {
		_show_status(edit.error, true);
		_refresh_selection_overlay(); // The field goes back to what the page has.
		return;
	}
	tools->write_properties(edit.properties, vformat(TTR("Box model: %s"), p_property), tools->is_writing_to_rule());
}

// ---- Changes ----

void HtmlUIEditor::_refresh_changes() {
	if (!changes_pane) {
		return;
	}
	Vector<HtmlUIChangesPane::FileChange> list;
	HtmlUIStyleFiles::TextSource text;
	text.set_own(path, source);
	for (const KeyValue<String, String> &kv : change_originals) {
		const String current = inline_files.has(kv.key) ? _read_text(kv.key) : text.get_text(kv.key);
		if (current == kv.value) {
			continue;
		}
		HtmlUIChangesPane::FileChange c;
		c.file = kv.key;
		c.lines = StyleTools::diff_lines(kv.value, current, 2);
		list.push_back(c);
	}
	changes_pane->set_changes(list);
}

void HtmlUIEditor::_revert_changes() {
	HtmlUIStyleFiles::TextSource text;
	text.set_own(path, source);
	Vector<String> files;
	for (const KeyValue<String, String> &kv : change_originals) {
		files.push_back(kv.key);
	}
	files.sort();
	for (const String &file : files) {
		const String current = text.get_text(file);
		_commit_file_text(vformat(TTR("Revert %s"), file.get_file()), file, current, change_originals[file]);
	}
	_show_status(TTR("Reverted every change of this session."));
}

Dictionary HtmlUIEditor::get_layout_state() const {
	Dictionary d;
	Array grids, flexes, labels, containers, fields;
	for (const HtmlUILayoutOverlay::Grid &g : layout_overlay->get_grids()) {
		grids.push_back(g.node);
	}
	for (const HtmlUILayoutOverlay::Flex &f : layout_overlay->get_flexes()) {
		flexes.push_back(f.node);
	}
	for (const String &l : layout_overlay->get_label_texts()) {
		labels.push_back(l);
	}
	for (const String &c : layout_pane->describe_entries()) {
		containers.push_back(c);
	}
	HtmlUIBoxModel *box = layout_pane->get_box_model();
	for (const String &f : box->describe_fields()) {
		fields.push_back(f);
	}
	Array grid_colors;
	for (const HtmlUILayoutOverlay::Grid &g : layout_overlay->get_grids()) {
		Array rgba; // (JSON writes a Color as text)
		rgba.push_back(g.color.r);
		rgba.push_back(g.color.g);
		rgba.push_back(g.color.b);
		rgba.push_back(g.color.a);
		grid_colors.push_back(rgba);
	}
	d["grid_colors"] = grid_colors;
	d["line_labels"] = layout_overlay->get_settings().line_labels;
	d["track_sizes"] = layout_overlay->get_settings().track_sizes;
	d["area_names"] = layout_overlay->get_settings().area_names;
	d["extend_lines"] = layout_overlay->get_settings().extend_lines;
	d["grids"] = grids;
	d["flexes"] = flexes;
	d["labels"] = labels;
	d["containers"] = containers;
	d["fields"] = fields;
	d["selected_node"] = selected_node;
	d["layout_tab_shown"] = layout_pane->is_visible_in_tree();
	d["box_editing"] = box->is_editing();
	Dictionary centers;
	for (const String &f : box->describe_fields()) {
		Point2 c;
		const String property = f.get_slicec('=', 0);
		if (box->get_field_center(property, c)) {
			centers[property] = box->get_global_transform().xform(c);
		}
	}
	d["field_centers"] = centers;
	d["box_model_rect"] = box->get_global_rect();
	d["overlay_rect"] = layout_overlay->get_global_rect();
	d["overlay_scale"] = layout_overlay->get_global_transform().get_scale();
	d["overlay_origin"] = layout_overlay->get_global_transform().get_origin();
	d["source"] = source;
	d["changes"] = changes_pane ? Variant(changes_pane->describe()) : Variant();
	return d;
}
