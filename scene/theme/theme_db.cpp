/**************************************************************************/
/*  theme_db.cpp                                                          */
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

#include "theme_db.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/templates/hash_set.h"
#include "scene/gui/control.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box.h"
#include "scene/resources/texture.h"
#include "scene/theme/default_theme.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_server.h"
#include "servers/text/text_server.h"

// Default engine theme creation and configuration.

void ThemeDB::initialize_theme() {
	// Default theme-related project settings.

	// Allow creating the default theme at a different scale to suit higher/lower base resolutions.
	float default_theme_scale = GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "gui/theme/default_theme_scale", PROPERTY_HINT_RANGE, "0.5,8,0.01", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_RESTART_IF_CHANGED), 1.0);

	// The variant, the root font scale and the colour scheme following, before any theme with a style sheet is loaded: it reads them.
	theme_variant = String(GLOBAL_DEF(PropertyInfo(Variant::STRING, "gui/theme/variant"), "")).strip_edges();
	const bool follow_os = GLOBAL_DEF("gui/theme/follow_os_color_scheme", false);
	root_font_scale = CLAMP((float)(double)GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "gui/theme/root_font_scale", PROPERTY_HINT_RANGE, "0.25,4,0.05"), 1.0), 0.25f, 4.0f);
	// The editor shows a project's variant to preview it, but the operating system's colour scheme is the editor's own business.
	if (follow_os && !(Engine::get_singleton() && Engine::get_singleton()->is_editor_hint())) {
		set_follow_os_color_scheme(true);
	}
	_refresh_effective_variant();

	String project_theme_path = GLOBAL_DEF_RST_BASIC(PropertyInfo(Variant::STRING, "gui/theme/custom", PROPERTY_HINT_FILE, "*.tres,*.res,*.theme", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_RESTART_IF_CHANGED), "");
	String project_font_path = GLOBAL_DEF_RST_BASIC(PropertyInfo(Variant::STRING, "gui/theme/custom_font", PROPERTY_HINT_FILE, "*.tres,*.res,*.otf,*.ttf,*.woff,*.woff2,*.fnt,*.font,*.pfb,*.pfm", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_RESTART_IF_CHANGED), "");

	TextServer::FontAntialiasing font_antialiasing = (TextServer::FontAntialiasing)(int)GLOBAL_GET("gui/theme/default_font_antialiasing");
	TextServer::Hinting font_hinting = (TextServer::Hinting)(int)GLOBAL_GET("gui/theme/default_font_hinting");
	TextServer::SubpixelPositioning font_subpixel_positioning = (TextServer::SubpixelPositioning)(int)GLOBAL_GET("gui/theme/default_font_subpixel_positioning");

	const bool font_msdf = GLOBAL_GET("gui/theme/default_font_multichannel_signed_distance_field");
	const bool font_generate_mipmaps = GLOBAL_GET("gui/theme/default_font_generate_mipmaps");

	// Attempt to load custom project theme and font.

	if (!project_theme_path.is_empty()) {
		Ref<Theme> theme = ResourceLoader::load(project_theme_path);
		if (theme.is_valid()) {
			set_project_theme(theme);
		} else {
			ERR_PRINT("Error loading custom project theme '" + project_theme_path + "'");
		}
	}

	Ref<Font> project_font;
	if (!project_font_path.is_empty()) {
		project_font = ResourceLoader::load(project_font_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		if (project_font.is_valid()) {
			set_fallback_font(project_font);
		} else {
			ERR_PRINT("Error loading custom project font '" + project_font_path + "'");
		}
	}

	// Always generate the default theme to serve as a fallback for all required theme definitions.

	if (RenderingServer::get_singleton()) {
		make_default_theme(default_theme_scale, project_font, font_subpixel_positioning, font_hinting, font_antialiasing, font_msdf, font_generate_mipmaps);
	}

	_init_default_theme_context();

	// A project theme linked to a style sheet was loaded before the default theme existed, which tells it which items a type has.
	if (project_theme.is_valid() && project_theme->get_stylesheet().is_valid()) {
		project_theme->reload_stylesheet();
	}
}

void ThemeDB::initialize_theme_noproject() {
	if (RenderingServer::get_singleton()) {
		make_default_theme(1.0, Ref<Font>());
	}

	_init_default_theme_context();
}

void ThemeDB::finalize_theme() {
	if (!RenderingServer::get_singleton()) {
		WARN_PRINT("Finalizing theme when there is no RenderingServer is an error; check the order of operations.");
	}

	_finalize_theme_contexts();
	default_theme.unref();

	fallback_font.unref();
	fallback_icon.unref();
	fallback_stylebox.unref();
}

// Global Theme resources.

