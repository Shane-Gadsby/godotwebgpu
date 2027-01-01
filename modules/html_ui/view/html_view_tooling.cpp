/**************************************************************************/
/*  html_view_tooling.cpp                                                 */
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

// HtmlView, part four: what the tools read. The CSS lint (`get_css_warnings()`), where a declaration or an element is in its file,
// the per-update counters the profiler graphs, the debug draw modes (overdraw, paint flashing), the inspector's highlight and
// picking an element at a point. The debugger side (view/html_inspector.cpp) and the editor's panels are built on these.

#include "../dom/html_message.h"
#include "../layout/image_source.h"
#include "../paint/paint_debug.h"
#include "../style/css_lint.h"
#include "../style/css_values.h"
#include "html_view.h"

#include "core/config/project_settings.h"
#include "core/debugger/engine_debugger.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "scene/resources/font.h"
#include "servers/rendering/rendering_server.h"

using namespace HtmlUI;

static LocalVector<HtmlView *> &live_view_list() {
	static LocalVector<HtmlView *> views;
	return views;
}

const LocalVector<HtmlView *> &HtmlView::get_live_views() {
	return live_view_list();
}

void HtmlView::_tooling_enter_tree() {
	LocalVector<HtmlView *> &views = live_view_list();
	if (!views.has(this)) {
		views.push_back(this);
	}
}

void HtmlView::_tooling_exit_tree() {
	live_view_list().erase(this);
}

// ---------------------------------------------------------------------------------------------------------------------
// Where things are in their files

const HtmlView::SheetOrigin *HtmlView::_find_sheet_origin(const CssStyleSheetData *p_data) const {
	for (const SheetOrigin &o : sheet_origins) {
		if (o.sheet.is_valid() && &o.sheet->get_data() == p_data) {
			return &o;
		}
	}
	return nullptr;
}

static Dictionary make_location(const String &p_file, int p_line, int p_column) {
	Dictionary d;
	d["file"] = p_file;
	d["line"] = p_line;
	d["column"] = p_column;
	return d;
}

// The place a code point offset of a sheet's own source is in its file: the .css file, or the document for a <style> element.
Dictionary HtmlView::_locate(const CssStyleSheetData *p_data, int p_offset) const {
	if (!p_data) {
		return make_location(String(), 0, 0);
	}
	int line = 1, column = 1;
	const SheetOrigin *origin = _find_sheet_origin(p_data);
	if (origin && origin->style_node != INVALID_NODE && origin->text_offset >= 0) {
		css_offset_to_line_column(html_source, origin->text_offset + p_offset, line, column);
		return make_location(origin->file, line, column);
	}
	css_offset_to_line_column(p_data->get_source(), p_offset, line, column);
	String file = origin ? origin->file : p_data->source_path;
	if (file.is_empty()) {
		file = base_path;
	}
	return make_location(file, line, column);
}

// A declaration of an element's style attribute: p_offset is into the attribute's value.
Dictionary HtmlView::_locate_inline(NodeId p_node, int p_offset) const {
	static const StringName style_attr("style");
	if (p_node != INVALID_NODE && dom.is_alive(p_node)) {
		dom.materialize_style_text(p_node);
		for (uint32_t i = 0; i < dom.get(p_node).attributes.size(); i++) {
			const SourceSpan value_span = dom.get_attribute_value_span(p_node, i);
			if (dom.get(p_node).attributes[i].name == style_attr && value_span.is_valid()) {
				int line = 1, column = 1;
				css_offset_to_line_column(html_source, value_span.begin + p_offset, line, column);
				return make_location(base_path, line, column);
			}
		}
	}
	return make_location(base_path, 0, 0);
}

Dictionary HtmlView::get_source_location(NodeId p_node) const {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node) || !dom.get_start_tag_span(p_node).is_valid()) {
		return make_location(base_path, 0, 0);
	}
	int line = 1, column = 1;
	css_offset_to_line_column(html_source, dom.get_start_tag_span(p_node).begin, line, column);
	return make_location(base_path, line, column);
}

// ---------------------------------------------------------------------------------------------------------------------
// CSS lint

static void add_warning_dict(Array &r_out, const CssWarning &p_w, const Dictionary &p_location) {
	Dictionary d = p_location;
	d["kind"] = String(CssWarning::kind_name(p_w.kind));
	d["message"] = p_w.message;
	d["property"] = p_w.property;
	d["value"] = p_w.value;
	d["selector"] = p_w.selector;
	d["severity"] = String("warning");
	r_out.push_back(d);
}

static Dictionary web_address_warning(Dictionary p_location, const String &p_url, const String &p_selector) {
	p_location["kind"] = String("remote-file");
	p_location["message"] = vformat("'%s' is not fetched: HtmlView loads files from the project only, so the page is drawn without it. Save the file into the project and point to it there (for a web font, download the font files and declare them with @font-face).", p_url);
	p_location["property"] = String();
	p_location["value"] = p_url;
	p_location["selector"] = p_selector;
	p_location["severity"] = String("warning");
	return p_location;
}

// The addresses of the url() values of a declaration, each with its token's offset in the text the declaration was parsed from.
static void find_web_urls(const CssDeclaration &p_decl, LocalVector<Pair<String, int>> &r_urls) {
	bool in_url = false;
	for (int i = 0; i < p_decl.value.size(); i++) {
		const CssToken &t = p_decl.value[i];
		if (t.type == CSS_TOKEN_FUNCTION) {
			in_url = css_ascii_eq(t.value, "url") || css_ascii_eq(t.value, "src");
		} else if (t.type == CSS_TOKEN_CLOSE_PAREN) {
			in_url = false;
		} else if ((t.type == CSS_TOKEN_URL || (t.type == CSS_TOKEN_STRING && in_url)) && HtmlUI::is_web_address(t.value)) {
			r_urls.push_back(Pair<String, int>(t.value, t.span.is_valid() ? t.span.begin : MAX(0, p_decl.value_span.begin)));
		}
	}
}

