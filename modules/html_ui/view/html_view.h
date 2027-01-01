/**************************************************************************/
/*  html_view.h                                                           */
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

#pragma once

#include "../dom/html_limits.h"
#include "../layout/layout_tree.h"
#include "../paint/canvas_painter.h"
#include "../paint/display_list.h"
#include "../paint/display_list_builder.h"
#include "../paint/element_draw.h"
#include "../paint/image_decode.h"
#include "../paint/paint_debug.h"
#include "../style/style_engine.h"
#include "../style/stylesheet_variables.h"
#include "css_style_sheet.h"
#include "form_controls.h"
#include "html_accessibility.h"
#include "html_animation.h" // Web Animations
#include "html_binding.h" // binding
#include "html_component.h" // components
#include "html_console.h" // the console: what went wrong in an event handler
#include "html_css.h" // CSS properties as Object properties
#include "html_document.h"
#include "html_element.h"
#include "html_event.h"
#include "html_font_display.h" // font-display
#include "html_input_glyphs.h"
#include "html_localization.h" // localisation
#include "html_media.h" // <canvas>, <video>, <iframe>
#include "html_sound_theme.h" // UI sounds
#include "html_view_devtools.h" // ListenerInfo, BindingInfo, PointerReport
#include "html_view_find.h" // find in page
#include "html_view_interaction.h" // drag and drop, pointers, gestures
#include "html_view_scroll.h" // scroll snapping, smooth scrolling, scrollbars
#include "html_view_scroll_keep.h" // scroll anchoring and following the end of a container
#include "html_view_text_fx.h" // the typewriter and text effects
#include "html_view_tooltip.h" // the title attribute's tooltip
#include "html_view_touch_selection.h" // selecting page text by touch
#include "html_view_transition.h" // view transitions
#include "html_view_widgets.h" // tabs, splitters and menus
#include "video_controls.h" // the control bar of <video controls>

#include "core/math/expression.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/variant/typed_array.h"
#include "scene/gui/control.h"
#include "scene/resources/font.h"

#include "modules/html_ui/view/html_deprecation.h"

// The Godot-facing node: owns one Dom, StyleEngine, StyleResult, LayoutTree and DisplayList, runs them in stages
// (style -> layout -> display list -> canvas items) once per frame when something is dirty, and turns Godot input into DOM
// events. See modules/html_ui/DESIGN.md.
namespace HtmlUI {
class ElementMotions;
class Inspector;
} //namespace HtmlUI

class HtmlView : public Control {
	GDCLASS(HtmlView, Control);

public:
	enum Direction {
		DIR_UP,
		DIR_DOWN,
		DIR_LEFT,
		DIR_RIGHT,
	};

	// Whether scrollbars take room beside the content (classic) or float over it (overlay). Auto asks the project setting
	// html_ui/scrollbars/style. Styling a scrollbar with ::-webkit-scrollbar makes it take room whichever this is.
	enum ScrollbarStyle {
		SCROLLBAR_STYLE_AUTO,
		SCROLLBAR_STYLE_OVERLAY,
		SCROLLBAR_STYLE_CLASSIC,
	};

	// Which key presses show the :focus-visible ring of what has the focus already (focus moved by a key shows it either way).
	enum FocusVisibleKeys {
		FOCUS_VISIBLE_KEYS_ANY, // Chrome's rule: any key not held with Ctrl, Alt or Meta
		FOCUS_VISIBLE_KEYS_NAVIGATION, // only Tab, the arrows, Enter, Escape, Home and End: a game's other keys leave it alone
	};

	// How a scripted scroll moves: instantly, with an animation, or as the container's scroll-behavior says.
	enum ScrollBehavior {
		SCROLL_BEHAVIOR_AUTO,
		SCROLL_BEHAVIOR_INSTANT,
		SCROLL_BEHAVIOR_SMOOTH,
	};

	// Which glyphs draw text (paint/text_rendering.h). The values are those of the `-godot-text-rendering` keywords.
	enum TextRendering {
		TEXT_RENDERING_AUTO, // MSDF for text that is scaled, rotated, animated in size or very large; hinted bitmap glyphs otherwise
		TEXT_RENDERING_BITMAP, // always the text server's bitmap glyphs at the size they are drawn
		TEXT_RENDERING_MSDF, // always multichannel signed distance field glyphs
	};

	// Tooling (view/html_view_tooling.cpp): a view can tint what it paints to show stacking or what was drawn again.
	enum DebugDraw {
		DEBUG_DRAW_NONE,
		DEBUG_DRAW_OVERDRAW, // every painted cell tinted by how many layers cover it (1 blue, 2 green, 3 yellow, 4 orange, 5 and more red)
		DEBUG_DRAW_PAINT_FLASH, // the regions recorded again by an update flash red and fade out
	};

	// Accessibility preferences (view/html_view_accessibility.cpp). Auto asks the project settings under
	// html_ui/accessibility/, and those the operating system.
	enum ColorScheme {
		COLOR_SCHEME_AUTO,
		COLOR_SCHEME_LIGHT,
		COLOR_SCHEME_DARK,
	};
	enum MotionPreference {
		MOTION_AUTO,
		MOTION_NO_PREFERENCE,
		MOTION_REDUCE,
	};
	// Whether the incidental UI sounds (hover, focus, drag, drop, change) play; press, open, close and error always do (view/html_view_sound.cpp).
	enum SoundPreference {
		SOUND_AUTO,
		SOUND_NORMAL,
		SOUND_REDUCED,
	};
	enum ContrastPreference {
		CONTRAST_AUTO,
		CONTRAST_NO_PREFERENCE,
		CONTRAST_MORE,
		CONTRAST_LESS,
	};
	enum ForcedColors {
		FORCED_COLORS_AUTO,
		FORCED_COLORS_NONE,
		FORCED_COLORS_ACTIVE,
	};
	enum ColorVision {
		COLOR_VISION_NONE,
		COLOR_VISION_PROTANOPIA,
		COLOR_VISION_DEUTERANOPIA,
		COLOR_VISION_TRITANOPIA,
		COLOR_VISION_ACHROMATOPSIA,
	};

	struct NodeRef {
		HtmlUI::NodeId id = HtmlUI::INVALID_NODE;
		uint32_t generation = 0;
	};

private:
	friend class HtmlElement;
	friend class HtmlEvent;
	friend class HtmlUI::FormControls; // forms: native form controls
	friend class HtmlUI::VideoControls; // view/video_controls.cpp
	friend class HtmlUI::DragDrop; // view/html_view_drag.cpp
	friend class HtmlUI::Pointers; // view/html_view_pointer.cpp, html_view_gestures.cpp
	friend class HtmlUI::ScrollController; // view/html_view_scroll.cpp
	friend class HtmlUI::ViewScrollbars;
	friend class HtmlUI::ViewTimelines;
	friend class HtmlUI::ViewBindings; // binding: data binding reads the form and component state
	friend class HtmlUI::Inspector; // tooling: the remote inspector
	friend class HtmlUI::Accessibility; // accessibility: view/html_accessibility.cpp
	friend class HtmlUI::AccessibilityBuilder;
	friend class HtmlUI::ViewLocalization; // localisation: lang and dir of the root, a locale change
	friend class HtmlUI::Tooltips; // view/html_view_tooltip.cpp
	friend class HtmlUI::TouchSelection; // view/html_view_touch_selection.cpp
	friend class HtmlUI::Widgets; // view/html_view_widgets.cpp
	friend class HtmlUI::TextFx; // view/html_view_text_fx.cpp
	friend class HtmlUI::MediaHost; // view/html_media.cpp
	friend class HtmlUI::ElementMotions; // view/html_motion.cpp
	friend class HtmlUI::ViewTransitions; // view/html_view_transition.cpp
	friend class HtmlViewTransition;
	friend class HtmlAnimation; // view/html_animation.cpp
	friend class HtmlCss; // view/html_css.cpp

	struct Listener {
		StringName type;
		Callable callable;
		bool capture = false;
	};

	// An `on:<type>="method"` binding, resolved once and cached per element and type.
	struct OnHandler {
		String method; // The attribute value this was resolved from.
		Callable callable; // Invalid when the method was not found (warned once).
		ObjectID object;
		StringName method_name; // `_on_level(3)` -> `_on_level`
		// `gm` in `gm.LoadScene(...)`, `%Menu`, `get_tree()`, `items`: the method is called on what this evaluates to, read again for
		// every event (an autoload's node or the model can be replaced). Empty: the method is looked for on the usual targets.
		String receiver;
		Vector<Variant> literal_args; // ... and 3
		// binding: an argument that is not a literal is an expression, read from the row and model when the event fires
		// (`select(item.id)`, `remove($index)`). Parallel to literal_args; empty for a literal. A bare word that does not
		// evaluate is passed as the text it is, as before expressions existed.
		Vector<String> arg_expressions;
		StringName attribute; // `on:click`, for messages
		bool via_model = false; // the method was found on a model (no script of the view's had it): looked for again each time, as models are set later
		mutable bool warned = false; // The engine's own warning is printed once; the console says it every time.
		bool target_freed = false; // The object the method was found on has been freed since (the console says so).
		// What a call works out that is the same for every event (task 721). None of it is part of what the handler is.
		mutable Ref<Expression> receiver_rest; // `%Name.rest`: `rest` parsed once
		mutable bool receiver_rest_busy = false; // it is running (a handler that fires the same handler): that one parses its own
		mutable ObjectID shape_object; // the receiver object `shape_pass_event` was worked out for,
		mutable const void *shape_script = nullptr; // its script instance,
		mutable int shape_argc = -1; // the argument count the method had,
		mutable int shape_literals = -1; // and the arguments written in the attribute
		mutable bool shape_pass_event = false; // whether the event goes after them
	};

	// ---- Properties ----
	Ref<HtmlDocument> document;
	Vector<Ref<CssStyleSheet>> stylesheets;
	String component_scope; // see set_component_scope
	// The document is a mod's own page (HtmlMod::load_page), and whether that mod is confined. Any other load clears them: the
	// "next" pair is what the load under way takes.
	String mod_page;
	String mod_page_next;
	bool mod_page_confined = false;
	bool mod_page_next_confined = false;
	bool user_agent_stylesheet = true;
	bool focus_on_click = true;
	FocusVisibleKeys focus_visible_keys = FOCUS_VISIBLE_KEYS_ANY;
	bool script_handlers_enabled = true;
	String base_path;

	// ---- The pipeline ----
	HtmlUI::Dom dom;
	HtmlUI::StyleEngine style_engine;
	HtmlUI::StyleResult style_result;
	HtmlUI::LayoutEngine layout_engine;
	HtmlUI::LayoutTree layout_tree;
	// The scratch engine and tree that measure the page's minimum size when the main layout cannot answer (a page with other flows, a height that
	// follows the view's): made by the first such measurement (a page that never needs one carries a pointer, not 1.4 KB and a second tree).
	struct Measure {
		HtmlUI::LayoutEngine engine;
		HtmlUI::LayoutTree tree;
	};
	Measure *measure = nullptr;
	Measure &_measure();
	HtmlUI::DisplayList display_list;
	HtmlUI::CullCache cull_cache; // what the display list's culling worked out; reused by an update that only scrolled (display_list_builder.h)
	HtmlUI::PaintCache paint_cache; // the last display list and what each small box of it was made from, for the next build (display_list_builder.h)
	bool suppress_navigation_transition = false; // a hot reload of the page that is shown is not a navigation
	uint64_t display_list_serial = 0; // counts the display lists built (a view transition re-records its live new images when it moves)
	HtmlUI::CanvasPainter painter;
	HtmlUI::FormControls forms; // forms: view/form_controls.cpp
	HtmlUI::VideoControls video_controls; // view/video_controls.cpp: the control bar of <video controls>
	HtmlUI::ViewComponents components; // components: view/html_component.cpp
	HtmlUI::Pointers pointers; // pointer events, capture, gestures: view/html_view_pointer.cpp, html_view_gestures.cpp
	HtmlUI::ViewTimelines timelines; // scroll-driven animations
	bool timelines_dirty = false; // a scroll position or the layout moved: animations on scroll and view timelines apply again
	HtmlUI::ViewScrollbars scrollbar_support; // the room and the look of scrollbars: view/html_view_scroll.cpp
	HtmlUI::ScrollController scroller; // smooth scrolling, snapping, scrollend, scrollbar dragging: view/html_view_scroll.cpp
	float drag_ghost_opacity = 0.7f;
	double drag_glide = 0.0; // seconds
	float drag_weight = 0.0f;
	float drag_pull = 0.0f;
	HtmlUI::ViewBindings bindings; // binding: view/html_binding.cpp
	HtmlUI::ViewLocalization localization; // localisation: view/html_localization.cpp
	HtmlUI::Tooltips tooltips; // the tooltip of a title attribute: view/html_view_tooltip.cpp
	bool title_tooltips = true;
	bool popups_leave_view = true; // a popup of the top layer (a picker, a menu, a tooltip, an anchored popover) may be drawn past the view (view/html_view_popup_layer.cpp, task 632)
	bool clip_released_for_layer = false; // the view's own clip is off because the page is clipped by the paint while such a popup is open
	bool touch_text_selection = false; // a long press on page text selects it (project setting html_ui/gestures/touch_text_selection)
	bool mouse_text_selection = false; // dragging the mouse over page text selects it (project setting html_ui/gestures/mouse_text_selection)
	double tooltip_delay = 0.5; // seconds the pointer rests on an element with a title before it shows
	HtmlUI::ViewTransitions view_transitions; // view/html_view_transition.cpp
	bool report_text_overflow = false;
	uint64_t overflow_version = UINT64_MAX;
	String overflow_names;
	RID overflow_item;
	void _refresh_overflow_report();
	void _clear_overflow_overlay();

	// ---- Limits and sandbox (view/html_view_limits.cpp; DESIGN.md "Limits and sandbox") ----
	HtmlUI::Limits limits;
	HtmlUI::ResourceGate gate;
	Vector<Ref<CssStyleSheet>> import_sheets; // what @import rules loaded, in cascade order (kept alive and watched)
	bool update_suspended = false; // an update ran over its time budget: nothing runs until the page, a sheet or the size changes
	uint64_t suspended_version = 0;
	Size2 suspended_size;
	bool warned_budget = false;
	bool handlers_due = false; // the on:* handlers are looked for at the end of the next update (task 637): a page loaded, a model or a scene owner that came
	void _limits_changed();
	bool _sandbox_call_listed(Object *p_object, const StringName &p_method) const;
	bool _sandbox_object_listed(Object *p_object) const;
	bool _sandbox_object_arg_ok(const Variant &p_value, int p_depth, String &r_what) const;
	void _suspend_update(const char *p_stage);
	bool _update_blocked(bool p_force);
	void _add_sheet_entry(const Ref<CssStyleSheet> &p_sheet, int &r_order, int p_import_depth, bool p_in_layer, const String &p_layer, Vector<String> &r_import_stack, const Vector<const HtmlUI::CssRule *> &p_import_rules = Vector<const HtmlUI::CssRule *>());
	String _resolve_sheet_path(const String &p_href, const String &p_from_path) const;
	// A style sheet file the page names (<link>, @import): ResourceLoader's for a page the game wrote, the plain text of a .css file
	// for a sandboxed one. Null when it cannot be loaded.
	Ref<CssStyleSheet> _load_sheet_file(const String &p_path);
	static void _bind_limits_methods();

	// ---- Test support (view/html_view_test_support.cpp; HtmlUITester) ----
	bool manual_clock = false; // the view does not advance itself: the caller does, with process_frame_for_test()
	static void _bind_test_methods();

	// Bumped whenever the DOM is replaced, so handles to the old one go invalid even when node ids repeat.
	uint32_t epoch = 1;

	Vector<Ref<CssStyleSheet>> string_sheets; // add_stylesheet_string()
	Vector<Ref<CssStyleSheet>> mod_page_sheets; // Of string_sheets: a mod page's own, gone at the next load.
	Vector<Ref<CssStyleSheet>> sandbox_sheets; // Of string_sheets: a confined mod's, gone when the sandbox is turned off.
	void _drop_sheets(Vector<Ref<CssStyleSheet>> &p_sheets);
	Vector<Ref<CssStyleSheet>> document_sheets; // <link> and <style>, document order
	Vector<HtmlUI::StyleSheetEntry> sheet_entries;
	// The sheets must be handed to the style engine again before the next update. Any assignment (`sheets_dirty = true`) asks for the
	// whole job: collect the document's sheets, make the entries, restyle every element. note_edit() asks for less, and only when
	// nothing asked for the whole job: a sheet's text changed, or a value of the theme did (task 688; _update_sheets_incrementally()).
	struct SheetsDirty {
		bool dirty = true;
		bool edits_only = false;
		bool collected = false; // load_html_string() has just collected the document's sheets: the first update takes them as they are (task 625)
		uint32_t changes = 0; // how often the page's <style> and <link> elements, or their text, have changed (task 925)
		SheetsDirty &operator=(bool p_dirty) {
			dirty = p_dirty;
			edits_only = false;
			collected = false;
			return *this;
		}
		operator bool() const { return dirty; }
		void note_removed() { // a <style> or <link> left the page: the whole job
			*this = true;
			changes++;
		}
		void note_edit() {
			changes++;
			if (!dirty) {
				dirty = true;
				edits_only = true;
			}
		}
	};
	SheetsDirty sheets_dirty;
	uint32_t sheet_rebuilds = 0; // how often the sheets were collected and handed to the style engine again (a restyle of the whole page follows each)
	uint32_t sheet_edits = 0; // how often an edit of a sheet or a theme value was taken without that: only the elements the changed rules reach restyled
	uint32_t sheet_edit_marked = 0; // the elements the last of those marked for a restyle
	uint32_t font_faces_kept = 0; // how often the sheets were handed over again and the faces they declare were the ones registered