void ThemeDB::set_default_theme(const Ref<Theme> &p_default) {
	default_theme = p_default;
}

Ref<Theme> ThemeDB::get_default_theme() {
	return default_theme;
}

void ThemeDB::set_project_theme(const Ref<Theme> &p_project_default) {
	project_theme = p_project_default;
}

Ref<Theme> ThemeDB::get_project_theme() {
	return project_theme;
}

// Universal fallback values for theme item types.

void ThemeDB::set_fallback_base_scale(float p_base_scale) {
	if (fallback_base_scale == p_base_scale) {
		return;
	}

	fallback_base_scale = p_base_scale;
	emit_signal(SNAME("fallback_changed"));
}

float ThemeDB::get_fallback_base_scale() {
	return fallback_base_scale;
}

void ThemeDB::set_fallback_font(const Ref<Font> &p_font) {
	if (fallback_font == p_font) {
		return;
	}

	fallback_font = p_font;
	emit_signal(SNAME("fallback_changed"));
}

Ref<Font> ThemeDB::get_fallback_font() {
	return fallback_font;
}

void ThemeDB::set_fallback_font_size(int p_font_size) {
	if (fallback_font_size == p_font_size) {
		return;
	}

	fallback_font_size = p_font_size;
	emit_signal(SNAME("fallback_changed"));
}

int ThemeDB::get_fallback_font_size() {
	return fallback_font_size;
}

void ThemeDB::set_fallback_icon(const Ref<Texture2D> &p_icon) {
	if (fallback_icon == p_icon) {
		return;
	}

	fallback_icon = p_icon;
	emit_signal(SNAME("fallback_changed"));
}

Ref<Texture2D> ThemeDB::get_fallback_icon() {
	return fallback_icon;
}

void ThemeDB::set_fallback_stylebox(const Ref<StyleBox> &p_stylebox) {
	if (fallback_stylebox == p_stylebox) {
		return;
	}

	fallback_stylebox = p_stylebox;
	emit_signal(SNAME("fallback_changed"));
}

Ref<StyleBox> ThemeDB::get_fallback_stylebox() {
	return fallback_stylebox;
}

void ThemeDB::set_fallback_sound(const Ref<AudioStream> &p_sound) {
	if (fallback_sound == p_sound) {
		return;
	}

	fallback_sound = p_sound;
	emit_signal(SNAME("fallback_changed"));
}

Ref<AudioStream> ThemeDB::get_fallback_sound() {
	return fallback_sound;
}

void ThemeDB::get_native_type_dependencies(const StringName &p_base_type, Vector<StringName> &r_result) {
	if (p_base_type == StringName()) {
		return;
	}

	// TODO: It may make sense to stop at Control/Window, because their parent classes cannot be used in
	// a meaningful way.
	if (!ClassDB::get_inheritance_chain_nocheck(p_base_type, r_result)) {
		r_result.push_back(p_base_type);
	}
}

// Global theme contexts.

ThemeContext *ThemeDB::create_theme_context(Node *p_node, Vector<Ref<Theme>> &p_themes) {
	ERR_FAIL_COND_V(!p_node->is_inside_tree(), nullptr);
	ERR_FAIL_COND_V(theme_contexts.has(p_node), nullptr);
	ERR_FAIL_COND_V(p_themes.is_empty(), nullptr);

	ThemeContext *context = memnew(ThemeContext);
	context->node = p_node;
	context->parent = get_nearest_theme_context(p_node);
	context->set_themes(p_themes);

	theme_contexts[p_node] = context;
	_propagate_theme_context(p_node, context);

	p_node->connect(SceneStringName(tree_exited), callable_mp(this, &ThemeDB::destroy_theme_context).bind(p_node));

	return context;
}

void ThemeDB::destroy_theme_context(Node *p_node) {
	ERR_FAIL_COND(!theme_contexts.has(p_node));

	p_node->disconnect(SceneStringName(tree_exited), callable_mp(this, &ThemeDB::destroy_theme_context));

	ThemeContext *context = theme_contexts[p_node];

	theme_contexts.erase(p_node);
	_propagate_theme_context(p_node, context->parent);

	memdelete(context);
}

void ThemeDB::_propagate_theme_context(Node *p_from_node, ThemeContext *p_context) {
	Control *from_control = Object::cast_to<Control>(p_from_node);
	Window *from_window = from_control ? nullptr : Object::cast_to<Window>(p_from_node);

	if (from_control) {
		from_control->set_theme_context(p_context);
	} else if (from_window) {
		from_window->set_theme_context(p_context);
	}

	for (int i = 0; i < p_from_node->get_child_count(); i++) {
		Node *child_node = p_from_node->get_child(i);

		// If the child is the root of another global context, stop the propagation
		// in this branch.
		if (theme_contexts.has(child_node)) {
			theme_contexts[child_node]->parent = p_context;
			continue;
		}

		_propagate_theme_context(child_node, p_context);
	}
}

