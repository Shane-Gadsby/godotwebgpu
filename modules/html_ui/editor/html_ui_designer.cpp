/**************************************************************************/
/*  html_ui_designer.cpp                                                  */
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

#include "html_ui_designer.h"

#include "../view/html_element.h"
#include "../view/html_view.h"
#include "editor_html_language.h"
#include "html_ui_editor_plugin.h"
#include "html_ui_tools.h"
#include "style_files.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_button.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/tree.h"
#include "scene/main/viewport.h"

using namespace HtmlUI;

namespace {

const Color SELECT_COLOR = Color(0.2, 0.55, 1.0, 1.0);
const Color HOVER_COLOR = Color(0.2, 0.55, 1.0, 0.55);
const Color PADDING_COLOR = Color(0.58, 0.77, 0.49, 0.5);
const Color MARGIN_COLOR = Color(0.98, 0.8, 0.62, 0.5);
const Color GAP_COLOR = Color(0.95, 0.3, 0.7, 0.4);
const Color GUIDE_COLOR = Color(1.0, 0.25, 0.75, 0.95);
const Color DROP_COLOR = Color(0.0, 0.8, 0.6, 1.0);
const Color DRAG_COLOR = Color(1.0, 0.6, 0.15, 1.0);
const Color CHIP_COLOR = Color(0.1, 0.12, 0.18, 0.92);

HtmlView *view_of(const HtmlUIEditor *p_editor);

bool is_flex(const String &p_display) {
	return p_display == "flex" || p_display == "inline-flex";
}

bool is_grid(const String &p_display) {
	return p_display == "grid" || p_display == "inline-grid";
}

Rect2 union_of(const Vector<Rect2> &p_rects) {
	Rect2 r;
	for (int i = 0; i < p_rects.size(); i++) {
		r = i == 0 ? p_rects[0] : r.merge(p_rects[i]);
	}
	return r;
}

String props_text(const Vector<StyleProperty> &p_props) {
	String out;
	for (const StyleProperty &p : p_props) {
		if (p.value.is_empty()) {
			continue; // A longhand taken away so the shorthand holds.
		}
		out += (out.is_empty() ? "" : "; ") + p.name + ": " + p.value;
	}
	return out;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// The overlay

HtmlUIDesignOverlay::HtmlUIDesignOverlay(HtmlUIDesigner *p_designer) :
		designer(p_designer) {
	set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	set_mouse_filter(MOUSE_FILTER_IGNORE);
	set_focus_mode(FOCUS_CLICK);
	set_clip_contents(false);
}

float HtmlUIDesignOverlay::get_zoom() const {
	const float z = get_global_transform().get_scale().x;
	return z > 0.001f ? z : 1.0f;
}

void HtmlUIDesignOverlay::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_DRAW: {
			designer->draw(this);
		} break;
		case NOTIFICATION_DRAG_BEGIN: {
			if (is_visible_in_tree() && get_viewport()) {
				designer->drag_begun(get_viewport()->gui_get_drag_data());
			}
		} break;
		case NOTIFICATION_DRAG_END: {
			designer->drag_ended();
		} break;
		case NOTIFICATION_MOUSE_EXIT: {
			designer->motion_event(Point2(-1e6, -1e6), HtmlUIDesigner::Keys(), false);
		} break;
	}
}

void HtmlUIDesignOverlay::gui_input(const Ref<InputEvent> &p_event) {
	if (!designer->is_active()) {
		return;
	}
	HtmlUIDesigner::Keys keys;
	Ref<InputEventWithModifiers> mod = p_event;
	if (mod.is_valid()) {
		keys.shift = mod->is_shift_pressed();
		keys.alt = mod->is_alt_pressed();
		keys.ctrl = mod->is_command_or_control_pressed();
	}
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid()) {
		if (mb->get_button_index() == MouseButton::LEFT) {
			if (mb->is_pressed()) {
				grab_focus();
				designer->press_event(mb->get_position(), keys);
			} else {
				designer->release_event(mb->get_position(), keys);
			}
			accept_event();
		} else if (mb->get_button_index() == MouseButton::RIGHT && mb->is_pressed()) {
			if (designer->get_gesture() != HtmlUIDesigner::G_NONE) {
				designer->cancel_gesture();
			} else {
				designer->open_context_menu(mb->get_position());
			}
			accept_event();
		}
		return; // The wheel goes on to the scroll container.
	}
	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid()) {
		designer->motion_event(mm->get_position(), keys, mm->get_button_mask().has_flag(MouseButtonMask::LEFT));
		accept_event();
		return;
	}
	Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && designer->key_event(key)) {
		accept_event();
	}
}

Control::CursorShape HtmlUIDesignOverlay::get_cursor_shape(const Point2 &p_pos) const {
	return designer->is_active() ? designer->get_cursor() : CURSOR_ARROW;
}

bool HtmlUIDesignOverlay::can_drop_data(const Point2 &p_point, const Variant &p_data) const {
	return designer->can_drop(p_point, p_data);
}

void HtmlUIDesignOverlay::drop_data(const Point2 &p_point, const Variant &p_data) {
	designer->drop_payload(p_point, p_data);
}

// ---------------------------------------------------------------------------------------------------------------------
// Reading the page

namespace {

HtmlView *view_of(const HtmlUIEditor *p_editor) {
	return Object::cast_to<HtmlView>(p_editor->get_view());
}

} // namespace

HtmlUIDesigner::HtmlUIDesigner(HtmlUIEditor *p_editor) :
		editor(p_editor) {
}

HtmlUIDesigner::~HtmlUIDesigner() {
}

float HtmlUIDesigner::_zoom() const {
	return overlay ? overlay->get_zoom() : 1.0f;
}

bool HtmlUIDesigner::_read_rect(int p_node, Rect2 &r_rect) const {
	HtmlView *hv = view_of(editor);
	if (!hv || p_node < 0) {
		return false;
	}
	Ref<HtmlElement> el = hv->query_selector(vformat("[data-hu-n=\"%d\"]", p_node));
	if (el.is_null() || !el->is_valid()) {
		return false;
	}
	r_rect = el->get_bounding_rect();
	return true;
}

void HtmlUIDesigner::_read_items() {
	items.clear();
	items_valid = true;
	HtmlView *hv = view_of(editor);
	if (!hv) {
		return;
	}
	hv->update_now();
	HashMap<int, int> by_node;
	TypedArray<HtmlElement> found = hv->query_selector_all("[data-hu-n]");
	for (int i = 0; i < found.size(); i++) {
		Ref<HtmlElement> el = found[i];
		if (el.is_null() || !el->is_valid()) {
			continue;
		}
		const int n = el->get_attribute("data-hu-n").to_int();
		if (!editor->tree.is_valid_node(n)) {
			continue;
		}
		DesignerItem it;
		it.node = n;
		it.tag = editor->tree.get(n).tag;
		it.rect = el->get_bounding_rect();
		it.display = el->get_computed_style("display");
		it.position = el->get_computed_style("position");
		it.direction = el->get_computed_style("flex-direction");
		it.wrap = el->get_computed_style("flex-wrap") != "nowrap";
		it.visible = it.display != "none" && (it.rect.size.x > 0 || it.rect.size.y > 0);
		it.can_contain = DesignerPatch::can_contain(it.tag) || (it.tag.contains("-") && editor->tree.get(n).children.size() > 0);
		by_node[n] = items.size();
		items.push_back(it);
	}
	// The parent of an item is the nearest ancestor that is one (an implied body has no start tag to mark).
	for (DesignerItem &it : items) {
		int a = editor->tree.get(it.node).parent;
		while (a >= 0 && !by_node.has(a)) {
			a = editor->tree.get(a).parent;
		}
		it.parent = a;
	}
}

int HtmlUIDesigner::_node_at(const Point2 &p_point) const {
	HtmlView *hv = view_of(editor);
	if (!hv) {
		return -1;
	}
	Ref<HtmlElement> el = hv->get_element_at_point(p_point);
	if (el.is_null()) {
		return -1;
	}
	return editor->_node_for_element(Variant(el));
}

bool HtmlUIDesigner::_is_root_element(int p_node) const {
	if (!editor->tree.is_valid_node(p_node)) {
		return true;
	}
	const String tag = editor->tree.get(p_node).tag;
	return tag == "html" || tag == "body";
}

String HtmlUIDesigner::_label_of(int p_node) const {
	if (!editor->tree.is_valid_node(p_node)) {
		return String();
	}
	return editor->_node_label(p_node);
}

void HtmlUIDesigner::_status(const String &p_text, bool p_error) {
	editor->_show_status(p_text, p_error);
}

HtmlUI::DesignerElement HtmlUIDesigner::_element_for(int p_node) const {
	DesignerElement e;
	Vector<int> elements;
	editor->tree.get_elements(elements);
	e.ordinal = elements.find(p_node);
	if (!editor->tree.is_valid_node(p_node)) {
		return e;
	}
	const HtmlSourceNode &n = editor->tree.get(p_node);
	e.tag = n.tag;
	const HtmlSourceNode::Attr *id = n.find_attribute("id");
	e.id = id ? id->value : String();
	const HtmlSourceNode::Attr *cls = n.find_attribute("class");
	if (cls) {
		e.classes = cls->value.split(" ", false);
	}
	HtmlView *hv = view_of(editor);
	if (hv) {
		Ref<HtmlElement> el = hv->query_selector(vformat("[data-hu-n=\"%d\"]", p_node));
		if (el.is_valid() && el->is_valid()) {
			e.matched = hv->get_matched_declarations(el);
		}
	}
	return e;
}

HtmlUI::DesignerPage HtmlUIDesigner::_page() const {
	DesignerPage page;
	page.html_file = editor->path;
	HtmlView *hv = view_of(editor);
	if (hv) {
		page.sheets = hv->get_sheet_list();
	}
	return page;
}

String HtmlUIDesigner::_destination_for(int p_node) const {
	if (p_node < 0 || !editor->tree.is_valid_node(p_node)) {
		return String();
	}
	HtmlUIStyleFiles::TextSource text;
	text.set_own(editor->path, editor->source);
	const DesignerPlacement placement = DesignerPatch::preview_placement(_page(), _element_for(p_node), "width", text);
	return placement.label.is_empty() ? String("the style attribute") : placement.label;
}

Vector<Rect2> HtmlUIDesigner::_snap_targets(const Vector<int> &p_exclude) {
	if (!items_valid) {
		_read_items();
	}
	HashMap<int, int> parent_of;
	for (const DesignerItem &it : items) {
		parent_of[it.node] = it.parent;
	}
	Vector<Rect2> out;
	for (const DesignerItem &it : items) {
		if (!it.visible) {
			continue;
		}
		bool excluded = false;
		for (int a = it.node; a >= 0 && !excluded; a = parent_of.has(a) ? parent_of[a] : -1) {
			excluded = p_exclude.has(a);
		}
		if (!excluded) {
			out.push_back(it.rect);
		}
	}
	return out;
}

// The selection as the overlay draws it, and the numbers a gesture on a single element needs.
void HtmlUIDesigner::_refresh_cache() {
	selection_rects.clear();
	has_target = false;
	has_group = false;
	gap_bars.clear();
	container_kind = String();
	if (!active) {
		return;
	}
	// A selection that no longer names elements of the page (it was typed over, the page reloaded) is the primary one.
	Vector<int> valid;
	for (int n : editor->selection) {
		if (editor->tree.is_valid_node(n) && editor->tree.get(n).type == HtmlSourceNode::ELEMENT) {
			valid.push_back(n);
		}
	}
	if (editor->selected_node >= 0 && !valid.has(editor->selected_node)) {
		valid.clear();
		valid.push_back(editor->selected_node);
	}
	editor->selection = valid;
	for (int n : editor->selection) {
		Rect2 r;
		if (_read_rect(n, r)) {
			selection_rects.push_back(r);
		}
	}
	has_group = false;
	if (editor->selection.size() > 1 && selection_rects.size() == editor->selection.size()) {
		bool usable = true;
		for (int n : editor->selection) {
			usable = usable && !_is_root_element(n);
			for (int a = editor->tree.get(n).parent; a >= 0 && usable; a = editor->tree.get(a).parent) {
				usable = !editor->selection.has(a); // An element and what is inside it do not scale together.
			}
		}
		const Vector<DesignerAlignItem> group = usable ? _selection_items() : Vector<DesignerAlignItem>();
		if (group.size() == editor->selection.size()) {
			has_group = true;
			group_target = DesignerGeometry::group_target(group);
		}
	}
	HtmlView *hv = view_of(editor);
	if (!hv || editor->selection.size() != 1) {
		return;
	}
	const int node = editor->selection[0];
	Ref<HtmlElement> el = hv->query_selector(vformat("[data-hu-n=\"%d\"]", node));
	if (el.is_null() || !el->is_valid() || !VisualEdit::read_target(hv, el, target)) {
		return;
	}
	has_target = true;
	const String display = el->get_computed_style("display");
	if (is_flex(display) || is_grid(display)) {
		container_kind = is_flex(display) ? "flex" : "grid";
		column_gap = el->get_computed_style("column-gap").to_float();
		row_gap = el->get_computed_style("row-gap").to_float();
		Vector<Rect2> kids;
		for (int c : editor->tree.get(node).children) {
			if (editor->tree.get(c).type != HtmlSourceNode::ELEMENT) {
				continue;
			}
			Ref<HtmlElement> k = hv->query_selector(vformat("[data-hu-n=\"%d\"]", c));
			if (k.is_null() || !k->is_valid()) {
				continue;
			}
			const String pos = k->get_computed_style("position");
			const Rect2 r = k->get_bounding_rect();
			if (pos == "absolute" || pos == "fixed" || k->get_computed_style("display") == "none" || (r.size.x <= 0 && r.size.y <= 0)) {
				continue;
			}
			kids.push_back(r);
		}
		gap_bars = DesignerGeometry::gap_bars(kids, column_gap, row_gap, 8.0f * _px());
	}
}

