/**************************************************************************/
/*  test_html_ui_sandbox.h                                                */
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

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/core_bind.h"
#include "core/error/error_macros.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/resource_uid.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/dom/html_limits.h"
#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The sandbox (dom/html_limits.h, view/html_view_limits.cpp; tasks 611 and 612): a sandboxed page may call only what its own scripts
// define, and may name only plain files of the kinds it is allowed, never a Godot resource (which can carry a script).

namespace TestHtmlUISandbox {

using namespace HtmlUI;

struct ScriptingOn {
	bool was_enabled = ScriptServer::is_scripting_enabled();
	ScriptingOn() {
		GDScriptLanguage::get_singleton()->init();
		ScriptServer::set_scripting_enabled(true);
	}
	~ScriptingOn() {
		ScriptServer::set_scripting_enabled(was_enabled);
		GDScriptLanguage::get_singleton()->finish();
	}
};

static Variant make_object(const String &p_source) {
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code(p_source);
	REQUIRE(script->reload() == OK);
	Object *o = ClassDB::instantiate(script->get_instance_base_type());
	REQUIRE(o != nullptr);
	RefCounted *rc = Object::cast_to<RefCounted>(o);
	REQUIRE(rc != nullptr);
	Ref<RefCounted> ref(rc);
	o->set_script(script);
	return Variant(ref);
}

static HtmlView *make_view(const String &p_html, bool p_sandbox, const Variant &p_model = Variant(), const String &p_doc = String()) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_content_minimum_size(false);
	view->set_sandbox(p_sandbox);
	if (p_sandbox) {
		PackedStringArray roots;
		roots.push_back("user://html_ui_sandbox_test/");
		view->set_allowed_roots(roots);
	}
	view->set_model(p_model);
	view->load_html_string(p_html, p_doc);
	view->update_now();
	return view;
}

static int console_count(HtmlView *p_view, const String &p_part) {
	int n = 0;
	for (const HtmlConsole::Entry &e : p_view->get_console().get_entries()) {
		if (e.text.contains(p_part)) {
			n += 1;
		}
	}
	return n;
}

static const String TEST_DIR = "user://html_ui_sandbox_test";