Array HtmlView::get_css_warnings() {
	Array result;
	if (sheets_dirty) {
		update_now(); // The sheets the document links or embeds are collected there.
	}
	HashSet<const CssStyleSheetData *> seen;
	// One remote-file entry for an address, at the first place found.
	HashSet<String> web_urls;
	const auto add_web = [&](const Dictionary &p_location, const String &p_url, const String &p_selector) {
		if (!web_urls.has(p_url)) {
			web_urls.insert(p_url);
			result.push_back(web_address_warning(p_location, p_url, p_selector));
		}
	};
	for (const StyleSheetEntry &e : sheet_entries) {
		if (!e.sheet || seen.has(e.sheet)) {
			continue;
		}
		seen.insert(e.sheet);
		for (const int index : e.sheet->top_level) {
			const CssRule &rule = e.sheet->rules[index];
			if (rule.type == CSS_RULE_IMPORT && HtmlUI::is_web_address(rule.at().name)) {
				add_web(_locate(e.sheet, MAX(0, rule.span.begin)), rule.at().name, "@import");
			}
		}
		// Pictures, cursors, sounds and fonts named by url(): every rule, those inside @media and @keyframes too.
		for (const CssRule &rule : e.sheet->rules) {
			LocalVector<Pair<String, int>> found;
			String selector;
			if (rule.type == CSS_RULE_STYLE || rule.type == CSS_RULE_FONT_FACE) {
				for (const CssDeclaration &d : rule.declarations) {
					find_web_urls(d, found);
				}
				selector = rule.type == CSS_RULE_FONT_FACE ? String("@font-face") : (rule.prelude_span.is_valid() ? e.sheet->source.substr(rule.prelude_span.begin, rule.prelude_span.end - rule.prelude_span.begin) : String());
			} else if (rule.type == CSS_RULE_KEYFRAMES) {
				for (const CssKeyframe &k : rule.at().keyframes) {
					for (const CssDeclaration &d : k.declarations) {
						find_web_urls(d, found);
					}
				}
				selector = "@keyframes " + rule.at().name;
			}
			for (const Pair<String, int> &u : found) {
				add_web(_locate(e.sheet, u.second), u.first, selector);
			}
		}
		Vector<CssWarning> warnings;
		css_lint_sheet(*e.sheet, warnings);
		for (const CssWarning &w : warnings) {
			Dictionary loc = _locate(e.sheet, w.offset >= 0 ? w.offset : 0);
			if (w.offset < 0) {
				loc["line"] = w.line;
				loc["column"] = w.column;
			}
			add_warning_dict(result, w, loc);
		}
	}
	// A <link rel="stylesheet"> to a file that is not there: no sheet was made for it, so the loop above never saw it (task 646).
	{
		static const StringName link_tag("link"), rel_attr("rel"), href_attr("href");
		const String doc_path = _document_path();
		for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
			const HtmlUI::Node &node = dom.get(n);
			if (node.type != NODE_ELEMENT || node.tag != link_tag) {
				continue;
			}
			const String *rel = dom.get_attribute(n, rel_attr);
			const String *href = dom.get_attribute(n, href_attr);
			if (!rel || !href || !(" " + rel->to_lower() + " ").contains(" stylesheet ") || href->begins_with("data:")) {
				continue;
			}
			// A web font or a framework from a CDN, as design tools write it: nothing is fetched, so say so.
			if (HtmlUI::is_web_address(*href)) {
				int line = 0, column = 0;
				source_place(n, href_attr, line, column);
				add_web(make_location(base_path, line, column), *href, "link");
				continue;
			}
			String path = *href;
			if (!path.contains("://") && !path.begins_with("/") && !doc_path.is_empty()) {
				path = doc_path.get_base_dir().path_join(path).simplify_path();
			}
			if (!gate.allows_path(path) || FileAccess::exists(path) || ResourceLoader::exists(path)) {
				continue;
			}
			int line = 0, column = 0;
			source_place(n, href_attr, line, column);
			Dictionary d = make_location(base_path, line, column);
			d["kind"] = String("missing-file");
			d["message"] = vformat("the style sheet '%s' does not exist, so the page is drawn without it. Check the href: it is relative to this page's folder.", path);
			d["property"] = String();
			d["value"] = *href;
			d["selector"] = String("link");
			d["severity"] = String("error");
			result.push_back(d);
		}
	}
	// Pictures and video a page's elements name by a web address: nothing draws them.
	{
		static const StringName type_attr("type");
		for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
			const HtmlUI::Node &node = dom.get(n);
			if (node.type != NODE_ELEMENT) {
				continue;
			}
			const String *type = dom.get_attribute(n, type_attr);
			for (const Attribute &a : node.attributes) {
				Vector<String> urls;
				HtmlUI::get_web_resource_urls(String(node.tag), String(a.name), a.value, type ? *type : String(), urls);
				for (const String &url : urls) {
					int line = 0, column = 0;
					source_place(n, a.name, line, column);
					add_web(make_location(base_path, line, column), url, String(node.tag));
				}
			}
		}
	}
	// style="" attributes.
	static const StringName style_attr("style");
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		const HtmlUI::Node &node = dom.get(n);
		if (node.type != NODE_ELEMENT) {
			continue;
		}
		dom.materialize_style_text(n);
		for (const Attribute &a : node.attributes) {
			if (a.name != style_attr || a.value.is_empty()) {
				continue;
			}
			Vector<CssWarning> warnings;
			css_lint_declaration_text(a.value, warnings);
			for (CssWarning &w : warnings) {
				w.selector = String(node.tag);
				add_warning_dict(result, w, _locate_inline(n, w.offset));
			}
			Vector<CssDeclaration> declarations;
			css_parse_declaration_list(a.value, declarations);
			LocalVector<Pair<String, int>> found;
			for (const CssDeclaration &d : declarations) {
				find_web_urls(d, found);
			}
			for (const Pair<String, int> &u : found) {
				add_web(_locate_inline(n, u.second), u.first, String(node.tag));
			}
		}
	}
	// What set_style() refused: not in a sheet or an attribute, so the loops above never saw it (task 650).
	for (const Dictionary &rejected : script_style_rejections) {
		Dictionary w = make_location(base_path, 0, 0);
		w.merge(rejected, true);
		result.push_back(w);
	}
	return result;
}