	bool style_full = true;
	bool layout_forced = true;
	bool images_read_viewport = false; // a layout chose an image source with the viewport's size (srcset sizes, <source media>): a resize lays out in full
	void _layout_main(const Size2 &p_size);
	bool picture_in_picture_enabled = false;
	bool paint_forced = true;
	// The display list is built again (it takes the changes of what the typewriter, text effects, find and a touch selection show), but the
	// cache of the last list stays: they name what changed themselves (task 622). paint_forced is for what the cache cannot see.
	bool paint_soft = false;
	LocalVector<HtmlUI::BoxId> scrolled_boxes; // scroll containers whose scroll offset or scrollbar visual changed since the last build
	void _mark_scrolled_box(HtmlUI::BoxId p_box) {
		if (unlikely(rare.is_made() && !rare->virtual_lists.is_empty() && p_box < layout_tree.boxes.size())) {
			bindings.virtual_scrolled(*this, layout_tree.boxes[p_box].node); // a bind:virtual list builds the rows the new offset shows
		}
		if (p_box != HtmlUI::INVALID_BOX && !scrolled_boxes.has(p_box)) {
			scrolled_boxes.push_back(p_box);
		}
	}
	HtmlUI::FindState find; // find in page
	void _find_rebuild(bool p_keep_current); // the matches again, from the page as it is now; sets the highlights (the view repaints them)
	void _find_set_highlights();
	int _find_go(int p_index); // makes a match current: revealed, scrolled to, highlighted
	bool _find_reveal(int p_index); // opens what hides the match's text (beforematch, <details>, content-visibility: auto); true when something changed
	// HtmlElement.set_shader_parameter: uniforms of an element's -godot-material set from script; they win over the CSS ones.
	HashMap<HtmlUI::NodeId, HtmlUI::ScriptShaderParams> script_shader_params;
	// HtmlElement.on_draw: what a script draws inside an element (paint/element_draw.h), by element. An entry whose element is gone is not drawn.
	HashMap<HtmlUI::NodeId, Ref<HtmlElementDraw>> element_draws;
	bool update_queued = false;
	bool queued_by_dom_only = false; // everything that queued the pending update was a write to the DOM (note_node_changed())
	bool updating = false;
	struct UpdateTimings {
		uint64_t sheets = 0, style = 0, layout = 0, display_list = 0, paint = 0; // Microseconds, of the last _update().
	} update_timings;
	uint64_t update_serial = 0; // Counts the updates that did work, so a profiler knows whether get_update_timings() is new.
	bool animating = false;
	uint64_t press_settled_version = UINT64_MAX; // Dom::get_version() when the last mouse press had done: see _mouse_button()
	bool tap_mouse = false; // _mouse_button() is running for the press and release a tap stands for (Pointers::_tap_as_mouse): no scrollbar
	double anim_time = 0.0;
	String _animation_easing(HtmlUI::NodeId p_node, const StringName &p_name);
	double animation_time_scale = 1.0; // the animations' clock runs this much faster than the frames (DevTools' Animations panel slows it)
	uint64_t seen_version = UINT64_MAX;
	bool min_size_requested = false;
	bool pool_measure_due = false; // a pooled view's first get_minimum_size() measures the page again, as a new view's does (html_view_pool.cpp)
	// The size the view is about to get, while get_minimum_size() asks for the first measurement from inside set_size() (the Control still
	// has its old size then): the page is styled for it, so a page that reads the viewport (vh, vw, @media) is styled once, not at 0 x 0 and
	// again at the real size (task 575).
	bool measure_size_given = false;
	String localization_seen; // the signature the page was last translated under, while it has not entered a tree (empty: it was not)
	bool first_enter_translation = false; // the view just entered a tree for the first time: its translation notification is not news
	bool entered_tree_once = false; // (a view that was styled before it first entered a tree does not style again for entering it)
	Size2 measure_size;
	Size2 min_size_cache;
	uint32_t min_size_derived = 0;
	HtmlUI::MediaEnvironment last_env;
	bool env_valid = false;
	// The display server's answers (colour scheme, scale, reduced motion) are kept once for every view (HtmlUI::SystemEnvironment).
	// What this view last read of the scale, for _raster_scale(); the serial of the answers it has seen.
	mutable float system_scale = 1.0f;
	mutable uint32_t system_env_serial = 0;
	// The env() variables of the last update and what they were made from: the display's answers come from HtmlUI::SystemEnvironment
	// (the serial says when they moved), so an update that changed none of the inputs reuses the map (building it was 0.25 ms of
	// every update, task 219).
	struct EnvVarsCache {
		uint64_t serial = 0; // counts the times `vars` was made
		bool valid = false;
		uint32_t system_serial = 0;
		uint32_t overrides_serial = 0;
		Rect2 on_screen;
		Size2 size;
		float scale = 1.0f;
		bool embedded = false;
		int keyboard = 0;
		HashMap<StringName, String> vars;
	};
	mutable EnvVarsCache env_vars_cache;
	uint32_t env_overrides_serial = 0;
	bool gamepad_connected = false;
	Size2 laid_out_size = Size2(-1, -1);

	// ---- Scrolling ----
	HashMap<HtmlUI::NodeId, Vector2> scroll_positions;
	ScrollbarStyle scrollbar_style = SCROLLBAR_STYLE_AUTO;
	Vector2 document_scroll;
	struct TouchScroll {
		bool active = false;
		int index = -1;
		HtmlUI::BoxId box = HtmlUI::INVALID_BOX;
		// The container is chosen by the finger's first movement past the slop, as browsers do: one at its end in that direction
		// hands the scroll to the one outside it, but a container at its right end still takes a finger moving it back left.
		bool choose = false;
		NodeRef node;
		Vector2 velocity; // px per second
		uint8_t allowed = 0; // the axes touch-action let the last movement scroll (ComputedStyle::TOUCH_PAN_*): the fling keeps to them
		bool inertia = false;
		// The finger's last positions and times (Pointers::now()): the fling takes the speed over the last FLING_WINDOW
		// seconds, as browsers do, not the last drag event's, which on a phone is often near zero as the finger lifts.
		static constexpr int SAMPLES = 8;
		Vector2 sample_pos[SAMPLES];
		double sample_time[SAMPLES] = {};
		int sample_count = 0;
		int sample_next = 0;
		void add_sample(const Vector2 &p_pos, double p_time) {
			sample_pos[sample_next] = p_pos;
			sample_time[sample_next] = p_time;
			sample_next = (sample_next + 1) % SAMPLES;
			sample_count = MIN(sample_count + 1, SAMPLES);
		}
		Vector2 release_velocity(const Vector2 &p_pos, double p_time, const Vector2 &p_fallback) const;
	};

	// ---- Elements handed to scripts ----
	HashMap<HtmlUI::NodeId, HtmlElement *> handles;
	// Elements a script holds outside the page (made by create_element(), or taken out by HtmlElement.remove()), by node and generation.
	// Such a subtree is destroyed, deferred, once no handle names a node of it.
	HashMap<HtmlUI::NodeId, uint32_t> detached;
	bool detached_sweep_queued = false;
	// ---- Web Animations (view/html_animation.cpp): the handles scripts hold, by the engine's animation id (rare->animation_handles) ----
	bool anim_dirty = false; // an animation changed since the style last showed it: reading a computed style applies it first
	TypedArray<HtmlAnimation> _wrap_animations(const Vector<HtmlUI::AnimationHandle> &p_handles);
	void _deliver_animation_event(const HtmlUI::StyleEvent &p_event);

	// ---- Events ----
	HashMap<HtmlUI::NodeId, Vector<Listener>> listeners;
	HashMap<StringName, int> listener_counts; // how many of `listeners` there are for each event type (kept by add_listener(), remove_listener() and the node and view clean-ups)
	// The names an event type is looked up by: the type and its `on:<type>` attribute, made once instead of at every dispatch.
	struct EventNames {
		StringName type;
		StringName on_attr; // lower case, as Dom stores attribute names
	};
	HashMap<StringName, EventNames> event_names;
	uint32_t mouse_events_made = 0;
	LocalVector<HtmlUI::NodeId> hover_old_chain, hover_new_chain; // _set_hover()'s ancestor chains, kept to be reused
	bool hover_chains_busy = false;
	mutable uint32_t events_made = 0; // every HtmlEvent built (_new_event), whatever the path
	const EventNames &_event_names(const StringName &p_type);
	void _drop_listeners(HtmlUI::NodeId p_node); // the node is gone: its listeners with it
	bool _event_wanted(const StringName &p_type); // whether anything could see an event of this type: a listener, an on: attribute, a connection to html_event
	HashMap<HtmlUI::NodeId, HashMap<StringName, OnHandler>> on_handlers;
	HtmlUI::HtmlConsole console; // view/html_view_console.cpp

	NodeRef hovered;
	NodeRef focused;
	NodeRef remembered_focus; // restored when the Godot control regains focus
	NodeRef pressed_target[3];
	NodeRef active_chain;
	Vector2 last_mouse_pos;
	bool pointer_inside = false; // the mouse is over the view (a shader's html_pointer reads it; task 291)
	HashSet<ObjectID> hidden_children; // child Controls this view hid because no <godot-slot> names them
	bool slots_checked = false;
	bool slots_dirty = false; // a child Control came, went or was renamed: re-place the slots even if layout stays as it is
	bool keyboard_modality = false;
	// The bottom strip of the view that the virtual keyboard covers, in view pixels (view/form_controls.cpp). The document's
	// scroll range ends that much higher up the page's own end, so a field at the very bottom can still be scrolled clear.
	float vk_inset = 0.0f;
	bool mouse_passthrough_empty = true;
	bool content_minimum_size = true;
	TextRendering text_rendering = TEXT_RENDERING_AUTO;
	float msdf_min_size = 64.0f;
	bool autofocus_pending = false;
	String pending_fragment; // a #fragment in the base path of the document being loaded: navigated to once it is laid out
	bool has_pending_fragment = false;
	bool fonts_dirty = true;
	uint64_t font_faces_signature = 0; // what the @font-face rules said when the faces were last registered (_font_faces_signature()); 0: never
	uint64_t _font_faces_signature();
	uint64_t face_list = 0; // the faces this view registered (HtmlUI::FontResolver::get_face_list()); 0 before it has
	void _note_face_list(uint64_t p_list); // (the resolver keeps what it resolved against a list some view holds)
	void _use_font_faces(); // the list in force is the last view's: this view's faces are put back before it lays out or draws
	uint32_t font_release_seen = HtmlUI::FontResolver::get_release_serial(); // see _tick_fonts()
	bool _tick_fonts(double p_delta);
	HtmlUI::FontDisplay font_display; // font-display: view/html_font_display.cpp
	// Pictures decode off the main thread (paint/image_decode.h): the update that is not a forced one opens an asynchronous decode scope,
	// collects the cache keys it found pending in image_waits, and _images_poll() (each frame) takes the arrivals of those keys.
	bool async_image_decode = true;
	HashSet<String> image_waits;
	uint64_t image_serial_seen = 0;
	uint64_t image_changed_seen = HtmlUI::ImageDecode::invalidation_serial(); // the pictures dropped from the cache since (reload_image(), a file that changed)
	void _images_poll(bool p_wait, uint64_t p_now_usec = 0); // p_now_usec: the clock, when the caller has just read it
	void _images_arrived(const Vector<String> &p_keys, bool p_all = false);

public:
	// The name and code of the colour vision filter's shader, for the export baker (task 1207).
	static void get_color_vision_shader_codes(Vector<Pair<String, String>> &r_codes);
	static uint64_t get_image_key_builds_for_test(); // cache keys built while marking what an arrived picture is used by
private:
	HashSet<ObjectID> warned_children;
	void _register_font_faces();
	void _fonts_arrived(const Vector<String> &p_families);
	// The elements whose style read a font's own measures (ch, ex, cap, ic, lh lengths) and that are set in one of these families (all of them
	// when p_all) are marked for a restyle, and what the engine shares between elements is let go of. True when any was marked (task 736).
	bool _restyle_font_readers(const Vector<String> &p_families, bool p_all);
	void _apply_autofocus();
	bool last_press_double = false;
	String focus_value; // an input's value when it got focus: `change` fires on blur if it differs