static void write_file(const String &p_name, const String &p_text) {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(TEST_DIR));
	Ref<FileAccess> f = FileAccess::open(TEST_DIR.path_join(p_name), FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

// A text resource that is a texture and carries a script: loading it runs `_init()`, which sets the environment variable.
static void write_evil_tres(const String &p_name, const String &p_variable) {
	write_file(p_name,
			"[gd_resource type=\"GradientTexture2D\" load_steps=3 format=3]\n"
			"[sub_resource type=\"Gradient\" id=\"g\"]\n"
			"[sub_resource type=\"GDScript\" id=\"s\"]\n"
			"script/source = \"extends GradientTexture2D\\nfunc _init():\\n\\tOS.set_environment('" +
					p_variable + "', 'ran')\\n\"\n"
								 "[resource]\n"
								 "script = SubResource(\"s\")\n"
								 "width = 64\n"
								 "height = 64\n"
								 "gradient = SubResource(\"g\")\n");
}

TEST_CASE("[HtmlUI][Sandbox] a sandboxed page cannot call an engine singleton from a handler or a binding (task 611)") {
	OS::get_singleton()->set_environment("HTMLUI_SBX_SECRET", "hunter2");
	OS::get_singleton()->unset_environment("HTMLUI_SBX_HANDLER");
	const String html = "<!DOCTYPE html><button id='b' style='width:200px;height:100px' on:click=\"OS.set_environment('HTMLUI_SBX_HANDLER', 'handler-ran')\">x</button>"
						"<p id='p'>{{ OS.get_environment('HTMLUI_SBX_SECRET') }}</p>";
	{
		// The control: the page runs as it always did when it is not sandboxed (it is what proves the checks below can fail).
		HtmlView *view = make_view(html, false);
		view->get_element_by_id("b")->click();
		view->update_now();
		CHECK(OS::get_singleton()->get_environment("HTMLUI_SBX_HANDLER") == "handler-ran");
		CHECK(view->get_element_by_id("p")->get_text_content() == "hunter2");
		memdelete(view);
	}
	OS::get_singleton()->unset_environment("HTMLUI_SBX_HANDLER");
	{
		HtmlView *view = make_view(html, true);
		for (int i = 0; i < 3; i++) {
			view->get_element_by_id("b")->click();
		}
		view->update_now();
		CHECK(OS::get_singleton()->get_environment("HTMLUI_SBX_HANDLER").is_empty());
		CHECK_FALSE(view->get_element_by_id("p")->get_text_content().contains("hunter2"));
		// Told once, naming what was blocked and why.
		CHECK(console_count(view, "autoload or engine singleton") == 1);
		CHECK(console_count(view, "'OS' is an autoload") == 1);
		memdelete(view);
	}
	OS::get_singleton()->unset_environment("HTMLUI_SBX_SECRET");
}

TEST_CASE("[HtmlUI][Sandbox] a sandboxed page may call what its own scripts define, and no other method (task 611)") {
	ScriptingOn scripting;
	const String source =
			"extends RefCounted\n"
			"var count = 0\n"
			"var name = 'ada'\n"
			"var items = [1, 2, 3]\n"
			"func bump(): count += 1\n"
			"func double(x): return x * 2\n";
	for (const bool sandbox : { false, true }) {
		const String html = String("<button id='ok' on:click='bump()'>x</button>") +
				"<button id='native' on:click=\"call('bump')\">x</button>" +
				"<button id='set' on:click=\"set('count', 99)\">x</button>" +
				"<p id='a'>{{ name.to_upper() }} {{ items.size() }} {{ double(21) }}</p>" +
				"<p id='b'>{{ get_class() }}</p>" +
				"<p id='c'>{{ format_number(1234) }}</p>" +
				(sandbox ? "<p id='m'>{{ items.map(Callable(self, 'bump')) }}</p>" : "");
		Variant model = make_object(source);
		RefCounted *object = Object::cast_to<RefCounted>(model.get_validated_object());
		HtmlView *view = make_view(html, sandbox, model);
		view->get_element_by_id("ok")->click();
		CHECK(int(object->get("count")) == 1); // its own method: both ways
		view->get_element_by_id("native")->click(); // the engine's `call` on the model
		view->get_element_by_id("set")->click(); // and `set`
		view->update_now();
		CHECK(view->get_element_by_id("a")->get_text_content() == "ADA 3 42");
		CHECK(view->get_element_by_id("c")->get_text_content().begins_with("1")); // the page's own locale helper
		if (sandbox) {
			CHECK(int(object->get("count")) == 1);
			CHECK_FALSE(view->get_element_by_id("b")->get_text_content().contains("RefCounted")); // get_class() is the engine's, not the page's
			CHECK(console_count(view, "call") >= 1);
			CHECK(console_count(view, "Callable") >= 1); // no Callable goes in as an argument
		} else {
			CHECK(int(object->get("count")) == 99); // not sandboxed: the same page does all of it
			CHECK(view->get_element_by_id("b")->get_text_content().contains("RefCounted"));
		}
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Sandbox] a sandboxed page cannot reach the game's scene or call on another object (task 611)") {
	ScriptingOn scripting;
	OS::get_singleton()->unset_environment("HTMLUI_SBX_NODE");
	Variant other = make_object("extends RefCounted\nfunc poke(): OS.set_environment('HTMLUI_SBX_NODE', 'poked')\n");
	Dictionary model;
	model["other"] = other;
	const String html = "<button id='b' on:click='other.poke()'>x</button><button id='e' on:click='%Nope.poke()'>x</button>"
						"<p id='p'>{{ other.poke() }}</p>";
	HtmlView *view = make_view(html, true, model);
	view->get_element_by_id("b")->click();
	view->get_element_by_id("e")->click();
	view->update_now();
	CHECK(OS::get_singleton()->get_environment("HTMLUI_SBX_NODE").is_empty()); // a model's member is not the page's own model
	CHECK(console_count(view, "poke") >= 1);
	CHECK(console_count(view, "scene") >= 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Sandbox] a Godot resource named as a file is never loaded by a sandboxed page (task 612)") {
	ScriptingOn scripting;
	const char *kinds[] = { "img", "link", "import", "iframe", "font", "sound" };
	for (const char *kind : kinds) {
		write_evil_tres(String("evil_") + kind + ".tres", String("HTMLUI_SBX_FILE_") + String(kind).to_upper());
	}
	write_file("import.css", "@import url('evil_import.tres'); #p{width:10px}");
	write_file("evil.png.import", "[remap]\nimporter=\"texture\"\npath=\"user://html_ui_sandbox_test/evil_img.tres\"\n");
	write_file("evil.png", "this is no png");
	write_file("ok.css", "#p{width:33px}");
	Ref<Image> png = Image::create_empty(30, 30, false, Image::FORMAT_RGBA8);
	png->save_png(ProjectSettings::get_singleton()->globalize_path(TEST_DIR.path_join("ok.png")));
	const String doc = TEST_DIR.path_join("page.html");
	const String html = "<link rel='stylesheet' href='evil_link.tres'><link rel='stylesheet' href='import.css'><link rel='stylesheet' href='ok.css'>"
						"<style>@font-face { font-family: 'Evil'; src: url('evil_font.tres'); }</style>"
						"<body style='margin:0'><p id='p' style='font-family: Evil'>x</p>"
						"<img id='evil' src='evil_img.tres'><img id='remap' src='evil.png'><img id='ok' src='ok.png'>"
						"<iframe id='f' src='evil_iframe.tres'></iframe></body>";
	for (const bool sandbox : { false, true }) {
		for (const char *kind : kinds) {
			OS::get_singleton()->unset_environment(String("HTMLUI_SBX_FILE_") + String(kind).to_upper());
		}
		HtmlView *view = make_view(html, sandbox, Variant(), doc);
		view->update_now();
		view->get_ui_sound_stream(TEST_DIR.path_join("evil_sound.tres"));
		const auto ran = [&](const char *p_kind) {
			return !OS::get_singleton()->get_environment(String("HTMLUI_SBX_FILE_") + String(p_kind).to_upper()).is_empty();
		};
		if (sandbox) {
			for (const char *kind : kinds) {
				CHECK_MESSAGE(!ran(kind), "a sandboxed page loaded this as a resource: " << kind);
			}
			CHECK(view->get_element_by_id("evil")->get_bounding_rect().size.x != 64.0f);
			// What is plain still works: the .css, the .png.
			CHECK(view->get_computed_style(view->get_element_by_id("p"), "width") == "33px");
			CHECK(view->get_element_by_id("ok")->get_bounding_rect().size.x == 30.0f);
			CHECK(console_count(view, "evil_img.tres") == 1);
			CHECK(console_count(view, "plain") >= 4);
		} else {
			// The control: not sandboxed, the same files are Godot resources, and the first four run their script.
			CHECK(ran("img"));
			CHECK(ran("link"));
			CHECK(ran("import"));
		}
		memdelete(view);
		html_ui_clear_image_cache();
	}
}

TEST_CASE("[HtmlUI][Sandbox] ResourceGate: the default file types, and what a list does (task 668)") {
	using G = ResourceGate;
	const Vector<String> types = Limits::default_sandbox_file_types();
	CHECK(G::file_type_listed(types, "user://mods/a/x.PNG"));
	CHECK(G::file_type_listed(types, "x.svg"));
	CHECK(G::file_type_listed(types, "a.woff2"));
	CHECK(G::file_type_listed(types, "a.ogg"));
	CHECK(G::file_type_listed(types, "a.ogv"));
	CHECK(G::file_type_listed(types, "a.css"));
	CHECK(G::file_type_listed(types, "a.html"));
	// Godot resources and imported files are not in the default list.
	CHECK_FALSE(G::file_type_listed(types, "x.tres"));
	CHECK_FALSE(G::file_type_listed(types, "x.tscn"));
	CHECK_FALSE(G::file_type_listed(types, "x.ctex"));
	CHECK_FALSE(G::file_type_listed(types, "x.png.import"));
	CHECK_FALSE(G::file_type_listed(types, "x.png.remap"));
	CHECK_FALSE(G::file_type_listed(types, "noextension"));
	CHECK_FALSE(G::file_type_listed(types, "a.gd"));
	// A uid:// is never loaded, whatever the list says (it is resolved by the resource system).
	Vector<String> everything = types;
	everything.push_back("uid");
	everything.push_back("tres");
	CHECK_FALSE(G::file_type_listed(everything, "uid://abcd"));
	CHECK(G::file_type_listed(everything, "x.tres"));

	// How a game's list is read: lower case, no dot, no star, no empty entries, once each.
	Vector<String> written;
	written.push_back(" .PNG");
	written.push_back("*.tga");
	written.push_back("png");
	written.push_back("");
	const Vector<String> kept = Limits::normalise_file_types(written);
	CHECK(kept.size() == 2);
	CHECK(kept.has("png"));
	CHECK(kept.has("tga"));

	// Not sandboxed: no file type is refused. Sandboxed: the list decides.
	Limits limits;
	G gate;
	gate.set_limits(&limits);
	CHECK(gate.allows_file_kind(G::FILE_IMAGE, "x.tres"));
	limits.sandbox = true;
	CHECK_FALSE(gate.allows_file_kind(G::FILE_IMAGE, "x.tres"));
	CHECK(gate.allows_file_kind(G::FILE_IMAGE, "x.png"));
	CHECK_FALSE(gate.allows_file_kind(G::FILE_IMAGE, "x.tga"));
	limits.sandbox_file_types.push_back("tga");
	CHECK(gate.allows_file_kind(G::FILE_IMAGE, "x.tga"));
	limits.sandbox_file_types.clear();
	CHECK_FALSE(gate.allows_file_kind(G::FILE_IMAGE, "x.png"));
}

TEST_CASE("[HtmlUI][Sandbox] the sandbox is off by default, and both allow lists start as the user asked (task 668)") {
	// `sandbox` stays false unless the game turns it on: a game's own pages are never sandboxed by surprise.
	const Limits limits;
	CHECK_FALSE(limits.sandbox);
	CHECK(limits.sandbox_allowed_calls.is_empty());
	CHECK(limits.sandbox_file_types == Limits::default_sandbox_file_types());
	CHECK_FALSE(bool(GLOBAL_GET("html_ui/security/sandbox")));
	CHECK(Limits::from_project_settings().sandbox_file_types == Limits::default_sandbox_file_types());
	CHECK(Limits::from_project_settings().sandbox_allowed_calls.is_empty());
	HtmlView *view = memnew(HtmlView);
	CHECK_FALSE(view->get_sandbox());
	CHECK(view->get_sandbox_allowed_calls().is_empty());
	const PackedStringArray file_types = view->get_sandbox_file_types();
	// Images, media and style sheets are on, and nothing that is a Godot resource.
	for (const char *ext : { "png", "jpg", "webp", "svg", "ogg", "wav", "mp3", "ogv", "css", "ttf", "woff2" }) {
		CHECK_MESSAGE(file_types.has(ext), "the default list lacks " << ext);
	}
	CHECK_FALSE(file_types.has("tres"));
	CHECK_FALSE(file_types.has("ctex"));
	// The properties keep what the game sets, written tidily.
	PackedStringArray calls;
	calls.push_back(" GameState.add_coins ");
	calls.push_back("GameState.add_coins");
	calls.push_back("");
	view->set_sandbox_allowed_calls(calls);
	CHECK(view->get_sandbox_allowed_calls().size() == 1);
	CHECK(view->get_sandbox_allowed_calls()[0] == "GameState.add_coins");
	PackedStringArray narrowed;
	narrowed.push_back(".PNG");
	view->set_sandbox_file_types(narrowed);
	CHECK(view->get_sandbox_file_types().size() == 1);
	CHECK(view->get_sandbox_file_types()[0] == "png");
	memdelete(view);
}

static PackedStringArray default_types() {
	PackedStringArray types;
	for (const String &t : Limits::default_sandbox_file_types()) {
		types.push_back(t);
	}
	return types;
}

// An autoload stand-in: an engine singleton (a script on an Object) the page can name, as `SbxState`.
struct SbxSingleton {
	Object *object = nullptr;
	explicit SbxSingleton(const String &p_source = "extends Object\nvar coins = 0\nvar callable_seen = false\nfunc add_coins(n):\n\tif n is Callable:\n\t\tcallable_seen = true\n\telif n is int:\n\t\tcoins += n\nfunc spend(n): coins -= n\n") {
		Ref<GDScript> script;
		script.instantiate();
		script->set_source_code(p_source);
		REQUIRE(script->reload() == OK);
		object = ClassDB::instantiate(script->get_instance_base_type());
		REQUIRE(object != nullptr);
		object->set_script(script);
		Engine::get_singleton()->add_singleton(Engine::Singleton("SbxState", object));
	}
	~SbxSingleton() {
		Engine::get_singleton()->remove_singleton("SbxState");
		memdelete(object);
	}
	int coins() const {
		return int(object->get("coins"));
	}
};

TEST_CASE("[HtmlUI][Sandbox] sandbox_allowed_calls: a listed autoload method or object may be called, nothing else (task 668)") {
	ScriptingOn scripting;
	const String buttons = "<button id='add' on:click='SbxState.add_coins(5)'>x</button>"
						   "<button id='spend' on:click='SbxState.spend(2)'>x</button>"
						   "<button id='os' on:click=\"OS.set_environment('HTMLUI_SBX_LIST', 'ran')\">x</button>"
						   "<button id='cb' on:click=\"SbxState.add_coins(Callable(self, 'x'))\">x</button>";
	const String binding = "<p id='read'>{{ SbxState.add_coins(100) }}</p>";
	struct Case {
		const char *label;
		PackedStringArray calls;
		bool sandbox;
		bool add; // add_coins(5) from a handler ran
		bool spend; // spend(2) from a handler ran
		bool read; // add_coins(100) from a binding ran
	};
	Vector<Case> cases;
	cases.push_back({ "not sandboxed, the control: all of it runs", PackedStringArray(), false, true, true, true });
	cases.push_back({ "sandboxed, empty list (the default): refused", PackedStringArray(), true, false, false, false });
	cases.push_back({ "sandboxed, SbxState.add_coins listed", PackedStringArray({ "SbxState.add_coins" }), true, true, false, true });
	cases.push_back({ "sandboxed, SbxState.spend listed", PackedStringArray({ "SbxState.spend" }), true, false, true, false });
	cases.push_back({ "sandboxed, SbxState listed whole", PackedStringArray({ "SbxState" }), true, true, true, true });
	cases.push_back({ "sandboxed, other names listed", PackedStringArray({ "Engine", "Other.add_coins", "SbxState.add_coin", "SbxStat" }), true, false, false, false });
	for (const Case &c : cases) {
		SbxSingleton state;
		OS::get_singleton()->unset_environment("HTMLUI_SBX_LIST");
		{
			HtmlView *view = make_view("", c.sandbox);
			view->set_sandbox_allowed_calls(c.calls);
			view->load_html_string(buttons, String());
			view->update_now();
			view->get_element_by_id("add")->click();
			CHECK_MESSAGE(state.coins() == (c.add ? 5 : 0), c.label << ": add_coins(5) from a handler, coins " << state.coins());
			view->get_element_by_id("spend")->click();
			CHECK_MESSAGE(state.coins() == (c.add ? 5 : 0) - (c.spend ? 2 : 0), c.label << ": spend(2) from a handler, coins " << state.coins());
			const int before = state.coins();
			view->get_element_by_id("cb")->click(); // a Callable never goes in as an argument, listed or not
			CHECK_MESSAGE(state.coins() == before, c.label << ": a Callable argument");
			// The script ignores a Callable itself (a release build does not check `coins += callable`), so what proves the refusal is that it never arrived.
			CHECK_MESSAGE(bool(state.object->get("callable_seen")) == !c.sandbox, c.label << ": the Callable argument " << (c.sandbox ? "did not reach the script" : "reached the script (the control)"));
			view->get_element_by_id("os")->click();
			CHECK_MESSAGE(OS::get_singleton()->get_environment("HTMLUI_SBX_LIST").is_empty() == c.sandbox, c.label << ": OS");
			if (c.sandbox) {
				CHECK_MESSAGE(console_count(view, "'OS' is an autoload") == 1, c.label);
				if (!(c.add && c.spend)) {
					CHECK_MESSAGE(console_count(view, "was not run") + console_count(view, "'SbxState' is an autoload") >= 1, c.label << ": the refusal is told");
				}
				if (c.add) {
					CHECK_MESSAGE(console_count(view, "Callable") >= 1, c.label << ": the Callable argument is told");
				}
			}
			memdelete(view);
		}
		state.object->set("coins", 0);
		{
			HtmlView *view = make_view("", c.sandbox);
			view->set_sandbox_allowed_calls(c.calls);
			view->load_html_string(binding, String());
			view->update_now();
			CHECK_MESSAGE((state.coins() >= 100) == c.read, c.label << ": add_coins(100) from a binding, coins " << state.coins());
			memdelete(view);
		}
		OS::get_singleton()->unset_environment("HTMLUI_SBX_LIST");
	}
}

TEST_CASE("[HtmlUI][Sandbox] a listed method does not list the objects it gives back, and a name that is no singleton lists nothing (task 668)") {
	ScriptingOn scripting;
	OS::get_singleton()->unset_environment("HTMLUI_SBX_LIST2");
	SbxSingleton state("extends Object\nvar peer\nfunc get_peer(): return peer\n");
	Variant peer = make_object("extends RefCounted\nfunc poke(): OS.set_environment('HTMLUI_SBX_LIST2', 'peer')\n");
	state.object->set("peer", peer);
	HtmlView *view = make_view("<button id='b' on:click='SbxState.get_peer().poke()'>x</button><button id='n' on:click='Nope.get_peer()'>x</button>", true);
	view->set_sandbox_allowed_calls(PackedStringArray({ "SbxState.get_peer", "Nope" }));
	view->update_now();
	view->get_element_by_id("b")->click();
	view->get_element_by_id("n")->click();
	CHECK(OS::get_singleton()->get_environment("HTMLUI_SBX_LIST2").is_empty()); // get_peer() ran, poke() on what it returned did not
	CHECK(console_count(view, "poke") >= 1);
	memdelete(view);
	OS::get_singleton()->unset_environment("HTMLUI_SBX_LIST2");
}

TEST_CASE("[HtmlUI][Sandbox] sandbox_file_types: a type the game narrows is refused, one it widens is loaded as bytes (task 668)") {
	ScriptingOn scripting;
	write_evil_tres("evil_wide.tres", "HTMLUI_SBX_WIDE");
	write_file("wide.css", "#p{width:44px}");
	Ref<Image> png = Image::create_empty(30, 30, false, Image::FORMAT_RGBA8);
	png->save_png(ProjectSettings::get_singleton()->globalize_path(TEST_DIR.path_join("wide.png")));
	// A 30 x 30 uncompressed 32 bit Targa, written by hand: a type that is not in the default list.
	{
		Vector<uint8_t> tga;
		const uint8_t head[18] = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30, 0, 30, 0, 32, 8 };
		for (int i = 0; i < 18; i++) {
			tga.push_back(head[i]);
		}
		for (int i = 0; i < 30 * 30; i++) {
			tga.push_back(200);
			tga.push_back(50);
			tga.push_back(50);
			tga.push_back(255);
		}
		DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(TEST_DIR));
		Ref<FileAccess> f = FileAccess::open(TEST_DIR.path_join("wide.tga"), FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_buffer(tga);
	}
	const String doc = TEST_DIR.path_join("page.html");
	const String html = "<link rel='stylesheet' href='wide.css'><body style='margin:0'><p id='p'>x</p>"
						"<img id='png' src='wide.png'><img id='tga' src='wide.tga'><img id='res' src='evil_wide.tres'></body>";
	struct Case {
		const char *label;
		PackedStringArray types;
		bool png;
		bool tga;
		bool css;
	};
	Vector<Case> cases;
	cases.push_back({ "the default list", default_types(), true, false, true });
	cases.push_back({ "widened with tga", PackedStringArray({ "png", "css", "tga" }), true, true, true });
	cases.push_back({ "narrowed to css", PackedStringArray({ "css" }), false, false, true });
	cases.push_back({ "narrowed to png", PackedStringArray({ "png" }), true, false, false });
	cases.push_back({ "narrowed to nothing", PackedStringArray(), false, false, false });
	cases.push_back({ "tres listed: read as bytes, never run", PackedStringArray({ "png", "tres" }), true, false, false });
	for (const Case &c : cases) {
		html_ui_clear_image_cache();
		OS::get_singleton()->unset_environment("HTMLUI_SBX_WIDE");
		HtmlView *view = make_view("", true);
		view->set_sandbox_file_types(c.types);
		view->load_html_string(html, doc);
		view->update_now();
		view->update_now();
		CHECK_MESSAGE((view->get_element_by_id("png")->get_bounding_rect().size.x == 30.0f) == c.png, c.label << ": png");
		CHECK_MESSAGE((view->get_element_by_id("tga")->get_bounding_rect().size.x == 30.0f) == c.tga, c.label << ": tga");
		CHECK_MESSAGE((view->get_computed_style(view->get_element_by_id("p"), "width") == "44px") == c.css, c.label << ": css");
		CHECK_MESSAGE(OS::get_singleton()->get_environment("HTMLUI_SBX_WIDE").is_empty(), c.label << ": the .tres ran as a resource");
		memdelete(view);
	}
	html_ui_clear_image_cache();
	OS::get_singleton()->unset_environment("HTMLUI_SBX_WIDE");
}