Vector<DesignerAlignItem> HtmlUIDesigner::_selection_items() const {
	Vector<DesignerAlignItem> out;
	HtmlView *hv = view_of(editor);
	for (int n : editor->selection) {
		Ref<HtmlElement> el = hv ? hv->query_selector(vformat("[data-hu-n=\"%d\"]", n)) : Ref<HtmlElement>();
		VisualTarget t;
		if (el.is_null() || !el->is_valid() || !VisualEdit::read_target(hv, el, t)) {
			continue;
		}
		DesignerAlignItem it;
		it.node = n;
		it.target = t;
		out.push_back(it);
	}
	return out;
}

void HtmlUIDesigner::selection_changed() {
	if (!active || !editor->overlay) {
		_update_pane();
		return;
	}
	_refresh_cache();
	// The designer draws the selection itself.
	editor->overlay->clear_selection();
	editor->overlay->clear_hover();
	_update_pane();
	if (overlay) {
		overlay->queue_redraw();
	}
}

void HtmlUIDesigner::document_reloaded() {
	items_valid = false;
	_refresh_palette();
	if (active) {
		_refresh_cache();
		editor->overlay->clear_selection();
		_update_pane();
		if (overlay) {
			overlay->queue_redraw();
		}
	}
}

Rect2 HtmlUIDesigner::test_selection_bounds() const {
	return union_of(selection_rects);
}

// ---------------------------------------------------------------------------------------------------------------------
// Handles

Rect2 HtmlUIDesigner::_handle_rect(VisualHandle p_handle) const {
	const Rect2 r = is_dragging() && gesture == G_RESIZE ? live_rect : (has_target ? target.border_rect : group_target.border_rect);
	const float s = 8.0f * _px();
	Point2 c;
	switch (p_handle) {
		case VH_N:
			c = Point2(r.position.x + r.size.x / 2, r.position.y);
			break;
		case VH_NE:
			c = Point2(r.get_end().x, r.position.y);
			break;
		case VH_E:
			c = Point2(r.get_end().x, r.position.y + r.size.y / 2);
			break;
		case VH_SE:
			c = r.get_end();
			break;
		case VH_S:
			c = Point2(r.position.x + r.size.x / 2, r.get_end().y);
			break;
		case VH_SW:
			c = Point2(r.position.x, r.get_end().y);
			break;
		case VH_W:
			c = Point2(r.position.x, r.position.y + r.size.y / 2);
			break;
		case VH_NW:
			c = r.position;
			break;
		default:
			return r;
	}
	return Rect2(c - Vector2(s, s) / 2, Vector2(s, s));
}

// The grabber of a padding (inside the border box) or margin (outside) band: a small pill in the middle of the side.
// A padding grip needs room inside the box: two of them on a thin box would sit on its middle, where a drag moves it.
bool HtmlUIDesigner::_pill_available(ZoneKind p_kind, DesignerSide p_side) const {
	if (p_kind != Z_PADDING) {
		return true;
	}
	const Rect2 r = target.border_rect;
	const float px = _px();
	const bool vertical = p_side == BAND_TOP || p_side == BAND_BOTTOM;
	const float extent = vertical ? r.size.y : r.size.x;
	const float cross = vertical ? r.size.x : r.size.y;
	return extent >= 33.0f * px && cross >= 34.0f * px;
}

Rect2 HtmlUIDesigner::_pill_rect(ZoneKind p_kind, DesignerSide p_side) const {
	const Rect2 r = target.border_rect;
	const float px = _px();
	const bool padding = p_kind == Z_PADDING;
	const float band = padding ? target.padding.top : target.margin.top;
	float amount = 0;
	float border = 0;
	switch (p_side) {
		case BAND_TOP:
			amount = padding ? target.padding.top : target.margin.top;
			border = target.border.top;
			break;
		case BAND_RIGHT:
			amount = padding ? target.padding.right : target.margin.right;
			border = target.border.right;
			break;
		case BAND_BOTTOM:
			amount = padding ? target.padding.bottom : target.margin.bottom;
			border = target.border.bottom;
			break;
		case BAND_LEFT:
			amount = padding ? target.padding.left : target.margin.left;
			border = target.border.left;
			break;
	}
	(void)band;
	const float reach = MAX(amount / 2.0f, 11.0f * px); // The middle of the band, but never so near the edge that it sits on a handle.
	const float long_side = 22.0f * px, short_side = 7.0f * px;
	Point2 c;
	switch (p_side) {
		case BAND_TOP:
			c = Point2(r.get_center().x, padding ? r.position.y + border + reach : r.position.y - reach);
			return Rect2(c - Vector2(long_side, short_side) / 2, Vector2(long_side, short_side));
		case BAND_BOTTOM:
			c = Point2(r.get_center().x, padding ? r.get_end().y - border - reach : r.get_end().y + reach);
			return Rect2(c - Vector2(long_side, short_side) / 2, Vector2(long_side, short_side));
		case BAND_LEFT:
			c = Point2(padding ? r.position.x + border + reach : r.position.x - reach, r.get_center().y);
			return Rect2(c - Vector2(short_side, long_side) / 2, Vector2(short_side, long_side));
		case BAND_RIGHT:
			c = Point2(padding ? r.get_end().x - border - reach : r.get_end().x + reach, r.get_center().y);
			return Rect2(c - Vector2(short_side, long_side) / 2, Vector2(short_side, long_side));
	}
	return Rect2();
}

// The band the pill changes, to tint while it is grabbed.
Rect2 HtmlUIDesigner::_band_rect(ZoneKind p_kind, DesignerSide p_side) const {
	const Rect2 r = target.border_rect;
	const bool padding = p_kind == Z_PADDING;
	const VisualEdges &e = padding ? target.padding : target.margin;
	const VisualEdges &b = target.border;
	switch (p_side) {
		case BAND_TOP:
			return padding ? Rect2(r.position.x + b.left, r.position.y + b.top, r.size.x - b.left - b.right, e.top) : Rect2(r.position.x, r.position.y - e.top, r.size.x, e.top);
		case BAND_BOTTOM:
			return padding ? Rect2(r.position.x + b.left, r.get_end().y - b.bottom - e.bottom, r.size.x - b.left - b.right, e.bottom) : Rect2(r.position.x, r.get_end().y, r.size.x, e.bottom);
		case BAND_LEFT:
			return padding ? Rect2(r.position.x + b.left, r.position.y + b.top, e.left, r.size.y - b.top - b.bottom) : Rect2(r.position.x - e.left, r.position.y, e.left, r.size.y);
		case BAND_RIGHT:
			return padding ? Rect2(r.get_end().x - b.right - e.right, r.position.y + b.top, e.right, r.size.y - b.top - b.bottom) : Rect2(r.get_end().x, r.position.y, e.right, r.size.y);
	}
	return Rect2();
}

bool HtmlUIDesigner::_pills_visible() const {
	if (!has_target || editor->selection.size() != 1 || _is_root_element(editor->selection[0])) {
		return false;
	}
	if (gesture == G_BAND) {
		return true;
	}
	if (gesture != G_NONE) {
		return false;
	}
	const float reach = 26.0f * _px();
	const Rect2 near_box = target.border_rect.grow_individual(target.margin.left, target.margin.top, target.margin.right, target.margin.bottom).grow(reach);
	return pointer_inside && near_box.has_point(pointer);
}

HtmlUIDesigner::Zone HtmlUIDesigner::_zone_at(const Point2 &p_point) const {
	Zone z;
	const bool single = has_target && editor->selection.size() == 1 && !_is_root_element(editor->selection[0]);
	if (!single && !(has_group && editor->selection.size() > 1)) {
		return z;
	}
	const float px = _px();
	static const VisualHandle order[8] = { VH_SE, VH_NE, VH_SW, VH_NW, VH_E, VH_S, VH_N, VH_W };
	const VisualTarget &shown = single ? target : group_target;
	const bool flow = shown.position != "absolute" && shown.position != "fixed" && shown.position != "relative";
	for (VisualHandle h : order) {
		if (flow && h != VH_SE && h != VH_E && h != VH_S) {
			continue; // The flow decides where an element starts: only its far edges resize it.
		}
		if (_handle_rect(h).grow(3.0f * px).has_point(p_point)) {
			z.kind = Z_RESIZE;
			z.handle = h;
			return z;
		}
	}
	if (!single) {
		return z;
	}
	if (_pills_visible()) {
		for (int k = 0; k < 2; k++) {
			for (int s = 0; s < 4; s++) {
				const ZoneKind kind = k == 0 ? Z_PADDING : Z_MARGIN;
				if (_pill_available(kind, DesignerSide(s)) && _pill_rect(kind, DesignerSide(s)).grow(1.5f * px).has_point(p_point)) {
					z.kind = kind;
					z.side = DesignerSide(s);
					return z;
				}
			}
		}
	}
	for (int i = 0; i < gap_bars.size(); i++) {
		if (gap_bars[i].rect.grow(2.0f * px).has_point(p_point)) {
			z.kind = Z_GAP;
			z.gap_index = i;
			return z;
		}
	}
	return z;
}

Control::CursorShape HtmlUIDesigner::get_cursor() const {
	Zone z = gesture == G_NONE || gesture == G_PENDING ? hover_zone : zone;
	switch (gesture) {
		case G_MOVE:
			return Control::CURSOR_MOVE;
		case G_REORDER:
			return Control::CURSOR_DRAG;
		case G_MARQUEE:
			return Control::CURSOR_CROSS;
		default:
			break;
	}
	switch (z.kind) {
		case Z_RESIZE:
			switch (z.handle) {
				case VH_N:
				case VH_S:
					return Control::CURSOR_VSIZE;
				case VH_E:
				case VH_W:
					return Control::CURSOR_HSIZE;
				case VH_NE:
				case VH_SW:
					return Control::CURSOR_BDIAGSIZE;
				default:
					return Control::CURSOR_FDIAGSIZE;
			}
		case Z_PADDING:
		case Z_MARGIN:
			return z.side == BAND_TOP || z.side == BAND_BOTTOM ? Control::CURSOR_VSIZE : Control::CURSOR_HSIZE;
		case Z_GAP:
			return z.gap_index >= 0 && z.gap_index < gap_bars.size() && gap_bars[z.gap_index].column ? Control::CURSOR_HSIZE : Control::CURSOR_VSIZE;
		default:
			break;
	}
	if (hover_node >= 0 && editor->selection.has(hover_node)) {
		return Control::CURSOR_MOVE;
	}
	return Control::CURSOR_ARROW;
}

// ---------------------------------------------------------------------------------------------------------------------
// Gestures

void HtmlUIDesigner::press_event(const Point2 &p_point, const Keys &p_keys) {
	if (!active) {
		return;
	}
	pointer = p_point;
	pointer_inside = true;
	_begin_gesture(p_point, p_keys);
}

void HtmlUIDesigner::motion_event(const Point2 &p_point, const Keys &p_keys, bool p_pressed) {
	if (!active) {
		return;
	}
	pointer = p_point;
	pointer_inside = p_point.x > -1e5f;
	if (gesture != G_NONE) {
		_update_gesture(p_point, p_keys);
		return;
	}
	hover_node = pointer_inside ? _node_at(p_point) : -1;
	if (hover_node >= 0 && _is_root_element(hover_node)) {
		hover_node = -1;
	}
	hover_zone = pointer_inside ? _zone_at(p_point) : Zone();
	if (overlay) {
		overlay->queue_redraw();
	}
}

void HtmlUIDesigner::release_event(const Point2 &p_point, const Keys &p_keys) {
	if (!active || gesture == G_NONE) {
		return;
	}
	_end_gesture(p_point, p_keys, true);
}

void HtmlUIDesigner::cancel_gesture() {
	if (gesture == G_NONE) {
		return;
	}
	_end_gesture(pointer, Keys(), false);
}