	// ---- Accessibility ----
	// Made when a screen reader asks (_a11y_frame) or a script reads the tree: a view nobody reads aloud carries a pointer, not the tree, its
	// lookup tables and the record of what was sent. Until it is made nothing needs telling: the first build is from scratch anyway.
	HtmlUI::LazyBox<HtmlUI::Accessibility> a11y_box;
	HtmlUI::Accessibility &a11y_made() {
		HtmlUI::Accessibility &a = a11y_box.make();
		a.set_view(this);
		return a;
	}
	void a11y_mark_dirty() {
		if (a11y_box.is_made()) {
			a11y_box->mark_dirty();
		}
	}
	ColorScheme color_scheme = COLOR_SCHEME_AUTO;
	MotionPreference reduced_motion = MOTION_AUTO;
	ContrastPreference contrast = CONTRAST_AUTO;
	ForcedColors forced_colors = FORCED_COLORS_AUTO;
	float text_scale = 1.0f;
	float min_font_size = 0.0f;
	// <canvas>, <video>, <iframe> (view/html_media.cpp): what they show, and how many frames deep this view is (an <iframe>'s document is
	// an HtmlView with iframe_depth one more than the page that holds it).
	HtmlUI::MediaHost media{ this };
	int iframe_depth = 0;
	float raster_scale = 1.0f; // device pixels per CSS px SVG was last rasterised for
	float raster_scale_override = 0.0f;
	// p_to_screen: the view's transform to the window's pixels, when the caller has it already.
	float _raster_scale(const Transform2D *p_to_screen = nullptr) const;
	// env() (view/html_view_env.cpp): the variables a game sets itself (rare->env_overrides), over the ones the display server gives.
	void _fill_env_vars(HtmlUI::MediaEnvironment &r_env, Window *p_window, const Transform2D &p_to_screen) const;
	ColorVision color_vision = COLOR_VISION_NONE;
	bool color_vision_correction = false;
	Ref<ShaderMaterial> color_vision_material;
	class ColorRect *color_vision_rect = nullptr;
	struct ProjectAccessibility { // html_ui/accessibility/* as last read
		int color_scheme = 0, reduced_motion = 0, reduced_sound = 0, contrast = 0, forced_colors = 0, color_vision = 0;
		float text_scale = 1.0f, min_font_size = 0.0f;
		bool color_vision_correction = false;
	} project_a11y;
	void _refresh_accessibility_settings();
	void _apply_accessibility_environment(HtmlUI::MediaEnvironment &r_env, const String &p_theme_variant) const;
	void _update_color_vision();
	void _sync_canvas_item_state(); // the view's light mask and material (its own, or its parent's with use_parent_material) reach the painter's items
	void _a11y_frame();
	void _a11y_notification_update();
	static void _bind_accessibility_methods();
	// ---- UI sounds (view/html_view_sound.cpp) ----
	typedef HtmlUI::ComputedStyle::SoundEvent SoundEvent;
	Ref<HtmlSoundTheme> sound_theme;
	StringName sound_bus;
	bool sounds_enabled = true;
	bool typewriter_accept = true;
	SoundPreference reduced_sound = SOUND_AUTO;
	struct UiSoundState {
		// The view's own clock, in seconds of the time its frames were given (`_frame`'s delta: the engine's, so a --write-movie run,
		// a paused tree and a time scale all keep the rate limit in step with what is shown, which the wall clock does not).
		double clock = 0.0;
		// A view that is given no frames (outside the tree, or with its processing switched off) would never move `clock`, and the rate
		// limit would hold every sound after its first for ever. Such a view reads the wall clock instead, from where its frames left
		// off: `wall_usec` is when `clock` was last brought up to date.
		uint64_t wall_usec = 0;
		HashMap<String, double> last_played; // sound key -> `clock` at the last request
		HashMap<String, Ref<AudioStream>> streams; // url -> loaded stream
		LocalVector<ObjectID> players; // the AudioStreamPlayers this view made (internal children)
		NodeRef hover_target; // the element the pointer last made a hover sound for
		Vector<NodeRef> deferred_close; // popovers and dialogs the page closed behind the view's back (an attribute taken away): their close sound waits for the update to end
		bool quiet_focus = false; // a dialog moving the focus into or out of itself: its open/close sound is the cue
	} ui_sound;
	Ref<HtmlSoundTheme> _effective_sound_theme() const;
	// Looks up the element's sound for the event and plays it (subject to the rate limit unless p_forced). True when requested.
	bool _ui_sound(SoundEvent p_event, HtmlUI::NodeId p_node, bool p_forced = false);
	bool _ui_sound_request(const String &p_key, int p_event, HtmlUI::NodeId p_node, float p_volume_db, float p_pitch, bool p_forced);
	bool _ui_sound_play(const String &p_key, float p_volume_db, float p_pitch);
	// The stream a key names: a theme name, or a path (url(), res://, user://, uid://) that passes the resource gate. Null for none.
	Ref<AudioStream> _ui_sound_stream(const String &p_key);
	bool _ui_sound_reduced_skips(SoundEvent p_event) const;
	// The element that owns the sound for a pointer event on p_node: the nearest focusable ancestor, else the nearest one whose
	// own value for the event differs from its parent's (a rule written for it). INVALID_NODE for none, or a disabled control.
	HtmlUI::NodeId _sound_target(HtmlUI::NodeId p_node, SoundEvent p_event) const;
	void _sound_hover(HtmlUI::NodeId p_node, const Ref<InputEventMouse> &p_mouse);
	void _sound_value_event(const String &p_type, HtmlUI::NodeId p_node);
	static void _bind_sound_methods();
	static void _bind_text_fx_methods(); // view/html_view_text_fx.cpp
	static void _bind_pool_methods(); // view/html_view_pool.cpp
	// ---- HDR UI brightness (view/html_view_hdr.cpp; DESIGN.md "World-space UI and HDR brightness") ----
	float paper_white = 0.0f; // nits of the page's white; 0 follows the project setting, which at 0 is the window's reference white
	float hdr_multiplier = 1.0f; // what the painter's root item is scaled by: 1 unless HDR output is on
	double hdr_poll_time = 1e9; // seconds since the display was asked
	struct HdrTest {
		bool active = false;
		bool enabled = false;
		float reference_nits = 0.0f;
	} hdr_test;
	void _hdr_frame(double p_delta);
	void _hdr_apply(float p_multiplier);
	// The Controls in the page's slots draw by themselves, outside the painter's root item: they are scaled here, in the canvas item's
	// own modulate (the Control's `modulate` property stays what the script set), so they are as bright as the page around them.
	LocalVector<ObjectID> slot_controls; // the Controls the last placement found a slot for
	HashSet<ObjectID> hdr_scaled_slots; // the ones whose canvas item carries the multiplier now
	void _hdr_scale_slots();
	static void _bind_hdr_methods();
	// ---- Scopes, actions and gamepad comfort (view/html_view_scopes.cpp) ----
	struct ModalEntry {
		NodeRef dialog;
		NodeRef previous_focus; // restored when the dialog closes
	};
	struct Hold {
		NodeRef node;
		StringName action; // empty: the element's own activation (accept, or the mouse)
		bool mouse = false;
		bool active = false;
		bool completed = false;
		float elapsed = 0.0f;
		float duration = 0.0f;
	};
	Vector<ModalEntry> modals; // showModal() order, the last one is on top
	// (rare->dialog_return_values and rare->group_memory, the -godot-focus-group's last focused descendant: see Rare)
	HashMap<HtmlUI::NodeId, NodeRef> dialog_previous_focus; // for dialogs opened with show(): also what says one is open, to sound its close when the page closes it another way
	LocalVector<NodeRef> inert_roots; // the elements the view marked STATE_INERT
	bool view_inert = false; // HtmlView.inert: the stack of screens uses it for the screens below the top one
	Hold hold;
	bool mouse_hold_press = false; // the pressed button went down on a hold-to-confirm element: its release is not a click
	HashMap<StringName, bool> actions_down;
	// ---- Per-player focus (view/html_view_players.cpp, task 658) ----
	// Player 0 is the view's own members above (`focused`, `hold`, `actions_down`, `nav_*`): the keyboard, the mouse and every pad
	// nobody else holds. Each player from 1 up that was given a pad (set_player_device()) has its own focused element, held
	// directions and hold, kept here and swapped in with the members while that player's input is handled (PlayerScope), so the
	// whole of the focus, navigation and action code runs unchanged for it.
	struct PlayerFocus {
		int device = -1; // the joypad this player holds, -1 for none
		NodeRef focused;
		NodeRef remembered_focus;
		String focus_value;
		HashMap<StringName, bool> actions_down;
		Hold hold;
		uint8_t nav_held = 0;
		int nav_repeat_dir = -1;
		double nav_repeat_wait = 0.0;
		Ref<InputEvent> nav_repeat_event;
		bool keyboard_modality = true; // (the keyboard rules do not apply to a pad: a swapped-in player always shows its ring)
		bool virtual_cursor_enabled = false; // (and the virtual cursor is the first player's)
	};
	HashMap<int, PlayerFocus> player_focus; // by player (1 and up)
	HashMap<int, int> device_players; // joypad device -> player
	int active_player = 0; // the player whose context is swapped into the members just now
	// Swaps player p_player in for the length of the scope (and back after).
	struct PlayerScope {
		HtmlView &view;
		int player;
		int previous;
		PlayerScope(HtmlView &p_view, int p_player);
		~PlayerScope();
	};
	void _player_swap(int p_player);
	const NodeRef &_player_focus_ref(int p_player) const;
	int _player_of_event(const Ref<InputEvent> &p_event) const;
	bool _player_input(int p_player, const Ref<InputEvent> &p_event);
	void _players_tick(double p_delta);
	void _players_sync_scopes();
	void _players_node_removed(HtmlUI::NodeId p_node);
	bool _other_players_focus_inside(HtmlUI::NodeId p_node, bool p_exact = false) const;
	void _mark_player_focus(HtmlUI::NodeId p_node);
	bool _player_allows(HtmlUI::NodeId p_node, int p_player) const;
	const InputEvent *cancel_handled_event = nullptr;
	bool external_action_routing = false; // an HtmlScreenStack routes the actions, gui_input() leaves them alone
	uint32_t device_serial_seen = 0;
	uint64_t prompts_seen_version = UINT64_MAX;
	// <godot-input> prompts: what each shows (so an unchanged one is left alone), the action and its bindings' signature (an
	// InputMap edit changes it), and whether the label is the author's.
	struct PromptState {
		String key;
		StringName action;
		uint32_t signature = 0;
		uint32_t inputs = 0; // everything the glyphs were made from (the environment, device, bindings, layout): same again, nothing to redo
		bool described = false;
		bool nothing_shown = false;
		String written_label; // the aria-label this view wrote, to tell it from one the author set
	};
	HashMap<HtmlUI::NodeId, PromptState> prompt_states;
	uint32_t prompts_env_seen = 0;
	int emitted_device = -1;
	int emitted_family = -1;
	int preview_device = -1; // set_preview_input_device(): the editor's preview matrix shows one view as a pad or a touch screen
	int preview_family = 0;
	bool haptics_enabled = true;
	bool stick_scroll_enabled = true;
	float stick_scroll_speed = 900.0f;
	bool virtual_cursor_enabled = false;
	uint8_t nav_held = 0; // the directions (bit 0 up, 1 down, 2 left, 3 right) a pad has held since their first press stepped once
	int nav_repeat_dir = -1; // the held direction that repeats, or -1
	double nav_repeat_wait = 0.0;
	Ref<InputEvent> nav_repeat_event; // the press that started it
	float virtual_cursor_speed = 700.0f;
	Vector2 cursor_pos;
	bool cursor_pos_valid = false;
	bool cursor_down = false;
	float cursor_idle = 0.0f;
	HtmlUI::NodeId cursor_node = HtmlUI::INVALID_NODE;
	Vector2 cursor_style_pos = Vector2(-1e9f, -1e9f);

	// ---- Popovers (view/html_view_popover.cpp) ----
	enum PopoverType {
		POPOVER_NONE,
		POPOVER_AUTO,
		POPOVER_HINT,
		POPOVER_MANUAL,
	};
	struct PopoverEntry {
		NodeRef node;
		NodeRef invoker;
		NodeRef previous_focus; // restored when it hides with focus inside
		PopoverType type = POPOVER_AUTO;
	};
	struct PendingToggle {
		NodeRef node;
		NodeRef source;
		bool opened = false;
	};
	Vector<PopoverEntry> popovers; // the popovers that are showing, oldest first
	Vector<PendingToggle> pending_toggles; // `toggle` events, fired at the start of the next update
	NodeRef popover_down_target; // light dismiss: the popover the press went down in (none: outside every popover)
	bool popover_down_valid = false;
	PopoverType _popover_type(HtmlUI::NodeId p_node) const;
	int _popover_index(HtmlUI::NodeId p_node) const;
	HtmlUI::NodeId _nearest_open_popover(HtmlUI::NodeId p_node) const;
	HtmlUI::NodeId _topmost_popover_ancestor(HtmlUI::NodeId p_node, HtmlUI::NodeId p_invoker, bool p_hint) const;
	void _popover_hide_all_until(HtmlUI::NodeId p_endpoint, bool p_focus_previous, bool p_hints_only = false);
	void _popover_finish_hide(int p_index, bool p_focus_previous, bool p_fire_events);
	bool _popover_invoker_activate(HtmlUI::NodeId p_invoker);
	HtmlUI::NodeId _popover_cancel_target() const; // the top layer's topmost thing Escape closes: a modal dialog or an auto popover
	void _popover_pointer_down(HtmlUI::NodeId p_target);
	void _popover_pointer_up(HtmlUI::NodeId p_target);
	void _sync_popovers();
	void _popover_focus_into(HtmlUI::NodeId p_popover);

	void _fire_context_menu_from_input();
	void _sync_scopes();
	void _sync_device();
	HtmlInputDevice::Device _prompt_device() const;
	HtmlInputDevice::Family _prompt_family() const;
	void _sync_prompts();
	bool _prompts_stale() const;
	uint32_t _prompt_environment() const;
	void _build_prompt_glyph(HtmlUI::NodeId p_parent, const Dictionary &p_part);
	void _sync_cursor_element();
	bool _is_inert(HtmlUI::NodeId p_node) const;
	bool _blocked_by_inert(const Vector2 &p_pos);
	void _dialog_focus_into(HtmlUI::NodeId p_dialog);
	HtmlUI::NodeId _top_modal() const;
	bool _in_document(HtmlUI::NodeId p_node) const;
	void _sound_close_behind_back(const NodeRef &p_node);
	void _sound_close_if_open(HtmlUI::NodeId p_node);
	const HtmlUI::ComputedStyle *_style_of(HtmlUI::NodeId p_node) const;

public:
	// Whether this view paints an opaque page over all of p_area (a rectangle in its parent's space): it is upright and not faded (whether it is shown is the caller's),
	// and its page (html, or body when html has no background) has a solid colour that is not faded or filtered. A HtmlScreenStack hides
	// the screens under a screen that does.
	bool covers_opaquely(const Rect2 &p_area) const;

private:
	bool _spatial_impl(Direction p_direction, bool &r_trapped);
	HtmlUI::NodeId _wrap_target(HtmlUI::NodeId p_container, HtmlUI::NodeId p_from, Direction p_direction) const;
	HtmlUI::NodeId _group_of(HtmlUI::NodeId p_node) const; // nearest strict ancestor with -godot-focus-group
	HtmlUI::NodeId _wrap_container_of(HtmlUI::NodeId p_node) const;
	HtmlUI::NodeId _entry_redirect(HtmlUI::NodeId p_from, HtmlUI::NodeId p_to) const;
	void _remember_group_focus(HtmlUI::NodeId p_node);
	bool _route_input_actions(const Ref<InputEvent> &p_event);
	bool _action_can_be_shortcut(const StringName &p_action, const Ref<InputEvent> &p_event) const; // data-shortcut
	bool _access_key(const Ref<InputEventKey> &p_event); // accesskey: Alt+key (Ctrl+Alt on macOS)
	void _focus_on_entry(); // focus arrived from a Control: the autofocus element, else the first one
	bool _is_typewriter_accept(const StringName &p_action) const;
	bool _cursor_joy_click(const Ref<InputEvent> &p_event);
	bool _on_action(const StringName &p_action, bool p_pressed, bool p_echo, float p_strength, const Ref<InputEvent> &p_event);
	bool _hold_start(HtmlUI::NodeId p_node, const StringName &p_action, bool p_mouse);
	void _hold_release(bool p_mouse, const StringName &p_action);
	void _hold_cancel(bool p_fire);
	void _hold_tick(double p_delta);
	void _set_hold_progress(HtmlUI::NodeId p_node, float p_progress);
	float _hold_duration_of(HtmlUI::NodeId p_node) const;
	void _tick_scroll_comfort(double p_delta);
	void _tick_virtual_cursor(double p_delta);
	void _haptic_for(HtmlUI::NodeId p_node);
	Ref<HtmlEvent> _new_action_event(const String &p_type, HtmlUI::NodeId p_target, const StringName &p_action, float p_strength, bool p_echo, const Ref<InputEvent> &p_input) const;

	// ---- Tooling (view/html_view_tooling.cpp) ----
	struct SheetOrigin {
		Ref<CssStyleSheet> sheet; // what was parsed (an edit can move its get_data())
		String file; // the .css file, or the document for a <style> element
		HtmlUI::NodeId style_node = HtmlUI::INVALID_NODE; // the <style> element, for a sheet made from one
		int text_offset = -1; // where that element's text starts in html_source (-1: not known)
	};
	struct Flash {
		Rect2 rect;
		double age = 0.0;
	};
	static constexpr double FLASH_SECONDS = 0.45;
	struct Tooling {
		DebugDraw draw = DEBUG_DRAW_NONE;
		RID overlay; // the canvas item over the page that the highlight and the debug draw views are drawn on
		NodeRef selected, hover;
		int highlight_layer = -1; // of the selected element's box, see set_highlight_layer()
		// set_forced_state(): the element :hover, :active and :focus are held on, whatever the pointer and the keyboard do.
		NodeRef forced;
		bool forced_hover = false, forced_active = false, forced_focus = false;
		HtmlUI::OverdrawResult overdraw;
		int cell = 4; // px per overdraw cell
		Vector<Flash> flashes;
		bool redraw = false;
		uint64_t restyled_last = 0;
		bool laid_out_last = false;
		bool full_layout_last = false;
		bool painted_last = false;
		uint32_t full_layouts_seen = 0;
		uint32_t update_serial = 0;
	} tooling;
	Vector<SheetOrigin> sheet_origins; // filled by _collect_document_sheets()
	// What a <link> sheet was edited to from the inspector (edit_sheet_source()), by file: the view reads a link's file again whenever it
	// rebuilds its sheets, which would give an edit back. The edit holds while the file's modification time is the one it was made
	// against (a change on disk is newer, and wins), and until another page is loaded.
	struct SheetOverride {
		String text;
		uint64_t modified = 0;
	};

	// ---- Views kept for a page that is made again and again (view/html_view_pool.cpp, task 625) ----
	// A view made by from_pool() carries a PoolState (the page it was made for, its console as the load left it): it is the one kind of
	// view release_to_pool() takes. pool_dirty is what happened to a view that a reset does not undo; each bit is a reason to refuse.
	struct PoolState;
	PoolState *pool = nullptr;
	enum PoolDirty : uint8_t {
		POOL_INPUT = 1, // gui_input() was called
		POOL_DOM_EDIT = 2, // the page was changed from outside the bindings (a script, a component, a reload of the document)
	};
	uint8_t pool_dirty = 0;
	String _pool_refusal() const;
	bool _pool_reset();
	void _pool_free_state();
	static HashMap<String, LocalVector<ObjectID>> &_pool_table();

	// ---- What few views use (task 742) ----
	// A record made on first use (rare.make()), so a view that never needs any of it carries a pointer, not about 1.6 KB: HtmlView is bounded
	// by the "a view carries what it uses" test (sizeof <= 13,500), and an empty one is counted in its heap line. A field only some views
	// ever touch goes here, not in HtmlView: a feature that sits idle until a script, a touch or the editor uses it (the typewriter, a
	// touch selection, a drag, a finger scrolling, the debugger's edits). The rule for a reader is the one the record is for: a code path
	// every view runs (a frame, an update, a mouse move) asks `rare.is_made()` and reads `rare->x` only then, and never makes the record;
	// the path that starts the feature makes it with `rare.make()`. A field read every frame by every view stays in HtmlView.
	struct Rare {
		HtmlUI::TextFx text_fx; // the typewriter and -godot-text-effect: view/html_view_text_fx.cpp
		HtmlUI::TouchSelection touch_selection; // a long press selects page text, with handles and a copy bar: view/html_view_touch_selection.cpp
		HtmlUI::DragDrop drag_drop; // drag and drop: view/html_view_drag.cpp
		HtmlUI::ContextMenuState context_menu; // the right-click menu of a text field, and a paste it waits for: view/form_context_menu.cpp
		HtmlUI::Widgets widgets; // a splitter being dragged or grabbed, menu type-ahead: view/html_view_widgets.cpp
		TouchScroll touch; // the finger that scrolls a container (and the inertia after it)
		HashMap<uint32_t, HtmlAnimation *> animation_handles;
		HashMap<StringName, String> env_overrides;
		HashMap<HtmlUI::NodeId, String> dialog_return_values;
		HashMap<HtmlUI::NodeId, NodeRef> group_memory; // -godot-focus-group: last focused descendant
		HashMap<HtmlUI::NodeId, HtmlUI::ScrollFollowState> scroll_follow; // -godot-scroll-follow: end (view/html_view_scroll_keep.cpp)
		HashMap<HtmlUI::NodeId, uint32_t> virtual_lists; // the scroll container of a bind:virtual list -> its bind:for binding (view/html_binding.cpp, task 631)
		HashMap<String, SheetOverride> sheet_overrides;
		HashSet<String> warned_css; // the lint findings already reported to the debugger
		HashSet<String> reported_handlers; // the on:* handlers the load check found no method for, by attribute, method and place (task 637): told once
		// Test seams: stand in for what the display server answers about the IME (modules/html_ui/tests/test_html_ui_ime.h). Never set outside tests.
		bool ime_test_override = false;
		String ime_test_text;
		Vector2i ime_test_selection;
	};
	HtmlUI::LazyBox<Rare> rare;
	String html_source; // the text the DOM was parsed from: node and attribute spans point into it
	void _tooling_enter_tree();
	void _tooling_exit_tree();
	void _tooling_free();
	void _tooling_warn_css();
	bool css_warnings_quiet = false;
	// What set_style() refused (an unknown property, a value that does not parse), newest last, one entry per property and value: get_css_warnings()
	// lists them with the ones of the sheets (task 650). Bounded, so a script that writes a bad value every frame costs nothing more.
	Vector<Dictionary> script_style_rejections;
	void _tooling_after_update(uint64_t p_restyled_before, bool p_laid_out, bool p_painted);
	void _tooling_tick(double p_delta);
	void _sync_forced_state();
	void _tooling_draw();
	const SheetOrigin *_find_sheet_origin(const HtmlUI::CssStyleSheetData *p_data) const;
	Dictionary _locate(const HtmlUI::CssStyleSheetData *p_data, int p_offset) const;
	Dictionary _locate_inline(HtmlUI::NodeId p_node, int p_offset) const;
	int _style_element_index(const HtmlUI::CssStyleSheetData *p_sheet) const;
	bool _has_style_text(HtmlUI::NodeId p_node) const;
	Dictionary _inline_rule_entry(HtmlUI::NodeId p_node) const;