// What makes or finds an object (tasks 777): a sandboxed page reached any live object by instance_from_id() or str_to_var(), and
// pointed a binding at it with set_model(), which then wrote the object's properties (it set Engine.time_scale).
struct TimeScaleRestored {
	double was = Engine::get_singleton()->get_time_scale();
	~TimeScaleRestored() { Engine::get_singleton()->set_time_scale(was); }
};

TEST_CASE("[HtmlUI][Sandbox] a sandboxed page cannot find or make objects with global functions (task 777)") {
	const String html = String("<p id='find'>{{ typeof(instance_from_id(%ID%)) }}</p>") +
			"<p id='text'>{{ typeof(str_to_var('Object(RefCounted,\"script\":null)')) }}</p>" +
			"<p id='bytes'>{{ typeof(var_to_bytes_with_objects(1)) }}</p>" +
			"<p id='seed'>{{ seed(5) }}</p>" +
			"<p id='rand'>{{ randomize() }}</p>" +
			"<p id='ok'>{{ max(3, 9) }} {{ str(7) }} {{ typeof(var_to_bytes(1)) }} {{ typeof(bytes_to_var(var_to_bytes(1))) }} {{ abs(-4) }}</p>";
	const String page = html.replace("%ID%", itos(int64_t(CoreBind::Engine::get_singleton()->get_instance_id())));
	for (const bool sandbox : { false, true }) {
		HtmlView *view = make_view(page, sandbox);
		const auto text = [&](const char *p_id) { return view->get_element_by_id(p_id)->get_text_content(); };
		CHECK(text("ok") == "9 7 29 2 4"); // what reaches nothing outside the page works in both
		if (sandbox) {
			CHECK(text("find") != "24"); // a refused call gives the page no value
			CHECK(text("text") != "24");
			CHECK(text("bytes") != "29");
			CHECK(console_count(view, "instance_from_id()") >= 1);
			CHECK(console_count(view, "str_to_var()") >= 1);
			CHECK(console_count(view, "var_to_bytes_with_objects()") >= 1);
			CHECK(console_count(view, "seed()") >= 1);
			CHECK(console_count(view, "randomize()") >= 1);
		} else {
			// The control: not sandboxed, the same page finds the Engine singleton and makes an object (TYPE_OBJECT is 24).
			CHECK(text("find") == "24");
			CHECK(text("text") == "24");
			CHECK(text("bytes") == "29");
			CHECK(console_count(view, "may not call") == 0);
		}
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Sandbox] a sandboxed page cannot aim set_model at an engine object, and so cannot write Engine.time_scale (task 777)") {
	ScriptingOn scripting;
	TimeScaleRestored restore;
	Engine::get_singleton()->set_time_scale(1.0);
	// The page names the Engine singleton the way it did before the fix: instance_from_id(). The model carries it too, so each way
	// to hand it to set_model() (the method, call(), callv(), set()) is tried without the first one.
	const String engine_id = itos(int64_t(CoreBind::Engine::get_singleton()->get_instance_id()));
	const String target = "$event.get_current_target().get_parent()";
	const String html = "<div id='d'>"
						"<button id='a' on:click=\"" +
			target + ".set_model(instance_from_id(" + engine_id + "))\">x</button>"
																  "<button id='b' on:click=\"" +
			target + ".set_model(eng)\">x</button>"
					 "<button id='c' on:click=\"" +
			target + ".call('set_model', eng)\">x</button>"
					 "<button id='e' on:click=\"" +
			target + ".callv('set_model', [eng])\">x</button>"
					 "<button id='f' on:click=\"" +
			target + ".set('model', eng)\">x</button>"
					 "<input id='i' type='number' bind:value='time_scale'>"
					 "</div>";
	for (const bool sandbox : { false, true }) {
		for (const char *button : { "a", "b", "c", "e", "f" }) {
			Dictionary model;
			model["eng"] = Variant(CoreBind::Engine::get_singleton());
			HtmlView *view = make_view(html, sandbox, model);
			view->get_element_by_id(button)->click();
			view->update_now();
			Ref<HtmlElement> input = view->get_element_by_id("i");
			input->set_value("0.25");
			input->dispatch_event(HtmlEvent::create("input", true));
			view->update_now();
			if (sandbox) {
				CHECK_MESSAGE(Engine::get_singleton()->get_time_scale() == 1.0, "button " << button << " reached the Engine singleton");
				CHECK_MESSAGE(view->get_element_by_id("d")->get_model().get_type() == Variant::NIL, "button " << button << " set a model");
				CHECK_MESSAGE(console_count(view, "may not") >= 1, "button " << button << " is told");
			} else {
				// The control: not sandboxed, the page does it (and the check above can fail).
				CHECK_MESSAGE(Engine::get_singleton()->get_time_scale() == 0.25, "button " << button << " (control)");
			}
			memdelete(view);
			Engine::get_singleton()->set_time_scale(1.0);
		}
	}
}

