/**************************************************************************/
/*  html_component.h                                                      */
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

#include "../dom/html_dom.h"
#include "css_style_sheet.h"
#include "html_component_props.h"
#include "html_console.h"
#include "html_element.h"

#include "core/object/ref_counted.h"
#include "core/object/script_language.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/vector.h"

class HtmlView;
class HtmlElement;

// Components (modules/html_ui/DESIGN.md, "Components"): a `.html` file registered under a tag name with a hyphen. Every such
// element of a document gets the component's template instantiated inside it (light DOM, no shadow DOM), its `<slot>`s
// receive the element's original children, its `<style>` applies only inside instances, and an optional script beside it
// gets lifecycle calls. All the work is in this file; HtmlView and HtmlElement only call the hooks listed in DESIGN.md.

// Optional base class for a component's script (`extends HtmlComponent`). A component script may also extend RefCounted:
// the engine calls `_ready`, `_attribute_changed` and `_removed` by name on whatever the script defines. The script's exported variables
// (`@export var max_hp := 3`) are set from the host's same-named attributes (`max-hp="5"`) in the variable's type, before `_ready` and
// again when the attribute changes; `_attribute_changed` runs after the variable is updated (task 636).
class HtmlComponent : public RefCounted {
	GDCLASS(HtmlComponent, RefCounted);

	Ref<HtmlElement> host;

protected:
	static void _bind_methods();

	GDVIRTUAL1(_ready, Ref<HtmlElement>)
	GDVIRTUAL3(_attribute_changed, String, String, String)
	GDVIRTUAL0(_removed)

public:
	void set_host(const Ref<HtmlElement> &p_host) { host = p_host; }
	Ref<HtmlElement> get_host() const { return host; }
};

namespace HtmlUI {

// One registered component: where its template and script come from. Process-wide, like the project settings it reads.
struct ComponentDefinition {
	String html_path; // Empty when html_source was given directly.
	String html_source;
	bool from_source = false;
	String script_path; // Empty: look beside html_path for a .gd or .gdb of the same base name.
	Ref<Script> script; // Given directly (register_component_source), wins over script_path.
	uint32_t version = 0; // Bumped on every (re)registration, so a view reloads a template whose definition changed.
	String owner_mod; // The id of the mod (HtmlMods) that registered it: a view set up by HtmlMod::load_page expands only its own mod's tags (task 798).
	bool no_script = false; // A mod component the policy gives no script: the .gd or .gdb beside the template is not looked for either.
	// A component of a mod that does not have the FULL policy: shown only where the view is sandboxed, and its markup is inert
	// except on the mod's own page (Node::inert).
	bool confined = false;
	Ref<RefCounted> grants; // A sandboxed mod's (view/html_mods_sandbox.h): what a `bind:` hands its script is filtered by them.
};

class ComponentRegistry {
	static HashMap<StringName, ComponentDefinition> &_definitions();
	static bool scanned;
	static uint32_t next_version;
	static HashMap<String, HashSet<StringName>> &_mod_grants();
	static void _scan_folder(const String &p_folder, int p_depth);

public:
	static bool is_valid_tag(const String &p_tag);
	// The game's components (and other mods') that a confined mod's markup may place (HtmlMod.grant_component()).
	static void grant_to_mod(const String &p_mod, const StringName &p_tag) { _mod_grants()[p_mod].insert(p_tag); }
	static void revoke_from_mod(const String &p_mod, const StringName &p_tag);
	static void revoke_all_from_mod(const String &p_mod) { _mod_grants().erase(p_mod); }
	static bool is_granted_to_mod(const String &p_mod, const StringName &p_tag);
	static Vector<StringName> get_granted_to_mod(const String &p_mod);
	static void register_path(const String &p_tag, const String &p_html_path, const String &p_script_path);
	static void register_source(const String &p_tag, const String &p_html, const Ref<Script> &p_script);
	// A component of a mod (view/html_mods.cpp): the script is only the one named (empty: none, and none is looked for beside the template).
	static void register_mod(const String &p_tag, const String &p_html_path, const String &p_script_path, const String &p_owner, bool p_confined);
	// The same for a SANDBOXED mod: p_script is already compiled in safe mode, or null for no script.
	static void register_sandboxed_mod(const String &p_tag, const String &p_html_path, const Ref<Script> &p_script, const String &p_owner, const Ref<RefCounted> &p_grants);
	static void unregister(const String &p_tag);
	// Drops every registration (module shutdown), so no Ref<Script> outlives the script languages.
	static void clear();
	// Registers every `<name>.html` under the project setting `html_ui/components/folder` whose name has a hyphen and which
	// was not registered by hand. Runs once, on first use; rescan() runs it again.
	static void ensure_scanned();
	static void rescan();
	static bool is_empty();
	static const ComponentDefinition *find(const StringName &p_tag);
	// The script of a registered component (the one given, the one named, or the .gd/.gdb beside the template), or null. The editor reads
	// its exported variables from it without running anything (task 636).
	static Ref<Script> load_script(const StringName &p_tag);
	static Vector<String> get_tags();
};

// What an HtmlView keeps for its components: parsed templates, instances and which nodes belong to which instance.
class ViewComponents {
	struct Template {
		bool valid = false;
		uint32_t definition_version = 0;
		Vector<NodeId> nodes; // Detached nodes in the view's own Dom; cloned for every instance.
		Ref<Script> script;
		Vector<ComponentExport> exports; // The script's exported variables: attributes set them (task 636).
		Ref<CssStyleSheet> sheet; // The scoped styles, also listed in `sheets`.
	};