	// ---- Internals ----
	void _on_document_changed();
	void _on_sheet_changed();
	uint64_t watched_stylebox_serial = UINT64_MAX; // DisplayList::watch_serial when the styleboxes were last looked for
	uint64_t watched_shader_serial = UINT64_MAX;
	Vector<Ref<StyleBox>> watched_styleboxes; // the -godot-stylebox resources the display list draws: a change in one repaints
	void _watch_styleboxes();
	void _on_stylebox_changed();
	Vector<Ref<Shader>> watched_shaders; // the shaders the display list draws with: a reload of one repaints
	void _on_shader_changed();
	void _watch_shaders();
	void _on_joy_changed(int p_device, bool p_connected);
	void _on_files_dropped(const Vector<String> &p_files); // Window.files_dropped: files dropped on a file input
	void _connect_sheet(const Ref<CssStyleSheet> &p_sheet);
	void _disconnect_sheet(const Ref<CssStyleSheet> &p_sheet);
	void _collect_document_sheets();
	void _keep_sheet_apart(const Ref<CssStyleSheet> &p_sheet);
	void _rebuild_sheet_entries();
	// view/html_view_sheet_edits.cpp: an edit of a sheet's text or of a theme value, without the whole page restyled.
	bool _update_sheets_incrementally();
	bool _refresh_document_sheets_in_place();
	// The theme as --theme-<Type>-<item> custom properties (view/html_view_theme.cpp).
	Ref<CssStyleSheet> theme_variables_sheet;
	String _make_theme_variable_source();
	bool theme_variables_used = false; // The page spells out a --theme-* name.
	bool theme_variables_pending = false; // ... and was asked before the view was in a tree.
	void _sync_theme_variables();
	// Style variables (ThemeDB::set_style_variable, Theme::set_stylesheet_variable_override, a Theme's sheet): a page that spells out a
	// custom property reads the value of the nearest Theme in scope as a user agent default (its own rules win), and the values set
	// at runtime as the last, important rule of the document, so they win over the page's own for the root and all it contains.
	Ref<CssStyleSheet> style_overrides_sheet;
	bool style_variables_used = false; // The page spells out a custom property a theme or a runtime value can give.
	bool style_variables_pending = false; // ... and was asked before the view was in a tree.
	HashSet<String> variable_mentions; // the names the last sheet sync found, and the sources it made for them (task 534)
	String variable_defaults_seen, variable_overrides_seen;
	void _collect_variable_mentions(HashSet<String> &r_names) const;
	void _make_style_variable_sources(const HashSet<String> &p_names, String &r_defaults, String &r_overrides) const;
	void _on_style_variable_changed(const String &p_name, const Ref<Theme> &p_theme);
	// The project-wide theme variant (ThemeDB.theme_variant) is the root element's data-theme, over the page's own while one is set.
	bool variant_attr_applied = false;
	bool variant_attr_had_author = false;
	String variant_attr_author;
	String _sync_theme_variant_attribute(); // the variant in force
	// The variant this page is in: its own theme_variant, else the one of the nearest Theme up the tree that has one
	// (Theme.stylesheet_variant, so a subtree can be in another variant), else the project's. What the page last saw is kept to
	// restyle when a Theme above it changes only that.
	String theme_variant;
	String seen_theme_variant;
	String _get_effective_theme_variant() const;
	void _on_theme_variant_changed(const String &p_variant);
	void _on_root_font_scale_changed(float p_scale);
	HtmlUI::MediaEnvironment _make_environment() const { return _make_environment(_get_effective_theme_variant()); }
	HtmlUI::MediaEnvironment _make_environment(const String &p_theme_variant) const; // the variant in force, which an update has just read
	Size2 _layout_size() const;
	String _document_path() const;

	void _clear_interaction_state();
	void _update(bool p_force, bool p_measure_only = false);
	void _update_once(bool p_force, bool p_measure_only = false);
	void _measure_min_size_only();
	void _frame(double p_delta);
	// Task 922: whether _frame() would do anything this frame. A view with nothing changed and nothing timed skips it (_skip_frame()).
	bool _needs_frame() const;
	bool _page_work_pending() const; // style, layout or paint is asked for, and there is a page to do it to
	static void _refresh_images_once();
	void _skip_frame(double p_delta);
	uint64_t frames_worked = 0; // frames the view ran in the tree (tests: an idle view adds none)
	// Task 1004: a view that had nothing to do for a few frames leaves the process list. One sweep after each frame's processing asks
	// every such view what it asked itself (_needs_frame(), _sync_canvas_item_state()) and runs the frame of one that has something to
	// do, in the same frame, so nothing has to remember to wake a view.
	static constexpr int FRAMES_BEFORE_SLEEP = 8; // (a view that changes every frame or nearly stays on the list, which is not re-sorted)
	static LocalVector<HtmlView *> sleepers;
	static LocalVector<uint8_t> sleeper_turns; // beside sleepers: which of the MAX_SWEEP_PARTS turns each has, kept while it sleeps (a place in the list is not: it changes when others wake)
	static uint8_t next_turn;
	// Task 1008: with many sleepers only a part of them is asked each frame, in turn, since what costs is fetching each view's memory. What
	// announces itself (_rouse()) or moves a counter every view reads still arrives in the same frame. A material or a light mask, which a
	// parent may pass on, arrives within BRISK_SWEEP_PARTS frames. Nothing else is known to change unannounced: the slow round is there
	// for what was missed.
	static constexpr int SWEEP_ALL_UP_TO = 32; // (so few are all asked, every frame)
	static constexpr int BRISK_SWEEP_PARTS = 4; // (a power of two, and so is every number of parts: every view has its turn within that many frames)
	static constexpr int MAX_SWEEP_PARTS = 32;
	static uint64_t material_seen; // CanvasItem::get_material_serial() at the last sweep
	static int brisk_sweeps; // how many more sweeps go at BRISK_SWEEP_PARTS
	static LocalVector<ObjectID> roused; // woken since the last sweep
	static uint32_t sweep_turn;
	static double sleep_time; // the frames' time while any view sleeps
	static uint64_t shared_seen; // _shared_serials() at the last sweep
	static uint64_t _shared_serials();
	double slept_to = 0.0; // how far of sleep_time this view's own clocks have come
	void _catch_up() { _catch_up_to(sleep_time); }
	void _catch_up_to(double p_time);
	static uint64_t sweep_asked; // views asked, for the tests
	int sleep_index = -1; // this view's place in sleepers, -1 while it is not there
	uint8_t idle_frames = 0;
	static constexpr double REJOIN_AFTER = 1.0; // seconds of sleep before the canvas items a busy page was split into are joined again
	static constexpr int REJOINS_A_FRAME = 4;
	double rejoin_at = Math::INF; // the sleep_time at which this view's are, if it has any
	void _process_tick(); // what NOTIFICATION_INTERNAL_PROCESS does
	double _frame_delta() const;
	void _sleep();
	void _leave_sleepers();
	void _rouse(); // back on the process list; still swept until it has run its frame
	void _apply_scroll_offsets();
	// Scroll anchoring and -godot-scroll-follow (view/html_view_scroll_keep.cpp, task 638).
	void _scroll_keep_arm(); // before a layout: the box each scrolled container keeps still
	const HtmlUI::ComputedStyle *_scroll_box_style(const HtmlUI::Box &p_box) const; // (the box's pointer may be freed then)
	bool _scroll_keep(HtmlUI::BoxId p_box, HtmlUI::NodeId p_key, bool p_follow, bool p_anchor, Vector2 &r_pos); // after it: the offset it asks for (true: changed)
	HtmlUI::NodeId _scroll_pick_anchor(HtmlUI::BoxId p_box, float p_top, float p_height, float &r_y) const;
	void _scroll_keep_arm_one(HtmlUI::BoxId p_box, HtmlUI::NodeId p_key, const Vector2 &p_pos);
	HashMap<HtmlUI::NodeId, HtmlUI::ScrollAnchor> scroll_anchors;
	struct ScrollMoved {
		NodeRef node;
		bool document = false;
	};
	LocalVector<ScrollMoved> scroll_moved_by_layout; // containers a layout moved (the anchor or the end): `scroll` is raised once the update is over
	void _fire_layout_scrolls();
	// content-visibility: auto (view/html_view_content_visibility.cpp)
	bool _cv_on_screen(HtmlUI::BoxId p_box, const Vector2 &p_margin) const;
	bool _sync_content_visibility(bool p_only_add);
	bool _content_visibility_pass(const Size2 &p_size, bool p_layout_ran);
	void _force_geometry(HtmlUI::NodeId p_node); // lays out the skipped contents p_node is in, for a geometry query
	HtmlUI::NodeId cv_pinned = HtmlUI::INVALID_NODE; // the element last scrolled to: what contains it stays relevant
	uint32_t cv_signature = 0; // the scroll, size, focus and top layer the content-visibility pass last judged
	void _position_slots();
	void _on_children_changed();
	void _on_child_renamed();
	void _update_min_size(bool p_main_layout_current = false);
	static constexpr int MAX_CONTAINER_QUERY_PASSES = 16;
	bool _sync_container_sizes();
	void _scan_and_clear_dirty(uint8_t &r_flags, bool p_clear);

	bool _alive(const NodeRef &p_ref) const { return p_ref.id != HtmlUI::INVALID_NODE && dom.is_alive(p_ref.id, p_ref.generation); }
	NodeRef _ref(HtmlUI::NodeId p_node) const;
	HtmlUI::NodeId _node_at(const Vector2 &p_pos) const;
	// One hit test for the several that ask about the same point while one pointer event is routed (the viewport's has_point() and
	// _gui_find_control, the scrollbars, then the element under it). The last answer is kept while nothing it depends on has changed:
	// the DOM's content (:hover and :active, which a press sets, are not content), the layout counters, the style stamp, the document
	// scroll, and everything that moves content without any of them (a scroll, a frame, an update) calls _hit_changed().
	struct HitMemo {
		bool filled = false;
		Vector2 pos;
		HtmlUI::BoxId box = HtmlUI::INVALID_BOX;
		uint64_t content_version = 0;
		uint32_t layouts = 0;
		uint32_t stamp = 0;
		Vector2 scroll;
	};
	mutable HitMemo hit_memo;
	void _hit_changed() const { hit_memo.filled = false; }
	HtmlUI::BoxId _hit_box(const Vector2 &p_pos) const; // LayoutTree::hit_test() through the memo
	HtmlUI::NodeId _element_of(HtmlUI::NodeId p_node) const; // text nodes -> their parent element
	HtmlUI::NodeId _root_element() const { return dom.get_document_element(); }

	// Events (html_view_input.cpp)
	Ref<HtmlEvent> _new_event(const String &p_type, HtmlUI::NodeId p_target, bool p_bubbles, bool p_cancelable) const;
	void _call_listener(const Callable &p_callable, const Ref<HtmlEvent> &p_event);
	// The console's half (view/html_view_console.cpp). A failure of a handler is an entry every time; the engine's own print stays as it was.
	friend class HtmlUI::HtmlConsole;
	bool _console_handler_failure(const HtmlEvent *p_event, HtmlUI::HtmlConsole::Scope::Kind p_kind, const void *p_handler, HtmlUI::HtmlConsole::Level p_level, const String &p_reason, Object *p_target = nullptr, const StringName &p_method = StringName());
	void _console_no_handler(const OnHandler &p_handler, const Ref<HtmlEvent> &p_event);
	void _console_engine_error(const HtmlUI::HtmlConsole::Scope &p_scope, const HtmlUI::HtmlConsole::EngineError &p_error);
	void _console_await_error(const HtmlUI::HtmlConsole::AwaitRecord &p_record, const HtmlUI::HtmlConsole::EngineError &p_error);
	void _console_font_failures();
	void _console_note_returned(const Variant &p_returned, const HtmlEvent *p_event, HtmlUI::HtmlConsole::Scope::Kind p_kind, const void *p_handler, Object *p_target, const StringName &p_method);
	void _console_fill_event(HtmlUI::HtmlConsole::Entry &r_entry, const HtmlEvent *p_event, HtmlUI::HtmlConsole::Scope::Kind p_kind, const void *p_handler, Object *p_target, const StringName &p_method, HtmlUI::NodeId p_node = HtmlUI::INVALID_NODE);
	String _console_element_label(HtmlUI::NodeId p_node, uint32_t p_generation) const;
	int _console_attribute_line(HtmlUI::NodeId p_node, const StringName &p_attribute) const;
	String _event_target_suffix(const HtmlEvent *p_event) const;
	void _call_on_handler(const OnHandler &p_handler, const Ref<HtmlEvent> &p_event);
	bool _resolve_handler_receiver(const OnHandler &p_handler, const Ref<HtmlEvent> &p_event, const Vector<Object *> &p_bases, Variant &r_receiver, String &r_error);
	Vector<Object *> _handler_fallback_bases();
	void _invoke_node_listeners(const NodeRef &p_target, const Ref<HtmlEvent> &p_event, const StringName &p_type, const StringName &p_on_attr, int p_phase, bool p_mod_listeners_only = false, const NodeRef *p_mod_target = nullptr);
	OnHandler *_get_on_handler(HtmlUI::NodeId p_node, const StringName &p_attr, const String &p_method);
	Object *_find_on_target(HtmlUI::NodeId p_node, const StringName &p_method, bool &r_via_model, StringName *r_resolved = nullptr);
	Object *_find_on_target_exact(HtmlUI::NodeId p_node, const StringName &p_method, bool &r_via_model);
	// A handler no receiver has (task 637): the words about it, shared by the load check and the first event; the nearest method name is the fix.
	void _unresolved_handler_texts(HtmlUI::NodeId p_node, const StringName &p_method, String &r_what, String &r_fix);
	String _unresolved_handler_key(HtmlUI::NodeId p_node, const StringName &p_attr, const String &p_method_text) const;
	void _check_handlers(); // every on:* method of the page exists on a receiver it can reach (debug builds, once, and again when a receiver is set)
public:
	void schedule_handler_check(); // a receiver came or the page changed: look again at the end of the next update
private:
	bool _fire(const StringName &p_type, HtmlUI::NodeId p_target, bool p_bubbles, bool p_cancelable, HtmlUI::NodeId p_related = HtmlUI::INVALID_NODE); // built and dispatched only when something could see it (true: not prevented)
	void _fill_mouse(const Ref<HtmlEvent> &p_event, const Ref<InputEventMouse> &p_mouse, int p_button) const;
	void _set_hover(HtmlUI::NodeId p_new, const Ref<InputEventMouse> &p_mouse);
	void _set_active_chain(HtmlUI::NodeId p_node, bool p_on);
	void _mouse_button(const Ref<InputEventMouseButton> &p_event);
	void _mouse_motion(const Ref<InputEventMouseMotion> &p_event);
	void _wheel(const Ref<InputEventMouseButton> &p_event);
	void _update_if_pending();
	bool _is_settled(bool p_measure_only) const;
	bool _sync_inputs_moved() const;
	bool _key_shows_focus_ring(const Ref<InputEventKey> &p_event) const; // whether a press shows the ring (focus_visible_keys)
	void _key_event(const Ref<InputEventKey> &p_event);
	void _touch_event(const Ref<InputEvent> &p_event);
	bool _handle_nav_action(const Ref<InputEvent> &p_event, bool p_allow_key = false);
	// One step of a navigation action: the open picker, the virtual cursor, a page scroll, a range or select that owns the direction,
	// else the focus. True when it was used. A held D-pad direction or stick repeats it from _nav_repeat_tick (html_view_input.cpp).
	bool _nav_step(const Ref<InputEvent> &p_event, int p_direction);
	int _pad_direction_of(const Ref<InputEvent> &p_event) const;
	void _nav_release(const Ref<InputEvent> &p_event);
	void _nav_reset();
	void _nav_repeat_tick(double p_delta);
	void _activate(HtmlUI::NodeId p_node, bool p_from_keyboard);
	void _default_click_action(HtmlUI::NodeId p_node);
	void _text_input(HtmlUI::NodeId p_node, const Ref<InputEventKey> &p_event);
	void _set_checked(HtmlUI::NodeId p_node, bool p_checked);

	// Focus
	bool _is_focusable(HtmlUI::NodeId p_node) const;
	bool _is_disabled_control(HtmlUI::NodeId p_node) const; // a form control that is disabled, itself or by its fieldset
	HtmlUI::NodeId _disabled_control_at(HtmlUI::NodeId p_node) const; // the nearest one, p_node or an ancestor
	bool _dispatch(const Ref<HtmlEvent> &p_event, HtmlUI::NodeId p_target, HtmlUI::NodeId p_stop); // p_stop and what is above it get nothing
	int _tab_index(HtmlUI::NodeId p_node) const;
	HtmlUI::NodeId _focusable_ancestor(HtmlUI::NodeId p_node) const;
	void _collect_focusable(bool p_tab_order_only, LocalVector<HtmlUI::NodeId> &r_nodes) const;
	void _set_focus(HtmlUI::NodeId p_node, bool p_visible);
	Rect2 _focus_rect(HtmlUI::NodeId p_node) const;