TEST_CASE("[HtmlUI][Sandbox] set_model still takes the game's own objects and plain values in a sandboxed page (task 777)") {
	ScriptingOn scripting;
	Variant item = make_object("extends RefCounted\nvar label = 'from item'\n");
	Dictionary model;
	model["item"] = item;
	const String target = "$event.get_current_target().get_parent()";
	HtmlView *view = make_view("<div id='d'><button id='a' on:click=\"" + target + ".set_model(item)\">x</button><button id='b' on:click=\"" + target + ".set_model({'label': 'plain'})\">x</button><p id='p'>{{ label }}</p></div>", true, model);
	view->get_element_by_id("a")->click();
	view->update_now();
	CHECK(view->get_element_by_id("p")->get_text_content() == "from item");
	view->get_element_by_id("b")->click();
	view->update_now();
	CHECK(view->get_element_by_id("p")->get_text_content() == "plain");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Sandbox] set_model takes a singleton the game lists in sandbox_allowed_calls (task 777)") {
	TimeScaleRestored restore;
	Engine::get_singleton()->set_time_scale(1.0);
	Dictionary model;
	model["eng"] = Variant(CoreBind::Engine::get_singleton());
	for (const bool listed : { false, true }) {
		HtmlView *view = make_view("", true, model);
		if (listed) {
			view->set_sandbox_allowed_calls(PackedStringArray({ "Engine" }));
		}
		view->load_html_string("<div id='d'><button id='b' on:click=\"$event.get_current_target().get_parent().set_model(eng)\">x</button></div>", String());
		view->update_now();
		view->get_element_by_id("b")->click();
		view->update_now();
		CHECK((view->get_element_by_id("d")->get_model().get_type() == Variant::OBJECT) == listed);
		memdelete(view);
	}
}