// While the game runs under the editor's debugger, each ignored declaration of the sheets is reported once as a warning that
// names its CSS file and line, so it lands in the debugger's Errors tab (`html_ui/debug/warn_unsupported_css`).
void HtmlView::_tooling_warn_css() {
#ifdef DEBUG_ENABLED
	if (!EngineDebugger::is_active() || !ProjectSettings::get_singleton() || !GLOBAL_GET("html_ui/debug/warn_unsupported_css")) {
		return;
	}
	HashSet<const CssStyleSheetData *> seen;
	for (const StyleSheetEntry &e : sheet_entries) {
		if (!e.sheet || seen.has(e.sheet)) {
			continue;
		}
		seen.insert(e.sheet);
		Vector<CssWarning> warnings;
		css_lint_sheet(*e.sheet, warnings);
		for (const CssWarning &w : warnings) {
			const Dictionary loc = _locate(e.sheet, w.offset >= 0 ? w.offset : 0);
			const String file = loc["file"];
			const int line = w.offset >= 0 ? int(loc["line"]) : w.line;
			const String key = vformat("%s:%d:%d:%s", file, line, w.column, w.message);
			if (rare.make().warned_css.has(key)) {
				continue;
			}
			rare->warned_css.insert(key);
			if (css_warnings_quiet) {
				continue;
			}
			_err_print_error("HtmlView", file.utf8().get_data(), line, w.message, false, ERR_HANDLER_WARNING);
		}
	}
#endif
}

// ---------------------------------------------------------------------------------------------------------------------
// Counters

Dictionary HtmlView::get_update_stats() const {
	Dictionary d = get_update_timings();
	const int64_t total = (int64_t)(update_timings.sheets + update_timings.style + update_timings.layout + update_timings.display_list + update_timings.paint);
	d["total"] = total;
	int elements = 0;
	for (uint32_t i = 0; i < dom.size(); i++) {
		if (dom.is_alive(i) && dom.get(i).type == NODE_ELEMENT) {
			elements++;
		}
	}
	d["elements"] = elements;
	// The slot list holds the boxes an incremental rebuild dropped until a full layout compacts it: they are not boxes.
	const int boxes = (int)(layout_tree.boxes.size() > 0 ? layout_tree.boxes.size() - 1 : 0) - (int)layout_tree.dead_boxes;
	d["boxes"] = MAX(boxes, 0);
	d["display_ops"] = (int)display_list.get_op_count();
	d["canvas_items"] = painter.count_items();
	d["recorded_items"] = painter.get_stats().created;
	d["kept_items"] = painter.get_stats().kept;
	d["restyled_elements"] = (int64_t)tooling.restyled_last;
	d["restyled_elements_total"] = (int64_t)style_engine.get_restyled_element_count();
	d["sheet_rebuilds"] = (int64_t)sheet_rebuilds;
	d["sheet_edits"] = (int64_t)sheet_edits;
	d["sheet_edit_marked"] = (int64_t)sheet_edit_marked;
	d["font_faces_kept"] = (int64_t)font_faces_kept;
	d["patched_elements_total"] = (int64_t)style_engine.get_patched_element_count();
	d["laid_out"] = tooling.laid_out_last;
	d["full_layout"] = tooling.full_layout_last;
	int relaid = 0;
	if (tooling.laid_out_last) {
		if (tooling.full_layout_last) {
			relaid = MAX(boxes, 0);
		} else {
			for (const Box &b : layout_tree.boxes) {
				relaid += b.laid_pass == layout_engine.cache_pass ? 1 : 0;
			}
		}
	}
	d["relaid_boxes"] = relaid;
	d["painted"] = tooling.painted_last;
	d["incremental_layouts"] = (int64_t)layout_tree.incremental_layouts;
	d["full_layouts"] = (int64_t)layout_tree.full_layouts;
	// Why partial layouts gave up (task 804), counted since the view was made: see HtmlUI::IncrementalBail.
	Dictionary bail_reasons;
	int64_t bails = 0;
	for (int i = HtmlUI::INCREMENTAL_BAIL_NONE + 1; i < HtmlUI::INCREMENTAL_BAIL_COUNT; i++) {
		bail_reasons[HtmlUI::incremental_bail_name((HtmlUI::IncrementalBail)i)] = (int64_t)layout_tree.incremental_bails[i];
		bails += layout_tree.incremental_bails[i];
	}
	d["incremental_bails"] = bails;
	d["incremental_bail_reasons"] = bail_reasons;
	d["region_layouts"] = (int64_t)layout_tree.region_layouts;
	d["soft_region_layouts"] = (int64_t)layout_tree.soft_region_layouts;
	d["soft_region_climbs"] = (int64_t)layout_tree.soft_region_climbs;
	d["shift_calls_total"] = (int64_t)layout_tree.shift_calls;
	d["shift_boxes_total"] = (int64_t)layout_tree.shift_boxes;
	d["blocks_laid_out_total"] = (int64_t)layout_tree.blocks_laid_out;
	d["owner_rebuilds"] = (int64_t)layout_tree.owner_rebuilds;
	d["child_rebuilds"] = (int64_t)layout_tree.child_rebuilds;
	d["text_patches"] = (int64_t)layout_tree.text_patches;
	d["reused_boxes"] = (int64_t)layout_tree.reused_boxes;
	d["boxes_built_total"] = (int64_t)layout_tree.boxes_built_total;
	d["boxes_dropped_total"] = (int64_t)layout_tree.boxes_dropped_total;
	d["white_space_skipped_total"] = (int64_t)layout_tree.white_space_skipped_total;
	d["geometry_keeps"] = (int64_t)layout_tree.geometry_keeps;
	d["child_batches"] = (int64_t)layout_tree.child_batches;
	d["box_slot_bytes"] = (int64_t)layout_tree.boxes.size() * (int64_t)sizeof(Box);
	d["dropped_box_lists"] = (int64_t)layout_tree.dropped_children.size();
	d["update_serial"] = (int64_t)tooling.update_serial;
	d["chunks_patched"] = (int64_t)paint_cache.chunks_patched;
	{
		const StyleEngine::StyleCounts counts = style_engine.count_styles(dom, style_result);
		d["style_instances"] = counts.total();
		d["style_slots"] = counts.result_slots;
		d["style_table_copies"] = counts.table_copies;
		d["style_animation_bases"] = counts.animation_bases;
		d["styled_elements"] = counts.styled_nodes;
		d["style_unique"] = counts.unique_styles;
		d["style_bytes"] = counts.total() * (int64_t)sizeof(ComputedStyle);
	}
	if (tooling.draw == DEBUG_DRAW_OVERDRAW) {
		d["overdraw_max_layers"] = tooling.overdraw.max_layers;
		d["overdraw_average_layers"] = tooling.overdraw.average_layers();
		d["overdrawn_area"] = (int64_t)tooling.overdraw.overdrawn_area;
		d["covered_area"] = (int64_t)tooling.overdraw.covered_area;
	}
	if (RenderingServer::get_singleton()) {
		d["frame_draw_calls"] = (int64_t)RenderingServer::get_singleton()->get_rendering_info(RSE::RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME);
	}
	return d;
}

