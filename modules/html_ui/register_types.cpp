/**************************************************************************/
/*  register_types.cpp                                                    */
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

#include "register_types.h"

#include "layout/layout_tree.h"
#include "layout/paragraph_cache.h"
#include "paint/canvas_painter.h"
#include "paint/css_shader.h"
#include "paint/display_list_builder.h"
#include "paint/element_draw.h"
#include "paint/shader_picture.h"
#include "style/motion_path.h"
#include "style/style_engine.h"
#include "style/text_effects.h"
#include "theme/style_box_css.h"
#include "theme/stylesheet_links.h"
#include "theme/theme_stylesheet.h"
#include "view/css_style_sheet.h"
#include "view/html_component.h"
#include "view/html_data_transfer.h"
#include "view/html_debugger.h"
#include "view/html_devtools_link.h"
#include "view/html_document.h"
#include "view/html_element.h"
#include "view/html_event.h"
#include "view/html_input_glyphs.h"
#include "view/html_model.h"
#include "view/html_mods.h"
#include "view/html_mods_sandbox.h"
#include "view/html_motion.h"
#if !defined(_3D_DISABLED) && !defined(HTML_UI_3D_DISABLED) // html_ui_3d=no leaves the world panel out of an export template (task 626)
#include "view/html_pointer_3d.h"
#endif
#include "view/html_screens.h"
#include "view/html_sound_theme.h"
#include "view/html_text_effect.h"
#include "view/html_ui_resource_format.h"
#ifndef HTML_UI_TESTER_DISABLED // html_ui_tester=no leaves HtmlUITester out of an export template (task 626)
#include "view/html_ui_recorder.h"
#include "view/html_ui_tester.h"
#endif
#include "view/html_deprecation.h"
#include "view/html_ui_singleton.h"
#include "view/html_view.h"
#if !defined(_3D_DISABLED) && !defined(HTML_UI_3D_DISABLED)
#include "view/html_view_3d.h"
#endif
#include "view/lottie_texture.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/main/scene_tree.h"
#include "scene/theme/theme_db.h"

#ifdef TOOLS_ENABLED
#include "editor/editor_html_language.h"
#include "editor/editor_node.h"
#include "editor/export/editor_export.h"
#include "editor/html_breadcrumbs.h"
#include "editor/html_code_colors.h"
#include "editor/html_code_editor.h"
#include "editor/html_code_hover.h"
#include "editor/html_code_navigation.h"
#include "editor/html_code_problems.h"
#include "editor/html_go_to.h"
#include "editor/html_navigation.h"
#include "editor/html_outline.h"
#include "editor/html_ui_commands.h"
#include "editor/html_ui_debugger.h"
#include "editor/html_ui_editor_plugin.h"
#include "editor/html_ui_export_plugin.h"
#include "editor/html_ui_gallery.h"
#include "editor/html_ui_gallery_dock.h"
#include "editor/scene_to_html.h"
#include "editor/scene_to_html_editor.h"
#include "editor/theme_stylesheet_export.h"
#include "editor/theme_variant_preview.h"
#endif

// Owned by the view work package: registers HtmlView, HtmlElement, HtmlEvent, HtmlDocument, CssStyleSheet and the loaders
// and savers that make `.html` and `.css` text resources. See modules/html_ui/DESIGN.md.
//
// Editor note: the FileSystem dock lists the files with their class (HtmlDocument, CssStyleSheet) because a loader claims
// the extension. Opening them as text in the script editor needs ScriptEditorPlugin::handles() and the script container's
// handled resource types to know the two classes, as they do for JSON: that is the editor package's change.

using HtmlUI::HtmlShaderPicture;

static Ref<ResourceFormatLoaderHtmlUI> resource_loader_html_ui;
static Ref<ResourceFormatSaverHtmlUI> resource_saver_html_ui;