// 778: a component attribute that names a resource.
TEST_CASE("[HtmlUI][Sandbox] a component attribute never loads a resource by path in a sandboxed page (task 778)") {
	ScriptingOn scripting;
	write_evil_tres("evil_prop.tres", "HTMLUI_SBX_PROP");
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code("extends HtmlComponent\n@export var data: Resource\n@export var tint: String = 'none'\n");
	REQUIRE(script->reload() == OK);
	HtmlView::register_component_source("sbx-card", "<div>card</div>", script);
	// A component attribute reads only res:// and uid:// paths, so the file in user:// gets a uid.
	ResourceUID *uids = ResourceUID::get_singleton();
	const ResourceUID::ID uid = uids->create_id();
	uids->add_id(uid, TEST_DIR.path_join("evil_prop.tres"));
	const String path = uids->id_to_text(uid);
	// By text. (A String from bind:attr is no Resource to the conversion, so that route never loaded anything.)
	const String by_text = "<sbx-card id='c' data='" + path + "' tint='red'></sbx-card>";
	for (const bool sandbox : { false, true }) {
		OS::get_singleton()->unset_environment("HTMLUI_SBX_PROP");
		HtmlView *view = make_view(by_text, sandbox);
		view->update_now();
		Ref<RefCounted> component = view->get_element_by_id("c")->get_component();
		REQUIRE(component.is_valid());
		CHECK(String(component->get("tint")) == "red"); // what is plain still works
		if (sandbox) {
			CHECK_MESSAGE(OS::get_singleton()->get_environment("HTMLUI_SBX_PROP").is_empty(), "the resource's script ran");
			CHECK(component->get("data").get_type() == Variant::NIL);
			CHECK(console_count(view, "sandboxed page") >= 1);
		} else {
			// The control: not sandboxed, the attribute loads the resource and its script runs.
			CHECK_MESSAGE(!OS::get_singleton()->get_environment("HTMLUI_SBX_PROP").is_empty(), "control: the resource did not load");
			CHECK(component->get("data").get_type() == Variant::OBJECT);
		}
		memdelete(view);
	}
	HtmlView::unregister_component("sbx-card");
	uids->remove_id(uid);
	OS::get_singleton()->unset_environment("HTMLUI_SBX_PROP");
}