	// Scroll helpers
	Vector2 _max_scroll(HtmlUI::BoxId p_box) const;
	Vector2 _scroll_origin(HtmlUI::BoxId p_box) const; // Box::scroll_min: what to add to a layout offset for the scrollLeft and scrollTop of the page
	Vector2 last_document_scroll_min; // the start of the document's overflow the last layout found: a change puts the scroll back at the origin side (vertical-rl documents start at the right)
	HtmlUI::NodeId _scroller_node(HtmlUI::NodeId p_node) const;
	Vector2 _scrollport_size(HtmlUI::BoxId p_box) const; // what a container shows of its content: its padding box less the scrollbars
	void _set_scroll_quiet(HtmlUI::BoxId p_box, const Vector2 &p_offset); // moves without a `scroll` event or a repaint request (inside an update)
	// The scroll container under p_start that p_delta can move, or INVALID_BOX. r_contained: it stopped at one whose overscroll-behavior
	// keeps the scroll from chaining on (the caller still consumes the input).
	HtmlUI::BoxId _find_scroll_box(HtmlUI::NodeId p_start, const Vector2 &p_delta, bool *r_contained = nullptr) const;
	// The part of a delta that the user may scroll a box by: nothing on an axis that is `overflow: hidden`, which only a script scrolls.
	Vector2 _user_scroll_delta(HtmlUI::BoxId p_box, const Vector2 &p_delta) const;
	bool _scroll_box_by(HtmlUI::BoxId p_box, const Vector2 &p_delta); // both axes, whatever their overflow
	Vector2 _scroll_of_ancestors(HtmlUI::BoxId p_box) const;

	bool _fire_mouse(const StringName &p_type, HtmlUI::NodeId p_target, bool p_bubbles, bool p_cancelable, const Ref<InputEventMouse> &p_mouse, int p_button, HtmlUI::NodeId p_related = HtmlUI::INVALID_NODE, int p_detail = 0);
	Rect2 _rect_of(HtmlUI::NodeId p_node, bool p_apply_scroll) const;
	// The bounding box of the element's border box where it is drawn: every transform of it and of its ancestors, 2D and 3D, applied
	// (a plane of a 3D rendering context through its whole matrix). With p_apply_scroll the scroll of the containers it sits in too.
	Rect2 _visual_rect_of(HtmlUI::NodeId p_node, bool p_apply_scroll) const;
	// The four corners (top left, top right, bottom right, bottom left) of the element's border box where they end up with every transform
	// and the scrolling above it applied (the quad _visual_rect_of() takes the bounds of). False when it has no box.
	bool _visual_quad_of(HtmlUI::NodeId p_node, bool p_apply_scroll, Vector2 *r_corners) const;
	// The point of the element's border box (layout coordinates, scrolling not applied) that p_view_point (the view's own coordinates) is
	// over, undoing the transforms (rotation, scale, skew, perspective) of the element and everything above it. False when it has no
	// box or its transformed box has no area.
	bool _view_point_to_box(HtmlUI::NodeId p_node, const Vector2 &p_view_point, Vector2 &r_local) const;
	void _sync_form_state(HtmlUI::NodeId p_node);
	bool _is_text_input(HtmlUI::NodeId p_node) const;
	bool _has_listener(HtmlUI::NodeId p_node, const Listener &p_listener) const;
	bool _scroll_for_key(const Ref<InputEventKey> &p_event);
	bool _page_scroll(int p_direction);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	// A full-rect page under a Node2D fills the viewport, as it does in the 2D view, instead of collapsing to its minimum size
	// around the Node2D's origin (Control::_stretch_anchors_fill_viewport_without_parent_rect()).
	virtual bool _stretch_anchors_fill_viewport_without_parent_rect() const override { return true; }
	// css/<selector>/<property>: the CSS properties of elements as Object properties, for Tween and AnimationPlayer (view/html_css.cpp).
	bool _css_target(const String &p_path, Ref<HtmlElement> &r_element, String &r_property) const;
	bool _get(const StringName &p_name, Variant &r_ret) const;
	bool _set(const StringName &p_name, const Variant &p_value);
	void _get_property_list(List<PropertyInfo> *p_list) const;
	virtual Size2 get_minimum_size() const override;
	virtual CursorShape get_cursor_shape(const Point2 &p_pos = Point2()) const override;
	virtual bool has_point(const Point2 &p_point) const override;
	virtual RID get_focused_accessibility_element() const override;
	// texture_filter, resolved through the nodes above (CanvasItem): the painter's items sample with it (paint/canvas_painter.h set_texture_filter()).
	virtual void _update_self_texture_filter(RSE::CanvasItemTextureFilter p_texture_filter) override;

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	// Drag and drop onto the page, from a Control or from the page itself once Godot's drag and drop has it.
	virtual bool can_drop_data(const Point2 &p_point, const Variant &p_data) const override;
	virtual void drop_data(const Point2 &p_point, const Variant &p_data) override;

protected:
public:
	// ---- Script API ----
	void set_document(const Ref<HtmlDocument> &p_document);
	Ref<HtmlDocument> get_document() const { return document; }
	void set_stylesheets(const TypedArray<CssStyleSheet> &p_sheets);
	TypedArray<CssStyleSheet> get_stylesheets() const;
	void set_user_agent_stylesheet(bool p_enabled);
	bool get_user_agent_stylesheet() const { return user_agent_stylesheet; }
	void set_focus_on_click(bool p_enabled) { focus_on_click = p_enabled; }
	void set_focus_visible_keys(FocusVisibleKeys p_keys) { focus_visible_keys = p_keys; }
	FocusVisibleKeys get_focus_visible_keys() const { return focus_visible_keys; }
	void set_mouse_passthrough_empty(bool p_enabled) { mouse_passthrough_empty = p_enabled; }
	bool get_mouse_passthrough_empty() const { return mouse_passthrough_empty; }
	void set_content_minimum_size(bool p_enabled);
	bool get_content_minimum_size() const { return content_minimum_size; }
	void set_text_rendering(TextRendering p_mode);
	TextRendering get_text_rendering() const { return text_rendering; }
	void set_msdf_min_size(float p_size);
	float get_msdf_min_size() const { return msdf_min_size; }
	void set_async_image_decode(bool p_enabled) { async_image_decode = p_enabled; }
	bool get_async_image_decode() const { return async_image_decode; }
	// Pictures this view is still waiting for (tests).
	int get_pending_image_count() const { return image_waits.size(); }
	uint64_t get_frames_worked_for_test() const { return frames_worked; }
	void reload_image(const String &p_url);
	void set_font_load_delay(double p_seconds);
	double get_font_load_delay() const { return font_display.get_load_delay(); }
	void set_font_load_delay_msec(double p_msec) { set_font_load_delay(p_msec / 1000.0); }
	double get_font_load_delay_msec() const { return get_font_load_delay() * 1000.0; }
	uint32_t get_font_faces_held_for_test() const { return font_display.get_held_count(); }
	// Whether the overflow menu of a <video controls> offers Picture-in-picture (off: the view has no window to put one in).
	void set_picture_in_picture_enabled(bool p_enabled) { picture_in_picture_enabled = p_enabled; }
	bool is_picture_in_picture_enabled() const { return picture_in_picture_enabled; }
	Array get_matched_declarations(const Ref<HtmlElement> &p_element);
	bool get_focus_on_click() const { return focus_on_click; }
	void set_script_handlers_enabled(bool p_enabled) { script_handlers_enabled = p_enabled; }
	bool get_script_handlers_enabled() const { return script_handlers_enabled; }

	// Data binding (view/html_binding.cpp; DESIGN.md "Data binding").
	void set_model(const Variant &p_model);
	Variant get_model() const { return bindings.get_model(); }
	void set_bind_poll(bool p_poll) { bindings.set_poll(p_poll); }
	bool get_bind_poll() const { return bindings.get_poll(); }
	void set_bind_preview(bool p_preview) { bindings.set_preview(*this, p_preview); }
	bool get_bind_preview() const { return bindings.get_preview(); }

	// Views kept for a page (view/html_view_pool.cpp, task 625).
	static HtmlView *from_pool(const String &p_path);
	bool release_to_pool(int p_max_idle = 16);
	String get_pool_refusal() const { return _pool_refusal(); }
	static int get_pool_idle_count(const String &p_path);
	// The one look a frame at every view that sleeps (registered as a SceneTree idle callback).
	static void _sweep_sleepers();
	static void clear_pool();
	// (tests) a reset step left out, to show a test fails without it: a bit of PoolStep (html_view_pool_members.inc).
	static inline uint32_t pool_skip_for_test = 0;
	static inline uint64_t pool_skip_rules_for_test = 0; // (tests) refusal rules left out: a bit of PoolRule
	static Vector<String> get_pool_rules_for_test();
	static uint64_t get_pool_rule_bit_for_test(const String &p_rule);
	static Vector<String> get_pool_steps_for_test();
	static uint32_t get_pool_step_bit_for_test(const String &p_step);
	static Vector<String> get_pool_members_for_test(); // "name|CLASS|note" for every data member

	// ---- Localisation (view/html_localization.cpp) ----
	void set_auto_lang(bool p_enabled);
	bool get_auto_lang() const { return localization.auto_lang; }
	void set_auto_direction(bool p_enabled);
	bool get_auto_direction() const { return localization.auto_direction; }
	void retranslate();
	static void set_fallback_fonts(const TypedArray<Font> &p_fonts, const String &p_language = String());
	static void set_hyphenation_dictionary(const String &p_language, const String &p_patterns);
	static void clear_hyphenation_dictionaries();
	static void clear_fallback_fonts();
	static void set_emoji_font(const Ref<Font> &p_font);
	static void set_system_fonts_enabled(bool p_enabled);
	static bool is_system_fonts_enabled();
	// Locale formatting for scripts and bindings (view/html_locale_format.cpp).
	static String format_number(double p_value, int p_decimals = -1, const String &p_locale = String());
	static String format_percent(double p_fraction, int p_decimals = 0, const String &p_locale = String());
	static String format_date(double p_unix_time, const String &p_style = "medium", const String &p_locale = String());
	static String format_currency(double p_value, const String &p_currency, const String &p_style = "symbol", const String &p_locale = String());
	static String format_relative_time(double p_value, const String &p_unit, const String &p_style = "long", const String &p_numeric = "always", const String &p_locale = String());
	// Text that does not fit its box (a translation that came out longer): view/html_text_overflow.cpp.
	void set_title_tooltips(bool p_enabled);
	void set_popups_leave_view(bool p_enabled);
	bool get_popups_leave_view() const { return popups_leave_view; }
	// The viewport layer (view/html_view_popup_layer.cpp): the rectangle of the viewport in the view's own coordinates, and whether there is one.
	Rect2 _popup_layer_rect(bool &r_available) const;
	void _popup_layer_prepare(); // before a layout: tells the layout tree the rectangle (and lays the popups out again when it moved)
	void _popup_layer_sync(); // after a layout: whether a popup is in the layer, and with it who clips the page
	void _popup_layer_frame(); // every frame while a popup is in the layer: the view moved, or the viewport changed size
	Rect2 _popup_area(HtmlUI::NodeId p_part) const; // where a popup part is placed: the viewport layer's rectangle, or the view's
	void _popup_layer_outside_press(const Ref<InputEvent> &p_event);
	bool get_title_tooltips() const { return title_tooltips; }
	void set_tooltip_delay(double p_seconds) { tooltip_delay = MAX(0.0, p_seconds); }
	double get_tooltip_delay() const { return tooltip_delay; }
	void set_tooltip_delay_msec(double p_msec) { set_tooltip_delay(p_msec / 1000.0); }
	double get_tooltip_delay_msec() const { return tooltip_delay * 1000.0; }
	void set_touch_text_selection(bool p_enabled);
	bool get_touch_text_selection() const { return touch_text_selection; }
	void set_mouse_text_selection(bool p_enabled);
	bool get_mouse_text_selection() const { return mouse_text_selection; }
	String get_selected_text();
	void clear_selection();
	void select_all_text();
	void set_report_text_overflow(bool p_enabled);
	bool get_report_text_overflow() const { return report_text_overflow; }
	Array find_text_overflows() const;
	void notify_changed(const String &p_path = String());
	void notify_list_changed(const String &p_path);
	Dictionary get_binding_stats() const;
	// The model history (task 664, view/html_model_history.h): while it is on, each announcement of a change is an entry with the bindings
	// it ran and the model's members before and after, and the model can be stepped back and forward.
	void set_model_history(bool p_enabled);
	bool is_model_history() const;
	void set_model_history_cap(int p_cap);
	int get_model_history_cap() const;
	Array get_model_history(int64_t p_since = 0) const;
	Dictionary get_model_history_state() const;
	bool model_history_step_to(int64_t p_seq);
	bool model_history_step(int p_delta);
	void clear_model_history();
	HtmlUI::ViewBindings &get_bindings() { return bindings; }
	void bound_object_changed(uint64_t p_object); // The `changed` signal of an Object a binding reads.
	void bound_property_changed(const Variant &p_name, uint64_t p_object); // Its `property_changed(name)` signal (task 654).
	// Clears focus, hover and the active chain when they sit in the subtree that is about to be detached (not destroyed).
	void drop_interaction(HtmlUI::NodeId p_root);

	// Components (view/html_component.cpp; DESIGN.md "Components"). The registry is process-wide.
	static void register_component(const String &p_tag, const String &p_html_path, const String &p_script_path = "");
	static void register_component_source(const String &p_tag, const String &p_html, const Ref<Script> &p_script = Ref<Script>());
	static void unregister_component(const String &p_tag);
	static void rescan_components();
	static PackedStringArray get_registered_components();

	void load_html_string(const String &p_html, const String &p_base_path = "");
	void add_stylesheet_string(const String &p_css);
	// A sheet of a mod's (HtmlMod). p_path is what its url()s are relative to (empty: the page). With p_confine_mod the sheet
	// styles only what that mod wrote inside its components (p_confine_tags), except on the mod's own page.
	void add_mod_stylesheet(const String &p_css, const String &p_path, bool p_needs_sandbox, bool p_page_only, const String &p_confine_mod = String(), const Vector<StringName> &p_confine_tags = Vector<StringName>());
	void clear_stylesheet_strings();
	String register_property(const String &p_name, const String &p_syntax, bool p_inherits, const Variant &p_initial_value = Variant());

	Ref<HtmlElement> get_document_element();
	Ref<HtmlElement> get_body();
	Ref<HtmlElement> get_element_by_id(const String &p_id);
	// C++ only: query_selector() and query_selector_all() with p_with_mods for the test tools.
	Ref<HtmlElement> _query_first(const String &p_selectors, bool p_with_mods);
	TypedArray<HtmlElement> _query_all(const String &p_selectors, bool p_with_mods);
	Ref<HtmlElement> query_selector(const String &p_selectors);
	TypedArray<HtmlElement> query_selector_all(const String &p_selectors);
	Ref<HtmlElement> create_element(const String &p_tag);
	String get_computed_style(const Ref<HtmlElement> &p_element, const String &p_property);
	// The computed value of a property of a scrollbar part of a scroll container: p_part is "::-webkit-scrollbar", "::-webkit-scrollbar-thumb",
	// "-track", "-button" or "-corner", optionally followed by the states ":hover", ":active", ":vertical", ":horizontal", ":start", ":end".
	// Empty when no rule styles that part.
	String get_part_computed_style(const Ref<HtmlElement> &p_element, const String &p_part, const String &p_property);
	HtmlUI::ViewScrollbars &get_scrollbars() { return scrollbar_support; }
	HtmlUI::ScrollController &get_scroller() { return scroller; }
	Dictionary dump_layout();
	void update_now();
	// CSS View Transitions: the page as it is now is snapshotted, p_update runs (it changes the document), and the page animates from the
	// snapshots to its new state. Returns the transition, which says when it is ready and finished and can be skipped.
	Ref<HtmlViewTransition> start_view_transition(const Callable &p_update, const PackedStringArray &p_types = PackedStringArray());
	Ref<HtmlViewTransition> get_view_transition() const;
	Dictionary get_update_timings() const;