#ifdef TOOLS_ENABLED
static void html_ui_editor_init() {
	Ref<HtmlUIExportPlugin> export_plugin;
	export_plugin.instantiate();
	EditorExport::get_singleton()->add_export_plugin(export_plugin);
	HtmlCodeEditor::register_with_editor();
	HtmlUIGalleryDock::install(); // the gallery of the UI screen (task 656), closed until opened
}
#endif

static HtmlUIBind::HtmlUI *html_ui_singleton = nullptr;

void initialize_html_ui_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_INTERNAL_CLASS(EditorHtmlLanguage); // Its index_changed signal.
		GDREGISTER_INTERNAL_CLASS(HtmlCodeEditor); // Its document_changed signal.
		GDREGISTER_INTERNAL_CLASS(HtmlCodeProblems); // Its problems_changed signal and the scripted looks.
		GDREGISTER_INTERNAL_CLASS(HtmlCodeColors); // Its colors_changed signal and the scripted looks.
		GDREGISTER_INTERNAL_CLASS(HtmlCodeHover); // The hover documentation.
		GDREGISTER_INTERNAL_CLASS(HtmlCodeNavigation); // The scripted drives of task 281.
		GDREGISTER_INTERNAL_CLASS(HtmlUsagesPanel);
		GDREGISTER_INTERNAL_CLASS(HtmlRenameDialog);
		GDREGISTER_INTERNAL_CLASS(HtmlOutlineProvider);
		GDREGISTER_INTERNAL_CLASS(HtmlBreadcrumbs);
		GDREGISTER_INTERNAL_CLASS(HtmlBreadcrumbBar);
		GDREGISTER_INTERNAL_CLASS(HtmlGoToDialog);
		GDREGISTER_INTERNAL_CLASS(HtmlCodeHighlighter);
		GDREGISTER_INTERNAL_CLASS(HtmlUI::ThemeVariantPreview); // Project > Tools > Preview Theme Variant.
		GDREGISTER_ABSTRACT_CLASS(HtmlSceneConverter); // Scenes to pages (editor/scene_to_html.h).
		EditorNode::add_init_callback(html_ui_editor_init);
		EditorPlugins::add_by_type<HtmlUIEditorPlugin>();
		EditorPlugins::add_by_type<HtmlUIThemeStylesheetEditorPlugin>();
		EditorPlugins::add_by_type<HtmlUISceneToHtmlEditorPlugin>();
		EditorPlugins::add_by_type<HtmlUIDebuggerEditorPlugin>();
	}
#endif
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	HtmlUI::HtmlConsole::install_error_tap(); // what the engine prints while an event handler runs is told to the view's console
	HtmlUI::ElementMotions::initialize();
	GDREGISTER_CLASS(HtmlDocument);
	GDREGISTER_CLASS(CssStyleSheet);
	GDREGISTER_CLASS(StyleBoxCss);
	GDREGISTER_ABSTRACT_CLASS(HtmlElement);
	GDREGISTER_ABSTRACT_CLASS(HtmlAnimation);
	GDREGISTER_ABSTRACT_CLASS(HtmlCss);
	GDREGISTER_CLASS(HtmlEvent);
	GDREGISTER_CLASS(HtmlModel);
	GDREGISTER_CLASS(HtmlDataTransfer);
	GDREGISTER_ABSTRACT_CLASS(HtmlViewTransition);
	GDREGISTER_CLASS(HtmlDrawContext); // The argument of the callback of HtmlElement.on_draw().
	GDREGISTER_INTERNAL_CLASS(HtmlElementDraw); // What on_draw() holds (paint/element_draw.h).
	GDREGISTER_INTERNAL_CLASS(HtmlShaderPicture); // A shader() drawn as an image (paint/shader_picture.h).
	GDREGISTER_CLASS(HtmlView);
	GDREGISTER_ABSTRACT_CLASS(HtmlUIBind::HtmlUI);
	html_ui_singleton = memnew(HtmlUIBind::HtmlUI);
	Engine::get_singleton()->add_singleton(Engine::Singleton("HtmlUI", html_ui_singleton));