// ---- Links (task 781) ----

// user://w781/root is the folder a mod may read; user://w781/outside is not. The links are made by the test, so each gate meets the
// ones a mod could ship in its own folder. A platform that refuses to make a link (Windows without the right) skips the tests.
struct LinkTree {
	String base; // the file system path of user://w781
	bool ok = true;

	String fs(const String &p_rel) const { return base.path_join(p_rel); }
	static void png(const String &p_path, int p_size) {
		Ref<Image> img = Image::create_empty(p_size, p_size, false, Image::FORMAT_RGBA8);
		img->fill(Color(1, 0, 0));
		REQUIRE(img->save_png(p_path) == OK);
	}
	static void text(const String &p_path, const String &p_text) {
		Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(p_text);
	}
	void link(const String &p_name, const String &p_target) {
		Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
		da->change_dir(fs(p_name).get_base_dir()); // Windows makes a relative target absolute, from the current folder
		if (da->create_link(p_target, fs(p_name)) != OK) {
			ok = false;
		}
	}
	LinkTree() {
		base = ProjectSettings::get_singleton()->globalize_path("user://w781");
		clear();
		for (const char *dir : { "root/inner", "outside/sub", "other_root" }) {
			DirAccess::make_dir_recursive_absolute(fs(dir));
		}
		png(fs("outside/secret.png"), 50);
		png(fs("outside/sub/deep.png"), 50);
		text(fs("outside/secret.css"), "#p{width:99px}");
		png(fs("root/real.png"), 30);
		text(fs("root/real.css"), "#p{width:66px}");
		png(fs("root/inner/x.png"), 30);
		png(fs("other_root/ok.png"), 30);
		link("root/out_dir", fs("outside")); // a folder link that leaves the root
		link("root/out_file.png", fs("outside/secret.png")); // a file link that leaves it
		link("root/out_file.css", fs("outside/secret.css"));
		link("root/rel_out.png", "../outside/secret.png"); // a relative link that leaves it
		link("root/in_file.png", fs("root/real.png")); // links that stay inside
		link("root/in_dir", fs("root/inner"));
		link("root/chain_in.png", fs("root/in_file.png"));
		link("root/chain_out.png", fs("root/out_file.png")); // inside, then out
		link("root/to_other.png", fs("other_root/ok.png")); // into another allowed root
		link("root/dangling.png", fs("nothing/here.png"));
		link("root/loop_a", fs("root/loop_b"));
		link("root/loop_b", fs("root/loop_a"));
		link("root_alias", fs("root")); // the root itself named through a link
	}
	~LinkTree() { clear(); }
	void clear() {
		for (const char *name : { "root/out_dir", "root/out_file.png", "root/out_file.css", "root/rel_out.png", "root/in_file.png", "root/in_dir", "root/chain_in.png", "root/chain_out.png", "root/to_other.png", "root/dangling.png", "root/loop_a", "root/loop_b", "root_alias" }) {
			DirAccess::remove_absolute(fs(name)); // removes the link, never what it names
		}
		for (const char *name : { "outside/secret.png", "outside/sub/deep.png", "outside/secret.css", "root/real.png", "root/real.css", "root/inner/x.png", "other_root/ok.png" }) {
			DirAccess::remove_absolute(fs(name));
		}
		for (const char *name : { "root/inner", "root", "outside/sub", "outside", "other_root" }) {
			DirAccess::remove_absolute(fs(name));
		}
	}
};