	// Tooling (view/html_view_tooling.cpp; DESIGN.md "Tooling"). The timings of the last update and what it did, as a dictionary.
	Dictionary get_update_stats() const;
	// Every property, value, selector and at-rule of the page's sheets and style attributes that is ignored, with file and line.
	Array get_css_warnings();
	// Holds :hover, :active and :focus on an element (and :hover and :active on its ancestors, :focus-within on them for :focus) as the
	// browsers' dev tools do, until it is called again: a null element or all three false lets go. The pointer and the keyboard go on
	// working; an element they have in that state keeps it when it is let go. Only one element is held at a time.
	void set_forced_state(const Ref<HtmlElement> &p_element, bool p_hover, bool p_active, bool p_focus);
	// The same by node id, for the debugger's `force_state` message; INVALID_NODE lets go.
	void set_forced_node_state(HtmlUI::NodeId p_node, bool p_hover, bool p_active, bool p_focus);
	Dictionary get_forced_state() const;
	void set_debug_draw(DebugDraw p_mode);
	DebugDraw get_debug_draw() const { return tooling.draw; }
	void highlight_element(const Ref<HtmlElement> &p_element, int p_layer = -1);
	void clear_highlight();
	void highlight_node(HtmlUI::NodeId p_node, bool p_hover = false);
	// The inspector's highlight of the selected element with one layer of its box model at full strength (0 margin, 1 border, 2 padding,
	// 3 content) and the others nearly gone: the debugger tab's box model diagram under the pointer. -1 draws all four evenly.
	void set_highlight_layer(int p_layer);
	int get_highlight_layer() const { return tooling.highlight_layer; }
	Ref<HtmlElement> get_element_at(const Vector2 &p_point); // deprecated: the old name of get_element_at_point() (task 650)
	HtmlUI::NodeId get_node_at(const Vector2 &p_point) const; // The topmost element a click at this point would reach.
	// For developer tools (view/html_view_devtools.cpp), C++ only: the handlers an element has, the data bindings on it with what each
	// reads now, and why a click at the element (at p_point, or at the centre of its box) does or does not reach it.
	Vector<HtmlUI::ListenerInfo> get_listener_infos(HtmlUI::NodeId p_node);
	Vector<HtmlUI::BindingInfo> get_binding_infos(HtmlUI::NodeId p_node);
	HtmlUI::PointerReport explain_pointer(HtmlUI::NodeId p_node, const Vector2 *p_point = nullptr);
	HtmlUI::UpdateSample get_update_sample() const;
	// The animations of the document now (get_animations() of the engine), without handles; keyframes only when asked.
	Vector<HtmlUI::AnimationSnapshot> get_animation_snapshots(bool p_keyframes);
	// play, pause, seek or change the rate of one animation as its handle would; the error text, empty when it worked.
	String control_animation(HtmlUI::NodeId p_node, uint32_t p_uid, HtmlUI::AnimationCommand p_command, double p_value = 0.0);
	// How fast the animations' clock runs against the frames (1: as written). Not a setting of the page: a tool's.
	void set_animation_time_scale(double p_scale) { animation_time_scale = p_scale; }
	double get_animation_time_scale() const { return animation_time_scale; }
	// The element's margin, border, padding and content boxes (rects, view space as drawn) and the four edge widths of each, in a dictionary.
	bool get_box_model(HtmlUI::NodeId p_node, Dictionary &r_model) const;
	// Where the element's start tag is in its document: {file, line, column}.
	Dictionary get_source_location(HtmlUI::NodeId p_node) const;
	Vector<Rect2> get_paint_flashes() const;
	const HtmlUI::OverdrawResult &get_overdraw() const;
	// Replaces the value of one declaration of a sheet the view uses (sheet_index: the index into the sheets in cascade order, as
	// get_matched_declarations() reports it) with new text, live. Returns an error message, empty when it worked.
	String edit_sheet_declaration(int p_sheet_index, int p_rule_index, int p_declaration_index, const String &p_value);
	// Replaces the whole text of a sheet the view uses (the Styles pane patches the file's text and hands the page the same text, so
	// renames, new declarations, switched-off declarations and new rules apply live too). Returns an error message, empty when it worked.
	String edit_sheet_source(int p_sheet_index, const String &p_text);
	// The author sheets in cascade order, for adding a rule: [{sheet_index, kind ("link" for a .css file, "style" for a <style> element),
	// file (the .css file, or the HTML file for a <style>), style_index (which <style> of the document, -1 for a file), text (the sheet's
	// source as the page has it now, for a sheet up to 256 KB)}].
	Array get_sheet_list() const;
	// What the ancestors' rules set that reaches the element (an inherited property, or a shorthand that sets one, or a custom property),
	// nearest ancestor first, for an "Inherited from" section of a Styles pane: [{node, tag, id, classes (space separated), entries (as
	// get_matched_declarations() lists them)}].
	Array get_inherited_declarations(const Ref<HtmlElement> &p_element);
	// The computed value (as text) of every property the engine has that is not empty, {name: value}.
	Dictionary get_computed_styles(const Ref<HtmlElement> &p_element);
	// The properties of get_computed_styles() whose value is the property's initial value, for a Computed pane that hides them until "Show all".
	PackedStringArray get_default_computed_properties(const Ref<HtmlElement> &p_element);
	// The views in the scene tree, for the inspector.
	static const LocalVector<HtmlView *> &get_live_views();
	Dictionary get_paint_stats() const;
	// Total live bytes allocated through the C heap (glibc mallinfo2(): uordblks + hblkhd), for benchmarking both Control and
	// HtmlView with third-party library allocations (HarfBuzz, ICU, FreeType, lexbor) included. Returns -1 where unavailable.
	static int64_t get_malloc_memory_usage();
	// Viewport::push_text_input() hands the text of a virtual keyboard's own input element to the focused control here.
	void _set_text(const String &p_text, bool p_emit_signal = false);
	// Tests (C++ and GDScript): play a composition into the focused field as the display server would report it, then send
	// MainLoop::NOTIFICATION_OS_IME_UPDATE (p_clause: where the clause being converted is, as (start, length) in the text);
	// an empty text (or _ime_test_end()) ends it. The display server is not asked again once either has been called.
	void _ime_test_set(const String &p_text, int p_clause_start = 0, int p_clause_length = 0);
	void _ime_test_end();
	// Pretends the virtual keyboard is p_height pixels tall (0: hidden, -1: ask the display server again).
	void _vk_test_set(int p_height);
	Ref<HtmlElement> get_focused_element();

	// Drag and drop (view/html_view_drag.cpp). A pick-up is the keyboard and gamepad way to drag: the element is carried,
	// focus navigation moves between the targets that accept it, put_down() drops it and cancel_drag() gives it up.
	bool is_dragging() const { return rare.is_made() && rare->drag_drop.is_active(); }
	void cancel_drag();
	bool pick_up(const Ref<HtmlElement> &p_element);
	bool put_down();
	void set_drag_ghost_opacity(float p_opacity) { drag_ghost_opacity = CLAMP(p_opacity, 0.0f, 1.0f); }
	float get_drag_ghost_opacity() const { return drag_ghost_opacity; }
	void set_drag_glide(double p_seconds) { drag_glide = MAX(p_seconds, 0.0); }
	double get_drag_glide() const { return drag_glide; }
	void set_drag_glide_msec(double p_msec) { set_drag_glide(p_msec / 1000.0); }
	double get_drag_glide_msec() const { return drag_glide * 1000.0; }
	void set_drag_weight(float p_weight) { drag_weight = CLAMP(p_weight, 0.0f, 1.0f); }
	float get_drag_weight() const { return drag_weight; }
	void set_drag_pull(float p_pull) { drag_pull = CLAMP(p_pull, 0.0f, 1.0f); }
	float get_drag_pull() const { return drag_pull; }
	// Scopes, screens, actions, prompts and gamepad comfort (view/html_view_scopes.cpp; DESIGN.md "Screens and input").
	void set_inert(bool p_inert);
	bool is_inert() const { return view_inert; }
	void set_external_action_routing(bool p_enabled) { external_action_routing = p_enabled; }
	// What the input recorder (HtmlUIRecorder, view/html_ui_recorder.cpp) listens with: told first of every event that reaches a view that
	// takes input, or an HtmlScreenStack (p_source), before the page sees it. Null, and so one test per event, while nothing records.
	typedef void (*InputTap)(::Node *p_source, const Ref<InputEvent> &p_event);
	static InputTap input_tap;
	void set_haptics_enabled(bool p_enabled) { haptics_enabled = p_enabled; }
	bool get_haptics_enabled() const { return haptics_enabled; }
	// UI sounds: HtmlSoundTheme, the bus and play_ui_sound (view/html_view_sound.cpp).
	void set_sound_theme(const Ref<HtmlSoundTheme> &p_theme) { sound_theme = p_theme; }
	Ref<HtmlSoundTheme> get_sound_theme() const { return sound_theme; }
	void set_sound_bus(const StringName &p_bus) { sound_bus = p_bus; }
	StringName get_sound_bus() const { return sound_bus; }
	void set_sounds_enabled(bool p_enabled) { sounds_enabled = p_enabled; }
	bool get_sounds_enabled() const { return sounds_enabled; }
	void set_reduced_sound(SoundPreference p_preference) {
		if (reduced_sound != p_preference) {
			reduced_sound = p_preference;
			queue_update(); // (-godot-prefers-reduced-sound) follows it
		}
	}
	SoundPreference get_reduced_sound() const { return reduced_sound; }
	// The typewriter and text effects (view/html_view_text_fx.cpp). register_text_effect() makes `-godot-text-effect: name(args)` run the
	// effect on every glyph; advance_typewriters() answers the player's accept: it goes on at a wait, or shows what is still being typed.
	void register_text_effect(const StringName &p_name, const Ref<HtmlTextEffect> &p_effect) { rare.make().text_fx.register_effect(p_name, p_effect); }
	void unregister_text_effect(const StringName &p_name) {
		if (rare.is_made()) {
			rare->text_fx.unregister_effect(p_name);
		}
	}
	bool advance_typewriters() { return rare.is_made() && rare->text_fx.advance_all(*this); }
	// The accept action (ui_accept, a pad's bottom face button, or ui_html_typewriter_accept when the project defines it) answers a running
	// typewriter on its own, unless the page handled the `action` event: the focused button does not also activate.
	void set_typewriter_accept(bool p_enabled) { typewriter_accept = p_enabled; }
	bool get_typewriter_accept() const { return typewriter_accept; }
	bool is_sound_reduced() const; // what the preference resolves to: the view's own, else the project's html_ui/accessibility/reduced_sound
	double get_ui_sound_clock() const { return ui_sound.clock; }
	static uint64_t get_sweep_asked_for_test() { return sweep_asked; }
	// The time the interaction windows run on (a double click's 600 ms, typing that is one undo step, the type-ahead buffer, how long a
	// validation bubble stays): the wall clock, or the view's own when its clock is manual, so a test that steps the view's time
	// gets the windows it stepped, not the ones the machine's speed happened to give.
	uint64_t interaction_msec() const { return (uint64_t)(pointers.now() * 1000.0); }
	StringName get_ui_sound_bus() const;
	bool play_ui_sound(const String &p_sound, float p_volume_db = 0.0f, float p_pitch_scale = 1.0f);
	// The stream a sound name or path plays here, or null: what a page's -godot-sound-* value, or play_ui_sound(), would play.
	Ref<AudioStream> get_ui_sound_stream(const String &p_sound) { return _ui_sound_stream(p_sound); }
	bool play_element_sound(HtmlUI::NodeId p_node, const String &p_event);
	void set_stick_scroll_enabled(bool p_enabled) { stick_scroll_enabled = p_enabled; }
	bool get_stick_scroll_enabled() const { return stick_scroll_enabled; }
	void set_stick_scroll_speed(float p_speed) { stick_scroll_speed = MAX(0.0f, p_speed); }
	float get_stick_scroll_speed() const { return stick_scroll_speed; }
	void set_virtual_cursor_enabled(bool p_enabled);
	bool get_virtual_cursor_enabled() const { return virtual_cursor_enabled; }
	void set_virtual_cursor_speed(float p_speed) { virtual_cursor_speed = MAX(0.0f, p_speed); }
	float get_virtual_cursor_speed() const { return virtual_cursor_speed; }
	void set_virtual_cursor_position(const Vector2 &p_position);
	Vector2 get_virtual_cursor_position() const { return cursor_pos; }
	// Routes an action as if the player pressed or released it: the `action` / `actionup` event reaches the focused element (or
	// the top modal dialog) and bubbles; what nothing handles runs the built-in behaviour (hold to confirm, dialog cancel,
	// the virtual cursor's click). True when something handled it.
	bool route_action(const StringName &p_action, bool p_pressed = true, float p_strength = 1.0f, bool p_echo = false, int p_player = 0);
	// Per-player focus for local co-op (view/html_view_players.cpp): player 0 is the keyboard, the mouse and every pad nobody holds.
	// A player from 1 to 7 given a pad has a focused element of its own, driven by that pad only.
	enum { MAX_PLAYERS = 8 };
	void set_player_device(int p_player, int p_device);
	int get_player_device(int p_player) const;
	int get_device_player(int p_device) const;
	PackedInt32Array get_players() const;
	void clear_players();
	Ref<HtmlElement> get_player_focused_element(int p_player);
	void set_player_focus(int p_player, const Ref<HtmlElement> &p_element);
	bool move_focus_for_player(Direction p_direction, int p_player = 0);
	bool focus_next_for_player(bool p_backward, int p_player = 0);
	// The player a pad event belongs to (0 for the keyboard, the mouse and a pad nobody holds); the recorder writes it with the step.
	int get_event_player(const Ref<InputEvent> &p_event) const { return _player_of_event(p_event); }
	// An action pressed or released as that player's pad does it: the action events, then the navigation (HtmlUITester::press_action).
	bool press_action_for_player(const StringName &p_action, bool p_pressed, int p_player);
	int get_active_player() const { return active_player; }
	bool has_players() const { return !player_focus.is_empty(); }
	// Escape / ui_cancel / the back button: the top modal dialog gets `cancel` and closes unless that is prevented; with none,
	// the document element gets `cancel`. True when something handled it.
	bool request_cancel();
	void haptic(const String &p_preset, int p_device = -1);
	// Adds the html_ui_scroll_* (right stick) and html_ui_cursor_* (left stick) actions to the InputMap when it lacks them.
	static void ensure_input_actions();
	static String get_input_device();
	static String get_gamepad_family();
	static void set_input_device(const String &p_device, const String &p_family = "generic");
	// While locked, what the player presses no longer changes the device (set_input_device() still does).
	static void set_input_device_locked(bool p_locked);
	static bool is_input_device_locked();
	bool is_animating() const { return animating; }
	// HDR UI brightness. paper_white is the luminance in nits the page's white is shown at on an HDR display (0: the project
	// setting html_ui/hdr/paper_white_nits, and at 0 there too the window's reference white, which is what an SDR page is).
	void set_paper_white(float p_nits);
	float get_paper_white() const { return paper_white; }
	// The factor the page is scaled by now: paper white over the window's reference luminance while the window's HDR output is on
	// and this view's viewport is a HDR 2D one; exactly 1 otherwise, so an SDR display is untouched.
	float get_hdr_multiplier() const { return hdr_multiplier; }
	// What a Control in a slot of the page is scaled by on top of its own modulate: the multiplier, or 1 when it is not scaled.
	float get_slot_brightness(const Control *p_control) const { return p_control && hdr_scaled_slots.has(p_control->get_instance_id()) ? hdr_multiplier : 1.0f; }
	static float compute_hdr_multiplier(float p_paper_white_nits, float p_reference_nits, bool p_hdr_output);
	// Tests: answer as if the window's HDR output were on/off with this reference luminance (p_active false: ask the display again).
	void set_hdr_test_environment(bool p_active, bool p_enabled = false, float p_reference_nits = 0.0f);
	void note_input_event(const Ref<InputEvent> &p_event);
	virtual void input(const Ref<InputEvent> &p_event) override;

	// Popovers (HtmlElement.show_popover / hide_popover / toggle_popover, the popover attribute, popovertarget).
	bool popover_show(HtmlUI::NodeId p_popover, HtmlUI::NodeId p_invoker = HtmlUI::INVALID_NODE);
	bool popover_hide(HtmlUI::NodeId p_popover);
	bool popover_toggle(HtmlUI::NodeId p_popover, int p_force = -1, HtmlUI::NodeId p_invoker = HtmlUI::INVALID_NODE);
	bool popover_is_open(HtmlUI::NodeId p_popover) const;
	String popover_get_type(HtmlUI::NodeId p_popover) const;

	// Dialogs (HtmlElement.show / show_modal / close).
	void dialog_show(HtmlUI::NodeId p_dialog, bool p_modal);
	void dialog_close(HtmlUI::NodeId p_dialog, const String *p_return_value = nullptr);
	String dialog_get_return_value(HtmlUI::NodeId p_dialog) const;
	void dialog_set_return_value(HtmlUI::NodeId p_dialog, const String &p_value);
	bool dialog_is_open(HtmlUI::NodeId p_dialog) const;
	bool dialog_is_modal(HtmlUI::NodeId p_dialog) const;
	int get_modal_count() const { return modals.size(); }
	bool is_node_inert(HtmlUI::NodeId p_node) const { return _is_inert(p_node); }
	bool is_hold_active() const { return hold.active; }
	// Public entry for an HtmlScreenStack, which turns the input events into actions itself.
	bool dispatch_action(const StringName &p_action, bool p_pressed, bool p_echo, float p_strength, const Ref<InputEvent> &p_event);
	// Focuses the first element of the tab order (or the first `autofocus` one) when nothing is focused. The focus ring shows
	// when p_visible.
	void focus_first(bool p_visible);

	void set_scroll_offset(const Vector2 &p_offset);
	void set_scrollbar_style(ScrollbarStyle p_style);
	ScrollbarStyle get_scrollbar_style() const { return scrollbar_style; }
	// Scrolls the document, or the scroll container of an element (INVALID_NODE is the document), to or by an offset. A container that snaps
	// ends on a snap position, as input does.
	void scroll_to(const Vector2 &p_position, ScrollBehavior p_behavior = SCROLL_BEHAVIOR_AUTO) { scroll_node_to(HtmlUI::INVALID_NODE, p_position, p_behavior); }
	void scroll_by(const Vector2 &p_delta, ScrollBehavior p_behavior = SCROLL_BEHAVIOR_AUTO) { scroll_node_by(HtmlUI::INVALID_NODE, p_delta, p_behavior); }
	void scroll_node_to(HtmlUI::NodeId p_node, const Vector2 &p_position, ScrollBehavior p_behavior);
	void scroll_node_by(HtmlUI::NodeId p_node, const Vector2 &p_delta, ScrollBehavior p_behavior);
	Vector2 get_node_scroll(HtmlUI::NodeId p_node); // scrollLeft and scrollTop
	Vector2 get_node_scroll_size(HtmlUI::NodeId p_node); // scrollWidth and scrollHeight
	Vector2 get_node_client_size(HtmlUI::NodeId p_node); // clientWidth and clientHeight: what the scrollbars leave
	Vector2 get_scroll_offset() const { return document_scroll + _scroll_origin(0); } // scrollX and scrollY

