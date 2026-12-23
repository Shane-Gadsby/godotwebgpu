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

#include "core/config/project_settings.h"
#include "core/error/error_macros.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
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

TEST_CASE("[HtmlUI][Sandbox] ResourceGate: the plain file types of each kind") {
	using G = ResourceGate;
	CHECK(G::plain_file_ok(G::FILE_IMAGE, "user://mods/a/x.PNG"));
	CHECK(G::plain_file_ok(G::FILE_IMAGE, "x.svg"));
	CHECK_FALSE(G::plain_file_ok(G::FILE_IMAGE, "x.tres"));
	CHECK_FALSE(G::plain_file_ok(G::FILE_IMAGE, "x.png.import"));
	CHECK_FALSE(G::plain_file_ok(G::FILE_IMAGE, "x.png.remap"));
	CHECK_FALSE(G::plain_file_ok(G::FILE_IMAGE, "uid://abcd"));
	CHECK_FALSE(G::plain_file_ok(G::FILE_IMAGE, "noextension"));
	CHECK(G::plain_file_ok(G::FILE_FONT, "a.woff2"));
	CHECK_FALSE(G::plain_file_ok(G::FILE_FONT, "a.fontdata"));
	CHECK(G::plain_file_ok(G::FILE_SOUND, "a.ogg"));
	CHECK_FALSE(G::plain_file_ok(G::FILE_SOUND, "a.tres"));
	CHECK(G::plain_file_ok(G::FILE_VIDEO, "a.ogv"));
	CHECK_FALSE(G::plain_file_ok(G::FILE_VIDEO, "a.tscn"));
	CHECK(G::plain_file_ok(G::FILE_STYLE, "a.css"));
	CHECK_FALSE(G::plain_file_ok(G::FILE_STYLE, "a.tres"));
	CHECK(G::plain_file_ok(G::FILE_DOCUMENT, "a.html"));
	CHECK_FALSE(G::plain_file_ok(G::FILE_DOCUMENT, "a.gd"));

	// Not sandboxed: no file type is refused.
	Limits limits;
	G gate;
	gate.set_limits(&limits);
	CHECK(gate.allows_file_kind(G::FILE_IMAGE, "x.tres"));
	limits.sandbox = true;
	CHECK_FALSE(gate.allows_file_kind(G::FILE_IMAGE, "x.tres"));
	CHECK(gate.allows_file_kind(G::FILE_IMAGE, "x.png"));
}

} // namespace TestHtmlUISandbox