void HtmlView::_tooling_after_update(uint64_t p_restyled_before, bool p_laid_out, bool p_painted) {
	if (handlers_due) {
		_check_handlers(); // (after the bindings and components of this update made their rows and instances: task 637)
	}
	tooling.update_serial++;
	tooling.restyled_last = style_engine.get_restyled_element_count() - p_restyled_before;
	tooling.laid_out_last = p_laid_out;
	tooling.full_layout_last = layout_tree.full_layouts != tooling.full_layouts_seen;
	tooling.full_layouts_seen = layout_tree.full_layouts;
	tooling.painted_last = p_painted;
	if (tooling.draw == DEBUG_DRAW_NONE && !_alive(tooling.selected) && !_alive(tooling.hover)) {
		return;
	}
	if (p_painted && tooling.draw == DEBUG_DRAW_OVERDRAW) {
		compute_overdraw(layout_tree, display_list, get_size(), tooling.cell, tooling.overdraw);
	}
	if (p_painted && tooling.draw == DEBUG_DRAW_PAINT_FLASH) {
		const CanvasPainter::Stats &st = painter.get_stats();
		if (st.full) {
			Flash f;
			f.rect = Rect2(Point2(), get_size());
			tooling.flashes.push_back(f);
		} else {
			// What an op drew again is measured in the op's own space: out through the layers (transforms, offscreen pictures) and
			// clips around it, to where it is on screen.
			Vector<Rect2> mapped;
			paint_map_to_view(display_list, st.repainted_ops, st.repainted, Rect2(Point2(), get_size()), mapped);
			for (const Rect2 &r : mapped) {
				Flash f;
				f.rect = r;
				tooling.flashes.push_back(f);
			}
		}
	}
	tooling.redraw = true;
	_rouse();
}

// ---------------------------------------------------------------------------------------------------------------------
// Debug draw and the inspector's highlight

// ---------------------------------------------------------------------------------------------------------------------
// Forced element state (the dev tools' :hov menu)

static void forced_chain(const Dom &p_dom, NodeId p_node, LocalVector<NodeId> &r_chain) {
	for (NodeId n = p_node; n != INVALID_NODE && p_dom.is_alive(n); n = p_dom.get(n).parent) {
		if (p_dom.get(n).type == NODE_ELEMENT) {
			r_chain.push_back(n);
		}
	}
}

static bool forced_has(const LocalVector<NodeId> &p_chain, NodeId p_node) {
	for (NodeId n : p_chain) {
		if (n == p_node) {
			return true;
		}
	}
	return false;
}

// Brings the held element and its ancestors to what is forced or what the pointer and the keyboard really have, so letting go
// leaves an element the pointer is on hovered.
void HtmlView::_sync_forced_state() {
	if (!_alive(tooling.forced)) {
		tooling.forced = NodeRef();
		tooling.forced_hover = tooling.forced_active = tooling.forced_focus = false;
		return;
	}
	LocalVector<NodeId> chain, real_hover, real_active, real_focus;
	forced_chain(dom, tooling.forced.id, chain);
	if (_alive(hovered)) {
		forced_chain(dom, hovered.id, real_hover);
	}
	if (_alive(active_chain)) {
		forced_chain(dom, active_chain.id, real_active);
	}
	const NodeId focus_node = _alive(focused) ? focused.id : INVALID_NODE;
	if (focus_node != INVALID_NODE) {
		forced_chain(dom, focus_node, real_focus);
	}
	for (NodeId n : chain) {
		dom.set_state(n, STATE_HOVER, tooling.forced_hover || forced_has(real_hover, n));
		dom.set_state(n, STATE_ACTIVE, tooling.forced_active || forced_has(real_active, n));
		if (n == tooling.forced.id) {
			const bool really = focus_node == n;
			dom.set_state(n, STATE_FOCUS, tooling.forced_focus || really);
			if (tooling.forced_focus) {
				dom.set_state(n, STATE_FOCUS_VISIBLE, true);
			} else if (!really) {
				dom.set_state(n, STATE_FOCUS_VISIBLE, false);
			}
		} else {
			dom.set_state(n, STATE_FOCUS_WITHIN, tooling.forced_focus || (focus_node != n && forced_has(real_focus, n)));
		}
	}
}