void ThemeDB::_init_default_theme_context() {
	default_theme_context = memnew(ThemeContext);

	Vector<Ref<Theme>> themes;

	// Only add the project theme to the default context when running projects.

#ifdef TOOLS_ENABLED
	if (!Engine::get_singleton()->is_editor_hint()) {
		themes.push_back(project_theme);
	}
#else
	themes.push_back(project_theme);
#endif

	themes.push_back(default_theme);
	default_theme_context->set_themes(themes);
}

void ThemeDB::_finalize_theme_contexts() {
	if (default_theme_context) {
		memdelete(default_theme_context);
		default_theme_context = nullptr;
	}
	while (theme_contexts.size()) {
		HashMap<Node *, ThemeContext *>::Iterator E = theme_contexts.begin();
		memdelete(E->value);
		theme_contexts.remove(E);
	}
}

ThemeContext *ThemeDB::get_theme_context(Node *p_node) const {
	if (!theme_contexts.has(p_node)) {
		return nullptr;
	}

	return theme_contexts[p_node];
}

ThemeContext *ThemeDB::get_default_theme_context() const {
	return default_theme_context;
}

ThemeContext *ThemeDB::get_nearest_theme_context(Node *p_for_node) const {
	ERR_FAIL_COND_V(!p_for_node->is_inside_tree(), nullptr);

	Node *parent_node = p_for_node->get_parent();
	while (parent_node) {
		if (theme_contexts.has(parent_node)) {
			return theme_contexts[parent_node];
		}

		parent_node = parent_node->get_parent();
	}

	return nullptr;
}

// Theme item binding.

void ThemeDB::bind_class_item(Theme::DataType p_data_type, const StringName &p_class_name, const StringName &p_prop_name, const StringName &p_item_name, ThemeItemSetter p_setter) {
	ERR_FAIL_COND_MSG(theme_item_binds[p_class_name].has(p_prop_name), vformat("Failed to bind theme item '%s' in class '%s': already bound", p_prop_name, p_class_name));

	ThemeItemBind bind;
	bind.data_type = p_data_type;
	bind.class_name = p_class_name;
	bind.item_name = p_item_name;
	bind.setter = p_setter;

	theme_item_binds[p_class_name][p_prop_name] = bind;
	theme_item_binds_list[p_class_name].push_back(bind);
}

void ThemeDB::bind_class_external_item(Theme::DataType p_data_type, const StringName &p_class_name, const StringName &p_prop_name, const StringName &p_item_name, const StringName &p_type_name, ThemeItemSetter p_setter) {
	ERR_FAIL_COND_MSG(theme_item_binds[p_class_name].has(p_prop_name), vformat("Failed to bind theme item '%s' in class '%s': already bound", p_prop_name, p_class_name));

	ThemeItemBind bind;
	bind.data_type = p_data_type;
	bind.class_name = p_class_name;
	bind.item_name = p_item_name;
	bind.type_name = p_type_name;
	bind.external = true;
	bind.setter = p_setter;

	theme_item_binds[p_class_name][p_prop_name] = bind;
	theme_item_binds_list[p_class_name].push_back(bind);
}

void ThemeDB::update_class_instance_items(Node *p_instance) {
	ERR_FAIL_NULL(p_instance);

	// Use the hierarchy to initialize all inherited theme caches. Setters carry the necessary
	// context and will set the values appropriately.
	StringName class_name = p_instance->get_class();
	while (class_name != StringName()) {
		HashMap<StringName, HashMap<StringName, ThemeItemBind>>::Iterator E = theme_item_binds.find(class_name);
		if (E) {
			for (const KeyValue<StringName, ThemeItemBind> &F : E->value) {
				F.value.setter(p_instance, F.value.item_name, F.value.type_name);
			}
		}

		class_name = ClassDB::get_parent_class_nocheck(class_name);
	}
}

void ThemeDB::get_class_list(HashSet<StringName> &r_list) const {
	for (const KeyValue<StringName, List<ThemeDB::ThemeItemBind>> &KV : theme_item_binds_list) {
		if (ClassDB::get_api_type(KV.key) == ClassDB::API_CORE) {
			// Don't include editor and extension classes.
			r_list.insert(KV.key);
		}
	}
}