void HtmlUIDesigner::_begin_gesture(const Point2 &p_point, const Keys &p_keys) {
	if (gesture != G_NONE) {
		cancel_gesture();
	}
	moved = false;
	press = p_point;
	press_node = -1;
	press_selected = false;
	guides.clear();
	last_edits.clear();
	gesture_text = String();
	gesture_where = String();
	zone = _zone_at(p_point);
	if (zone.kind != Z_NONE) {
		const bool group = editor->selection.size() > 1;
		start_target = group ? group_target : target;
		start_nodes = editor->selection;
		start_items = group ? _selection_items() : Vector<DesignerAlignItem>();
		snap_boxes = _snap_targets(start_nodes);
		snap = DesignerGeometry::snap_lines(snap_boxes);
		live_rect = start_target.border_rect;
		String property;
		switch (zone.kind) {
			case Z_RESIZE: {
				gesture = G_RESIZE;
				const bool vertical_only = zone.handle == VH_N || zone.handle == VH_S;
				property = vertical_only ? "height" : "width";
			} break;
			case Z_PADDING:
			case Z_MARGIN: {
				gesture = G_BAND;
				const VisualEdges &e = zone.kind == Z_PADDING ? target.padding : target.margin;
				start_band[0] = e.top;
				start_band[1] = e.right;
				start_band[2] = e.bottom;
				start_band[3] = e.left;
				static const char *const SIDES[4] = { "top", "right", "bottom", "left" };
				property = String(zone.kind == Z_PADDING ? "padding-" : "margin-") + SIDES[zone.side];
			} break;
			default: {
				gesture = G_GAP;
				const bool column = zone.gap_index >= 0 && zone.gap_index < gap_bars.size() && gap_bars[zone.gap_index].column;
				start_gap = column ? column_gap : row_gap;
				property = column ? "column-gap" : "row-gap";
			} break;
		}
		HtmlUIStyleFiles::TextSource text;
		text.set_own(editor->path, editor->source);
		gesture_where = DesignerPatch::preview_placement(_page(), _element_for(start_nodes[0]), property, text).label;
		if (gesture_where.is_empty()) {
			gesture_where = "style attribute";
		}
		if (overlay) {
			overlay->queue_redraw();
		}
		return;
	}
	gesture = G_PENDING;
	const int node = _node_at(p_point);
	if (node < 0 || _is_root_element(node)) {
		return; // Nothing: a click clears the selection, a drag is a marquee.
	}
	press_node = node;
	Vector<int> sel = editor->selection;
	press_selected = sel.has(node);
	if (p_keys.shift) {
		if (press_selected) {
			sel.erase(node);
		} else {
			sel.push_back(node);
		}
		editor->_set_selection(sel, sel.has(node) ? node : (sel.is_empty() ? -1 : sel[sel.size() - 1]));
		press_node = sel.has(node) ? node : -1;
		press_selected = false;
	} else if (!press_selected) {
		editor->_select_node(node);
	}
}

void HtmlUIDesigner::_begin_drag(const Point2 &p_point, const Keys &p_keys) {
	moved = true;
	if (!items_valid) {
		_read_items();
	}
	if (press_node < 0) {
		gesture = G_MARQUEE;
		marquee_rect = Rect2(press, Size2());
		return;
	}
	HtmlView *hv = view_of(editor);
	start_nodes = editor->selection;
	if (!start_nodes.has(press_node)) {
		start_nodes.clear();
		start_nodes.push_back(press_node);
	}
	start_items.clear();
	bool all_out_of_flow = true;
	Vector<Rect2> rects;
	for (int n : start_nodes) {
		Ref<HtmlElement> el = hv ? hv->query_selector(vformat("[data-hu-n=\"%d\"]", n)) : Ref<HtmlElement>();
		VisualTarget t;
		if (el.is_null() || !VisualEdit::read_target(hv, el, t)) {
			continue;
		}
		DesignerAlignItem it;
		it.node = n;
		it.target = t;
		start_items.push_back(it);
		rects.push_back(t.border_rect);
		all_out_of_flow = all_out_of_flow && (t.position == "absolute" || t.position == "fixed");
	}
	if (start_items.is_empty()) {
		gesture = G_NONE;
		return;
	}
	live_rect = union_of(rects);
	start_target.border_rect = live_rect; // The group box a move snaps.
	if (all_out_of_flow) {
		gesture = G_MOVE;
		snap_boxes = _snap_targets(start_nodes);
		snap = DesignerGeometry::snap_lines(snap_boxes);
	} else {
		gesture = G_REORDER;
		drag_items = items;
	}
}

void HtmlUIDesigner::_update_gesture(const Point2 &p_point, const Keys &p_keys) {
	const Vector2 raw = p_point - press;
	if (gesture == G_PENDING) {
		if (raw.length() < 4.0f * _px()) {
			return;
		}
		_begin_drag(p_point, p_keys);
		if (gesture == G_PENDING || gesture == G_NONE) {
			return;
		}
	}
	HtmlUIEditorTools *tools = editor->get_tools();
	const bool snap_on = (!tools || tools->is_snap_enabled()) && !p_keys.ctrl;
	const float threshold = 6.0f * _px();
	moved = true;
	switch (gesture) {
		case G_MARQUEE: {
			Rect2 r(press, Size2());
			r = r.expand(p_point);
			marquee_rect = r;
			marquee_hits.clear();
			for (int n : DesignerGeometry::marquee(items, r)) {
				for (const DesignerItem &it : items) {
					if (it.node == n) {
						marquee_hits.push_back(it.rect);
					}
				}
			}
		} break;
		case G_MOVE: {
			Vector2 d = raw;
			if (p_keys.shift) {
				d = DesignerGeometry::constrain_axis(d);
			}
			const Rect2 group = start_target.border_rect;
			const DesignerSnapResult s = DesignerGeometry::snap_move(group, d, snap_on ? &snap : nullptr, threshold);
			last_edits.clear();
			gesture_text = String();
			for (const DesignerAlignItem &it : start_items) {
				const VisualEditResult r = VisualEdit::drag(it.target, VH_MOVE, s.delta, nullptr, 0);
				if (!r.ok) {
					gesture_text = r.error;
					last_edits.clear();
					break;
				}
				NodeProps np;
				np.node = it.node;
				np.properties = r.properties;
				last_edits.push_back(np);
			}
			live_rect = Rect2(group.position + s.delta, group.size);
			guides = DesignerGeometry::guides_for(live_rect, s.hit_x, s.hit_y, snap_boxes);
			// Alt: the copies go to the new place and the originals stay, so the originals are not previewed moving.
			copy_move = p_keys.alt;
			ghost_rects.clear();
			if (copy_move) {
				_clear_live();
				for (const DesignerAlignItem &it : start_items) {
					ghost_rects.push_back(Rect2(it.target.border_rect.position + s.delta, it.target.border_rect.size));
				}
			}
			if (!last_edits.is_empty()) {
				gesture_text = (copy_move ? TTR("Copy  ") : String()) + (last_edits.size() > 1 ? vformat("%d elements: ", last_edits.size()) : String()) + props_text(last_edits[0].properties);
				if (gesture_where.is_empty()) {
					HtmlUIStyleFiles::TextSource text;
					text.set_own(editor->path, editor->source);
					const Vector<StyleProperty> &first = last_edits[0].properties;
					gesture_where = first.is_empty() ? String() : DesignerPatch::preview_placement(_page(), _element_for(last_edits[0].node), first[0].name, text).label;
					if (gesture_where.is_empty()) {
						gesture_where = "style attribute";
					}
				}
				if (copy_move) {
					gesture_where = TTR("style attribute of the copy");
				} else {
					_live(last_edits);
				}
			}
		} break;
		case G_RESIZE: {
			last_edits.clear();
			if (start_nodes.size() > 1) {
				// A group: every element scales about the bounds' origin, as the box the handle drags does.
				const DesignerGroupResult r = DesignerGeometry::group_resize(start_items, zone.handle, raw, snap_on ? &snap : nullptr, threshold, p_keys.shift, p_keys.alt);
				if (r.ok) {
					for (const DesignerGroupResult::PerItem &it : r.items) {
						NodeProps np;
						np.node = it.node;
						np.properties = it.properties;
						last_edits.push_back(np);
					}
					live_rect = r.rect;
					guides = DesignerGeometry::guides_for(r.rect, r.guides_x, r.guides_y, snap_boxes);
					gesture_text = last_edits.is_empty() ? String() : vformat(TTR("%d elements  %d x %d"), start_nodes.size(), int(Math::round(r.rect.size.x)), int(Math::round(r.rect.size.y)));
					_live(last_edits);
				} else {
					gesture_text = r.error;
					guides.clear();
				}
				break;
			}
			const VisualEditResult r = DesignerGeometry::drag(start_target, zone.handle, raw, snap_on ? &snap : nullptr, threshold, p_keys.shift, p_keys.alt);
			if (r.ok) {
				NodeProps np;
				np.node = start_nodes[0];
				np.properties = r.properties;
				last_edits.push_back(np);
				live_rect = r.rect;
				guides = DesignerGeometry::guides_for(r.rect, r.guides_x, r.guides_y, snap_boxes);
				gesture_text = props_text(r.properties);
				_live(last_edits);
			} else {
				gesture_text = r.error;
				guides.clear();
			}
		} break;
		case G_BAND: {
			const DesignerBandResult b = DesignerGeometry::band_drag(zone.kind == Z_PADDING ? "padding" : "margin", zone.side, start_band, raw, p_keys.alt, p_keys.shift, snap_on);
			last_edits.clear();
			if (b.ok) {
				NodeProps np;
				np.node = start_nodes[0];
				np.properties = b.properties;
				last_edits.push_back(np);
				gesture_text = props_text(b.properties);
				_live(last_edits);
			}
		} break;
		case G_GAP: {
			const bool column = zone.gap_index >= 0 && zone.gap_index < gap_bars.size() && gap_bars[zone.gap_index].column;
			const Vector<StyleProperty> props = DesignerGeometry::gap_drag(column, start_gap, column ? raw.x : raw.y, p_keys.shift);
			last_edits.clear();
			NodeProps np;
			np.node = start_nodes[0];
			np.properties = props;
			last_edits.push_back(np);
			gesture_text = props_text(props);
			_live(last_edits);
		} break;
		case G_REORDER: {
			reorder_drop = DesignerGeometry::drop_target(drag_items, start_nodes, p_point);
			if (!reorder_drop.valid) {
				const int body = editor->tree.get_body_container();
				if (editor->tree.is_valid_node(body)) {
					reorder_drop.valid = true;
					reorder_drop.parent = body;
					reorder_drop.before = -1;
					reorder_drop.line = false;
				}
			}
			live_rect = Rect2(start_target.border_rect.position + raw, start_target.border_rect.size);
			gesture_text = reorder_drop.valid ? (p_keys.alt ? TTR("Copy here") : TTR("Move here")) : reorder_drop.error;
		} break;
		default:
			break;
	}
	if (overlay) {
		overlay->queue_redraw();
	}
}