	// Limits and sandbox: what user and mod content may cost and read. The defaults are the html_ui/limits/* and
	// html_ui/security/* project settings.
#define HTML_VIEW_LIMIT_ACCESSORS(m_name) \
	void set_##m_name(int p_value) { \
		limits.m_name = p_value; \
		_limits_changed(); \
	} \
	int get_##m_name() const { \
		return limits.m_name; \
	}
	HTML_VIEW_LIMIT_ACCESSORS(max_dom_nodes)
	HTML_VIEW_LIMIT_ACCESSORS(max_dom_depth)
	HTML_VIEW_LIMIT_ACCESSORS(max_stylesheet_bytes)
	HTML_VIEW_LIMIT_ACCESSORS(max_style_rules)
	HTML_VIEW_LIMIT_ACCESSORS(max_selector_complexity)
	HTML_VIEW_LIMIT_ACCESSORS(max_import_depth)
	HTML_VIEW_LIMIT_ACCESSORS(max_image_dimension)
	HTML_VIEW_LIMIT_ACCESSORS(max_image_pixels)
	HTML_VIEW_LIMIT_ACCESSORS(max_images)
	HTML_VIEW_LIMIT_ACCESSORS(max_animations)
	HTML_VIEW_LIMIT_ACCESSORS(max_svg_cache_bytes)
	HTML_VIEW_LIMIT_ACCESSORS(max_iframe_depth)
	HTML_VIEW_LIMIT_ACCESSORS(update_budget_ms)
#undef HTML_VIEW_LIMIT_ACCESSORS
	void set_sandbox(bool p_sandbox);
	bool get_sandbox() const { return limits.sandbox; }
	// The id of the mod this view shows (HtmlMod::load_page), or empty: a view with a scope expands only that mod's components and the
	// game's own, not another mod's (task 798). Not bound: the loader sets it.
	void set_component_scope(const String &p_mod) { component_scope = p_mod; }
	const String &get_component_scope() const { return component_scope; }
	// Says that the next load_html_string() loads a page of the mod p_mod (view/html_mods.cpp).
	void set_next_mod_page(const String &p_mod, bool p_confined) {
		mod_page_next = p_mod;
		mod_page_next_confined = p_confined;
	}
	// The mod whose page the document is, empty for any other page: its components' markup is live only there (task 823).
	const String &get_mod_page() const { return mod_page; }
	bool is_mod_page_confined() const { return mod_page_confined; }
	// The sandbox's call check (DESIGN.md "Limits and sandbox"): whether a page expression or an on:* handler may call p_method on
	// p_receiver. A sandboxed page may call methods its own view, component or model scripts define (on p_instance, the object a bare
	// name is looked up on, or the view or its scene owner), anything on the page's own HtmlEvent and HtmlElement objects, and the methods
	// of plain values (a String, an Array); never a method of another object (an engine singleton, an autoload, a node), and never
	// with a Callable or Signal as argument, or on one. Always true when the view is not sandboxed.
	// An Object an element or event is given as an argument (also inside an Array or Dictionary) must be an HtmlElement or HtmlEvent, an
	// object with a script (the game's own: the model, a component, an item of the model), or a singleton the game lists in
	// sandbox_allowed_calls; an engine singleton or a bare engine object is refused, so `set_model(...)` and `call('set_model', ...)`
	// cannot aim a binding at one (task 777).
	bool sandbox_allows_call(const Variant &p_receiver, const StringName &p_method, const Variant **p_args, int p_argc, Object *p_instance, String &r_reason) const;
	// The same check for the global utility functions an expression can call (instance_from_id(), str_to_var(), ...): the ones that
	// make or find an object are refused in a sandboxed page, and so are the ones that change state shared with the game (seed(),
	// randomize()). Always true when the view is not sandboxed.
	bool sandbox_allows_function(const StringName &p_function, String &r_reason) const;
	// Tells the console, once per key, what a sandboxed page asked for that was refused and why.
	void sandbox_blocked(const String &p_key, const String &p_text);
	void set_allowed_roots(const PackedStringArray &p_roots);
	PackedStringArray get_allowed_roots() const;
	// The sandbox's allow lists (DESIGN.md "Limits and sandbox"): the file types a sandboxed page may load (png, css, ...) and the
	// extra calls it may make ("GameState", "GameState.add_coins": an autoload or engine singleton, whole or one method).
	void set_sandbox_file_types(const PackedStringArray &p_types);
	PackedStringArray get_sandbox_file_types() const;
	void set_sandbox_allowed_calls(const PackedStringArray &p_calls);
	PackedStringArray get_sandbox_allowed_calls() const;
	// Whether sandbox_allowed_calls names the autoload or engine singleton p_name (whole, or one of its methods): a sandboxed page
	// may then read it by name. A name that is not there, or not listed, stays refused.
	bool sandbox_lists_global(const StringName &p_name) const;
	const HtmlUI::Limits &get_limits() const { return limits; }
	const HtmlUI::ResourceGate &get_resource_gate() const { return gate; }
	// The element under a point of the view (elementFromPoint), null over nothing.
	Ref<HtmlElement> get_element_at_point(const Vector2 &p_point);
	// Manual clock: the view stops running its own frames (animations, transitions, caret, long presses, drags) and moves only when
	// process_frame_for_test() or HtmlUITester say so, which makes a run repeatable. Off by default.
	bool is_animating_for_test() const { return animating; }
	void set_manual_clock(bool p_manual);
	bool is_manual_clock() const { return manual_clock; }
	// True while an update that ran over update_budget_ms keeps the page as it was last drawn.
	bool is_update_suspended() const { return update_suspended; }
	// ---- Accessibility (view/html_view_accessibility.cpp; DESIGN.md "Accessibility") ----
	void set_theme_variant(const String &p_variant);
	String get_theme_variant() const { return theme_variant; }
	// The variant names the page's own style sheets have rules for ([data-theme="x"], prefers-color-scheme, prefers-contrast).
	PackedStringArray get_theme_variants() const;
	static void collect_page_theme_variants(HashSet<String> &r_variants);
	// The @font-face rules of the page's own sheets (<style> and linked), with the file they came from: the document's for an inline one.
	void collect_font_faces(Vector<HtmlUI::StylesheetFontFace> &r_faces) const;
	void set_color_scheme(ColorScheme p_scheme);
	ColorScheme get_color_scheme() const { return color_scheme; }
	void set_reduced_motion(MotionPreference p_preference);
	MotionPreference get_reduced_motion() const { return reduced_motion; }
	const String &get_final_text(HtmlUI::NodeId p_text) const { return bindings.get_final_text(dom, p_text); }
	bool is_reduced_motion_active() const { return _make_environment().prefers_reduced_motion; } // what the page sees, the system's answer included
	void set_contrast(ContrastPreference p_preference);
	ContrastPreference get_contrast() const { return contrast; }
	void set_forced_colors(ForcedColors p_mode);
	ForcedColors get_forced_colors() const { return forced_colors; }
	void set_text_scale(float p_scale);
	float get_text_scale() const { return text_scale; }
	// Not bound: the editor's preview matrix only. p_device and p_family are HtmlInputDevice values; -1 follows the real device again.
	void set_preview_input_device(int p_device, int p_family = 0);
	// env(name): `safe-area-inset-top|right|bottom|left` from the display's safe area (cut-outs, rounded corners, a TV's
	// overscan) as far as it overlaps this view, `titlebar-area-x|y|width|height` when the window extends into its title bar and
	// `keyboard-inset-*` while the on-screen keyboard is up. set_env_variable() adds or replaces a variable (a console's
	// title-safe area, say) with CSS text such as "24px"; an empty value takes it away again.
	void set_raster_scale(float p_scale); // device pixels per CSS px for SVG; 0 follows the display and the canvas scale
	float get_raster_scale() const { return raster_scale_override; }
	void set_env_variable(const String &p_name, const String &p_value);
	String get_env_variable(const String &p_name) const;
	void set_min_font_size(float p_size);
	float get_min_font_size() const { return min_font_size; }
	void set_color_vision(ColorVision p_mode);
	ColorVision get_color_vision() const { return color_vision; }
	void set_color_vision_correction(bool p_correct);
	bool get_color_vision_correction() const { return color_vision_correction; }
	void refresh_accessibility_settings() { _refresh_accessibility_settings(); } // after changing html_ui/accessibility/* from script
	Array audit_accessibility();
	Dictionary get_accessibility_tree();
	String get_accessibility_tree_text();
	void announce(const String &p_text, bool p_assertive = false);
	HtmlUI::Accessibility &get_accessibility() { return a11y_made(); }
	bool has_accessibility_state() const { return a11y_box.is_made(); } // tests: a view no screen reader reads never makes it
	// What a screen reader asked an element to do (the callable behind each accessibility action).
	void _accessibility_action(const Variant &p_data, int64_t p_node, int64_t p_generation, int p_action);

	// ---- Native API (HtmlElement, tests, other packages) ----
	HtmlUI::Dom &get_dom() { return dom; }
	const HtmlUI::Dom &get_dom() const { return dom; }
	const HtmlUI::LayoutTree &get_layout_tree() const { return layout_tree; }
	const HtmlUI::DisplayList &get_display_list() const {
		display_list.ensure_flat();
		return display_list;
	}
	const HtmlUI::DisplayList &get_display_list_raw() const { return display_list; } // tests: inspect retained chunks without triggering ensure_flat()
	bool display_list_uses_time() const { return display_list.uses_time; }
	const HtmlUI::CullCache &get_cull_cache() const { return cull_cache; }
	const HtmlUI::PaintCache &get_paint_cache() const { return paint_cache; } // tests
	HtmlUI::PaintCache &get_paint_cache_mut() { return paint_cache; } // tests
	uint32_t get_a11y_dirty_marks_for_test() const { return a11y_box.is_made() ? a11y_box->get_dirty_marks_for_test() : 0; } // how often something asked for an accessibility rebuild
	const HtmlUI::ViewTransitions &view_transitions_for_test() const { return view_transitions; }
	HtmlUI::ViewTransitions &view_transitions_for_test() { return view_transitions; }
	uint64_t get_display_list_serial_for_test() const { return display_list_serial; } // tests: how many display lists were built (a frame that builds none leaves it)
	HtmlUI::StyleEngine &get_style_engine() { return style_engine; }
	HtmlUI::FormControls &get_forms() { return forms; }
	HtmlUI::ViewComponents &get_components() { return components; }
	HtmlUI::DragDrop &get_drag_drop() { return rare.make().drag_drop; }
	bool has_rare_state() const { return rare.is_made(); } // whether the record of rarely used state was made (tests: a plain view must not)
	HtmlUI::DragDrop *peek_drag_drop() { return rare.is_made() ? &rare->drag_drop : nullptr; } // for what runs for every view: it does not make the drag state
	HtmlUI::Pointers &get_pointers() { return pointers; }
	const HtmlUI::StyleResult &get_style_result() const { return style_result; }
	HtmlUI::CanvasPainter &get_painter() { return painter; }
	void sync_canvas_item_state_for_test() { _sync_canvas_item_state(); } // what the view does every frame outside a tree
	Size2 measure_min_size_for_test() {
		_update_min_size(false);
		return min_size_cache;
	} // measured by a second layout whatever the width (test seam)
	uint32_t get_min_size_derived_count() const { return min_size_derived; } // measurements taken from the main layout instead of a second one (test seam)
	Size2 get_measured_min_size() const { return min_size_cache; } // what get_minimum_size() answers, without the Control's cache
	uint32_t get_epoch() const { return epoch; }
	// An edit on its way (DevTools sends a value with every key): what it makes wrong is not told, then or later.
	void set_css_warnings_quiet(bool p_quiet) { css_warnings_quiet = p_quiet; }
	const String &get_parsed_source() const { return html_source; } // The text the document was parsed from.
	String get_base_path() const { return base_path; }
	// The console (DESIGN.md, "The console"): what went wrong in this page, above all in its event handlers.
	HtmlUI::HtmlConsole &get_console() { return console; }
	const HtmlUI::HtmlConsole &get_console() const { return console; }
	// Adds an entry about the page itself (a binding that cannot be read, a file that is missing). p_line is 1-based, 0 when not known.
	void console_page_entry(HtmlUI::HtmlConsole::Level p_level, const String &p_text, const String &p_file = String(), int p_line = 0, HtmlUI::NodeId p_node = HtmlUI::INVALID_NODE);
	// Tells the author a problem of the page in the one format (dom/html_message.h: page, line, column, what, what to do): a console entry
	// and one line in the log however often it repeats (the console counts the repeats). Level warning is a warning, error an error;
	// a view in bind_preview mode (the page check, the editor's preview) logs verbose only. Task 646.
	void report_problem(HtmlUI::HtmlConsole::Level p_level, const String &p_file, int p_line, int p_column, HtmlUI::NodeId p_node, const String &p_subject, const String &p_what, const String &p_fix);
	// The 1-based line and column of an element's start tag (p_attribute empty) or of the value of one of its attributes, in the page's own
	// text. False, and 0 and 0, when the source does not say (an element a script made, a component's template, innerHTML).
	bool source_place(HtmlUI::NodeId p_node, const StringName &p_attribute, int &r_line, int &r_column) const;

	// Test seam: stands in for what the display server answers about the virtual keyboard (the IME ones are in Rare).
	int vk_height_override = -1;

	// p_generation == UINT32_MAX means "the node's current generation" (a fresh lookup).
	Ref<HtmlElement> get_element_handle(HtmlUI::NodeId p_node, uint32_t p_generation = UINT32_MAX);
	Ref<HtmlAnimation> get_animation_handle(HtmlUI::NodeId p_node, uint32_t p_uid, HtmlUI::AnimationHandle::Kind p_kind);
	// document.getAnimations() and document.timeline.currentTime (ms).
	TypedArray<HtmlAnimation> get_animations();
	double get_timeline_time() const;
	// The `css/#id/<property>` properties of the elements that have an id, as the editor lists them for the animation track picker.
	void list_css_properties(List<PropertyInfo> *p_list) const;
	bool is_handle_valid(HtmlUI::NodeId p_node, uint32_t p_generation, uint32_t p_epoch) const;

	// Dispatches a prepared event (DOM Standard section 2.9). Returns false when preventDefault() was called.
	bool dispatch_event(const Ref<HtmlEvent> &p_event, HtmlUI::NodeId p_target);
	void add_listener(HtmlUI::NodeId p_node, const StringName &p_type, const Callable &p_callable, bool p_capture);
	void remove_listener(HtmlUI::NodeId p_node, const StringName &p_type, const Callable &p_callable, bool p_capture);

	void focus_node(HtmlUI::NodeId p_node, bool p_focus_visible = false);
	void _show_focus_ring(); // :focus-visible on what has the focus already (a key or a pad push that moved nothing)
	void _focus_node(HtmlUI::NodeId p_node, bool p_focus_visible, bool p_update); // p_update: run the pending pass first (see _mouse_button())
	void blur_node(HtmlUI::NodeId p_node);
	HtmlUI::NodeId get_focused_node() const { return _alive(focused) ? focused.id : HtmlUI::INVALID_NODE; }
	void click_node(HtmlUI::NodeId p_node);
	bool navigate_tab(bool p_backward);
	bool navigate_spatial(Direction p_direction);
	void scroll_node_into_view(HtmlUI::NodeId p_node, bool p_align_start = false);
	// The HTML "ancestor revealing algorithm": every inclusive ancestor of p_node that has hidden="until-found" gets a bubbling
	// `beforematch` event (the nearest first, while it still has the attribute), then loses the attribute; every closed <details> above it
	// opens (and fires `toggle`). Run by what finds content in this engine: a fragment navigation (a click on `<a href="#id">`,
	// scroll_to_fragment(), a `#fragment` in the base path given to load_html_string()) and find in page (find_text(), for a match in hidden text).
	void _reveal_ancestors(HtmlUI::NodeId p_node);
	// Find in page (view/html_view_find.cpp). find_text() looks for the text in what the page shows (case-insensitively unless asked
	// otherwise), highlights every match (yellow, the current one orange) and goes to the first one: it is revealed as a fragment target is
	// (hidden=until-found, a closed <details>, content-visibility: auto) and scrolled to the middle of the view. Returns the number of
	// matches. find_next() and find_previous() move the current match, wrapping round, and return its index (-1 with no matches);
	// clear_find() takes the highlights away. The matches are looked for again after every layout, so they follow the page's changes.
	// `find_changed(index, count)` is emitted when the current match or the count changes.
	int find_text(const String &p_text, bool p_case_sensitive = false);
	int find_next();
	int find_previous();
	void clear_find();
	int get_find_match_count() const { return find.matches.size(); }
	int get_find_current_index() const { return find.current; }
	// The rectangles of a match in the view's coordinates as drawn (scroll applied): one for each line it is on. Empty for an index
	// out of range and for a match whose text is not laid out (it is until the match is made current).
	Vector<Rect2> get_find_match_rects(int p_index) const;
	TypedArray<Rect2> _get_find_match_rects(int p_index) const; // the script binding of get_find_match_rects()
	// A fragment navigation within the document (HTML "navigate to a fragment"): the element whose id (or <a name>) is p_fragment becomes
	// the :target, is revealed (_reveal_ancestors) and scrolled to the top of the view; an empty fragment or "top" with no such element
	// scrolls to the top of the document. False when nothing matches (the :target is then cleared, as in a browser).
	bool scroll_to_fragment(const String &p_fragment);
	// Border box of the element's principal box, in the view's coordinates as drawn (scroll applied) or page space.
	Rect2 get_node_rect(HtmlUI::NodeId p_node, bool p_apply_scroll = true);
	Rect2 get_node_transformed_rect(HtmlUI::NodeId p_node);
	// Call before destroying nodes from script: drops listeners, focus, hover and scroll state that refer to the subtree.
	void notify_subtree_removed(HtmlUI::NodeId p_root);
	// HtmlElement.remove(): out of the page but alive, to be put back.
	void detach_element(HtmlUI::NodeId p_node);
	void element_attached(HtmlUI::NodeId p_node) { detached.erase(p_node); }
	void element_handle_released(HtmlUI::NodeId p_node);
	void free_detached_elements();
	// Marks a style/link element change: the sheets are collected again before the next update.
	void note_node_changed(HtmlUI::NodeId p_node);
	void note_sheets_inserted(HtmlUI::NodeId p_root); // nodes that came into the page: a <style> or <link> anywhere in them
	void queue_update();
	void queue_update_for_dom(); // queue_update() for a write to the DOM (the update that follows has nothing more to find than that)
	// Whether a mutation made through the API changed anything the sheets depend on.
	void invalidate_sheets() {
		sheets_dirty = true;
		queue_update();
	}
	static bool sheet_edits_incremental; // (tests) false: every edit of a sheet or a theme value restyles the whole page, as it did before task 688
	static uint64_t get_input_action_checks_for_test(); // how often a frame or an event looked the html_ui input actions up (process-wide)
	uint32_t get_events_made_for_test() const { return events_made; } // every DOM event built so far, by any path (one nothing listens to is not)
	uint64_t get_handler_compiles_for_test() const { return bindings.get_stats().handler_compiles; } // on: handler receivers and arguments compiled so far
	uint32_t get_mouse_events_made_for_test() const { return mouse_events_made; } // pointer and mouse DOM events built so far (one nothing listens to is not)
	HtmlUI::BoxId hit_box_for_test(const Vector2 &p_pos) const { return _hit_box(p_pos); } // through the memo
	bool has_point_for_test(const Point2 &p_point) const { return has_point(p_point); } // what Godot asks first to find the Control under the mouse
	uint64_t get_lottie_visibility_tests_for_test() const { return media.get_lottie_visibility_tests(); }
	HtmlUI::TouchSelection &touch_selection_for_test() { return rare.make().touch_selection; }
	void process_frame_for_test(double p_delta) {
		pointers.advance_test_clock(p_delta);
		_frame(p_delta);
	}

	HtmlView();
	~HtmlView();