	struct Instance {
		uint32_t generation = 0;
		StringName tag;
		Ref<RefCounted> object; // The script instance, null when the component has no script.
		bool expanded = false;
		bool ready = false; // `_ready` has been called.
		bool detached = false; // Taken out by remove(): a new script instance, and `_ready`, when it is put back.
		HashMap<StringName, Variant> defaults; // An exported variable's value before an attribute first set it: what removing the attribute restores.
	};

	HashMap<StringName, Template> templates;
	HashMap<NodeId, Instance> instances;
	HashMap<NodeId, NodeId> scope_of; // Node cloned from a template -> the host whose template it came from.
	Vector<Ref<CssStyleSheet>> sheets; // Scoped, one per component used in this view.
	int depth = 0;
	bool from_binding = false; // A bind: write is in progress: the variable has its real value already, the attribute's text is not parsed again.

	Template *_get_template(HtmlView &p_view, const StringName &p_tag, const ComponentDefinition &p_def);
	bool _load_template(HtmlView &p_view, const StringName &p_tag, const ComponentDefinition &p_def, Template &r_template);
	void _expand(HtmlView &p_view, NodeId p_host, const Template &p_template, bool p_inert);
	NodeId _clone(HtmlView &p_view, NodeId p_source, NodeId p_host, bool p_inert);
	void _distribute_slots(HtmlView &p_view, NodeId p_host, Vector<NodeId> &p_light);
	void _forget_subtree(Dom &p_dom, NodeId p_root);
	void _destroy_template(HtmlView &p_view, Template &r_template);
	bool _is_attached(const HtmlView &p_view, NodeId p_node) const;
	Ref<RefCounted> _instantiate_script(HtmlView &p_view, const Ref<Script> &p_script, const String &p_tag);
	NodeId use_site = INVALID_NODE; // the element being expanded, for messages (task 646)
	void _report(HtmlView &p_view, HtmlConsole::Level p_level, const StringName &p_tag, const String &p_what, const String &p_fix);
	void _call(HtmlView &p_view, Object *p_object, const StringName &p_method, const Variant *p_args, int p_argc);
	const Vector<ComponentExport> *_exports_of(NodeId p_node) const;
	const ComponentDefinition *_definition_of(NodeId p_host) const;
	// The confined mod whose markup or script p_node is in: its nearest component, else the mod page. Empty for none.
	String _mod_around(const HtmlView &p_view, NodeId p_node) const;
	bool _in_game_template(NodeId p_node) const; // Cloned from the template of a component that is no confined mod's.
	bool _may_place(HtmlView &p_view, NodeId p_node, const ComponentDefinition &p_def, const StringName &p_tag);
	int host_writes = 0; // Above 0: the game's own code is writing markup.
	// Sets the exported variable `p_export` of the instance on p_node: from the attribute's text, from a real value, or (both null) back to
	// its default. A value that does not fit is one console problem at the attribute, and the variable keeps what it had.
	void _assign_export(HtmlView &p_view, NodeId p_node, const ComponentExport &p_export, const StringName &p_attribute, const String *p_text, const Variant *p_value);
	void _apply_attributes(HtmlView &p_view, NodeId p_node);

public:
	// Expands every unexpanded component host in the subtree of p_root (which must be attached to the document), nested
	// hosts included, then calls `_ready` on the new instances, innermost first.
	void expand_subtree(HtmlView &p_view, NodeId p_root);
	// Around the expansion of markup the game's own code wrote (set_inner_html(), append_child()) into a confined mod's page.
	void begin_host_write() { host_writes++; }
	void end_host_write() { host_writes--; }
	// Whether a mod's script may set p_name on p_node (task 827). r_why is set when not.
	bool mod_script_may_set(const HtmlView &p_view, NodeId p_node, const String &p_name, String &r_why) const;
	// The whole document: after a load.
	void expand_all(HtmlView &p_view);
	// Called before a subtree is destroyed: `_removed` on its instances, and forget them.
	void subtree_removed(HtmlView &p_view, NodeId p_root);
	// HtmlElement.remove(): `_removed` on the instances, which are let go; the expanded content stays.
	void subtree_detached(HtmlView &p_view, NodeId p_root);
	// Drops everything (the DOM is about to be replaced); p_notify calls `_removed` first.
	void clear(HtmlView &p_view, bool p_notify);
	// `set_attribute`/`remove_attribute` on an expanded host. The exported variable of that name is updated, then `_attribute_changed` runs.
	void attribute_changed(HtmlView &p_view, NodeId p_node, const String &p_name, const String &p_old, const String &p_new, bool p_was_present = true, bool p_is_present = true);
	// `bind:name="expr"` on a component host: when the component exports a variable of that name, the real value goes to it (an Array, a
	// Resource, not their text). A value that is not plain text (an Array, Dictionary, Object...) is then not written to the attribute at
	// all (its text would be a cost and no use) and `_attribute_changed(name, "", "")` is called: BIND_DONE. For any other value the
	// caller writes the attribute under a BindWrite, which keeps the text from being parsed a second time: BIND_TEXT.
	enum BindResult {
		BIND_NONE, // Not an exported variable: the binding writes the attribute as it always did.
		BIND_TEXT,
		BIND_DONE,
	};
	BindResult bind_value(HtmlView &p_view, NodeId p_node, const String &p_name, const Variant &p_value);
	struct BindWrite {
		ViewComponents &components;
		BindWrite(ViewComponents &p_components, bool p_on) :
				components(p_components) {
			components.from_binding = p_on;
		}
		~BindWrite() { components.from_binding = false; }
	};
	// The exported variables of the component on p_node (empty when it has none or is not one): for the Inspector and tests.
	Vector<ComponentExport> get_exports(NodeId p_node) const {
		const Vector<ComponentExport> *e = _exports_of(p_node);
		return e ? *e : Vector<ComponentExport>();
	}
	// The component script object `on:click="method"` on p_node resolves to, or nullptr.
	Object *find_handler_object(NodeId p_node, const StringName &p_method) const;
	// The script object of the component whose template made this node, or null (no component, or one with no script).
	Object *get_scope_object(NodeId p_node) const;
	Ref<RefCounted> get_component(NodeId p_node) const;
	// The host whose template p_node was cloned from, or INVALID_NODE for a node of the page (binding).
	NodeId get_scope_host(NodeId p_node) const {
		HashMap<NodeId, NodeId>::ConstIterator it = scope_of.find(p_node);
		return it ? it->value : INVALID_NODE;
	}
	// A node cloned from p_like (a template node of a list) belongs to the same component scope (binding).
	void adopt_scope(NodeId p_new, NodeId p_like) {
		HashMap<NodeId, NodeId>::ConstIterator it = scope_of.find(p_like);
		if (it) {
			const NodeId host = it->value;
			scope_of[p_new] = host;
		}
	}
	const Vector<Ref<CssStyleSheet>> &get_sheets() const { return sheets; }
	bool has_instances() const { return !instances.is_empty(); }
};

} // namespace HtmlUI

// A component's CSS with every selector scoped to its tag (see the comment above scope_css() in html_component.cpp); exposed
// for the tests.
String html_ui_scope_component_css(const String &p_css, const String &p_tag);