void HtmlView::set_forced_state(const Ref<HtmlElement> &p_element, bool p_hover, bool p_active, bool p_focus) {
	set_forced_node_state(p_element.is_valid() && p_element->is_valid() ? p_element->node : INVALID_NODE, p_hover, p_active, p_focus);
}

void HtmlView::set_forced_node_state(NodeId p_node, bool p_hover, bool p_active, bool p_focus) {
	if (_alive(tooling.forced)) {
		tooling.forced_hover = tooling.forced_active = tooling.forced_focus = false;
		_sync_forced_state(); // lets go of the old element
	}
	tooling.forced = NodeRef();
	tooling.forced_hover = tooling.forced_active = tooling.forced_focus = false;
	if (p_node != INVALID_NODE && dom.is_alive(p_node) && (p_hover || p_active || p_focus)) {
		tooling.forced = _ref(p_node);
		tooling.forced_hover = p_hover;
		tooling.forced_active = p_active;
		tooling.forced_focus = p_focus;
		_sync_forced_state();
	}
	queue_update();
}

Dictionary HtmlView::get_forced_state() const {
	Dictionary d;
	d["hover"] = tooling.forced_hover;
	d["active"] = tooling.forced_active;
	d["focus"] = tooling.forced_focus;
	d["node"] = _alive(tooling.forced) ? int64_t(tooling.forced.id) : int64_t(-1);
	return d;
}

void HtmlView::set_debug_draw(DebugDraw p_mode) {
	if (tooling.draw == p_mode) {
		return;
	}
	tooling.draw = p_mode;
	tooling.flashes.clear();
	tooling.overdraw = OverdrawResult();
	painter.set_track_repaints(p_mode == DEBUG_DRAW_PAINT_FLASH);
	if (p_mode == DEBUG_DRAW_OVERDRAW) {
		update_now();
		compute_overdraw(layout_tree, display_list, get_size(), tooling.cell, tooling.overdraw);
	}
	if (p_mode == DEBUG_DRAW_PAINT_FLASH) {
		Flash f; // Turning it on shows the whole view once, so the mode is seen to work before the first change.
		f.rect = Rect2(Point2(), get_size());
		tooling.flashes.push_back(f);
		painter.set_track_repaints(true);
	}
	tooling.redraw = true;
	_rouse();
	queue_update();
}

void HtmlView::highlight_node(NodeId p_node, bool p_hover) {
	NodeRef &ref = p_hover ? tooling.hover : tooling.selected;
	ref = (p_node != INVALID_NODE && dom.is_alive(p_node)) ? _ref(p_node) : NodeRef();
	tooling.redraw = true;
	_rouse();
	update_now();
	_tooling_draw();
}

void HtmlView::set_highlight_layer(int p_layer) {
	p_layer = CLAMP(p_layer, -1, 3);
	if (p_layer == tooling.highlight_layer) {
		return;
	}
	tooling.highlight_layer = p_layer;
	tooling.redraw = true;
	_rouse();
	_tooling_draw();
}

void HtmlView::highlight_element(const Ref<HtmlElement> &p_element, int p_layer) {
	highlight_node(p_element.is_valid() && p_element->is_valid() ? p_element->get_node() : INVALID_NODE, false);
	set_highlight_layer(p_layer);
}

void HtmlView::clear_highlight() {
	tooling.highlight_layer = -1;
	tooling.selected = NodeRef();
	tooling.hover = NodeRef();
	tooling.redraw = true;
	_rouse();
	_tooling_draw();
}

Ref<HtmlElement> HtmlView::get_element_at_point(const Vector2 &p_point) {
	update_now();
	const NodeId n = _node_at(p_point);
	return n == INVALID_NODE ? Ref<HtmlElement>() : get_element_handle(n);
}

Ref<HtmlElement> HtmlView::get_element_at(const Vector2 &p_point) {
	return get_element_at_point(p_point); // the old name, kept for the scripts and plugins that call it
}

NodeId HtmlView::get_node_at(const Vector2 &p_point) const {
	return _node_at(p_point);
}

Vector<Rect2> HtmlView::get_paint_flashes() const {
	Vector<Rect2> out;
	for (const Flash &f : tooling.flashes) {
		out.push_back(f.rect);
	}
	return out;
}

const HtmlUI::OverdrawResult &HtmlView::get_overdraw() const {
	return tooling.overdraw;
}

void HtmlView::_tooling_tick(double p_delta) {
	bool changed = tooling.redraw;
	if (!tooling.flashes.is_empty()) {
		changed = true;
		for (int i = tooling.flashes.size() - 1; i >= 0; i--) {
			tooling.flashes.write[i].age += p_delta;
			if (tooling.flashes[i].age >= FLASH_SECONDS) {
				tooling.flashes.remove_at(i);
			}
		}
	}
	// A highlighted element moves with scrolling and layout.
	if (_alive(tooling.selected) || _alive(tooling.hover)) {
		changed = true;
	}
	if (changed) {
		_tooling_draw();
	}
}