#if !defined(_3D_DISABLED) && !defined(HTML_UI_3D_DISABLED)
	GDREGISTER_CLASS(HtmlView3D);
	GDREGISTER_CLASS(HtmlPointer3D);
#endif
	GDREGISTER_CLASS(HtmlComponent);
	GDREGISTER_ABSTRACT_CLASS(HtmlMods); // Mods: the loader, the manifest and the script policy (task 798).
	GDREGISTER_ABSTRACT_CLASS(HtmlMod);
	HtmlUI::ModSandbox::register_classes(); // What a SANDBOXED mod's scripts may use of the classes above.
	GDREGISTER_CLASS(HtmlInputGlyphs);
	GDREGISTER_CLASS(HtmlSoundTheme);
	GDREGISTER_CLASS(HtmlGlyphFx);
	GDREGISTER_CLASS(HtmlTextEffect);
	GDREGISTER_CLASS(LottieTexture);
	GDREGISTER_CLASS(HtmlScreenStack);
#ifndef HTML_UI_TESTER_DISABLED
	GDREGISTER_CLASS(HtmlUITester);
	GDREGISTER_CLASS(HtmlUIRecorder);
#endif
#ifdef TOOLS_ENABLED
	GDREGISTER_CLASS(HtmlUIGallery); // every page in every state, as pictures: a core class of an editor build, so a test script (-s) can make one (editor/html_ui_gallery.h)
#endif
	HtmlUI::html_debugger_initialize();
	HtmlUI::devtools_link_initialize();
	HtmlUI::ThemeStylesheet::install();
	ThemeDB::page_variants_collector = &HtmlView::collect_page_theme_variants;
	HtmlUI::StylesheetLinks::install();
	GLOBAL_DEF(PropertyInfo(Variant::STRING, "html_ui/input/glyphs", PROPERTY_HINT_FILE, "*.tres,*.res"), "");
	// What <godot-input> draws when the glyph set has nothing of its own: the built-in vector glyphs (Icons) or key caps made of text.
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/input/glyph_style", PROPERTY_HINT_ENUM, "Icons,Text"), 0);
	// How far the player has to move the mouse, or a stick, before the prompts follow to the keyboard or the pad (HtmlInputDevice).
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/input/device_switch/mouse_distance", PROPERTY_HINT_RANGE, "0,200,1,or_greater,suffix:px"), 12.0);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/input/device_switch/axis_engage", PROPERTY_HINT_RANGE, "0,1,0.01"), 0.5);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/input/device_switch/axis_release", PROPERTY_HINT_RANGE, "0,1,0.01"), 0.25);
	// A D-pad direction or a stick held over moves the focus (or changes a focused range) once, then repeats after the delay at the interval.
	// Before the GLOBAL_DEFs of the new names: which old names the project sets (html_deprecation.h).
	const uint32_t renamed_settings = HtmlUI::find_renamed_settings();

	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/input/gamepad_repeat_delay", PROPERTY_HINT_RANGE, "50,2000,1,suffix:ms"), 400.0f);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/input/gamepad_repeat_interval", PROPERTY_HINT_RANGE, "20,1000,1,suffix:ms"), 140.0f);
	// UI sounds (view/html_view_sound.cpp): the bus every HtmlView plays them on ("UI" when the project has such a bus, else Master)
	// and the HtmlSoundTheme that names them.
	// Task 1004: a view with nothing to do leaves the process list. Off: every view is processed every frame, as before.
	GLOBAL_DEF("html_ui/performance/idle_views_sleep", true);
	SceneTree::add_idle_callback(&HtmlView::_sweep_sleepers);
	GLOBAL_DEF("html_ui/audio/bus", "UI");
	GLOBAL_DEF(PropertyInfo(Variant::STRING, "html_ui/audio/sound_theme", PROPERTY_HINT_FILE, "*.tres,*.res"), "");
	GLOBAL_DEF(PropertyInfo(Variant::STRING, "html_ui/components/folder", PROPERTY_HINT_DIR), "res://components/");
	// Mods (view/html_mods.cpp): where HtmlMods.scan() looks, what a mod's scripts may do unless the game says otherwise (0 None, 1 Sandboxed,
	// 2 Full), and whether a web export may run full scripts (they reach JavaScriptBridge.eval).
	GLOBAL_DEF(PropertyInfo(Variant::STRING, "html_ui/mods/folder", PROPERTY_HINT_DIR), "user://mods");
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/mods/default_script_policy", PROPERTY_HINT_ENUM, "None,Sandboxed,Full"), 0);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "html_ui/mods/allow_full_on_web"), false);
	// The limits on the scripts of a sandboxed mod (view/html_mods_sandbox.cpp): what it takes to have them disabled.
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/mods/sandbox/max_script_size_kb", PROPERTY_HINT_RANGE, "1,1024,1,or_greater,suffix:KiB"), 128);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/mods/sandbox/instruction_budget", PROPERTY_HINT_RANGE, "1000,100000000,1000,or_greater"), 4000000);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/mods/sandbox/frame_budget_msec", PROPERTY_HINT_RANGE, "0.5,100,0.5,or_greater,suffix:ms"), 8.0);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/mods/sandbox/frame_spike_msec", PROPERTY_HINT_RANGE, "1,1000,1,or_greater,suffix:ms"), 100.0);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/mods/sandbox/memory_limit_mb", PROPERTY_HINT_RANGE, "1,1024,1,or_greater,suffix:MiB"), 64);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/mods/sandbox/log_lines_per_second", PROPERTY_HINT_RANGE, "1,1000,1,or_greater"), 50);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/text/rendering", PROPERTY_HINT_ENUM, "Auto,Bitmap,MSDF"), 0);
	GLOBAL_DEF("html_ui/debug/keep_source_spans", true);
	GLOBAL_DEF("html_ui/debug/warn_unsupported_css", true);
	GLOBAL_DEF("html_ui/debug/warn_unnotified_changes", true);