public:
	// Deprecated names (html_deprecation.h).
	void _process_frame_for_test_msec(double p_msec) { process_frame_for_test(p_msec / 1000.0); }

public:
	// Deprecated names (html_deprecation.h).
	Ref<HtmlElement> get_focused_element_of(int p_player) { return p_player == 0 ? get_focused_element() : get_player_focused_element(p_player); }

public:
	// Deprecated names (html_deprecation.h).
	bool _deprecated_get_user_agent_stylesheet() const {
		HtmlUI::warn_deprecated("HtmlView.get_user_agent_stylesheet()", "is_user_agent_stylesheet()");
		return get_user_agent_stylesheet();
	}
	bool _deprecated_get_script_handlers_enabled() const {
		HtmlUI::warn_deprecated("HtmlView.get_script_handlers_enabled()", "is_script_handlers_enabled()");
		return get_script_handlers_enabled();
	}
	bool _deprecated_get_focus_on_click() const {
		HtmlUI::warn_deprecated("HtmlView.get_focus_on_click()", "is_focus_on_click()");
		return get_focus_on_click();
	}
	bool _deprecated_get_mouse_passthrough_empty() const {
		HtmlUI::warn_deprecated("HtmlView.get_mouse_passthrough_empty()", "is_mouse_passthrough_empty()");
		return get_mouse_passthrough_empty();
	}
	bool _deprecated_get_title_tooltips() const {
		HtmlUI::warn_deprecated("HtmlView.get_title_tooltips()", "is_title_tooltips()");
		return get_title_tooltips();
	}
	bool _deprecated_get_popups_leave_view() const {
		HtmlUI::warn_deprecated("HtmlView.get_popups_leave_view()", "is_popups_leave_view()");
		return get_popups_leave_view();
	}
	bool _deprecated_get_touch_text_selection() const {
		HtmlUI::warn_deprecated("HtmlView.get_touch_text_selection()", "is_touch_text_selection()");
		return get_touch_text_selection();
	}
	bool _deprecated_get_mouse_text_selection() const {
		HtmlUI::warn_deprecated("HtmlView.get_mouse_text_selection()", "is_mouse_text_selection()");
		return get_mouse_text_selection();
	}
	bool _deprecated_get_report_text_overflow() const {
		HtmlUI::warn_deprecated("HtmlView.get_report_text_overflow()", "is_report_text_overflow()");
		return get_report_text_overflow();
	}
	bool _deprecated_get_auto_lang() const {
		HtmlUI::warn_deprecated("HtmlView.get_auto_lang()", "is_auto_lang()");
		return get_auto_lang();
	}
	bool _deprecated_get_auto_direction() const {
		HtmlUI::warn_deprecated("HtmlView.get_auto_direction()", "is_auto_direction()");
		return get_auto_direction();
	}
	bool _deprecated_get_async_image_decode() const {
		HtmlUI::warn_deprecated("HtmlView.get_async_image_decode()", "is_async_image_decode()");
		return get_async_image_decode();
	}
	bool _deprecated_get_bind_poll() const {
		HtmlUI::warn_deprecated("HtmlView.get_bind_poll()", "is_bind_poll()");
		return get_bind_poll();
	}
	bool _deprecated_get_bind_preview() const {
		HtmlUI::warn_deprecated("HtmlView.get_bind_preview()", "is_bind_preview()");
		return get_bind_preview();
	}
	bool _deprecated_get_haptics_enabled() const {
		HtmlUI::warn_deprecated("HtmlView.get_haptics_enabled()", "is_haptics_enabled()");
		return get_haptics_enabled();
	}
	bool _deprecated_get_stick_scroll_enabled() const {
		HtmlUI::warn_deprecated("HtmlView.get_stick_scroll_enabled()", "is_stick_scroll_enabled()");
		return get_stick_scroll_enabled();
	}
	bool _deprecated_get_virtual_cursor_enabled() const {
		HtmlUI::warn_deprecated("HtmlView.get_virtual_cursor_enabled()", "is_virtual_cursor_enabled()");
		return get_virtual_cursor_enabled();
	}
	bool _deprecated_get_sandbox() const {
		HtmlUI::warn_deprecated("HtmlView.get_sandbox()", "is_sandbox()");
		return get_sandbox();
	}
	bool _deprecated_get_color_vision_correction() const {
		HtmlUI::warn_deprecated("HtmlView.get_color_vision_correction()", "is_color_vision_correction()");
		return get_color_vision_correction();
	}
	bool _deprecated_get_sounds_enabled() const {
		HtmlUI::warn_deprecated("HtmlView.get_sounds_enabled()", "is_sounds_enabled()");
		return get_sounds_enabled();
	}
	bool _deprecated_get_typewriter_accept() const {
		HtmlUI::warn_deprecated("HtmlView.get_typewriter_accept()", "is_typewriter_accept()");
		return get_typewriter_accept();
	}
	void _deprecated_set_content_minimum_size(bool p_enabled) {
		HtmlUI::warn_deprecated("HtmlView.set_content_minimum_size()", "set_fit_content()");
		set_content_minimum_size(p_enabled);
	}
	bool _deprecated_get_content_minimum_size() const {
		HtmlUI::warn_deprecated("HtmlView.get_content_minimum_size()", "is_fit_content()");
		return get_content_minimum_size();
	}
	void _deprecated_process_frame_for_test(double p_msec) {
		HtmlUI::warn_deprecated("HtmlView.process_frame_for_test()", "HtmlUITester.step()");
		_process_frame_for_test_msec(p_msec);
	}
	void _deprecated_set_manual_clock(bool p_manual) {
		HtmlUI::warn_deprecated("HtmlView.set_manual_clock()", "HtmlUITester");
		set_manual_clock(p_manual);
	}
	bool _deprecated_is_manual_clock() const {
		HtmlUI::warn_deprecated("HtmlView.is_manual_clock()", "HtmlUITester");
		return is_manual_clock();
	}
	Dictionary _deprecated_dump_layout() {
		HtmlUI::warn_deprecated("HtmlView.dump_layout()", "nothing (engine debugging)");
		return dump_layout();
	}
	static int64_t _deprecated_get_malloc_memory_usage() {
		HtmlUI::warn_deprecated("HtmlView.get_malloc_memory_usage()", "Performance (engine debugging only)");
		return get_malloc_memory_usage();
	}
	static float _deprecated_compute_hdr_multiplier(float p_paper_white_nits, float p_reference_nits, bool p_hdr_output) {
		HtmlUI::warn_deprecated("HtmlView.compute_hdr_multiplier()", "get_hdr_multiplier()");
		return compute_hdr_multiplier(p_paper_white_nits, p_reference_nits, p_hdr_output);
	}
	Dictionary _deprecated_get_update_timings() const {
		HtmlUI::warn_deprecated("HtmlView.get_update_timings()", "get_update_stats()");
		return get_update_timings();
	}
	Ref<HtmlElement> _deprecated_get_element_at(const Vector2 &p_point) {
		HtmlUI::warn_deprecated("HtmlView.get_element_at()", "get_element_at_point()");
		return get_element_at(p_point);
	}
	Ref<HtmlElement> _deprecated_get_player_focused_element(int p_player) {
		HtmlUI::warn_deprecated("HtmlView.get_player_focused_element()", "get_focused_element(player)");
		return get_player_focused_element(p_player);
	}

public:
	// Deprecated names (html_deprecation.h).
	Error _register_property_bound(const String &p_name, const String &p_syntax, bool p_inherits, const Variant &p_initial_value) {
		const String error = register_property(p_name, p_syntax, p_inherits, p_initial_value);
		if (error.is_empty()) {
			return OK;
		}
		ERR_PRINT(error);
		return error.begins_with("InvalidModificationError") ? ERR_ALREADY_EXISTS : ERR_PARSE_ERROR;
	}

public:
	// Deprecated names (html_deprecation.h).
	Dictionary _deprecated_get_computed_styles(const Ref<HtmlElement> &p_element) {
		HtmlUI::warn_deprecated("HtmlView.get_computed_styles()", "HtmlElement.get_computed_styles()");
		return get_computed_styles(p_element);
	}
	String _deprecated_get_part_computed_style(const Ref<HtmlElement> &p_element, const String &p_part, const String &p_property) {
		HtmlUI::warn_deprecated("HtmlView.get_part_computed_style()", "HtmlElement.get_part_computed_style()");
		return get_part_computed_style(p_element, p_part, p_property);
	}
	Array _deprecated_get_matched_declarations(const Ref<HtmlElement> &p_element) {
		HtmlUI::warn_deprecated("HtmlView.get_matched_declarations()", "HtmlElement.get_matched_declarations()");
		return get_matched_declarations(p_element);
	}
	Array _deprecated_get_inherited_declarations(const Ref<HtmlElement> &p_element) {
		HtmlUI::warn_deprecated("HtmlView.get_inherited_declarations()", "HtmlElement.get_inherited_declarations()");
		return get_inherited_declarations(p_element);
	}
	PackedStringArray _deprecated_get_default_computed_properties(const Ref<HtmlElement> &p_element) {
		HtmlUI::warn_deprecated("HtmlView.get_default_computed_properties()", "HtmlElement.get_default_computed_properties()");
		return get_default_computed_properties(p_element);
	}
	String _deprecated_get_computed_style(const Ref<HtmlElement> &p_element, const String &p_property) {
		HtmlUI::warn_deprecated("HtmlView.get_computed_style()", "HtmlElement.get_computed_style()");
		return get_computed_style(p_element, p_property);
	}

public:
	// Deprecated names (html_deprecation.h).
	TypedArray<Dictionary> _get_css_warnings_typed() { return TypedArray<Dictionary>(get_css_warnings()); }

public:
	// Deprecated names (html_deprecation.h).
	TypedArray<Dictionary> _audit_accessibility_typed() { return TypedArray<Dictionary>(audit_accessibility()); }

public:
	// Deprecated names (html_deprecation.h).
	TypedArray<Dictionary> _find_text_overflows_typed() const { return TypedArray<Dictionary>(find_text_overflows()); }

public:
	// Deprecated names (html_deprecation.h).
	TypedArray<Dictionary> _get_model_history_typed(int64_t p_since) const { return TypedArray<Dictionary>(get_model_history(p_since)); }

public:
	// Deprecated names (html_deprecation.h).
	TypedArray<Dictionary> _get_sheet_list_typed() const { return TypedArray<Dictionary>(get_sheet_list()); }

public:
	// Deprecated names (html_deprecation.h).
	static void _deprecated_set_fallback_fonts(const TypedArray<Font> &p_fonts, const String &p_language) {
		HtmlUI::warn_deprecated("HtmlView.set_fallback_fonts()", "HtmlUI.set_fallback_fonts()");
		set_fallback_fonts(p_fonts, p_language);
	}
	static void _deprecated_clear_fallback_fonts() {
		HtmlUI::warn_deprecated("HtmlView.clear_fallback_fonts()", "HtmlUI.clear_fallback_fonts()");
		clear_fallback_fonts();
	}
	static void _deprecated_set_emoji_font(const Ref<Font> &p_font) {
		HtmlUI::warn_deprecated("HtmlView.set_emoji_font()", "HtmlUI.set_emoji_font()");
		set_emoji_font(p_font);
	}
	static void _deprecated_set_system_fonts_enabled(bool p_enabled) {
		HtmlUI::warn_deprecated("HtmlView.set_system_fonts_enabled()", "HtmlUI.set_system_fonts_enabled()");
		set_system_fonts_enabled(p_enabled);
	}
	static bool _deprecated_is_system_fonts_enabled() {
		HtmlUI::warn_deprecated("HtmlView.is_system_fonts_enabled()", "HtmlUI.is_system_fonts_enabled()");
		return is_system_fonts_enabled();
	}
	static void _deprecated_set_hyphenation_dictionary(const String &p_language, const String &p_patterns) {
		HtmlUI::warn_deprecated("HtmlView.set_hyphenation_dictionary()", "HtmlUI.set_hyphenation_dictionary()");
		set_hyphenation_dictionary(p_language, p_patterns);
	}
	static void _deprecated_clear_hyphenation_dictionaries() {
		HtmlUI::warn_deprecated("HtmlView.clear_hyphenation_dictionaries()", "HtmlUI.clear_hyphenation_dictionaries()");
		clear_hyphenation_dictionaries();
	}
	static String _deprecated_format_number(double p_value, int p_decimals, const String &p_locale) {
		HtmlUI::warn_deprecated("HtmlView.format_number()", "HtmlUI.format_number()");
		return format_number(p_value, p_decimals, p_locale);
	}
	static String _deprecated_format_percent(double p_fraction, int p_decimals, const String &p_locale) {
		HtmlUI::warn_deprecated("HtmlView.format_percent()", "HtmlUI.format_percent()");
		return format_percent(p_fraction, p_decimals, p_locale);
	}
	static String _deprecated_format_date(double p_unix_time, const String &p_style, const String &p_locale) {
		HtmlUI::warn_deprecated("HtmlView.format_date()", "HtmlUI.format_date()");
		return format_date(p_unix_time, p_style, p_locale);
	}
	static String _deprecated_format_currency(double p_value, const String &p_currency, const String &p_style, const String &p_locale) {
		HtmlUI::warn_deprecated("HtmlView.format_currency()", "HtmlUI.format_currency()");
		return format_currency(p_value, p_currency, p_style, p_locale);
	}
	static String _deprecated_format_relative_time(double p_value, const String &p_unit, const String &p_style, const String &p_numeric, const String &p_locale) {
		HtmlUI::warn_deprecated("HtmlView.format_relative_time()", "HtmlUI.format_relative_time()");
		return format_relative_time(p_value, p_unit, p_style, p_numeric, p_locale);
	}
	static void _deprecated_ensure_input_actions() {
		HtmlUI::warn_deprecated("HtmlView.ensure_input_actions()", "HtmlUI.ensure_input_actions()");
		ensure_input_actions();
	}
	static String _deprecated_get_input_device() {
		HtmlUI::warn_deprecated("HtmlView.get_input_device()", "HtmlUI.get_input_device()");
		return get_input_device();
	}
	static String _deprecated_get_gamepad_family() {
		HtmlUI::warn_deprecated("HtmlView.get_gamepad_family()", "HtmlUI.get_gamepad_family()");
		return get_gamepad_family();
	}
	static void _deprecated_set_input_device(const String &p_device, const String &p_family) {
		HtmlUI::warn_deprecated("HtmlView.set_input_device()", "HtmlUI.set_input_device()");
		set_input_device(p_device, p_family);
	}
	static void _deprecated_set_input_device_locked(bool p_locked) {
		HtmlUI::warn_deprecated("HtmlView.set_input_device_locked()", "HtmlUI.set_input_device_locked()");
		set_input_device_locked(p_locked);
	}
	static bool _deprecated_is_input_device_locked() {
		HtmlUI::warn_deprecated("HtmlView.is_input_device_locked()", "HtmlUI.is_input_device_locked()");
		return is_input_device_locked();
	}
};

VARIANT_ENUM_CAST(HtmlView::Direction);
VARIANT_ENUM_CAST(HtmlView::FocusVisibleKeys);
VARIANT_ENUM_CAST(HtmlView::TextRendering);
VARIANT_ENUM_CAST(HtmlView::ScrollBehavior);
VARIANT_ENUM_CAST(HtmlView::ScrollbarStyle);
VARIANT_ENUM_CAST(HtmlView::DebugDraw);
VARIANT_ENUM_CAST(HtmlView::ColorScheme);
VARIANT_ENUM_CAST(HtmlView::MotionPreference);
VARIANT_ENUM_CAST(HtmlView::SoundPreference);
VARIANT_ENUM_CAST(HtmlView::ContrastPreference);
VARIANT_ENUM_CAST(HtmlView::ForcedColors);
VARIANT_ENUM_CAST(HtmlView::ColorVision);
