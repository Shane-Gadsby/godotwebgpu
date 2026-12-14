/**************************************************************************/
/*  theme_db.h                                                            */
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

#include "core/object/ref_counted.h"
#include "scene/resources/theme.h"

#include <functional>

class Font;
class Node;
class AudioStream;
class StyleBox;
class Texture2D;
class ThemeContext;

// Macros for binding theme items of this class. This information is used for the documentation, theme
// overrides, etc. This is also the basis for theme cache.

#define BIND_THEME_ITEM(m_data_type, m_class, m_prop) \
	ThemeDB::get_singleton()->bind_class_item(m_data_type, get_class_static(), #m_prop, #m_prop, \
			[](Node *p_instance, const StringName &p_item_name, const StringName &p_type_name) { \
				m_class *p_cast = Object::cast_to<m_class>(p_instance); \
				p_cast->theme_cache.m_prop = p_cast->get_theme_item(m_data_type, p_item_name, p_type_name); \
			})

#define BIND_THEME_ITEM_CUSTOM(m_data_type, m_class, m_prop, m_item_name) \
	ThemeDB::get_singleton()->bind_class_item(m_data_type, get_class_static(), #m_prop, m_item_name, \
			[](Node *p_instance, const StringName &p_item_name, const StringName &p_type_name) { \
				m_class *p_cast = Object::cast_to<m_class>(p_instance); \
				p_cast->theme_cache.m_prop = p_cast->get_theme_item(m_data_type, p_item_name, p_type_name); \
			})

// Macro for binding theme items used by this class, but defined/binded by other classes. This is primarily used for
// the theme cache. Can also be used to list such items in documentation.

#define BIND_THEME_ITEM_EXT(m_data_type, m_class, m_prop, m_item_name, m_type_name) \
	ThemeDB::get_singleton()->bind_class_external_item(m_data_type, get_class_static(), #m_prop, m_item_name, m_type_name, \
			[](Node *p_instance, const StringName &p_item_name, const StringName &p_type_name) { \
				m_class *p_cast = Object::cast_to<m_class>(p_instance); \
				p_cast->theme_cache.m_prop = p_cast->get_theme_item(m_data_type, p_item_name, p_type_name); \
			})

class ThemeDB : public Object {
	GDCLASS(ThemeDB, Object);

	static ThemeDB *singleton;

	// Global Theme resources used by the default theme context.

	Ref<Theme> default_theme;
	Ref<Theme> project_theme;

	HashMap<String, Variant> style_variables;
	HashMap<String, String> style_variable_texts;
	void _announce_style_variable(const String &p_name);

	// Theme variants: one name for the whole project (`dark`, `high-contrast`, `colour-blind`), the root font scale, and whether the
	// operating system's dark mode picks the variant while none is set.
	String theme_variant;
	bool follow_os_color_scheme = false;
	bool os_dark = false;
	bool os_callback_set = false;
	bool os_poll_armed = false;
	uint64_t os_poll_last_usec = 0;
	void _arm_os_poll();
	void _poll_os_color_scheme();
	float root_font_scale = 1.0f;
	String effective_variant;
	void _refresh_effective_variant();
	void _announce_theme_state(const StringName &p_signal, const Variant &p_value);
	void _update_os_follow();
	void _on_os_theme_callback();

	// Universal default values, final fallback for every theme.

	float fallback_base_scale = 1.0;
	Ref<Font> fallback_font;
	int fallback_font_size = 16;
	Ref<Texture2D> fallback_icon;
	Ref<StyleBox> fallback_stylebox;
	Ref<AudioStream> fallback_sound;

	// Global theme contexts used to scope global Theme resources.

	ThemeContext *default_theme_context = nullptr;
	HashMap<Node *, ThemeContext *> theme_contexts;

	void _propagate_theme_context(Node *p_from_node, ThemeContext *p_context);
	void _init_default_theme_context();
	void _finalize_theme_contexts();

	// Binding of theme items to Node classes.

public:
	typedef std::function<void(Node *, const StringName &, const StringName &)> ThemeItemSetter;

	struct ThemeItemBind {
		Theme::DataType data_type;
		StringName class_name;
		StringName item_name;
		StringName type_name;
		bool external = false;