void HtmlUIDesigner::_end_gesture(const Point2 &p_point, const Keys &p_keys, bool p_commit) {
	const Gesture g = gesture;
	const bool dragged = moved;
	const bool was_selected = press_selected;
	const int node = press_node;
	const Vector<NodeProps> edits = last_edits;
	const DesignerDrop dropped = reorder_drop;
	const Rect2 marquee = marquee_rect;
	const String error = gesture_text;
	gesture = G_NONE;
	_clear_live();
	guides.clear();
	marquee_hits.clear();
	marquee_rect = Rect2();
	reorder_drop = DesignerDrop();
	last_edits.clear();
	gesture_text = String();
	gesture_where = String();
	moved = false;
	copy_move = false;
	ghost_rects.clear();
	switch (g) {
		case G_PENDING: {
			if (!p_commit) {
				break;
			}
			if (node < 0) {
				if (!p_keys.shift && !editor->selection.is_empty()) {
					editor->_select_node(-1);
				}
			} else if (was_selected && !p_keys.shift && editor->selection.size() > 1) {
				editor->_select_node(node); // A click on one of several selected elements picks that one.
			}
		} break;
		case G_MARQUEE: {
			if (!p_commit || !dragged) {
				break;
			}
			Vector<int> hits = DesignerGeometry::marquee(items, marquee);
			if (p_keys.shift) {
				for (int n : editor->selection) {
					if (!hits.has(n)) {
						hits.push_back(n);
					}
				}
			}
			editor->_set_selection(hits, hits.is_empty() ? -1 : hits[hits.size() - 1]);
		} break;
		case G_RESIZE:
		case G_BAND:
		case G_GAP:
		case G_MOVE: {
			if (!p_commit) {
				break;
			}
			if (g == G_MOVE && p_keys.alt && !edits.is_empty()) {
				_commit_move_copy(edits);
			} else if (!edits.is_empty()) {
				const char *action = g == G_RESIZE ? "Resize" : (g == G_BAND ? (zone.kind == Z_PADDING ? "Padding" : "Margin") : (g == G_GAP ? "Gap" : "Move"));
				_commit_properties(edits, TTR(action));
			} else if (dragged && !error.is_empty()) {
				_status(error, true);
			}
		} break;
		case G_REORDER: {
			if (p_commit && dragged && dropped.valid) {
				_duplicate_or_move(dropped, p_keys.alt);
			}
		} break;
		default:
			break;
	}
	_refresh_cache();
	hover_zone = _zone_at(p_point);
	if (overlay) {
		overlay->queue_redraw();
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Live preview, and writing

void HtmlUIDesigner::_clear_live() {
	HtmlView *hv = view_of(editor);
	if (hv) {
		for (const KeyValue<int, Vector<String>> &kv : live_properties) {
			Ref<HtmlElement> el = hv->query_selector(vformat("[data-hu-n=\"%d\"]", kv.key));
			if (el.is_valid() && el->is_valid()) {
				for (const String &n : kv.value) {
					el->set_style(n, String());
				}
			}
		}
	}
	live_properties.clear();
}

void HtmlUIDesigner::_live(const Vector<NodeProps> &p_edits) {
	HtmlView *hv = view_of(editor);
	if (!hv) {
		return;
	}
	for (const NodeProps &np : p_edits) {
		Ref<HtmlElement> el = hv->query_selector(vformat("[data-hu-n=\"%d\"]", np.node));
		if (el.is_null() || !el->is_valid()) {
			continue;
		}
		Vector<String> &mine = live_properties[np.node];
		// A property an earlier update of this drag wrote and this one does not goes back.
		for (int i = mine.size() - 1; i >= 0; i--) {
			bool still = false;
			for (const StyleProperty &p : np.properties) {
				still = still || p.name == mine[i];
			}
			if (!still) {
				el->set_style(mine[i], String());
				mine.remove_at(i);
			}
		}
		for (const StyleProperty &p : np.properties) {
			if (p.value.is_empty()) {
				continue; // A longhand the commit takes away: nothing to show.
			}
			el->set_style(p.name, p.value);
			if (!mine.has(p.name)) {
				mine.push_back(p.name);
			}
		}
	}
	hv->update_now();
	editor->overlay->clear_selection();
	editor->overlay->clear_hover();
	// The cache shows the element as the drag has it now; the drag's own numbers are the ones taken at its start.
	const Rect2 keep = live_rect;
	const VisualTarget start = start_target;
	_refresh_cache();
	live_rect = keep;
	start_target = start;
}

bool HtmlUIDesigner::_commit_properties(const Vector<NodeProps> &p_edits, const String &p_action, bool p_name_unnamed) {
	Vector<DesignerEdit> edits;
	for (const NodeProps &np : p_edits) {
		DesignerEdit e;
		e.element = _element_for(np.node);
		e.properties = np.properties;
		edits.push_back(e);
	}
	HtmlUIStyleFiles::TextSource text;
	text.set_own(editor->path, editor->source);
	const DesignerPlan plan = p_name_unnamed ? DesignerPatch::plan_named(_page(), edits, text) : DesignerPatch::plan(_page(), edits, text);
	if (!plan.error.is_empty()) {
		_status(plan.error, true);
		return false;
	}
	if (!plan.changed()) {
		return true;
	}
	editor->_commit_files_text(p_action, plan.writes);
	last_destination = plan.describe();
	_status(p_action + ". " + last_destination);
	if (pane) {
		pane->set_last(last_destination);
	}
	return true;
}

// After an edit the source's caret goes with the selection: the caret picks the selected element when it settles, and left where the
// edit put it, it would pick whatever is at that place now (a reorder swaps the two, so the other one).
void HtmlUIDesigner::_show_selection_in_source(const String &p_status) {
	if (editor->selected_node >= 0) {
		editor->_select_source_location(editor->selected_node);
	}
	editor->_show_status(p_status);
}

// Alt-drag of elements placed by offsets: a copy of each lands where the pointer let go, with its new offsets in its own style attribute
// (never in a rule the original shares), and the originals stay. One patch of the page, one undo step.
bool HtmlUIDesigner::_commit_move_copy(const Vector<NodeProps> &p_edits) {
	HashMap<int, Vector<StyleProperty>> properties;
	for (const NodeProps &np : p_edits) {
		properties[np.node] = np.properties;
	}
	String error;
	Vector<int> offsets;
	const String text = DesignerPatch::copy_with_style(editor->source, editor->tree, start_nodes, properties, offsets, &error);
	if (!error.is_empty() || text.is_empty()) {
		_status(error.is_empty() ? TTR("Nothing was copied.") : error, true);
		return false;
	}
	const String what = start_nodes.size() > 1 ? vformat(TTR("Copy %d elements"), start_nodes.size()) : TTR("Copy element");
	editor->pending_select_offsets = offsets;
	editor->_commit_source(what, text);
	editor->pending_select_offsets.clear();
	editor->pending_select_offset = -1;
	_show_selection_in_source(what);
	last_destination = TTR("style attribute of the copy");
	_status(what + ". " + last_destination);
	if (pane) {
		pane->set_last(last_destination);
	}
	return true;
}

void HtmlUIDesigner::_duplicate_or_move(const DesignerDrop &p_drop, bool p_copy) {
	String error;
	const Vector<int> nodes = start_nodes;
	const Vector<SourceEdit> edits = p_copy ? DesignerPatch::copy(editor->source, editor->tree, nodes, p_drop.parent, p_drop.before, &error) : DesignerPatch::move(editor->source, editor->tree, nodes, p_drop.parent, p_drop.before, &error);
	if (error.is_empty() && edits.is_empty()) {
		return; // It is where it was dropped.
	}
	editor->pending_select_offsets = DesignerPatch::inserted_offsets(edits);
	const String what = nodes.size() > 1 ? vformat(p_copy ? TTR("Copy %d elements") : TTR("Move %d elements"), nodes.size()) : (p_copy ? TTR("Copy element") : TTR("Move element"));
	editor->_apply_html_edits(what, edits, error);
	_show_selection_in_source(what);
}

void HtmlUIDesigner::_insert_at(const DesignerDrop &p_drop, const String &p_html, const String &p_label) {
	int parent = p_drop.parent, before = p_drop.before;
	if (!p_drop.valid || !editor->tree.is_valid_node(parent)) {
		parent = editor->tree.get_body_container();
		before = -1;
	}
	const String markup = p_html.replace("\t", SourceText::detect_indent_unit(editor->source));
	String error;
	int offset = -1;
	const Vector<SourceEdit> edits = DesignerPatch::insert(editor->source, editor->tree, parent, before, markup, offset, &error);
	editor->pending_select_offset = offset;
	editor->_apply_html_edits(vformat(TTR("Insert %s"), p_label), edits, error);
}

void HtmlUIDesigner::test_insert_at(const Point2 &p_point, const String &p_html, const String &p_label) {
	if (!items_valid) {
		_read_items();
	}
	_insert_at(DesignerGeometry::drop_target(items, Vector<int>(), p_point), p_html, p_label);
}

// What each file of a FileSystem dock drag becomes on the page (nothing for a folder or a file the page cannot use). A file that is a
// component's page becomes the component's element.
Vector<DesignerFileDrop> HtmlUIDesigner::_file_drops(const Variant &p_data) const {
	Vector<DesignerFileDrop> out;
	if (p_data.get_type() != Variant::DICTIONARY) {
		return out;
	}
	const Dictionary d = p_data;
	const String type = d.get("type", String());
	if ((type != "files" && type != "files_and_dirs") || !d.has("files")) {
		return out;
	}
	Vector<LangComponentInfo> components;
	if (EditorHtmlLanguage::get_singleton()) {
		components = EditorHtmlLanguage::get_singleton()->get_snapshot()->get_components();
	}
	const Vector<String> files = d["files"];
	for (const String &file : files) {
		String tag;
		Vector<String> props;
		for (const LangComponentInfo &c : components) {
			if (c.html_path == file) {
				tag = c.tag;
				props = c.props;
			}
		}
		const DesignerFileDrop drop = DesignerPatch::file_drop(file, editor->path, tag, props);
		if (drop.kind != DesignerFileDrop::NONE) {
			out.push_back(drop);
		}
	}
	return out;
}

bool HtmlUIDesigner::editor_path_empty() const {
	return editor->path.is_empty();
}

void HtmlUIDesigner::drop_files_at(int p_parent, int p_before, const Variant &p_data) {
	DesignerDrop d;
	d.valid = true;
	d.parent = p_parent;
	d.before = p_before;
	_drop_files(d, _file_drops(p_data));
}

void HtmlUIDesigner::drag_begun(const Variant &p_data) {
	if (active || file_drag_woke_overlay || !overlay || editor->path.is_empty() || _file_drops(p_data).is_empty()) {
		return;
	}
	file_drag_woke_overlay = true;
	items_valid = false;
	overlay->set_mouse_filter(Control::MOUSE_FILTER_PASS);
}

// Images and components land where the pointer is, as a palette element does; a style sheet is linked in the head.
void HtmlUIDesigner::_drop_files(const DesignerDrop &p_drop, const Vector<DesignerFileDrop> &p_drops) {
	int parent = p_drop.parent, before = p_drop.before;
	if (!p_drop.valid || !editor->tree.is_valid_node(parent)) {
		parent = editor->tree.get_body_container();
		before = -1;
	}
	Vector<String> markups;
	Vector<String> links;
	String label;
	for (const DesignerFileDrop &drop : p_drops) {
		if (drop.kind == DesignerFileDrop::STYLESHEET) {
			// Already linked: once is enough.
			bool linked = false;
			Vector<int> elements;
			editor->tree.get_elements(elements);
			for (int n : elements) {
				const HtmlSourceNode &node = editor->tree.get(n);
				const HtmlSourceNode::Attr *href = node.find_attribute("href");
				if (node.tag == "link" && href && href->value == drop.href) {
					linked = true;
				}
			}
			if (!linked && !links.has(drop.markup)) {
				links.push_back(drop.markup);
			} else {
				_status(vformat(TTR("%s is already linked in this page."), drop.href), true);
			}
		} else {
			markups.push_back(drop.markup);
		}
		label = label.is_empty() ? drop.label : label;
	}
	if (markups.is_empty() && links.is_empty()) {
		return;
	}
	String error;
	Vector<SourceEdit> edits = DesignerPatch::paste(editor->source, editor->tree, markups, parent, before, &error);
	if (error.is_empty() && !links.is_empty()) {
		int head = editor->tree.find_element_by_tag("head");
		int link_parent = head;
		int link_before = -1;
		if (head < 0) {
			link_parent = editor->tree.get_body_container();
			const Vector<int> &children = editor->tree.get(link_parent).children;
			link_before = children.is_empty() ? -1 : children[0];
		}
		SourceText::append_edits(edits, DesignerPatch::paste(editor->source, editor->tree, links, link_parent, link_before, &error));
	}
	const int count = markups.size() + links.size();
	const String what = count > 1 ? vformat(TTR("Drop %d files"), count) : vformat(TTR("Drop %s"), label);
	Vector<int> offsets = DesignerPatch::inserted_offsets(edits);
	const String after = SourceText::apply_edits(editor->source, edits);
	Vector<int> kept;
	for (int o : offsets) {
		if (after.substr(o, 5) != "<link") {
			kept.push_back(o);
		}
	}
	editor->pending_select_offsets = kept;
	editor->_apply_html_edits(what, edits, error);
	editor->pending_select_offsets.clear();
	editor->pending_select_offset = -1;
}

bool HtmlUIDesigner::can_drop(const Point2 &p_point, const Variant &p_data) {
	if (p_data.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary d = p_data;
	const String type = d.get("type", String());
	const bool files = type == "files" || type == "files_and_dirs";
	if (files ? _file_drops(p_data).is_empty() || editor->path.is_empty() : (!active || (type != "html_ui_insert" && type != "html_ui_node"))) {
		return false;
	}
	if (!items_valid) {
		_read_items();
	}
	Vector<int> dragged;
	if (type == "html_ui_node") {
		dragged.push_back(d.get("node", -1));
	}
	palette_dragging = true;
	palette_drop = DesignerGeometry::drop_target(items, dragged, p_point);
	if (overlay) {
		overlay->queue_redraw();
	}
	return true;
}

void HtmlUIDesigner::drop_payload(const Point2 &p_point, const Variant &p_data) {
	const Dictionary d = p_data;
	const String type = d.get("type", String());
	palette_dragging = false;
	palette_drop = DesignerDrop();
	if (type == "files" || type == "files_and_dirs") {
		const Vector<DesignerFileDrop> drops = _file_drops(p_data);
		set_active(true); // A drop on the page is the designer's work, as a palette drag is.
		if (!items_valid) {
			_read_items();
		}
		_drop_files(DesignerGeometry::drop_target(items, Vector<int>(), p_point), drops);
		if (overlay) {
			overlay->queue_redraw();
		}
		return;
	}
	if (!items_valid) {
		_read_items();
	}
	// Where it lands is read at the drop, from where the drop is.
	Vector<int> dragged;
	if (type == "html_ui_node") {
		dragged.push_back(d.get("node", -1));
	}
	const DesignerDrop target_drop = DesignerGeometry::drop_target(items, dragged, p_point);
	if (type == "html_ui_insert") {
		_insert_at(target_drop, d.get("html", String()), d.get("label", String("element")));
	} else if (type == "html_ui_node" && target_drop.valid) {
		start_nodes.clear();
		const int node = d.get("node", -1);
		start_nodes.push_back(node);
		if (editor->selection.has(node)) {
			start_nodes = editor->selection;
		}
		_duplicate_or_move(target_drop, false);
	}
	if (overlay) {
		overlay->queue_redraw();
	}
}

void HtmlUIDesigner::drag_ended() {
	palette_dragging = false;
	palette_drop = DesignerDrop();
	if (file_drag_woke_overlay) {
		file_drag_woke_overlay = false;
		if (overlay) {
			overlay->set_mouse_filter(active ? Control::MOUSE_FILTER_PASS : Control::MOUSE_FILTER_IGNORE);
		}
	}
	if (overlay) {
		overlay->queue_redraw();
	}
}

// The arrow keys, as Figma has them: an element placed by offsets moves by the step (Shift: 10 px); an element in the flow (its place is
// the flow's, so there is nothing to nudge) moves one place along the way its container lays its children out, before or after the
// neighbour that is in its way (Shift: all the way to the start or the end).
bool HtmlUIDesigner::_nudge(const Vector2 &p_delta, bool p_far) {
	HtmlView *hv = view_of(editor);
	Vector<NodeProps> edits;
	int placed = 0, in_flow = 0;
	for (int n : editor->selection) {
		Ref<HtmlElement> el = hv ? hv->query_selector(vformat("[data-hu-n=\"%d\"]", n)) : Ref<HtmlElement>();
		VisualTarget t;
		if (el.is_null() || !VisualEdit::read_target(hv, el, t)) {
			continue;
		}
		if (!(t.position == "absolute" || t.position == "fixed" || t.position == "relative")) {
			in_flow++;
			continue;
		}
		placed++;
		const VisualEditResult r = VisualEdit::drag(t, VH_MOVE, p_delta * (p_far ? 10.0f : 1.0f), nullptr, 0);
		if (r.ok) {
			NodeProps np;
			np.node = n;
			np.properties = r.properties;
			edits.push_back(np);
		}
	}
	if (placed > 0 && in_flow > 0) {
		_status(TTR("Arrow keys move elements placed by offsets or reorder elements in the flow: select one kind at a time."), true);
		return false;
	}
	if (in_flow > 0) {
		return _reorder_by_key(p_delta, p_far);
	}
	if (edits.is_empty()) {
		return false;
	}
	return _commit_properties(edits, TTR("Nudge"));
}

// An arrow key on elements in the flow: they move before the previous neighbour or after the next one (Shift: to the first or last
// place). The key must run along the way the container lays its children out (left and right for a row, a grid or inline boxes, up and
// down for a column or blocks); a reversed flex direction swaps what is earlier and later in the page.
bool HtmlUIDesigner::_reorder_by_key(const Vector2 &p_delta, bool p_far) {
	_read_items();
	const Vector<int> selected = editor->selection;
	if (selected.is_empty()) {
		return false;
	}
	const int parent = editor->tree.get(selected[0]).parent;
	HashMap<int, int> at;
	for (int i = 0; i < items.size(); i++) {
		at[items[i].node] = i;
	}
	for (int n : selected) {
		if (editor->tree.get(n).parent != parent || !at.has(n) || items[at[n]].out_of_flow()) {
			_status(TTR("Arrow keys reorder elements that share a parent and are in the flow."), true);
			return false;
		}
	}
	int parent_item = parent;
	while (parent_item >= 0 && !at.has(parent_item)) {
		parent_item = editor->tree.get(parent_item).parent;
	}
	const DesignerItem *container = parent_item >= 0 ? &items[at[parent_item]] : nullptr;
	const DesignerItem &first = items[at[selected[0]]];
	bool horizontal = first.display.begins_with("inline");
	bool reversed = false;
	if (container && container->is_flex()) {
		horizontal = !container->is_column_flow();
		reversed = container->is_reverse();
	} else if (container && container->is_grid()) {
		horizontal = true;
	}
	const bool along = horizontal ? p_delta.x != 0 : p_delta.y != 0;
	if (!along) {
		_status(horizontal ? TTR("This container lays its children out left to right: use the left and right keys.") : TTR("This container lays its children out top to bottom: use the up and down keys."), true);
		return false;
	}
	bool later = (horizontal ? p_delta.x : p_delta.y) > 0; // Visually later: the right or lower neighbour.
	if (reversed) {
		later = !later;
	}
	// The children that take part: elements in the flow and shown.
	Vector<int> kids, flow;
	for (int c : editor->tree.get(parent).children) {
		if (editor->tree.get(c).type != HtmlSourceNode::ELEMENT) {
			continue;
		}
		kids.push_back(c);
		if (at.has(c) && !items[at[c]].out_of_flow() && items[at[c]].visible) {
			flow.push_back(c);
		}
	}
	int lowest = flow.size(), highest = -1;
	for (int n : selected) {
		const int i = flow.find(n);
		if (i < 0) {
			_status(TTR("Arrow keys reorder elements that are shown and in the flow."), true);
			return false;
		}
		lowest = MIN(lowest, i);
		highest = MAX(highest, i);
	}
	int before = -1;
	if (later) {
		// After the neighbour (the last one in the flow for Shift): before whatever follows it, else at the end.
		int neighbour = -1;
		for (int i = highest + 1; i < flow.size(); i++) {
			if (!selected.has(flow[i])) {
				neighbour = flow[i];
				if (!p_far) {
					break;
				}
			}
		}
		if (neighbour < 0) {
			_status(TTR("Already last."));
			return true;
		}
		for (int k = kids.find(neighbour) + 1; k < kids.size(); k++) {
			if (!selected.has(kids[k])) {
				before = kids[k];
				break;
			}
		}
	} else {
		// Before the neighbour (the first one in the flow for Shift).
		int neighbour = -1;
		for (int i = lowest - 1; i >= 0; i--) {
			if (!selected.has(flow[i])) {
				neighbour = flow[i];
				if (!p_far) {
					break;
				}
			}
		}
		if (neighbour < 0) {
			_status(TTR("Already first."));
			return true;
		}
		before = neighbour;
	}
	String error;
	const Vector<SourceEdit> edits = DesignerPatch::move(editor->source, editor->tree, selected, parent, before, &error);
	if (error.is_empty() && edits.is_empty()) {
		return true;
	}
	if (error.is_empty()) {
		// The moved elements stay selected: where they are in the page after it, found from their place among the parent's children
		// (a swap of neighbours is one edit that no insertion marks).
		Vector<int> order;
		for (int k : kids) {
			if (k == before) {
				for (int n : kids) {
					if (selected.has(n)) {
						order.push_back(n);
					}
				}
			}
			if (!selected.has(k)) {
				order.push_back(k);
			}
		}
		if (before < 0) {
			for (int n : kids) {
				if (selected.has(n)) {
					order.push_back(n);
				}
			}
		}
		const HtmlSourceTree after = HtmlSourceTree::scan(SourceText::apply_edits(editor->source, edits));
		Vector<int> old_elements, new_elements;
		editor->tree.get_elements(old_elements);
		after.get_elements(new_elements);
		const int parent_ordinal = old_elements.find(parent);
		const int new_parent = parent_ordinal >= 0 && parent_ordinal < new_elements.size() ? new_elements[parent_ordinal] : parent;
		Vector<int> new_kids;
		if (after.is_valid_node(new_parent)) {
			for (int c : after.get(new_parent).children) {
				if (after.get(c).type == HtmlSourceNode::ELEMENT) {
					new_kids.push_back(c);
				}
			}
		}
		editor->pending_select_offsets.clear();
		if (new_kids.size() == order.size()) {
			for (int i = 0; i < order.size(); i++) {
				if (selected.has(order[i])) {
					editor->pending_select_offsets.push_back(after.get(new_kids[i]).start_tag_span.begin);
				}
			}
		}
	}
	const String what = selected.size() > 1 ? vformat(TTR("Reorder %d elements"), selected.size()) : TTR("Reorder element");
	editor->_apply_html_edits(what, edits, error);
	_show_selection_in_source(what);
	return true;
}

bool HtmlUIDesigner::key_event(const Ref<InputEvent> &p_event) {
	// The keys (Delete, the arrows, Ctrl+D, Escape) are shortcuts of the command list, so the user can change them in Editor Settings.
	return HtmlUICommands::dispatch(editor, p_event, EditorCommand::CANVAS);
}

void HtmlUIDesigner::open_context_menu(const Point2 &p_point) {
	if (overlay) {
		editor->open_page_context_menu(p_point, overlay);
	}
}

bool HtmlUIDesigner::escape() {
	if (gesture != G_NONE) {
		cancel_gesture();
		return true;
	}
	if (!editor->selection.is_empty()) {
		editor->_select_node(-1);
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Drawing

void HtmlUIDesigner::draw(Control *p_overlay) {
	if (!active && !palette_dragging) {
		return;
	}
	const float px = _px();
	Ref<Font> font = p_overlay->get_theme_default_font();
	const int font_size = MAX(4, int(Math::round(12.0f * px)));
	auto chip = [&](const Point2 &p_at, const String &p_text, const Color &p_color) {
		if (font.is_null() || p_text.is_empty()) {
			return;
		}
		const Size2 ts = font->get_string_size(p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size);
		const Rect2 box(p_at, ts + Vector2(10, 5) * px);
		p_overlay->draw_rect(box, p_color);
		p_overlay->draw_string(font, p_at + Vector2(5 * px, 2.5f * px + font->get_ascent(font_size)), p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(1, 1, 1));
	};
	auto label_above = [&](const Rect2 &p_rect, const String &p_text, const Color &p_color) {
		const float h = 5.0f * px + font_size;
		Point2 at(p_rect.position.x, p_rect.position.y - h - 3.0f * px);
		if (at.y < 0) {
			at.y = p_rect.get_end().y + 3.0f * px;
		}
		chip(at, p_text, p_color);
	};

	const bool dragging = gesture != G_NONE && gesture != G_PENDING;

	// Hover.
	if (!dragging && !palette_dragging && hover_node >= 0 && !editor->selection.has(hover_node) && hover_zone.kind == Z_NONE) {
		Rect2 r;
		if (_read_rect(hover_node, r)) {
			p_overlay->draw_rect(r, Color(HOVER_COLOR.r, HOVER_COLOR.g, HOVER_COLOR.b, 0.08));
			p_overlay->draw_rect(r, HOVER_COLOR, false, 1.0f * px);
			label_above(r, vformat("%s  %d x %d", _label_of(hover_node), int(Math::round(r.size.x)), int(Math::round(r.size.y))), Color(CHIP_COLOR.r, CHIP_COLOR.g, CHIP_COLOR.b, 0.85));
		}
	}

	// The selection.
	const bool single = editor->selection.size() == 1;
	if (!dragging || gesture == G_BAND || gesture == G_GAP || gesture == G_RESIZE) {
		for (int i = 0; i < selection_rects.size(); i++) {
			const Rect2 r = (gesture == G_RESIZE && single) ? live_rect : selection_rects[i];
			p_overlay->draw_rect(r, SELECT_COLOR, false, 1.5f * px);
		}
	}
	if (editor->selection.size() > 1) {
		const Rect2 group = union_of(selection_rects);
		if (!dragging) {
			p_overlay->draw_rect(group.grow(2.0f * px), Color(SELECT_COLOR.r, SELECT_COLOR.g, SELECT_COLOR.b, 0.6), false, 1.0f * px);
			label_above(group, vformat("%d elements  %d x %d", editor->selection.size(), int(Math::round(group.size.x)), int(Math::round(group.size.y))), SELECT_COLOR);
		}
	} else if (single && !selection_rects.is_empty() && !dragging) {
		label_above(selection_rects[0], vformat("%s  %d x %d", _label_of(editor->selection[0]), int(Math::round(selection_rects[0].size.x)), int(Math::round(selection_rects[0].size.y))), SELECT_COLOR);
	}

	// Handles, bands and gaps of a single element.
	if (has_target && single && !_is_root_element(editor->selection[0]) && (!dragging || gesture == G_BAND || gesture == G_GAP || gesture == G_RESIZE)) {
		const bool pills = _pills_visible();
		const Zone shown = gesture == G_NONE ? hover_zone : zone;
		if (pills) {
			for (int k = 0; k < 2; k++) {
				const ZoneKind kind = k == 0 ? Z_PADDING : Z_MARGIN;
				for (int s = 0; s < 4; s++) {
					const DesignerSide side = DesignerSide(s);
					const bool hot = shown.kind == kind && shown.side == side;
					if (hot || (gesture == G_BAND && zone.kind == kind && zone.side == side)) {
						p_overlay->draw_rect(_band_rect(kind, side), kind == Z_PADDING ? PADDING_COLOR : MARGIN_COLOR);
					}
					if (!_pill_available(kind, side)) {
						continue;
					}
					const Rect2 pill = _pill_rect(kind, side);
					const Color fill = kind == Z_PADDING ? Color(0.45, 0.72, 0.35) : Color(0.95, 0.65, 0.3);
					p_overlay->draw_rect(pill, hot ? fill : fill.lerp(Color(1, 1, 1), 0.35));
					p_overlay->draw_rect(pill, Color(0, 0, 0, 0.5), false, 1.0f * px);
				}
			}
		}
		for (int i = 0; i < gap_bars.size(); i++) {
			const DesignerGapBar &bar = gap_bars[i];
			const bool hot = (shown.kind == Z_GAP && shown.gap_index == i) || (gesture == G_GAP && zone.gap_index == i);
			p_overlay->draw_rect(bar.rect, Color(GAP_COLOR.r, GAP_COLOR.g, GAP_COLOR.b, hot ? 0.6 : 0.3));
			const Point2 c = bar.rect.get_center();
			const Vector2 grip = bar.column ? Vector2(4, 16) * px : Vector2(16, 4) * px;
			p_overlay->draw_rect(Rect2(c - grip / 2, grip), hot ? Color(0.95, 0.3, 0.7) : Color(0.95, 0.5, 0.8));
		}
		const Rect2 outer = gesture == G_RESIZE ? live_rect : target.border_rect;
		(void)outer;
		static const VisualHandle all[8] = { VH_N, VH_NE, VH_E, VH_SE, VH_S, VH_SW, VH_W, VH_NW };
		const bool flow = target.position != "absolute" && target.position != "fixed" && target.position != "relative";
		for (VisualHandle h : all) {
			if (flow && h != VH_SE && h != VH_E && h != VH_S) {
				continue;
			}
			const Rect2 hr = _handle_rect(h);
			p_overlay->draw_rect(hr, Color(1, 1, 1));
			p_overlay->draw_rect(hr, shown.kind == Z_RESIZE && shown.handle == h ? DRAG_COLOR : SELECT_COLOR, false, 1.0f * px);
		}
	}

	// The size handles of a group of elements.
	if (has_group && !single && (!dragging || gesture == G_RESIZE)) {
		static const VisualHandle all[8] = { VH_N, VH_NE, VH_E, VH_SE, VH_S, VH_SW, VH_W, VH_NW };
		const bool flow = group_target.position != "absolute";
		const Zone shown = gesture == G_NONE ? hover_zone : zone;
		for (VisualHandle h : all) {
			if (flow && h != VH_SE && h != VH_E && h != VH_S) {
				continue;
			}
			const Rect2 hr = _handle_rect(h);
			p_overlay->draw_rect(hr, Color(1, 1, 1));
			p_overlay->draw_rect(hr, shown.kind == Z_RESIZE && shown.handle == h ? DRAG_COLOR : SELECT_COLOR, false, 1.0f * px);
		}
	}

	// A drag in progress.
	if (dragging) {
		for (const SnapGuide &g : guides) {
			if (g.vertical) {
				p_overlay->draw_line(Point2(g.position, g.from), Point2(g.position, g.to), GUIDE_COLOR, px);
			} else {
				p_overlay->draw_line(Point2(g.from, g.position), Point2(g.to, g.position), GUIDE_COLOR, px);
			}
		}
		if (gesture == G_MOVE || gesture == G_RESIZE) {
			p_overlay->draw_rect(live_rect, Color(DRAG_COLOR.r, DRAG_COLOR.g, DRAG_COLOR.b, 0.12));
			p_overlay->draw_rect(live_rect, DRAG_COLOR, false, 2.0f * px);
			if (gesture == G_MOVE && copy_move) {
				// The copies, solid where they would be; the originals are where they were.
				for (const Rect2 &r : ghost_rects) {
					p_overlay->draw_rect(r, Color(DROP_COLOR.r, DROP_COLOR.g, DROP_COLOR.b, 0.35));
					p_overlay->draw_rect(r, DROP_COLOR, false, 1.5f * px);
				}
			}
		}
		if (gesture == G_REORDER) {
			p_overlay->draw_rect(live_rect, Color(SELECT_COLOR.r, SELECT_COLOR.g, SELECT_COLOR.b, 0.15));
			p_overlay->draw_rect(live_rect, SELECT_COLOR, false, 1.0f * px);
		}
		if (gesture == G_MARQUEE) {
			for (const Rect2 &r : marquee_hits) {
				p_overlay->draw_rect(r, SELECT_COLOR, false, 1.5f * px);
			}
			p_overlay->draw_rect(marquee_rect, Color(SELECT_COLOR.r, SELECT_COLOR.g, SELECT_COLOR.b, 0.12));
			p_overlay->draw_rect(marquee_rect, SELECT_COLOR, false, 1.0f * px);
		}
		if (gesture == G_BAND || gesture == G_GAP) {
			if (gesture == G_BAND) {
				p_overlay->draw_rect(_band_rect(zone.kind, zone.side), zone.kind == Z_PADDING ? PADDING_COLOR : MARGIN_COLOR);
			}
		}
		if (!gesture_text.is_empty() && (gesture == G_MOVE || gesture == G_RESIZE || gesture == G_BAND || gesture == G_GAP)) {
			const String text = gesture_where.is_empty() ? gesture_text : gesture_text + "   >   " + gesture_where;
			const Rect2 anchor = gesture == G_BAND || gesture == G_GAP ? (selection_rects.is_empty() ? live_rect : selection_rects[0]) : live_rect;
			chip(Point2(anchor.position.x, anchor.get_end().y + 8.0f * px), text, CHIP_COLOR);
		}
	}

	// Where something dropped here would go.
	const DesignerDrop &d = gesture == G_REORDER ? reorder_drop : palette_drop;
	if ((gesture == G_REORDER || palette_dragging) && d.valid) {
		p_overlay->draw_rect(d.container, DROP_COLOR, false, 1.5f * px);
		if (d.line) {
			p_overlay->draw_rect(d.indicator, DROP_COLOR);
		} else {
			p_overlay->draw_rect(d.indicator, Color(DROP_COLOR.r, DROP_COLOR.g, DROP_COLOR.b, 0.15));
			p_overlay->draw_rect(d.indicator, DROP_COLOR, false, 3.0f * px);
		}
		if (gesture == G_REORDER && !gesture_text.is_empty()) {
			chip(Point2(d.container.position.x, d.container.position.y - 22.0f * px < 0 ? d.container.get_end().y + 3.0f * px : d.container.position.y - 22.0f * px), gesture_text + "  " + vformat(TTR("into %s"), _label_of(d.parent)), DROP_COLOR.darkened(0.45));
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Building, switching on and off

void HtmlUIDesigner::build_toolbar(Container *p_bar) {
	toggle = memnew(Button);
	toggle->set_name("DesignTool");
	toggle->set_toggle_mode(true);
	toggle->set_theme_type_variation("FlatButton");
	toggle->set_accessibility_name(TTRC("Design"));
	toggle->set_tooltip_text(TTR("Design on the Canvas: click, Shift-click or drag a box to select, drag a selected element to move it (placed by offsets) or to another place in the page, drag the handles to size it, the green and orange grips for padding and margin, the pink bars for the gaps of a flex or grid container. Everything is written as CSS and HTML text. Shift keeps proportions or one axis, Alt grows from the centre or copies, Ctrl turns snapping off."));
	toggle->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIDesigner::_toggled));
	p_bar->add_child(toggle);
}

Control *HtmlUIDesigner::get_toggle() const {
	return toggle;
}

void HtmlUIDesigner::build_overlay(Control *p_stage) {
	overlay = memnew(HtmlUIDesignOverlay(this));
	p_stage->add_child(overlay);
}

void HtmlUIDesigner::build_tabs(TabContainer *p_tabs) {
	pane = memnew(HtmlUIDesignPane(this));
	pane->set_name(TTR("Design"));
	p_tabs->add_child(pane);
}

// The elements, the project's components and the UI kit's pieces the palette offers.
void HtmlUIDesigner::_refresh_palette() {
	if (!pane) {
		return;
	}
	Vector<HtmlUIDesignPane::PaletteItem> out;
	for (int i = 0; i < HtmlUIEditor::get_palette_size(); i++) {
		out.push_back({ TTR("Elements"), HtmlUIEditor::get_palette_label(i), HtmlUIEditor::get_palette_html(i) });
	}
	if (EditorHtmlLanguage::get_singleton()) {
		const Ref<ProjectIndexSnapshot> snapshot = EditorHtmlLanguage::get_singleton()->get_snapshot();
		Vector<LangComponentInfo> components = snapshot->get_components();
		for (const LangComponentInfo &c : components) {
			String attrs;
			for (const String &prop : c.props) {
				attrs += vformat(" %s=\"\"", prop);
			}
			out.push_back({ TTR("Components"), "<" + c.tag + ">", vformat("<%s%s></%s>", c.tag, attrs, c.tag) });
		}
	}
	if (FileAccess::exists("res://ui_kit/kit.css")) {
		for (int i = 0; i < HtmlUIEditor::get_kit_palette_size(); i++) {
			out.push_back({ TTR("UI kit"), HtmlUIEditor::get_kit_palette_label(i), HtmlUIEditor::get_kit_palette_html(i) });
		}
	}
	pane->set_palette(out);
}

void HtmlUIDesigner::_toggled(bool p_on) {
	if (updating_toggle) {
		return;
	}
	set_active(p_on);
}

void HtmlUIDesigner::set_active(bool p_active) {
	if (active == p_active) {
		return;
	}
	active = p_active;
	if (toggle && toggle->is_pressed() != active) {
		updating_toggle = true;
		toggle->set_pressed(active);
		updating_toggle = false;
	}
	if (overlay) {
		overlay->set_mouse_filter(active ? Control::MOUSE_FILTER_PASS : Control::MOUSE_FILTER_IGNORE);
	}
	gesture = G_NONE;
	items_valid = false;
	hover_node = -1;
	if (active) {
		// The older tools take the mouse too: one at a time.
		HtmlUIEditorTools *tools = editor->get_tools();
		if (tools) {
			tools->set_visual_editing(false);
		}
		if (editor->pick_button && editor->pick_button->is_pressed()) {
			editor->pick_button->set_pressed(false);
		}
		if (editor->tabs && pane) {
			editor->show_tab_of(pane);
		}
		_refresh_cache();
		editor->overlay->clear_selection();
		editor->overlay->clear_hover();
	} else {
		selection_rects.clear();
		has_target = false;
		gap_bars.clear();
		_clear_live();
		editor->_refresh_selection_overlay();
	}
	_update_pane();
	if (overlay) {
		overlay->queue_redraw();
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// The Design tab's commands

Vector<DesignerAlignItem> HtmlUIDesigner::_align_items() const {
	Vector<DesignerAlignItem> out;
	HtmlView *hv = view_of(editor);
	if (!hv) {
		return out;
	}
	for (int n : editor->selection) {
		Ref<HtmlElement> el = hv->query_selector(vformat("[data-hu-n=\"%d\"]", n));
		VisualTarget t;
		if (el.is_null() || !VisualEdit::read_target(hv, el, t)) {
			continue;
		}
		DesignerAlignItem it;
		it.node = n;
		it.target = t;
		Ref<HtmlElement> parent = el->get_parent();
		if (parent.is_valid() && parent->is_valid()) {
			it.parent_display = parent->get_computed_style("display");
			it.parent_direction = parent->get_computed_style("flex-direction");
			it.parent_rect = parent->get_bounding_rect();
			it.parent_node = editor->_node_for_element(Variant(parent));
		}
		out.push_back(it);
	}
	return out;
}

void HtmlUIDesigner::_align(int p_mode) {
	const DesignerAlignResult r = DesignerGeometry::align(_align_items(), DesignerAlign(p_mode));
	if (!r.ok) {
		_status(r.error, true);
		return;
	}
	Vector<NodeProps> edits;
	for (const DesignerAlignResult::PerItem &per : r.items) {
		NodeProps np;
		np.node = per.node;
		np.properties = per.properties;
		edits.push_back(np);
	}
	if (!edits.is_empty()) {
		_commit_properties(edits, TTR("Align"));
	}
}

void HtmlUIDesigner::_distribute(int p_mode) {
	const DesignerAlignResult r = DesignerGeometry::distribute(_align_items(), DesignerDistribute(p_mode));
	if (!r.ok) {
		_status(r.error, true);
		return;
	}
	Vector<NodeProps> edits;
	for (const DesignerAlignResult::PerItem &per : r.items) {
		NodeProps np;
		np.node = per.node;
		np.properties = per.properties;
		edits.push_back(np);
	}
	if (r.container_node >= 0) {
		NodeProps np;
		np.node = r.container_node;
		np.properties = r.container_properties;
		edits.push_back(np);
	}
	if (!edits.is_empty()) {
		_commit_properties(edits, TTR("Distribute"));
	}
}

void HtmlUIDesigner::_container_property(const String &p_name, const String &p_value) {
	if (editor->selected_node < 0) {
		return;
	}
	NodeProps np;
	np.node = editor->selected_node;
	np.properties.push_back({ p_name, p_value });
	Vector<NodeProps> edits;
	edits.push_back(np);
	_commit_properties(edits, TTR("Container"));
}

void HtmlUIDesigner::layout_preset(int p_preset) {
	if (p_preset < 0 || p_preset >= LP_COUNT) {
		return;
	}
	HtmlView *hv = view_of(editor);
	if (!hv || editor->selection.is_empty()) {
		_status(TTR("Select an element to pin first."), true);
		return;
	}
	Vector<NodeProps> edits;
	Vector<int> parents_made_relative;
	String form;
	for (int n : editor->selection) {
		if (_is_root_element(n)) {
			continue;
		}
		Ref<HtmlElement> el = hv->query_selector(vformat("[data-hu-n=\"%d\"]", n));
		if (el.is_null() || !el->is_valid()) {
			continue;
		}
		Ref<HtmlElement> parent = el->get_parent();
		const bool has_parent = parent.is_valid() && parent->is_valid();
		const String parent_display = has_parent ? parent->get_computed_style("display") : String("block");
		LayoutPresetContext c;
		c.position = el->get_computed_style("position");
		const bool out_of_flow = c.position == "absolute" || c.position == "fixed";
		if (!out_of_flow && is_flex(parent_display)) {
			c.kind = LayoutPresetContext::FLEX_ITEM;
			c.column = parent->get_computed_style("flex-direction").begins_with("column");
		} else if (!out_of_flow && is_grid(parent_display)) {
			c.kind = LayoutPresetContext::GRID_ITEM;
		}
		const Array matched = hv->get_matched_declarations(el);
		// The longhands and the margin shorthand as the cascade has them: top, right, bottom, left of the margin as a word each.
		String margin_longhand[4], margin_shorthand;
		static const char *const MARGINS[4] = { "margin-top", "margin-right", "margin-bottom", "margin-left" };
		for (int i = 0; i < matched.size(); i++) {
			const Dictionary d = matched[i];
			if (bool(d.get("overridden", false)) || bool(d.get("disabled", false)) || bool(d.get("invalid", false))) {
				continue;
			}
			const String property = d.get("property", String());
			const String value = String(d.get("value", String())).strip_edges();
			if (property == "inset" && String(d.get("kind", String())) != "ua") {
				c.inset_declared = true;
			} else if (property == "width" && c.width == "auto") {
				c.width = value;
			} else if (property == "height" && c.height == "auto") {
				c.height = value;
			} else if (property == "margin" && margin_shorthand.is_empty()) {
				margin_shorthand = value;
			}
			for (int m = 0; m < 4; m++) {
				if (property == MARGINS[m] && margin_longhand[m].is_empty()) {
					margin_longhand[m] = value;
				}
			}
		}
		const PackedStringArray words = margin_shorthand.split(" ", false);
		for (int m = 0; m < 4; m++) {
			String word = margin_longhand[m];
			if (word.is_empty() && !words.is_empty()) {
				// One to four values, CSS's order: all; vertical horizontal; top horizontal bottom; top right bottom left.
				static const int PICK[4][4] = { { 0, 0, 0, 0 }, { 0, 1, 0, 1 }, { 0, 1, 2, 1 }, { 0, 1, 2, 3 } };
				word = words[PICK[MIN(words.size(), 4) - 1][m]];
			}
			c.margin_auto[m] = word == "auto";
		}
		const LayoutPresetResult r = DesignerGeometry::layout_preset(p_preset, c);
		NodeProps np;
		np.node = n;
		np.properties = r.properties;
		edits.push_back(np);
		form = c.kind == LayoutPresetContext::POSITIONED ? TTR("position and insets") : (c.kind == LayoutPresetContext::FLEX_ITEM ? TTR("align-self and auto margins") : TTR("justify-self and align-self"));
		if (r.needs_positioned_parent && has_parent) {
			// What it is pinned to is the nearest positioned ancestor: the parent is made one, so it is the parent and not the page.
			const int parent_node = editor->_node_for_element(Variant(parent));
			if (parent_node >= 0 && !_is_root_element(parent_node) && parent->get_computed_style("position") == "static" && !parents_made_relative.has(parent_node)) {
				parents_made_relative.push_back(parent_node);
				NodeProps pp;
				pp.node = parent_node;
				pp.properties.push_back({ "position", "relative" });
				edits.push_back(pp);
			}
		}
	}
	if (edits.is_empty()) {
		_status(TTR("The page's root element cannot be pinned. Select an element inside it."), true);
		return;
	}
	_commit_properties(edits, vformat(TTR("Layout: %s (%s)"), TTR(DesignerGeometry::layout_preset_name(p_preset)), form), true);
}

void HtmlUIDesigner::container_preset(int p_kind, int p_columns) {
	HtmlView *hv = view_of(editor);
	if (!hv || editor->selection.is_empty()) {
		_status(TTR("Select an element to lay out first."), true);
		return;
	}
	Vector<NodeProps> edits;
	for (int n : editor->selection) {
		if (_is_root_element(n)) {
			continue;
		}
		Ref<HtmlElement> el = hv->query_selector(vformat("[data-hu-n=\"%d\"]", n));
		if (el.is_null() || !el->is_valid()) {
			continue;
		}
		NodeProps np;
		np.node = n;
		np.properties = DesignerGeometry::container_preset(ContainerPreset(p_kind), p_columns, is_grid(el->get_computed_style("display")), el->get_computed_style("flex-direction").begins_with("column"));
		edits.push_back(np);
	}
	if (edits.is_empty()) {
		_status(TTR("The page's root element cannot be laid out this way. Select an element inside it."), true);
		return;
	}
	static const char *const NAMES[4] = { "Row", "Column", "Centred", "Grid" };
	_commit_properties(edits, vformat(TTR("Container: %s"), TTR(NAMES[CLAMP(p_kind, 0, 3)])), true);
}

void HtmlUIDesigner::_container_cell(int p_x, int p_y) {
	if (editor->selected_node < 0) {
		return;
	}
	HtmlView *hv = view_of(editor);
	Ref<HtmlElement> el = hv ? hv->query_selector(vformat("[data-hu-n=\"%d\"]", editor->selected_node)) : Ref<HtmlElement>();
	if (el.is_null()) {
		return;
	}
	const String display = el->get_computed_style("display");
	const bool grid = is_grid(display);
	NodeProps np;
	np.node = editor->selected_node;
	np.properties = DesignerGeometry::container_alignment(grid, el->get_computed_style("flex-direction").begins_with("column"), p_x, p_y);
	Vector<NodeProps> edits;
	edits.push_back(np);
	_commit_properties(edits, TTR("Container alignment"));
}

void HtmlUIDesigner::_update_pane() {
	if (!pane) {
		return;
	}
	pane->set_last(String()); // What the last gesture wrote is about what was selected then.
	const int count = editor->selection.size();
	if (!active) {
		pane->set_selection_text(TTR("Design mode is off. Switch Design on in the toolbar to select and edit on the canvas."));
	} else if (count == 0) {
		pane->set_selection_text(TTR("Nothing selected. Click an element, or drag a box around several."));
	} else if (count == 1) {
		pane->set_selection_text(_label_of(editor->selection[0]));
	} else {
		pane->set_selection_text(vformat(TTR("%d elements selected"), count));
	}
	String destination;
	if (active && editor->selected_node >= 0) {
		destination = vformat(TTR("A change to %s goes to: %s"), _label_of(editor->selected_node), _destination_for(editor->selected_node));
	}
	pane->set_destination(destination);
	bool container = false;
	String display, direction, justify, justify_items, align_items;
	float gap = 0;
	if (active && count == 1) {
		HtmlView *hv = view_of(editor);
		Ref<HtmlElement> el = hv ? hv->query_selector(vformat("[data-hu-n=\"%d\"]", editor->selection[0])) : Ref<HtmlElement>();
		if (el.is_valid() && el->is_valid()) {
			display = el->get_computed_style("display");
			direction = el->get_computed_style("flex-direction");
			justify = el->get_computed_style("justify-content");
			justify_items = el->get_computed_style("justify-items");
			align_items = el->get_computed_style("align-items");
			gap = el->get_computed_style("column-gap").to_float();
			container = !_is_root_element(editor->selection[0]); // Shown for any element, so a block can be made a flex or grid container.
		}
	}
	pane->set_container(container, display, direction, justify, justify_items, align_items, gap);
	pane->set_layout_visible(active && count > 0);
}

// Where something added "near the selection" goes: inside the selected element when it can hold it, else after it. Elements being pasted
// that include the selected one go after it, not into it: a copy of an element pasted into itself would only nest.
DesignerDrop HtmlUIDesigner::_target_near_selection(const Vector<String> &p_pasting) const {
	DesignerDrop d;
	d.valid = true;
	d.parent = editor->tree.get_body_container();
	d.before = -1;
	const int node = editor->selected_node;
	if (editor->tree.is_valid_node(node) && !_is_root_element(node)) {
		bool same = false;
		if (!p_pasting.is_empty()) {
			Vector<int> one;
			one.push_back(node);
			for (const String &m : DesignerPatch::extract(editor->source, editor->tree, one)) {
				same = same || p_pasting.has(m);
			}
		}
		if (DesignerPatch::can_contain(editor->tree.get(node).tag) && !same) {
			d.parent = node;
		} else {
			d.parent = editor->tree.get(node).parent;
			const Vector<int> &siblings = editor->tree.get(d.parent).children;
			const int at = siblings.find(node);
			d.before = at >= 0 && at + 1 < siblings.size() ? siblings[at + 1] : -1;
		}
	}
	return d;
}

void HtmlUIDesigner::insert_near_selection(const String &p_html, const String &p_label) {
	_insert_at(_target_near_selection(), p_html, p_label);
}

void HtmlUIDesigner::paste_near_selection(const Vector<String> &p_markups, const String &p_label) {
	if (p_markups.is_empty()) {
		return;
	}
	const DesignerDrop d = _target_near_selection(p_markups);
	Vector<String> markups;
	const String unit = SourceText::detect_indent_unit(editor->source);
	for (const String &m : p_markups) {
		markups.push_back(m.replace("\t", unit));
	}
	String error;
	const Vector<SourceEdit> edits = DesignerPatch::paste(editor->source, editor->tree, markups, d.parent, d.before, &error);
	editor->pending_select_offsets = DesignerPatch::inserted_offsets(edits);
	editor->_apply_html_edits(p_label, edits, error);
	editor->pending_select_offsets.clear();
	editor->pending_select_offset = -1;
	_show_selection_in_source(p_label);
}

// ---------------------------------------------------------------------------------------------------------------------
// The Design tab

void HtmlUIDesignPane::_bind_methods() {
}

HtmlUIDesignPane::HtmlUIDesignPane(HtmlUIDesigner *p_designer) :
		designer(p_designer) {
	set_custom_minimum_size(Size2(260, 0) * EDSCALE);
	selection_label = memnew(Label);
	selection_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	add_child(selection_label);
	destination_label = memnew(Label);
	destination_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	destination_label->set_modulate(Color(1, 1, 1, 0.75));
	destination_label->set_tooltip_text(TTR("Where a change of a property is written: the rule that wins the cascade for the element when it is in a project file, else a new rule for its id or class in the page's style sheet, else its style attribute."));
	destination_label->set_mouse_filter(Control::MOUSE_FILTER_PASS);
	add_child(destination_label);
	last_label = memnew(Label);
	last_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	last_label->set_modulate(Color(0.6, 0.9, 0.6, 0.9));
	add_child(last_label);

	Label *align_title = memnew(Label);
	align_title->set_text(TTR("Align and distribute"));
	add_child(align_title);
	HFlowContainer *align = memnew(HFlowContainer);
	align_box = align;
	add_child(align);
	const char *const NAMES[8] = { "Left", "Centre", "Right", "Top", "Middle", "Bottom", "Spread across", "Spread down" };
	const char *const TIPS[8] = {
		"Align the left edges (the left edge of the selection; of the container for a single element)",
		"Centre horizontally",
		"Align the right edges",
		"Align the top edges",
		"Centre vertically",
		"Align the bottom edges",
		"Equal space between three or more elements along the row (flex and grid items get the container's gap)",
		"Equal space between three or more elements down the column"
	};
	for (int i = 0; i < 8; i++) {
		Button *b = memnew(Button);
		b->set_text(TTR(NAMES[i]));
		b->set_tooltip_text(TTR(TIPS[i]));
		if (i < 6) {
			b->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIDesignPane::_align_pressed).bind(i));
		} else {
			b->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIDesignPane::_distribute_pressed).bind(i - 6));
		}
		align->add_child(b);
	}

	VBoxContainer *layout = memnew(VBoxContainer);
	layout_box = layout;
	add_child(layout);
	Label *layout_title = memnew(Label);
	layout_title->set_text(TTR("Layout presets"));
	layout->add_child(layout_title);
	HBoxContainer *layout_row = memnew(HBoxContainer);
	layout->add_child(layout_row);
	pin_menu = memnew(MenuButton);
	pin_menu->set_text(TTR("Pin to..."));
	pin_menu->set_flat(false);
	pin_menu->set_tooltip_text(TTR("Pin the selection to a corner, an edge or the centre of its parent, or fill it, like Control's anchor presets. A positioned element gets position and insets; a flex or grid item gets align-self, justify-self or auto margins. Written to the element's rule in the page's sheet (a class is added when it has none)."));
	for (int i = 0; i < LP_COUNT; i++) {
		pin_menu->get_popup()->add_item(TTR(DesignerGeometry::layout_preset_name(i)), i);
		if (i % 4 == 3 && i < LP_COUNT - 1) {
			pin_menu->get_popup()->add_separator();
		}
	}
	pin_menu->get_popup()->connect("id_pressed", callable_mp(this, &HtmlUIDesignPane::_pin_chosen));
	layout_row->add_child(pin_menu);
	container_menu = memnew(MenuButton);
	container_menu->set_text(TTR("Make it a..."));
	container_menu->set_flat(false);
	container_menu->set_tooltip_text(TTR("Turn the selected element into a row, a column, a centred box or a grid: display and the properties that go with it, written to its rule."));
	{
		PopupMenu *popup = container_menu->get_popup();
		popup->add_item(TTR("Row"), 0);
		popup->add_item(TTR("Column"), 1);
		popup->add_item(TTR("Centred box"), 2);
		popup->add_separator();
		popup->add_item(TTR("Grid of 2 columns"), 3);
		popup->add_item(TTR("Grid of 3 columns"), 4);
		popup->add_item(TTR("Grid of 4 columns"), 5);
		popup->connect("id_pressed", callable_mp(this, &HtmlUIDesignPane::_container_chosen));
	}
	layout_row->add_child(container_menu);

	VBoxContainer *box = memnew(VBoxContainer);
	container_box = box;
	add_child(box);
	Label *container_title = memnew(Label);
	container_title->set_text(TTR("Container"));
	box->add_child(container_title);
	HBoxContainer *row = memnew(HBoxContainer);
	box->add_child(row);
	display_option = memnew(OptionButton);
	for (const char *d : { "block", "flex", "grid" }) {
		display_option->add_item(d);
	}
	display_option->set_tooltip_text(TTR("display"));
	display_option->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIDesignPane::_display_selected));
	row->add_child(display_option);
	direction_option = memnew(OptionButton);
	for (const char *d : { "row", "column", "row-reverse", "column-reverse" }) {
		direction_option->add_item(d);
	}
	direction_option->set_tooltip_text(TTR("flex-direction"));
	direction_option->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIDesignPane::_direction_selected));
	row->add_child(direction_option);
	HBoxContainer *row2 = memnew(HBoxContainer);
	box->add_child(row2);
	cells = memnew(GridContainer);
	cells->set_columns(3);
	cells->set_tooltip_text(TTR("Where the items sit in the container: justify-content and align-items (justify-items and align-items for a grid)."));
	for (int i = 0; i < 9; i++) {
		Button *b = memnew(Button);
		b->set_toggle_mode(true);
		b->set_text(String::utf8("\u00b7"));
		b->set_custom_minimum_size(Size2(24, 24) * EDSCALE);
		b->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIDesignPane::_cell_pressed).bind(i));
		cells->add_child(b);
		cell_buttons.push_back(b);
	}
	row2->add_child(cells);
	VBoxContainer *right = memnew(VBoxContainer);
	right->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	row2->add_child(right);
	justify_option = memnew(OptionButton);
	for (const char *d : { "flex-start", "center", "flex-end", "space-between", "space-around", "space-evenly" }) {
		justify_option->add_item(d);
	}
	justify_option->set_tooltip_text(TTR("justify-content: how the free space is shared"));
	justify_option->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIDesignPane::_justify_selected));
	right->add_child(justify_option);
	gap_spin = memnew(SpinBox);
	gap_spin->set_min(0);
	gap_spin->set_max(1000);
	gap_spin->set_suffix("px gap");
	gap_spin->connect(SceneStringName(value_changed), callable_mp(this, &HtmlUIDesignPane::_gap_changed));
	right->add_child(gap_spin);

	Label *insert_title = memnew(Label);
	insert_title->set_text(TTR("Insert: drag onto the page, or double-click"));
	add_child(insert_title);
	palette_tree = memnew(Tree);
	palette_tree->set_hide_root(true);
	palette_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	palette_tree->set_custom_minimum_size(Size2(0, 160) * EDSCALE);
	palette_tree->set_drag_forwarding(callable_mp(this, &HtmlUIDesignPane::_palette_get_drag_data), Callable(), Callable());
	palette_tree->connect("item_activated", callable_mp(this, &HtmlUIDesignPane::_palette_activated));
	add_child(palette_tree);
}