static const Color BOX_MARGIN = Color(0.976, 0.8, 0.616, 0.55);
static const Color BOX_BORDER = Color(1.0, 0.898, 0.6, 0.55);
static const Color BOX_PADDING = Color(0.576, 0.769, 0.49, 0.55);
static const Color BOX_CONTENT = Color(0.435, 0.659, 0.863, 0.55);

static void draw_ring(RenderingServer *p_rs, RID p_item, const Rect2 &p_outer, const Rect2 &p_inner, const Color &p_color) {
	if (p_outer.size.x <= 0 && p_outer.size.y <= 0) {
		return;
	}
	Rect2 inner = p_inner.intersection(p_outer);
	if (inner.size.x < 0 || inner.size.y < 0) {
		inner = Rect2(p_outer.get_center(), Size2());
	}
	p_rs->canvas_item_add_rect(p_item, Rect2(p_outer.position, Size2(p_outer.size.x, inner.position.y - p_outer.position.y)), p_color);
	p_rs->canvas_item_add_rect(p_item, Rect2(Point2(p_outer.position.x, inner.get_end().y), Size2(p_outer.size.x, p_outer.get_end().y - inner.get_end().y)), p_color);
	p_rs->canvas_item_add_rect(p_item, Rect2(Point2(p_outer.position.x, inner.position.y), Size2(inner.position.x - p_outer.position.x, inner.size.y)), p_color);
	p_rs->canvas_item_add_rect(p_item, Rect2(Point2(inner.get_end().x, inner.position.y), Size2(p_outer.get_end().x - inner.get_end().x, inner.size.y)), p_color);
}

// The element's boxes in view space as the inspector shows them: margin, border, padding and content rectangles, and the label.
bool HtmlView::get_box_model(NodeId p_node, Dictionary &r_model) const {
	NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(p_node);
	if (!it || it->value >= layout_tree.boxes.size()) {
		return false;
	}
	const Box &bx = layout_tree.boxes[it->value];
	Rect2 border = bx.border_rect;
	border.position -= _scroll_of_ancestors(it->value);
	const EdgeSizes &m = bx.margin;
	const EdgeSizes &b = bx.has_border_override ? bx.rare().border_override : bx.border;
	const EdgeSizes &p = bx.padding;
	const Rect2 margin = border.grow_individual(m.left, m.top, m.right, m.bottom);
	const Rect2 padding = border.grow_individual(-b.left, -b.top, -b.right, -b.bottom);
	Rect2 content = padding.grow_individual(-p.left, -p.top, -p.right, -p.bottom);
	content.size = content.size.max(Size2());
	r_model["border_box"] = border;
	r_model["margin_box"] = margin;
	r_model["padding_box"] = padding;
	r_model["content_box"] = content;
	Array ma, ba, pa;
	ma.push_back(m.top), ma.push_back(m.right), ma.push_back(m.bottom), ma.push_back(m.left);
	ba.push_back(b.top), ba.push_back(b.right), ba.push_back(b.bottom), ba.push_back(b.left);
	pa.push_back(p.top), pa.push_back(p.right), pa.push_back(p.bottom), pa.push_back(p.left);
	r_model["margin"] = ma; // top, right, bottom, left
	r_model["border"] = ba;
	r_model["padding"] = pa;
	return true;
}

void HtmlView::_tooling_draw() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	tooling.redraw = false;
	const bool anything = tooling.draw != DEBUG_DRAW_NONE || _alive(tooling.selected) || _alive(tooling.hover);
	if (!tooling.overlay.is_valid()) {
		if (!anything) {
			return;
		}
		tooling.overlay = rs->canvas_item_create();
		rs->canvas_item_set_parent(tooling.overlay, get_canvas_item());
		rs->canvas_item_set_z_index(tooling.overlay, RSE::CANVAS_ITEM_Z_MAX);
	}
	rs->canvas_item_clear(tooling.overlay);
	if (tooling.draw == DEBUG_DRAW_OVERDRAW) {
		for (const OverdrawRect &r : tooling.overdraw.rects) {
			rs->canvas_item_add_rect(tooling.overlay, r.rect, overdraw_color(r.layers));
		}
	}
	if (tooling.draw == DEBUG_DRAW_PAINT_FLASH) {
		for (const Flash &f : tooling.flashes) {
			Color c(1.0, 0.15, 0.1, 0.55 * (1.0 - f.age / FLASH_SECONDS));
			rs->canvas_item_add_rect(tooling.overlay, f.rect, c);
		}
	}
	for (int pass = 0; pass < 2; pass++) {
		const NodeRef &ref = pass == 0 ? tooling.hover : tooling.selected;
		if (!_alive(ref)) {
			continue;
		}
		Dictionary model;
		if (!get_box_model(ref.id, model)) {
			continue;
		}
		const Rect2 margin = model["margin_box"], border = model["border_box"], padding = model["padding_box"], content = model["content_box"];
		Color layer_colors[4] = { BOX_MARGIN, BOX_BORDER, BOX_PADDING, BOX_CONTENT };
		if (pass == 1 && tooling.highlight_layer >= 0) {
			// The layer the editor's box model diagram has the pointer on at full strength, the rest nearly gone.
			for (int i = 0; i < 4; i++) {
				layer_colors[i].a = i == tooling.highlight_layer ? 0.9f : 0.08f;
			}
		}
		draw_ring(rs, tooling.overlay, margin, border, layer_colors[0]);
		draw_ring(rs, tooling.overlay, border, padding, layer_colors[1]);
		draw_ring(rs, tooling.overlay, padding, content, layer_colors[2]);
		rs->canvas_item_add_rect(tooling.overlay, content, layer_colors[3]);
		const Color edge = Color(0.2, 0.55, 1.0, 1.0);
		rs->canvas_item_add_rect(tooling.overlay, Rect2(border.position, Size2(border.size.x, 1)), edge);
		rs->canvas_item_add_rect(tooling.overlay, Rect2(Point2(border.position.x, border.get_end().y - 1), Size2(border.size.x, 1)), edge);
		rs->canvas_item_add_rect(tooling.overlay, Rect2(border.position, Size2(1, border.size.y)), edge);
		rs->canvas_item_add_rect(tooling.overlay, Rect2(Point2(border.get_end().x - 1, border.position.y), Size2(1, border.size.y)), edge);
		// The label, as the browsers' devtools: tag#id.class and the size, above the box (below it at the top of the view).
		const HtmlUI::Node &node = dom.get(ref.id);
		String label = String(node.tag);
		if (node.id != StringName()) {
			label += "#" + String(node.id);
		}
		for (const StringName &c : node.classes) {
			label += "." + String(c);
		}
		label += vformat("  %d x %d", (int)Math::round(border.size.x), (int)Math::round(border.size.y));
		Ref<Font> font = get_theme_default_font();
		if (font.is_valid()) {
			const int size = MAX(11, get_theme_default_font_size());
			const Size2 text = font->get_string_size(label, HORIZONTAL_ALIGNMENT_LEFT, -1, size);
			Point2 at(border.position.x, border.position.y - 4.0f);
			if (at.y - text.y < 0.0f) {
				at.y = border.get_end().y + text.y + 2.0f;
			}
			rs->canvas_item_add_rect(tooling.overlay, Rect2(at + Vector2(-3, -text.y + 2), text + Vector2(6, 4)), Color(0.12, 0.17, 0.25, 0.92));
			font->draw_string(tooling.overlay, at, label, HORIZONTAL_ALIGNMENT_LEFT, -1, size, Color(1, 1, 1));
		}
	}
}