		ThemeItemSetter setter;

		struct SortByType {
			_FORCE_INLINE_ bool operator()(const ThemeItemBind &l, const ThemeItemBind &r) const {
				return l.data_type < r.data_type;
			}
		};
	};

private:
	HashMap<StringName, HashMap<StringName, ThemeItemBind>> theme_item_binds;
	HashMap<StringName, List<ThemeItemBind>> theme_item_binds_list; // Used for listing purposes.

	void _sort_theme_items();

protected:
	static void _bind_methods();

public:
	void initialize_theme();
	void initialize_theme_noproject();
	void finalize_theme();

	// Global Theme resources.

	void set_default_theme(const Ref<Theme> &p_default);
	Ref<Theme> get_default_theme();

	void set_project_theme(const Ref<Theme> &p_project_default);
	Ref<Theme> get_project_theme();

	// Universal fallback values.

	void set_fallback_base_scale(float p_base_scale);
	float get_fallback_base_scale();

	void set_fallback_font(const Ref<Font> &p_font);
	Ref<Font> get_fallback_font();

	void set_fallback_font_size(int p_font_size);
	int get_fallback_font_size();

	void set_fallback_icon(const Ref<Texture2D> &p_icon);
	Ref<Texture2D> get_fallback_icon();

	void set_fallback_stylebox(const Ref<StyleBox> &p_stylebox);
	Ref<StyleBox> get_fallback_stylebox();

	void set_fallback_sound(const Ref<AudioStream> &p_sound);
	Ref<AudioStream> get_fallback_sound();

	void get_native_type_dependencies(const StringName &p_base_type, Vector<StringName> &r_result);

	// Style variables: the custom properties (`--accent`) of the style sheets of the themes, readable and settable at runtime. A
	// project-wide value is read by every theme that has a style sheet (over the sheet's own), a theme's own by that theme
	// (Theme::set_stylesheet_variable_override); the value nearest to a node, in the themes it is styled by, is the one it sees.
	struct StyleVariable {
		Variant value;
		String text; // As CSS text with its units.
		Ref<Theme> theme; // The theme it was found in, null for a project-wide value no theme holds.
	};
	// The themes that style an object, nearest first: its own and its ancestors' (Control or Window), then the project theme. Null
	// gives the project theme alone.
	static Vector<Ref<Theme>> get_themes_in_scope(const Object *p_object);
	bool find_style_variable(const Object *p_from, const String &p_name, StyleVariable &r_variable) const;
	// The values set at runtime that apply to an object: the project-wide ones, then those of the themes it is styled by, the
	// nearest last, as CSS text.
	void get_style_variable_overrides_in_scope(const Object *p_from, HashMap<String, String> &r_texts) const;
	const HashMap<String, Variant> &get_style_variable_map() const { return style_variables; }
	String get_style_variable_text(const String &p_name) const;

	void set_style_variable(const String &p_name, const Variant &p_value);
	void clear_style_variable(const String &p_name);
	bool has_style_variable(const String &p_name, const Node *p_from = nullptr) const;
	Variant get_style_variable(const String &p_name, const Node *p_from = nullptr) const;
	PackedStringArray get_style_variable_names(const Node *p_from = nullptr) const;