#ifdef TOOLS_ENABLED
	// The Web-Types file Rider and WebStorm read about the dialect (editor/editor_html_ide_files.h).
	GLOBAL_DEF("html_ui/editor/web_types/update_automatically", false);
	GLOBAL_DEF(PropertyInfo(Variant::STRING, "html_ui/editor/web_types/path", PROPERTY_HINT_SAVE_FILE, "*.json"), "res://.godot/html_ui/web-types.json");
	GLOBAL_DEF("html_ui/editor/web_types/custom_data", false);
	// The live templates of this project, added to the built-in ones (editor/html_code_snippets.h).
	GLOBAL_DEF(PropertyInfo(Variant::STRING, "html_ui/editor/live_templates/path", PROPERTY_HINT_SAVE_FILE, "*.json"), "res://html_ui_templates.json");
	// The problems the code editor underlines (editor/html_code_problems.h): the checks that read the project's index.
	GLOBAL_DEF("html_ui/editor/problems/unknown_names", true);
	GLOBAL_DEF("html_ui/editor/problems/unused_rules", true);
	GLOBAL_DEF("html_ui/editor/problems/duplicate_properties", true);
	GLOBAL_DEF("html_ui/editor/problems/missing_files", true);
#endif
	// Pictures decode off the main thread and arrive when they are ready (paint/image_decode.h); off, a view decodes them in place.
	GLOBAL_DEF("html_ui/images/async_decode", true);
	// A web export without thread support hands png, jpeg and webp files to the browser's decoder (a worker) instead of decoding them on the main thread.
	GLOBAL_DEF("html_ui/images/web_decode", true);
	// Small pictures that arrive are copied into shared atlas pages, one upload for each page a frame (paint/image_atlas.h). Off by default:
	// with the painter ordering a run by texture (task 715), a list of icons drew 120 calls with the atlas off and on alike.
	GLOBAL_DEF("html_ui/images/atlas", false);
	// Megabytes of pictures the cache keeps for pages that no longer draw them: over it, the least recently used are dropped (a picture a view
	// draws is never dropped). 0 keeps nothing a view is not drawing. A picture whose file changed is loaded again whatever this says.
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/images/cache_megabytes", PROPERTY_HINT_RANGE, "0,4096,1,or_greater,suffix:MB"), 64);
	// Seconds every picture takes to arrive, to see the pending state on a machine whose files load at once.
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/debug/image_load_delay", PROPERTY_HINT_RANGE, "0,60000,1,or_greater,suffix:ms"), 0.0);
	// Seconds every @font-face font takes to arrive, so font-display's block, swap and fallback periods can be seen (view/html_font_display.h).
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/debug/font_load_delay", PROPERTY_HINT_RANGE, "0,60000,1,or_greater,suffix:ms"), 0.0);
	// Which .svg files an export holds as source (editor/html_ui_export_plugin.h): the ones the exported documents name, all, none.
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/export/svg_files", PROPERTY_HINT_ENUM, "Referenced by Documents,All,None"), 0);
	// Whether an export's shader bake includes the shaders HtmlView builds from code (editor/html_ui_export_plugin.h): when the project uses the
	// module, always, never.
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/export/bake_shaders", PROPERTY_HINT_ENUM, "Automatic,Always,Never"), 0);
	// HDR UI brightness (view/html_view_hdr.cpp): the nits a page's white is shown at on an HDR display; 0 is the window's reference white.
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/hdr/paper_white_nits", PROPERTY_HINT_RANGE, "0,10000,1,or_greater,suffix:nits"), 0.0f);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/accessibility/color_scheme", PROPERTY_HINT_ENUM, "Auto,Light,Dark"), 0);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/accessibility/reduced_motion", PROPERTY_HINT_ENUM, "Auto,No Preference,Reduce"), 0);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/accessibility/reduced_sound", PROPERTY_HINT_ENUM, "Auto,Normal,Reduced"), 0);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/accessibility/contrast", PROPERTY_HINT_ENUM, "Auto,No Preference,More,Less"), 0);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/accessibility/forced_colors", PROPERTY_HINT_ENUM, "Auto,Off,Active"), 0);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/accessibility/text_scale", PROPERTY_HINT_RANGE, "0.25,4,0.05"), 1.0);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/accessibility/min_font_size", PROPERTY_HINT_RANGE, "0,64,0.5,suffix:px"), 0.0);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/accessibility/color_vision", PROPERTY_HINT_ENUM, "None,Protanopia,Deuteranopia,Tritanopia,Achromatopsia"), 0);
	GLOBAL_DEF("html_ui/accessibility/color_vision_correction", false);
	GLOBAL_DEF(PropertyInfo(Variant::PACKED_STRING_ARRAY, "html_ui/text/fallback_fonts"), PackedStringArray());
	GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "html_ui/text/fallback_fonts_by_language"), Dictionary());
	GLOBAL_DEF(PropertyInfo(Variant::STRING, "html_ui/text/emoji_font", PROPERTY_HINT_FILE, "*.ttf,*.otf,*.woff,*.woff2"), String());
	GLOBAL_DEF("html_ui/text/system_fonts", true);
	GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "html_ui/text/hyphenation_dictionaries"), Dictionary());
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/text/msdf_min_size", PROPERTY_HINT_RANGE, "1,512,0.5,suffix:px"), 64.0f);
	GLOBAL_DEF(PropertyInfo(Variant::STRING, "html_ui/text/glyph_cache_folder"), String());
	// Drag and drop and gestures (view/html_view_drag.cpp, view/html_view_gestures.cpp).
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/drag/threshold", PROPERTY_HINT_RANGE, "0,64,0.5,suffix:px"), 5.0f);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/drag/autoscroll_edge", PROPERTY_HINT_RANGE, "0,256,1,suffix:px"), 48.0f);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/drag/autoscroll_speed", PROPERTY_HINT_RANGE, "0,4000,10,suffix:px/s"), 700.0f);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/drag/gamepad_repeat_delay", PROPERTY_HINT_RANGE, "50,2000,1,suffix:ms"), 400.0f);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/drag/gamepad_repeat_interval", PROPERTY_HINT_RANGE, "50,1000,1,suffix:ms"), 180.0f);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "html_ui/scrolling/trackpad_momentum"), OS::get_singleton()->get_name() != "macOS");
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/scrollbars/style", PROPERTY_HINT_ENUM, "Overlay,Classic"), 0);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/gestures/touch_slop", PROPERTY_HINT_RANGE, "0,64,0.5,suffix:px"), 8.0f);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/gestures/long_press_time", PROPERTY_HINT_RANGE, "50,5000,1,suffix:ms"), 500.0f);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "html_ui/gestures/touch_text_selection"), false);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "html_ui/gestures/mouse_text_selection"), false);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/gestures/double_tap_time", PROPERTY_HINT_RANGE, "50,2000,1,suffix:ms"), 300.0f);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/gestures/double_tap_distance", PROPERTY_HINT_RANGE, "0,256,1,suffix:px"), 32.0f);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/gestures/swipe_distance", PROPERTY_HINT_RANGE, "0,1024,1,suffix:px"), 48.0f);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/gestures/swipe_time", PROPERTY_HINT_RANGE, "50,5000,1,suffix:ms"), 600.0f);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/gestures/swipe_velocity", PROPERTY_HINT_RANGE, "0,5000,10,suffix:px/s"), 250.0f);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/gestures/pinch_threshold", PROPERTY_HINT_RANGE, "0,1,0.005"), 0.04f);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "html_ui/gestures/rotate_threshold", PROPERTY_HINT_RANGE, "0,90,0.5,suffix:deg"), 6.0f);
	HtmlUI::apply_renamed_settings(renamed_settings);

	// The HTML UI's time settings are in milliseconds (they were seconds before 1.0): a value under 10 is a project written for seconds.
	for (const char *name : { "html_ui/input/gamepad_repeat_delay", "html_ui/input/gamepad_repeat_interval", "html_ui/debug/image_load_delay", "html_ui/debug/font_load_delay",
				 "html_ui/drag/gamepad_repeat_delay", "html_ui/drag/gamepad_repeat_interval", "html_ui/gestures/long_press_time", "html_ui/gestures/double_tap_time", "html_ui/gestures/swipe_time" }) {
		const double value = GLOBAL_GET(name);
		if (value > 0.0 && value < 10.0) {
			WARN_PRINT(vformat("Project setting '%s' is %s ms. HTML UI times are in milliseconds, not seconds: multiply the old value by 1000.", name, String::num(value)));
		}
	}

	// Limits and sandbox for user and mod content (dom/html_limits.h): every HtmlView starts with these; the same names are
	// properties of HtmlView. 0 turns a limit off.
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/limits/max_dom_nodes", PROPERTY_HINT_RANGE, "0,10000000,1,or_greater"), 200000);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/limits/max_dom_depth", PROPERTY_HINT_RANGE, "0,4096,1,or_greater"), 256);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/limits/max_stylesheet_bytes", PROPERTY_HINT_RANGE, "0,1073741824,1,or_greater,suffix:B"), 4 * 1024 * 1024);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/limits/max_style_rules", PROPERTY_HINT_RANGE, "0,10000000,1,or_greater"), 50000);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/limits/max_selector_complexity", PROPERTY_HINT_RANGE, "0,4096,1,or_greater"), 256);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/limits/max_import_depth", PROPERTY_HINT_RANGE, "0,64,1,or_greater"), 8);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/limits/max_image_dimension", PROPERTY_HINT_RANGE, "0,65536,1,or_greater,suffix:px"), 8192);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/limits/max_image_pixels", PROPERTY_HINT_RANGE, "0,1073741824,1,or_greater"), 33554432);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/limits/max_images", PROPERTY_HINT_RANGE, "0,1000000,1,or_greater"), 1024);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/limits/max_svg_cache_bytes", PROPERTY_HINT_RANGE, "0,1073741824,1,or_greater,suffix:B"), 32 * 1024 * 1024);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/limits/max_iframe_depth", PROPERTY_HINT_RANGE, "0,16,1,or_greater"), 3);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/limits/max_animations", PROPERTY_HINT_RANGE, "0,1000000,1,or_greater"), 2048);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "html_ui/limits/update_budget_ms", PROPERTY_HINT_RANGE, "0,60000,1,or_greater,suffix:ms"), 1000);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "html_ui/security/sandbox"), false);
	GLOBAL_DEF(PropertyInfo(Variant::PACKED_STRING_ARRAY, "html_ui/security/allowed_roots"), PackedStringArray({ "res://", "user://" }));
	PackedStringArray default_sandbox_file_types;
	for (const String &t : HtmlUI::Limits::default_sandbox_file_types()) {
		default_sandbox_file_types.push_back(t);
	}
	GLOBAL_DEF(PropertyInfo(Variant::PACKED_STRING_ARRAY, "html_ui/security/sandbox_file_types"), default_sandbox_file_types);
	GLOBAL_DEF(PropertyInfo(Variant::PACKED_STRING_ARRAY, "html_ui/security/sandbox_allowed_calls"), PackedStringArray());

	resource_loader_html_ui.instantiate();
	ResourceLoader::add_resource_format_loader(resource_loader_html_ui);
	resource_saver_html_ui.instantiate();
	ResourceSaver::add_resource_format_saver(resource_saver_html_ui);
}