void ThemeDB::get_class_items(const StringName &p_class_name, List<ThemeItemBind> *r_list, bool p_include_inherited, Theme::DataType p_filter_type) {
	List<StringName> class_hierarchy;
	StringName class_name = p_class_name;
	while (class_name != StringName()) {
		class_hierarchy.push_front(class_name); // Put parent classes in front.
		class_name = ClassDB::get_parent_class_nocheck(class_name);
	}

	HashSet<StringName> inherited_props;
	for (const StringName &theme_type : class_hierarchy) {
		HashMap<StringName, List<ThemeItemBind>>::Iterator E = theme_item_binds_list.find(theme_type);
		if (E) {
			for (const ThemeItemBind &F : E->value) {
				if (p_filter_type != Theme::DATA_TYPE_MAX && F.data_type != p_filter_type) {
					continue;
				}
				if (inherited_props.has(F.item_name)) {
					continue; // Skip inherited properties.
				}
				if (F.external || F.class_name != p_class_name) {
					inherited_props.insert(F.item_name);

					if (!p_include_inherited) {
						continue; // Track properties defined in parent classes, and skip them.
					}
				}

				r_list->push_back(F);
			}
		}
	}
}

void ThemeDB::_sort_theme_items() {
	for (KeyValue<StringName, List<ThemeDB::ThemeItemBind>> &E : theme_item_binds_list) {
		E.value.sort_custom<ThemeItemBind::SortByType>();
	}
}

#ifdef TOOLS_ENABLED
// Debug icons re-scaling.
void ThemeDB::regenerate_debug_icons(float p_scale) {
	::regenerate_debug_icons(default_theme, p_scale);
}
#endif

// Object methods.

void ThemeDB::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_default_theme"), &ThemeDB::get_default_theme);
	ClassDB::bind_method(D_METHOD("get_project_theme"), &ThemeDB::get_project_theme);

	ClassDB::bind_method(D_METHOD("set_fallback_base_scale", "base_scale"), &ThemeDB::set_fallback_base_scale);
	ClassDB::bind_method(D_METHOD("get_fallback_base_scale"), &ThemeDB::get_fallback_base_scale);
	ClassDB::bind_method(D_METHOD("set_fallback_font", "font"), &ThemeDB::set_fallback_font);
	ClassDB::bind_method(D_METHOD("get_fallback_font"), &ThemeDB::get_fallback_font);
	ClassDB::bind_method(D_METHOD("set_fallback_font_size", "font_size"), &ThemeDB::set_fallback_font_size);
	ClassDB::bind_method(D_METHOD("get_fallback_font_size"), &ThemeDB::get_fallback_font_size);
	ClassDB::bind_method(D_METHOD("set_fallback_icon", "icon"), &ThemeDB::set_fallback_icon);
	ClassDB::bind_method(D_METHOD("get_fallback_icon"), &ThemeDB::get_fallback_icon);
	ClassDB::bind_method(D_METHOD("set_fallback_stylebox", "stylebox"), &ThemeDB::set_fallback_stylebox);
	ClassDB::bind_method(D_METHOD("get_fallback_stylebox"), &ThemeDB::get_fallback_stylebox);
	ClassDB::bind_method(D_METHOD("set_fallback_sound", "audio"), &ThemeDB::set_fallback_sound);
	ClassDB::bind_method(D_METHOD("get_fallback_sound"), &ThemeDB::get_fallback_sound);

	ADD_GROUP("Fallback values", "fallback_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fallback_base_scale", PROPERTY_HINT_RANGE, "0.0,2.0,0.01,or_greater"), "set_fallback_base_scale", "get_fallback_base_scale");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "fallback_font", PROPERTY_HINT_RESOURCE_TYPE, Font::get_class_static(), PROPERTY_USAGE_NONE), "set_fallback_font", "get_fallback_font");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "fallback_font_size", PROPERTY_HINT_RANGE, "0,256,1,or_greater,suffix:px"), "set_fallback_font_size", "get_fallback_font_size");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "fallback_icon", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static(), PROPERTY_USAGE_NONE), "set_fallback_icon", "get_fallback_icon");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "fallback_stylebox", PROPERTY_HINT_RESOURCE_TYPE, StyleBox::get_class_static(), PROPERTY_USAGE_NONE), "set_fallback_stylebox", "get_fallback_stylebox");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "fallback_sound", PROPERTY_HINT_RESOURCE_TYPE, AudioStream::get_class_static(), PROPERTY_USAGE_NONE), "set_fallback_sound", "get_fallback_sound");

	ClassDB::bind_method(D_METHOD("set_style_variable", "name", "value"), &ThemeDB::set_style_variable);
	ClassDB::bind_method(D_METHOD("clear_style_variable", "name"), &ThemeDB::clear_style_variable);
	ClassDB::bind_method(D_METHOD("has_style_variable", "name", "from"), &ThemeDB::has_style_variable, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("get_style_variable", "name", "from"), &ThemeDB::get_style_variable, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("get_style_variable_names", "from"), &ThemeDB::get_style_variable_names, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("set_theme_variant", "variant"), &ThemeDB::set_theme_variant);
	ClassDB::bind_method(D_METHOD("get_theme_variant"), &ThemeDB::get_theme_variant);
	ClassDB::bind_method(D_METHOD("get_effective_theme_variant"), &ThemeDB::get_effective_theme_variant);
	ClassDB::bind_method(D_METHOD("get_theme_variants"), &ThemeDB::get_theme_variants);
	ClassDB::bind_method(D_METHOD("set_follow_os_color_scheme", "follow"), &ThemeDB::set_follow_os_color_scheme);
	ClassDB::bind_method(D_METHOD("is_following_os_color_scheme"), &ThemeDB::is_following_os_color_scheme);
	ClassDB::bind_method(D_METHOD("set_root_font_scale", "scale"), &ThemeDB::set_root_font_scale);
	ClassDB::bind_method(D_METHOD("get_root_font_scale"), &ThemeDB::get_root_font_scale);
	ClassDB::bind_method(D_METHOD("link_property", "object", "property", "variable"), &ThemeDB::link_property);
	ClassDB::bind_method(D_METHOD("unlink_property", "object", "property"), &ThemeDB::unlink_property);
	ClassDB::bind_method(D_METHOD("get_property_link", "object", "property"), &ThemeDB::get_property_link);
	ClassDB::bind_method(D_METHOD("get_property_links", "object"), &ThemeDB::get_property_links);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "theme_variant", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_theme_variant", "get_theme_variant");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "follow_os_color_scheme", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_follow_os_color_scheme", "is_following_os_color_scheme");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "root_font_scale", PROPERTY_HINT_RANGE, "0.25,4,0.05", PROPERTY_USAGE_NONE), "set_root_font_scale", "get_root_font_scale");

	ADD_SIGNAL(MethodInfo("fallback_changed"));
	ADD_SIGNAL(MethodInfo("theme_variant_changed", PropertyInfo(Variant::STRING, "variant")));
	ADD_SIGNAL(MethodInfo("root_font_scale_changed", PropertyInfo(Variant::FLOAT, "scale")));
	ADD_SIGNAL(MethodInfo("style_variable_changed", PropertyInfo(Variant::STRING, "name"), PropertyInfo(Variant::OBJECT, "theme", PROPERTY_HINT_RESOURCE_TYPE, "Theme")));
}