void HtmlUIDesignPane::set_selection_text(const String &p_text) {
	selection_label->set_text(p_text);
}

void HtmlUIDesignPane::set_destination(const String &p_text) {
	destination_label->set_text(p_text);
	destination_label->set_visible(!p_text.is_empty());
}

void HtmlUIDesignPane::set_last(const String &p_text) {
	last_label->set_text(p_text);
	last_label->set_visible(!p_text.is_empty());
}

void HtmlUIDesignPane::set_container(bool p_visible, const String &p_display, const String &p_direction, const String &p_justify_content, const String &p_justify_items, const String &p_align_items, float p_gap) {
	container_box->set_visible(p_visible);
	updating = true;
	const bool flex = p_display == "flex" || p_display == "inline-flex";
	const bool grid = p_display == "grid" || p_display == "inline-grid";
	display_option->select(flex ? 1 : (grid ? 2 : 0));
	static const char *const DIRS[4] = { "row", "column", "row-reverse", "column-reverse" };
	for (int i = 0; i < 4; i++) {
		if (p_direction == DIRS[i]) {
			direction_option->select(i);
		}
	}
	direction_option->set_disabled(!flex);
	static const char *const JUSTIFY[6] = { "flex-start", "center", "flex-end", "space-between", "space-around", "space-evenly" };
	int j = -1;
	for (int i = 0; i < 6; i++) {
		if (p_justify_content == JUSTIFY[i] || (i == 0 && (p_justify_content == "start" || p_justify_content == "normal"))) {
			j = i;
		}
	}
	justify_option->select(j);
	justify_option->set_disabled(!flex && !grid);
	gap_spin->set_value_no_signal(p_gap);
	gap_spin->set_editable(flex || grid);
	const Vector2i cell = DesignerGeometry::container_cell(grid, p_direction.begins_with("column"), grid ? p_justify_items : p_justify_content, p_align_items);
	for (int i = 0; i < cell_buttons.size(); i++) {
		cell_buttons[i]->set_pressed_no_signal(cell.x >= 0 && i % 3 == cell.x && i / 3 == cell.y);
		cell_buttons[i]->set_disabled(!flex && !grid);
	}
	updating = false;
}