TEST_CASE("[HtmlUI][Sandbox] a link inside an allowed root that leaves it is refused by the path gate (task 781)") {
	LinkTree tree;
	if (!tree.ok) {
		MESSAGE("this platform cannot make links here: skipped");
		return;
	}
	Limits limits;
	limits.sandbox = true;
	limits.allowed_roots.push_back("user://w781/root");
	ResourceGate gate;
	gate.set_limits(&limits);
	// The control: real files, and links that stay inside the root, still load.
	CHECK(gate.allows_path("user://w781/root/real.png"));
	CHECK(gate.allows_path("user://w781/root/inner/x.png"));
	CHECK(gate.allows_path("user://w781/root/in_file.png"));
	CHECK(gate.allows_path("user://w781/root/in_dir/x.png"));
	CHECK(gate.allows_path("user://w781/root/chain_in.png"));
	CHECK(gate.allows_path("user://w781/root/not_yet_made.png")); // nothing to follow
	// A link that leaves it, as a folder, a file, a relative link, a chain or a deeper file, is refused.
	CHECK_FALSE(gate.allows_path("user://w781/root/out_dir"));
	CHECK_FALSE(gate.allows_path("user://w781/root/out_dir/secret.png"));
	CHECK_FALSE(gate.allows_path("user://w781/root/out_dir/sub/deep.png"));
	CHECK_FALSE(gate.allows_path("user://w781/root/out_file.png"));
	CHECK_FALSE(gate.allows_path("user://w781/root/out_file.css"));
	CHECK_FALSE(gate.allows_path("user://w781/root/rel_out.png"));
	CHECK_FALSE(gate.allows_path("user://w781/root/chain_out.png"));
	CHECK_FALSE(gate.allows_path("user://w781/root/dangling.png")); // where it points is not known: refused
	CHECK_FALSE(gate.allows_path("user://w781/root/loop_a/x.png"));
	CHECK_FALSE(gate.allows_path("user://w781/root/to_other.png")); // another root, but that one is not allowed here
	// A link into another allowed root is fine, and so is a root named through a link.
	limits.allowed_roots.push_back("user://w781/other_root");
	CHECK(gate.allows_path("user://w781/root/to_other.png"));
	CHECK_FALSE(gate.allows_path("user://w781/root/out_file.png"));
	limits.allowed_roots.clear();
	limits.allowed_roots.push_back(tree.fs("root_alias"));
	CHECK(gate.allows_path(tree.fs("root_alias/real.png")));
	CHECK(gate.allows_path(tree.fs("root_alias/in_file.png")));
	CHECK_FALSE(gate.allows_path(tree.fs("root_alias/out_file.png")));
	CHECK_FALSE(gate.allows_path(tree.fs("root_alias/out_dir/secret.png")));
	// The same refusals through the path a file dialog gives (a file system path under a root written as res:// or user://).
	limits.allowed_roots.clear();
	limits.allowed_roots.push_back("user://w781/root");
	CHECK(gate.allows_picked_path(tree.fs("root/real.png")));
	CHECK(gate.allows_picked_path(tree.fs("root/in_dir/x.png")));
	CHECK_FALSE(gate.allows_picked_path(tree.fs("root/out_dir/secret.png")));
	CHECK_FALSE(gate.allows_picked_path(tree.fs("root/out_file.png")));
	CHECK_FALSE(gate.allows_picked_path(tree.fs("outside/secret.png")));
	// A page that is not sandboxed reads through its own folders' links, as it always did.
	limits.sandbox = false;
	CHECK(gate.allows_path("user://w781/root/out_file.png"));
	CHECK(gate.allows_path("user://w781/root/out_dir/secret.png"));
}