// ---- Style variables ----

Vector<Ref<Theme>> ThemeDB::get_themes_in_scope(const Object *p_object) {
	Vector<Ref<Theme>> themes;
	const Node *node = Object::cast_to<Node>(p_object);
	for (const Node *n = node; n; n = n->get_parent()) {
		Ref<Theme> theme;
		if (const Control *c = Object::cast_to<Control>(n)) {
			theme = c->get_theme();
		} else if (const Window *w = Object::cast_to<Window>(n)) {
			theme = w->get_theme();
		}
		if (theme.is_valid() && !themes.has(theme)) {
			themes.push_back(theme);
		}
	}
	if (singleton) {
		Ref<Theme> project = singleton->get_project_theme();
		if (project.is_valid() && !themes.has(project)) {
			themes.push_back(project);
		}
	}
	return themes;
}

String ThemeDB::get_style_variable_text(const String &p_name) const {
	const String *text = style_variable_texts.getptr(p_name);
	return text ? *text : String();
}

bool ThemeDB::find_style_variable(const Object *p_from, const String &p_name, StyleVariable &r_variable) const {
	r_variable = StyleVariable();
	for (const Ref<Theme> &theme : get_themes_in_scope(p_from)) {
		if (theme->has_stylesheet_variable(p_name)) {
			r_variable.value = theme->get_stylesheet_variable(p_name);
			r_variable.text = theme->get_stylesheet_variable_text(p_name);
			r_variable.theme = theme;
			return true;
		}
	}
	// A theme without a style sheet does not hold the project-wide values.
	const Variant *value = style_variables.getptr(p_name);
	if (value) {
		r_variable.value = *value;
		r_variable.text = get_style_variable_text(p_name);
		return true;
	}
	return false;
}

void ThemeDB::get_style_variable_overrides_in_scope(const Object *p_from, HashMap<String, String> &r_texts) const {
	for (const KeyValue<String, String> &E : style_variable_texts) {
		r_texts[E.key] = E.value;
	}
	const Vector<Ref<Theme>> themes = get_themes_in_scope(p_from);
	for (int i = themes.size() - 1; i >= 0; i--) {
		for (const KeyValue<String, String> &E : themes[i]->get_stylesheet_variable_override_text_map()) {
			r_texts[E.key] = E.value;
		}
	}
}