void HtmlUIDesignPane::set_layout_visible(bool p_visible) {
	layout_box->set_visible(p_visible);
}

void HtmlUIDesignPane::_pin_chosen(int p_id) {
	designer->layout_preset(p_id);
}

void HtmlUIDesignPane::_container_chosen(int p_id) {
	if (p_id < 3) {
		designer->container_preset(p_id, 0);
	} else {
		designer->container_preset(CP_GRID, p_id - 1);
	}
}

void HtmlUIDesignPane::set_palette(const Vector<PaletteItem> &p_items) {
	String signature;
	for (const PaletteItem &i : p_items) {
		signature += i.group + "|" + i.label + "|" + i.html + "\n";
	}
	if (signature == palette_signature) {
		return;
	}
	palette_signature = signature;
	palette_items = p_items;
	palette_tree->clear();
	TreeItem *root = palette_tree->create_item();
	HashMap<String, TreeItem *> groups;
	for (int i = 0; i < p_items.size(); i++) {
		if (!groups.has(p_items[i].group)) {
			TreeItem *g = palette_tree->create_item(root);
			g->set_text(0, p_items[i].group);
			g->set_selectable(0, false);
			g->set_custom_color(0, Color(0.7, 0.8, 1.0));
			groups[p_items[i].group] = g;
		}
		TreeItem *it = palette_tree->create_item(groups[p_items[i].group]);
		it->set_text(0, p_items[i].label);
		it->set_metadata(0, i);
		it->set_tooltip_text(0, p_items[i].html);
	}
}