	// Theme variants. A variant is a name; the style sheets of the themes (Theme.stylesheet) and of every HtmlView answer to it:
	// `[data-theme="name"]` on the root element (the data-theme attribute of every HtmlView's root element is the variant too), and
	// the words `dark` and `light` set prefers-color-scheme, `high-contrast` (or `more-contrast`) and `low-contrast` (or
	// `less-contrast`) set prefers-contrast. A name of several words ("dark high-contrast") does all of them at once; the empty name
	// is no variant. Setting one re-resolves every theme with a sheet, then tells the Controls and the pages.
	struct ThemeVariantInfo {
		String name;
		int color_scheme = -1; // -1 not said, 0 light, 1 dark
		int contrast = -1; // -1 not said, 0 none, 1 more, 2 less
	};
	static ThemeVariantInfo parse_theme_variant(const String &p_name);
	void set_theme_variant(const String &p_variant);
	String get_theme_variant() const { return theme_variant; }
	// What is in force: the variant that was set, else the operating system's colour scheme when it is followed, else nothing.
	String get_effective_theme_variant() const { return effective_variant; }
	// A variant in force that names no colour scheme is light: the Controls and the pages then agree whatever the system is in.
	ThemeVariantInfo get_effective_theme_variant_info() const;
	// The variants the style sheets of the themes have rules for, and (through page_variants_collector, which the module that reads
	// pages fills in) those of the pages on screen.
	PackedStringArray get_theme_variants() const;
	static inline void (*page_variants_collector)(HashSet<String> &r_variants) = nullptr;
	// While the operating system's colour scheme is followed it is also read by the clock once a frame: not every display server calls back when it
	// changes (the web one does not), and a poll costs one call a second. Seconds between two reads.
	static inline double os_poll_interval = 1.0;
	// Whether the operating system is in dark mode; a test sets another reader for it (the display server is asked when it is none).
	static inline bool (*os_dark_mode_reader)() = nullptr;
	// The system's colour scheme changed (what the display server's callback calls, deferred): the variant follows when it is followed.
	void os_color_scheme_changed();
	void set_follow_os_color_scheme(bool p_follow);
	bool is_following_os_color_scheme() const { return follow_os_color_scheme; }
	void set_root_font_scale(float p_scale);
	float get_root_font_scale() const { return root_font_scale; }

	// The module that reads style sheets (html_ui) fills these in; without it a link stays inert metadata.
	struct StyleLinkHooks {
		bool (*set_link)(Object *p_object, const String &p_property, const String &p_expression) = nullptr;
		String (*get_link)(const Object *p_object, const String &p_property) = nullptr;
		Dictionary (*get_links)(const Object *p_object) = nullptr;
	};
	static StyleLinkHooks style_link_hooks;
	bool link_property(Object *p_object, const String &p_property, const String &p_variable);
	void unlink_property(Object *p_object, const String &p_property);
	String get_property_link(const Object *p_object, const String &p_property) const;
	Dictionary get_property_links(const Object *p_object) const;

	// Global theme contexts.

	ThemeContext *create_theme_context(Node *p_node, Vector<Ref<Theme>> &p_themes);
	void destroy_theme_context(Node *p_node);

	ThemeContext *get_theme_context(Node *p_node) const;
	ThemeContext *get_default_theme_context() const;
	ThemeContext *get_nearest_theme_context(Node *p_for_node) const;

	// Theme item binding.

	void bind_class_item(Theme::DataType p_data_type, const StringName &p_class_name, const StringName &p_prop_name, const StringName &p_item_name, ThemeItemSetter p_setter);
	void bind_class_external_item(Theme::DataType p_data_type, const StringName &p_class_name, const StringName &p_prop_name, const StringName &p_item_name, const StringName &p_type_name, ThemeItemSetter p_setter);
	void update_class_instance_items(Node *p_instance);

	void get_class_list(HashSet<StringName> &r_list) const;
	void get_class_items(const StringName &p_class_name, List<ThemeItemBind> *r_list, bool p_include_inherited = false, Theme::DataType p_filter_type = Theme::DATA_TYPE_MAX);

#ifdef TOOLS_ENABLED
	// Debug icons re-scaling.
	void regenerate_debug_icons(float p_scale);
#endif

	// Memory management, reference, and initialization.

	static ThemeDB *get_singleton();
	ThemeDB();
	~ThemeDB();
};

class ThemeContext : public Object {
	GDCLASS(ThemeContext, Object);

	friend class ThemeDB;

	Node *node = nullptr;
	ThemeContext *parent = nullptr;

	// Themes are stacked in the order of relevance, for easy iteration.
	// This means that the first theme is the one you should check first,
	// and the last theme is the fallback theme where every lookup ends.
	Vector<Ref<Theme>> themes;

	void _emit_changed();

protected:
	static void _bind_methods();

public:
	void set_themes(Vector<Ref<Theme>> &p_themes);
	const Vector<Ref<Theme>> get_themes() const;
	Ref<Theme> get_fallback_theme() const;
};