// The themes with a style sheet first (what their items and variables derive from it), then everything that listens: once for
// the variable, once for each other variable that changed with it.
void ThemeDB::_announce_style_variable(const String &p_name) {
	HashSet<String> changed;
	Theme::reapply_all_stylesheets(changed);
	changed.erase(p_name);
	emit_signal(SNAME("style_variable_changed"), p_name, Ref<Theme>());
	Vector<String> derived;
	for (const String &name : changed) {
		derived.push_back(name);
	}
	derived.sort();
	for (const String &name : derived) {
		emit_signal(SNAME("style_variable_changed"), name, Ref<Theme>());
	}
}

void ThemeDB::set_style_variable(const String &p_name, const Variant &p_value) {
	ERR_FAIL_COND_MSG(!p_name.begins_with("--") || p_name.length() < 3 || p_name.contains_char(' ') || p_name.contains_char(':'), vformat("'%s' is not a custom property name (it starts with two dashes, like \"--accent\").", p_name));
	String text;
	ERR_FAIL_COND_MSG(!Theme::style_variable_to_text(p_value, text), vformat("A style variable is a Color, an int, a float or CSS text without braces or semicolons, not '%s'.", p_value.get_type() == Variant::NIL ? String("null") : p_value.stringify()));
	const String *previous = style_variable_texts.getptr(p_name);
	const bool same = previous && *previous == text;
	style_variables[p_name] = p_value;
	style_variable_texts[p_name] = text;
	if (same) {
		return;
	}
	_announce_style_variable(p_name);
}

void ThemeDB::clear_style_variable(const String &p_name) {
	if (!style_variables.erase(p_name)) {
		return;
	}
	style_variable_texts.erase(p_name);
	_announce_style_variable(p_name);
}

bool ThemeDB::has_style_variable(const String &p_name, const Node *p_from) const {
	StyleVariable variable;
	return find_style_variable(p_from, p_name, variable);
}

Variant ThemeDB::get_style_variable(const String &p_name, const Node *p_from) const {
	StyleVariable variable;
	if (!find_style_variable(p_from, p_name, variable)) {
		return Variant();
	}
	return variable.value;
}

PackedStringArray ThemeDB::get_style_variable_names(const Node *p_from) const {
	HashSet<String> names;
	for (const Ref<Theme> &theme : get_themes_in_scope(p_from)) {
		for (const KeyValue<String, Variant> &E : theme->get_stylesheet_variables()) {
			names.insert(E.key);
		}
	}
	for (const KeyValue<String, Variant> &E : style_variables) {
		names.insert(E.key);
	}
	Vector<String> sorted;
	for (const String &name : names) {
		sorted.push_back(name);
	}
	sorted.sort();
	PackedStringArray out;
	for (const String &name : sorted) {
		out.push_back(name);
	}
	return out;
}

// ---- Theme variants and the root font scale ----

ThemeDB::ThemeVariantInfo ThemeDB::parse_theme_variant(const String &p_name) {
	ThemeVariantInfo info;
	info.name = p_name.strip_edges();
	for (const String &word : info.name.to_lower().replace(",", " ").replace("\t", " ").split(" ", false)) {
		if (word == "dark") {
			info.color_scheme = 1;
		} else if (word == "light") {
			info.color_scheme = 0;
		} else if (word == "high-contrast" || word == "more-contrast" || word == "contrast-more") {
			info.contrast = 1;
		} else if (word == "low-contrast" || word == "less-contrast" || word == "contrast-less") {
			info.contrast = 2;
		}
	}
	return info;
}

ThemeDB::ThemeVariantInfo ThemeDB::get_effective_theme_variant_info() const {
	ThemeVariantInfo info = parse_theme_variant(effective_variant);
	if (!info.name.is_empty() && info.color_scheme < 0) {
		info.color_scheme = 0;
	}
	return info;
}

void ThemeDB::_refresh_effective_variant() {
	if (!theme_variant.is_empty()) {
		effective_variant = theme_variant;
		return;
	}
	if (follow_os_color_scheme) {
		DisplayServer *ds = DisplayServer::get_singleton();
		os_dark = os_dark_mode_reader ? os_dark_mode_reader() : (ds && ds->is_dark_mode_supported() && ds->is_dark_mode());
		effective_variant = os_dark ? "dark" : "light";
		return;
	}
	effective_variant = String();
}