int HtmlUIDesignPane::_palette_index_at(const Point2 &p_point) const {
	TreeItem *it = palette_tree->get_item_at_position(p_point);
	if (!it || it->get_metadata(0).get_type() != Variant::INT) {
		return -1;
	}
	return it->get_metadata(0);
}

Variant HtmlUIDesignPane::_palette_get_drag_data(const Point2 &p_point) {
	const int index = _palette_index_at(p_point);
	if (index < 0 || index >= palette_items.size()) {
		return Variant();
	}
	Label *preview = memnew(Label);
	preview->set_text(palette_items[index].label);
	palette_tree->set_drag_preview(preview);
	Dictionary d;
	d["type"] = "html_ui_insert";
	d["html"] = palette_items[index].html;
	d["label"] = palette_items[index].label;
	designer->set_active(true);
	return d;
}

void HtmlUIDesignPane::_palette_activated() {
	TreeItem *it = palette_tree->get_selected();
	if (!it || it->get_metadata(0).get_type() != Variant::INT) {
		return;
	}
	const int index = it->get_metadata(0);
	if (index >= 0 && index < palette_items.size()) {
		designer->insert_near_selection(palette_items[index].html, palette_items[index].label);
	}
}

void HtmlUIDesignPane::_align_pressed(int p_mode) {
	designer->_align(p_mode);
}