void HtmlView::_tooling_free() {
	if (tooling.overlay.is_valid() && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(tooling.overlay);
	}
	tooling.overlay = RID();
}

// ---------------------------------------------------------------------------------------------------------------------
// Editing a sheet from the inspector

String HtmlView::edit_sheet_declaration(int p_sheet_index, int p_rule_index, int p_declaration_index, const String &p_value) {
	if (p_sheet_index < 0 || p_sheet_index >= sheet_entries.size() || !sheet_entries[p_sheet_index].sheet) {
		return "This declaration does not come from a stylesheet.";
	}
	const CssStyleSheetData *sheet_data = sheet_entries[p_sheet_index].sheet;
	if (p_rule_index < 0 || p_rule_index >= sheet_data->rules.size()) {
		return "The rule is gone.";
	}
	const CssRule &rule = sheet_data->rules[p_rule_index];
	if (p_declaration_index < 0 || p_declaration_index >= rule.declarations.size()) {
		return "The declaration is gone.";
	}
	const SourceSpan &span = rule.declarations[p_declaration_index].value_span;
	if (!span.is_valid() || span.end > sheet_data->source.length()) {
		return "The declaration has no source text to edit.";
	}
	const String value = p_value.strip_edges();
	if (value.is_empty()) {
		return "A rule's declaration needs a value.";
	}
	return edit_sheet_source(p_sheet_index, sheet_data->source.substr(0, span.begin) + value + sheet_data->source.substr(span.end));
}

String HtmlView::edit_sheet_source(int p_sheet_index, const String &p_text) {
	if (p_sheet_index < 0 || p_sheet_index >= sheet_entries.size() || !sheet_entries[p_sheet_index].sheet) {
		return "This declaration does not come from a stylesheet.";
	}
	const CssStyleSheetData *sheet_data = sheet_entries[p_sheet_index].sheet;
	const String &text = p_text;
	const SheetOrigin *origin = _find_sheet_origin(sheet_data);
	if (origin && origin->style_node != INVALID_NODE && dom.is_alive(origin->style_node)) {
		// A <style> element: its text is what the sheet is made from.
		dom.set_text_content(origin->style_node, text);
		note_node_changed(origin->style_node);
		return String();
	}
	Vector<Ref<CssStyleSheet>> owners;
	for (const Ref<CssStyleSheet> &s : components.get_sheets()) {
		owners.push_back(s);
	}
	for (const Ref<CssStyleSheet> &s : stylesheets) {
		owners.push_back(s);
	}
	for (const Ref<CssStyleSheet> &s : document_sheets) {
		owners.push_back(s);
	}
	for (const Ref<CssStyleSheet> &s : string_sheets) {
		owners.push_back(s);
	}
	for (const Ref<CssStyleSheet> &s : owners) {
		if (&s->get_data() == sheet_data) {
			if (origin && !origin->file.is_empty() && origin->style_node == INVALID_NODE) {
				// A <link> file: kept across the rebuilds of the view's sheets, which read the file again.
				SheetOverride keep;
				keep.text = text;
				keep.modified = FileAccess::get_modified_time(origin->file);
				rare.make().sheet_overrides[origin->file] = keep;
			}
			s->set_source(text);
			return String();
		}
	}
	return "The stylesheet is not one this view owns.";
}

static const int SHEET_TEXT_LIMIT = 256 * 1024;