// The themes with a style sheet resolve again first (what they derive from the new state, and the variables that changed with it),
// then the state's own signal, then one signal for each variable that moved, which the linked properties and the pages follow.
void ThemeDB::_announce_theme_state(const StringName &p_signal, const Variant &p_value) {
	HashSet<String> changed;
	Theme::reapply_all_stylesheets(changed);
	emit_signal(p_signal, p_value);
	Vector<String> names;
	for (const String &name : changed) {
		names.push_back(name);
	}
	names.sort();
	for (const String &name : names) {
		emit_signal(SNAME("style_variable_changed"), name, Ref<Theme>());
	}
}

void ThemeDB::set_theme_variant(const String &p_variant) {
	const String variant = p_variant.strip_edges();
	if (variant == theme_variant) {
		return;
	}
	const String before = effective_variant;
	theme_variant = variant;
	_refresh_effective_variant();
	if (before == effective_variant) {
		return;
	}
	_announce_theme_state(SNAME("theme_variant_changed"), effective_variant);
}

PackedStringArray ThemeDB::get_theme_variants() const {
	HashSet<String> names;
	Theme::collect_stylesheet_variants(names);
	if (page_variants_collector) {
		page_variants_collector(names);
	}
	Vector<String> sorted;
	for (const String &name : names) {
		sorted.push_back(name);
	}
	sorted.sort();
	PackedStringArray out;
	for (const String &name : sorted) {
		out.push_back(name);
	}
	return out;
}

void ThemeDB::_on_os_theme_callback() {
	callable_mp(this, &ThemeDB::os_color_scheme_changed).call_deferred();
}

void ThemeDB::os_color_scheme_changed() {
	if (!follow_os_color_scheme || !theme_variant.is_empty()) {
		return;
	}
	const String before = effective_variant;
	_refresh_effective_variant();
	if (before != effective_variant) {
		_announce_theme_state(SNAME("theme_variant_changed"), effective_variant);
	}
}

// The operating system tells when its colour scheme changes on Linux (X11 and Wayland, through the desktop portal), Windows, macOS,
// iOS and Android. A platform without the callback keeps the scheme it had at start, and set_theme_variant() is how a game follows it
// by hand. The editor owns that callback of its own, so it never follows.
void ThemeDB::_update_os_follow() {
	DisplayServer *ds = DisplayServer::get_singleton();
	if (!ds || (Engine::get_singleton() && Engine::get_singleton()->is_editor_hint())) {
		return;
	}
	if (follow_os_color_scheme && !os_callback_set) {
		ds->set_system_theme_change_callback(callable_mp(this, &ThemeDB::_on_os_theme_callback));
		os_callback_set = true;
		if (SceneTree::get_singleton()) {
			_arm_os_poll();
		} else if (MessageQueue::get_singleton()) {
			callable_mp(this, &ThemeDB::_arm_os_poll).call_deferred();
		}
	} else if (!follow_os_color_scheme && os_callback_set) {
		ds->set_system_theme_change_callback(Callable());
		os_callback_set = false;
	}
}

// The scene tree the poll runs on: it is a connection to the tree's process_frame signal, which dies with the tree (a test makes one
// for each case), so another tree is armed again.
static ObjectID _os_poll_tree;

// The poll runs once a frame from the scene tree, which does not exist while the project settings are read: it is armed from the
// message queue's first run (set_follow_os_color_scheme() defers it). It counts real time (OS ticks) and not a SceneTreeTimer's: a
// timer counts the scaled step, which is 0 while a game is paused with Engine.time_scale = 0 (a slow-motion pause, a menu), and the
// system going dark must still be noticed then. process_frame is emitted whether or not the tree is paused.
void ThemeDB::_arm_os_poll() {
	if (!follow_os_color_scheme) {
		return;
	}
	SceneTree *tree = SceneTree::get_singleton();
	if (!tree || (os_poll_armed && _os_poll_tree == tree->get_instance_id())) {
		return;
	}
	os_poll_armed = true;
	_os_poll_tree = tree->get_instance_id();
	os_poll_last_usec = OS::get_singleton()->get_ticks_usec();
	const Callable poll = callable_mp(this, &ThemeDB::_poll_os_color_scheme);
	if (!tree->is_connected(SNAME("process_frame"), poll)) {
		tree->connect(SNAME("process_frame"), poll);
	}
}