void HtmlUIDesignPane::_distribute_pressed(int p_mode) {
	designer->_distribute(p_mode);
}

void HtmlUIDesignPane::_cell_pressed(int p_index) {
	if (!updating) {
		designer->_container_cell(p_index % 3, p_index / 3);
	}
}

void HtmlUIDesignPane::_display_selected(int p_index) {
	if (!updating) {
		designer->_container_property("display", display_option->get_item_text(p_index));
	}
}

void HtmlUIDesignPane::_direction_selected(int p_index) {
	if (!updating) {
		designer->_container_property("flex-direction", direction_option->get_item_text(p_index));
	}
}

void HtmlUIDesignPane::_justify_selected(int p_index) {
	if (!updating) {
		designer->_container_property("justify-content", justify_option->get_item_text(p_index));
	}
}

void HtmlUIDesignPane::_gap_changed(double p_value) {
	if (!updating) {
		designer->_container_property("gap", VisualEdit::format_px(float(p_value)));
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// What the windowed test reads

Dictionary HtmlUIDesigner::get_state() const {
	Dictionary d;
	d["active"] = active;
	d["gesture"] = int(gesture);
	Array ids;
	for (int n : editor->selection) {
		const HtmlSourceNode::Attr *id = editor->tree.is_valid_node(n) ? editor->tree.get(n).find_attribute("id") : nullptr;
		ids.push_back(id ? id->value : String());
	}
	d["selection_ids"] = ids;
	d["selection_count"] = editor->selection.size();
	if (!overlay) {
		return d;
	}
	const Transform2D t = overlay->get_global_transform();
	auto global = [&](const Rect2 &p_rect) {
		return Rect2(t.xform(p_rect.position), p_rect.size * t.get_scale());
	};
	Dictionary handles;
	static const char *const NAMES[8] = { "n", "ne", "e", "se", "s", "sw", "w", "nw" };
	static const VisualHandle ALL[8] = { VH_N, VH_NE, VH_E, VH_SE, VH_S, VH_SW, VH_W, VH_NW };
	if (has_group && !has_target) {
		for (int i = 0; i < 8; i++) {
			handles[NAMES[i]] = global(_handle_rect(ALL[i]));
		}
		d["target_rect"] = global(group_target.border_rect);
	}
	if (has_target) {
		for (int i = 0; i < 8; i++) {
			handles[NAMES[i]] = global(_handle_rect(ALL[i]));
		}
		static const char *const SIDES[4] = { "top", "right", "bottom", "left" };
		for (int s = 0; s < 4; s++) {
			handles[String("padding_") + SIDES[s]] = global(_pill_rect(Z_PADDING, DesignerSide(s)));
			handles[String("margin_") + SIDES[s]] = global(_pill_rect(Z_MARGIN, DesignerSide(s)));
		}
		d["target_rect"] = global(target.border_rect);
	}
	d["handles"] = handles;
	Array gaps;
	for (const DesignerGapBar &b : gap_bars) {
		gaps.push_back(global(b.rect));
	}
	d["gaps"] = gaps;
	d["guides"] = guides.size();
	d["drop_valid"] = reorder_drop.valid || palette_drop.valid;
	d["drop_parent"] = (gesture == G_REORDER ? reorder_drop : palette_drop).parent;
	d["drop_container"] = global((gesture == G_REORDER ? reorder_drop : palette_drop).container);
	d["copy_move"] = copy_move;
	d["gesture_text"] = gesture_text;
	d["gesture_where"] = gesture_where;
	d["last_destination"] = last_destination;
	d["scale"] = t.get_scale().x;
	return d;
}