void uninitialize_html_ui_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	if (html_ui_singleton) {
		Engine::get_singleton()->remove_singleton("HtmlUI");
		memdelete(html_ui_singleton);
		html_ui_singleton = nullptr;
	}
	HtmlView::clear_pool(); // the views kept for pages (task 625)
	HtmlUI::ElementMotions::finalize();
	HtmlUI::ComponentRegistry::clear();
	HtmlUI::ModSandbox::unregister_classes();
#ifdef TOOLS_ENABLED
	HtmlUI::HtmlUICommands::free_list();
#endif
	if (resource_loader_html_ui.is_valid()) {
		ResourceLoader::remove_resource_format_loader(resource_loader_html_ui);
		resource_loader_html_ui.unref();
	}
	if (resource_saver_html_ui.is_valid()) {
		ResourceSaver::remove_resource_format_saver(resource_saver_html_ui);
		resource_saver_html_ui.unref();
	}
	HtmlUI::HtmlConsole::remove_error_tap();
	HtmlUI::StylesheetLinks::uninstall();
	HtmlUI::ThemeStylesheet::uninstall();
	ThemeDB::page_variants_collector = nullptr;
	HtmlUI::devtools_link_deinitialize();
	HtmlUI::html_debugger_deinitialize();
	HtmlUI::FontResolver::release_all();
	HtmlUI::StyleEngine::release_shared_sheets();
	HtmlUI::paragraph_cache_clear();
	HtmlUI::release_shared_icb_style();
	HtmlUI::css_selector_cache_clear();
	HtmlUI::css_motion_cache_clear();
	HtmlUI::css_text_effects_cache_clear();
	HtmlUI::CanvasPainter::free_shared_shader();
#if !defined(_3D_DISABLED) && !defined(HTML_UI_3D_DISABLED)
	HtmlView3D::free_shared_shaders();
#endif
	HtmlUI::html_ui_clear_image_cache();
	HtmlUI::html_ui_clear_shader_cache();
	HtmlUI::html_ui_shader_pictures_clear();
	HtmlInputGlyphs::free_default();
}