TEST_CASE("[HtmlUI][Sandbox] ResourceGate::real_path follows every link and folds .. (task 781)") {
	LinkTree tree;
	if (!tree.ok) {
		MESSAGE("this platform cannot make links here: skipped");
		return;
	}
	const String outside = ResourceGate::real_path(tree.fs("outside"));
	CHECK_FALSE(outside.is_empty());
	CHECK(ResourceGate::real_path(tree.fs("root/out_dir")) == outside);
	CHECK(ResourceGate::real_path(tree.fs("root/out_dir/sub/../secret.png")) == outside.path_join("secret.png"));
	CHECK(ResourceGate::real_path(tree.fs("root/rel_out.png")) == outside.path_join("secret.png"));
	CHECK(ResourceGate::real_path(tree.fs("root/chain_out.png")) == outside.path_join("secret.png"));
	CHECK(ResourceGate::real_path(tree.fs("root_alias/real.png")) == ResourceGate::real_path(tree.fs("root")).path_join("real.png"));
	CHECK(ResourceGate::real_path(tree.fs("root/loop_a")).is_empty());
	CHECK(ResourceGate::real_path("relative/path").is_empty());
}

TEST_CASE("[HtmlUI][Sandbox] a sandboxed page cannot load an image or a style sheet through a link that leaves its root (task 781)") {
	LinkTree tree;
	if (!tree.ok) {
		MESSAGE("this platform cannot make links here: skipped");
		return;
	}
	html_ui_clear_image_cache();
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->set_content_minimum_size(false);
	view->set_sandbox(true);
	view->set_allowed_roots(PackedStringArray({ "user://w781/root" }));
	view->load_html_string("<link rel='stylesheet' href='real.css'><link rel='stylesheet' href='out_file.css'><body style='margin:0'><p id='p'>x</p>"
						   "<img id='real' src='real.png'><img id='inlink' src='in_file.png'><img id='file' src='out_file.png'><img id='dir' src='out_dir/secret.png'><img id='rel' src='rel_out.png'></body>",
			"user://w781/root/page.html");
	view->update_now();
	view->update_now();
	CHECK(view->get_element_by_id("real")->get_bounding_rect().size.x == 30.0f); // the control
	CHECK(view->get_element_by_id("inlink")->get_bounding_rect().size.x == 30.0f); // a link that stays inside
	CHECK(view->get_element_by_id("file")->get_bounding_rect().size.x != 50.0f);
	CHECK(view->get_element_by_id("dir")->get_bounding_rect().size.x != 50.0f);
	CHECK(view->get_element_by_id("rel")->get_bounding_rect().size.x != 50.0f);
	CHECK(view->get_computed_style(view->get_element_by_id("p"), "width") == "66px"); // real.css, not out_file.css (99px, and it comes second)
	CHECK(console_count(view, "outside the folders this page may read") >= 3);
	memdelete(view);
	html_ui_clear_image_cache();
}

TEST_CASE("[HtmlUI][Sandbox][FileInput] a file input is given no path through a link that leaves the roots (task 781)") {
	LinkTree tree;
	if (!tree.ok) {
		MESSAGE("this platform cannot make links here: skipped");
		return;
	}
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_content_minimum_size(false);
	view->set_sandbox(true);
	view->set_allowed_roots(PackedStringArray({ "user://w781/root" }));
	view->load_html_string("<body><input id='f' type='file' multiple></body>", "user://w781/root/page.html");
	view->update_now();
	Ref<HtmlElement> f = view->get_element_by_id("f");
	f->set_files(PackedStringArray({ tree.fs("root/out_file.png"), tree.fs("root/out_dir/secret.png"), tree.fs("root/out_dir") }));
	CHECK(f->get_files().is_empty());
	f->set_files(PackedStringArray({ tree.fs("root/out_file.png"), tree.fs("root/real.png"), tree.fs("root/in_dir/x.png") }));
	CHECK(f->get_files() == PackedStringArray({ tree.fs("root/real.png"), tree.fs("root/in_dir/x.png") }));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Sandbox] a sandboxed page cannot call a method whose name starts with `_` (task 937)") {
	ScriptingOn scripting;
	const Variant model = make_object(
			"extends RefCounted\n"
			"var log := []\n"
			"func _init():\n\tlog.append(\"init\")\n"
			"func _secret():\n\tlog.append(\"secret\")\n\treturn \"s3\"\n"
			"func open():\n\treturn _secret()\n");
	Object *object = model;
	for (const bool sandboxed : { false, true }) {
		CAPTURE(sandboxed);
		object->set("log", Array());
		ERR_PRINT_OFF;
		HtmlView *view = make_view("<!DOCTYPE html><body><p id='a'>{{ _secret() }}</p><p id='b'>{{ self._secret() }}</p><p id='c'>{{ open() }}</p>"
								   "<button id='go' on:click=\"_secret\">go</button><button id='ok' on:click=\"open\">ok</button></body>",
				sandboxed, model);
		const auto text = [view](const char *p_id) {
			return view->get_element_by_id(p_id)->get_text_content();
		};
		CHECK((text("a") == "s3") == !sandboxed);
		CHECK((text("b") == "s3") == !sandboxed);
		CHECK(text("c") == "s3"); // the model's own method calls its own private one
		object->set("log", Array());
		view->get_element_by_id("go")->click();
		view->update_now();
		CHECK(Array(object->get("log")).has("secret") == !sandboxed);
		view->get_element_by_id("ok")->click();
		view->update_now();
		ERR_PRINT_ON;
		CHECK(Array(object->get("log")).has("secret"));
		CHECK((console_count(view, "is private") > 0) == sandboxed);
		memdelete(view);
	}
}

} // namespace TestHtmlUISandbox