void ThemeDB::_poll_os_color_scheme() {
	if (!follow_os_color_scheme) {
		// Not followed any more: the poll stops (and arms again if it is followed again).
		SceneTree *tree = SceneTree::get_singleton();
		const Callable poll = callable_mp(this, &ThemeDB::_poll_os_color_scheme);
		if (tree && tree->is_connected(SNAME("process_frame"), poll)) {
			tree->disconnect(SNAME("process_frame"), poll);
		}
		os_poll_armed = false;
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if ((double)(now - os_poll_last_usec) * 1e-6 < os_poll_interval) {
		return;
	}
	os_poll_last_usec = now;
	os_color_scheme_changed();
}

void ThemeDB::set_follow_os_color_scheme(bool p_follow) {
	if (follow_os_color_scheme == p_follow) {
		return;
	}
	follow_os_color_scheme = p_follow;
	_update_os_follow();
	if (!theme_variant.is_empty()) {
		return;
	}
	const String before = effective_variant;
	_refresh_effective_variant();
	if (before != effective_variant && MessageQueue::get_singleton()) {
		_announce_theme_state(SNAME("theme_variant_changed"), effective_variant);
	}
}

void ThemeDB::set_root_font_scale(float p_scale) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_scale) || p_scale <= 0.0f, "The root font scale is a number above 0 (1 is the size the style sheets say).");
	p_scale = CLAMP(p_scale, 0.25f, 4.0f);
	if (p_scale == root_font_scale) {
		return;
	}
	root_font_scale = p_scale;
	_announce_theme_state(SNAME("root_font_scale_changed"), root_font_scale);
}

bool ThemeDB::link_property(Object *p_object, const String &p_property, const String &p_variable) {
	ERR_FAIL_NULL_V(p_object, false);
	ERR_FAIL_COND_V_MSG(!style_link_hooks.set_link, false, "This build cannot read style sheets, so a property cannot be linked to a variable.");
	ERR_FAIL_COND_V_MSG(p_variable.strip_edges().is_empty(), false, "Name the variable to link to, like \"--accent\"; unlink_property() removes a link.");
	return style_link_hooks.set_link(p_object, p_property, p_variable);
}

void ThemeDB::unlink_property(Object *p_object, const String &p_property) {
	ERR_FAIL_NULL(p_object);
	if (style_link_hooks.set_link) {
		style_link_hooks.set_link(p_object, p_property, String());
	}
}

String ThemeDB::get_property_link(const Object *p_object, const String &p_property) const {
	ERR_FAIL_NULL_V(p_object, String());
	return style_link_hooks.get_link ? style_link_hooks.get_link(p_object, p_property) : String();
}

Dictionary ThemeDB::get_property_links(const Object *p_object) const {
	ERR_FAIL_NULL_V(p_object, Dictionary());
	return style_link_hooks.get_links ? style_link_hooks.get_links(p_object) : Dictionary();
}

// Memory management, reference, and initialization.

ThemeDB *ThemeDB::singleton = nullptr;
ThemeDB::StyleLinkHooks ThemeDB::style_link_hooks;

ThemeDB *ThemeDB::get_singleton() {
	return singleton;
}

ThemeDB::ThemeDB() {
	singleton = this;
	if (MessageQueue::get_singleton()) { // May not exist in tests etc.
		callable_mp(this, &ThemeDB::_sort_theme_items).call_deferred();
	}
}

ThemeDB::~ThemeDB() {
	if (os_callback_set && DisplayServer::get_singleton()) {
		DisplayServer::get_singleton()->set_system_theme_change_callback(Callable());
	}

	// For technical reasons unit tests recreate and destroy the default
	// theme over and over again. Make sure that finalize_theme() also
	// frees any objects that can be recreated by initialize_theme*().

	_finalize_theme_contexts();

	default_theme.unref();
	project_theme.unref();

	fallback_font.unref();
	fallback_icon.unref();
	fallback_stylebox.unref();
	fallback_sound.unref();

	singleton = nullptr;
}

void ThemeContext::_emit_changed() {
	emit_signal(CoreStringName(changed));
}

void ThemeContext::set_themes(Vector<Ref<Theme>> &p_themes) {
	for (const Ref<Theme> &theme : themes) {
		theme->disconnect_changed(callable_mp(this, &ThemeContext::_emit_changed));
	}

	themes.clear();

	for (const Ref<Theme> &theme : p_themes) {
		if (theme.is_null()) {
			continue;
		}

		themes.push_back(theme);
		theme->connect_changed(callable_mp(this, &ThemeContext::_emit_changed));
	}

	_emit_changed();
}

const Vector<Ref<Theme>> ThemeContext::get_themes() const {
	return themes;
}

Ref<Theme> ThemeContext::get_fallback_theme() const {
	// We expect all contexts to be valid and non-empty, but just in case...
	if (themes.is_empty()) {
		return ThemeDB::get_singleton()->get_default_theme();
	}

	return themes[themes.size() - 1];
}

void ThemeContext::_bind_methods() {
	ADD_SIGNAL(MethodInfo("changed"));
}