Array HtmlView::get_sheet_list() const {
	Array out;
	int style_n = 0;
	// The <style> elements count in the order the document lists them, as get_matched_declarations() numbers them.
	HashMap<const CssStyleSheetData *, int> style_index;
	for (const Ref<CssStyleSheet> &sh : document_sheets) {
		if (sh->get_path().is_empty()) {
			style_index[&sh->get_data()] = style_n++;
		}
	}
	for (int i = 0; i < sheet_entries.size(); i++) {
		const StyleSheetEntry &e = sheet_entries[i];
		if (!e.sheet || e.origin != ORIGIN_AUTHOR) {
			continue;
		}
		Dictionary d;
		d["sheet_index"] = i;
		const bool is_style = e.sheet->source_path.is_empty();
		d["kind"] = is_style ? "style" : "link";
		const SheetOrigin *origin = _find_sheet_origin(e.sheet);
		String file = origin ? origin->file : e.sheet->source_path;
		if (file.is_empty()) {
			file = base_path;
		}
		d["file"] = file;
		HashMap<const CssStyleSheetData *, int>::ConstIterator it = style_index.find(e.sheet);
		d["style_index"] = is_style && it ? it->value : -1;
		// What the page has of the sheet now (the file's text unless something edited it live), so a Styles pane can tell the page and
		// the file have drifted apart. Left out for a big sheet: the pane then cannot tell, and edits as it always did.
		if (e.sheet->source.length() <= SHEET_TEXT_LIMIT) {
			d["text"] = e.sheet->source;
		}
		out.push_back(d);
	}
	return out;
}

Array HtmlView::get_inherited_declarations(const Ref<HtmlElement> &p_element) {
	Array inherited;
	ERR_FAIL_COND_V_MSG(p_element.is_null() || !p_element->is_valid(), inherited, HTML_ELEMENT_NOT_VALID("get_inherited_declarations"));
	update_now();
	int depth = 0;
	for (NodeId a = dom.get(p_element->node).parent; a != INVALID_NODE && depth < 64; a = dom.get(a).parent, depth++) {
		if (dom.get(a).type != NODE_ELEMENT) {
			continue;
		}
		Array entries;
		for (const Variant &v : get_matched_declarations(get_element_handle(a))) {
			const Dictionary e = v;
			if (String(e.get("kind", String())) == "ua") {
				continue;
			}
			// A rule with no declaration is kept (what it holds switched off may be inherited): the pane decides from the file.
			if (!bool(e.get("rule_only", false)) && !css_property_name_is_inherited(e.get("property", String()))) {
				continue;
			}
			entries.push_back(e);
		}
		// A style attribute with nothing that inherits left in it (the one inheriting declaration switched off, say) is still listed:
		// the pane reads what is switched off from the file.
		bool inline_listed = false;
		for (const Variant &v : entries) {
			inline_listed = inline_listed || String(Dictionary(v).get("kind", String())) == "inline";
		}
		if (!inline_listed && _has_style_text(a)) {
			entries.push_back(_inline_rule_entry(a));
		}
		if (entries.is_empty()) {
			continue;
		}
		const HtmlUI::Node &an = dom.get(a);
		Dictionary section;
		section["node"] = (int64_t)a;
		section["tag"] = String(an.tag);
		section["id"] = String(an.id);
		String classes;
		for (const StringName &c : an.classes) {
			classes += (classes.is_empty() ? "" : " ") + String(c);
		}
		section["classes"] = classes;
		section["entries"] = entries;
		// Where the ancestor is in its file and what its style attribute says: the pane edits that attribute from this section.
		section["source"] = get_source_location(a);
		const String *style_attr = dom.get_attribute(a, SNAME("style"));
		section["inline_value"] = style_attr ? *style_attr : String();
		inherited.push_back(section);
	}
	return inherited;
}

Dictionary HtmlView::get_computed_styles(const Ref<HtmlElement> &p_element) {
	Dictionary computed;
	ERR_FAIL_COND_V_MSG(p_element.is_null() || !p_element->is_valid(), computed, HTML_ELEMENT_NOT_VALID("get_computed_styles"));
	update_now();
	const ComputedStyle *style = style_result.get(dom, p_element->node);
	ComputedStyle *owned = nullptr;
	if (!style) {
		owned = memnew(ComputedStyle);
		if (style_engine.compute_on_demand(dom, style_result, p_element->node, *owned)) {
			style = owned;
		} else {
			memdelete(owned);
			return computed;
		}
	}
	for (const StringName &prop : css_get_supported_properties()) {
		const String value = StyleEngine::get_property_value_text(*style, prop);
		if (!value.is_empty()) {
			computed[String(prop)] = value;
		}
	}
	if (owned) {
		memdelete(owned);
	}
	return computed;
}

PackedStringArray HtmlView::get_default_computed_properties(const Ref<HtmlElement> &p_element) {
	PackedStringArray defaults;
	ERR_FAIL_COND_V_MSG(p_element.is_null() || !p_element->is_valid(), defaults, HTML_ELEMENT_NOT_VALID("get_default_computed_properties"));
	update_now();
	// What each property serialises to on a style nothing has touched: the initial value.
	static HashMap<StringName, String> initial;
	if (initial.is_empty()) {
		const ComputedStyle blank;
		for (const StringName &prop : css_get_supported_properties()) {
			const CssProp p = css_property_from_name(StringName(String(prop).to_lower()));
			if (p != CSS_PROP_INVALID) {
				initial[prop] = css_serialize_property(p, blank);
			}
		}
	}
	const ComputedStyle *style = style_result.get(dom, p_element->node);
	ComputedStyle *owned = nullptr;
	if (!style) {
		owned = memnew(ComputedStyle);
		if (style_engine.compute_on_demand(dom, style_result, p_element->node, *owned)) {
			style = owned;
		} else {
			memdelete(owned);
			return defaults;
		}
	}
	for (const StringName &prop : css_get_supported_properties()) {
		HashMap<StringName, String>::Iterator it = initial.find(prop);
		if (it && it->value == StyleEngine::get_property_value_text(*style, prop)) {
			defaults.push_back(String(prop));
		}
	}
	if (owned) {
		memdelete(owned);
	}
	return defaults;
}
