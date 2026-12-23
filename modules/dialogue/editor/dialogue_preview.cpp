/**************************************************************************/
/*  dialogue_preview.cpp                                                  */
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

#include "dialogue_preview.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/variant/variant_utility.h"
#include "scene/gui/button.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tree.h"
#include "scene/scene_string_names.h"

using namespace DialogueTalk;

bool DialoguePreviewBag::_set(const StringName &p_name, const Variant &p_value) {
	const String n = p_name;
	if (n.begins_with("_") || n == "script") {
		return false;
	}
	values[n] = p_value;
	return true;
}

bool DialoguePreviewBag::_get(const StringName &p_name, Variant &r_ret) const {
	const String n = p_name;
	if (n.begins_with("_") || n == "script") {
		return false;
	}
	r_ret = values.has(n) ? values[n] : Variant();
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------

namespace {

bool is_ident_start(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool is_ident_char(char32_t c) {
	return is_ident_start(c) || (c >= '0' && c <= '9');
}

void scan_expression(const String &p_expr, HashMap<String, Vector<String>> &r_names) {
	const int n = p_expr.length();
	int i = 0;
	while (i < n) {
		const char32_t c = p_expr[i];
		if (c == '"' || c == '\'') {
			i++;
			while (i < n && p_expr[i] != c) {
				i += p_expr[i] == '\\' ? 2 : 1;
			}
			i++;
			continue;
		}
		if (is_ident_start(c) && (i == 0 || (!is_ident_char(p_expr[i - 1]) && p_expr[i - 1] != '.'))) {
			int e = i;
			while (e < n && is_ident_char(p_expr[e])) {
				e++;
			}
			const String name = p_expr.substr(i, e - i);
			if (e + 1 < n && p_expr[e] == '.' && is_ident_start(p_expr[e + 1]) && name[0] >= 'A' && name[0] <= 'Z') {
				int m = e + 1;
				while (m < n && is_ident_char(p_expr[m])) {
					m++;
				}
				const String member = p_expr.substr(e + 1, m - e - 1);
				Vector<String> &members = r_names[name];
				if (!members.has(member)) {
					members.push_back(member);
				}
			}
			i = e;
			continue;
		}
		i++;
	}
}

} // namespace

void DialoguePreview::collect_names(const DialogueTalk::Tree &p_tree, HashMap<String, Vector<String>> &r_names) {
	for (const KeyValue<int, Stmt *> &kv : p_tree.index) {
		const Stmt *s = kv.value;
		scan_expression(s->cond, r_names);
		scan_expression(s->expr, r_names);
		if (s->type == ST_SET) {
			scan_expression(s->name, r_names);
		}
		if (!s->text.is_empty()) {
			Vector<Interpolation> found;
			find_interpolations(s->text, found);
			for (int i = 0; i < found.size(); i++) {
				scan_expression(found[i].expr, r_names);
			}
		}
	}
}

Variant DialoguePreview::_parse_value(const String &p_text) {
	const String t = p_text.strip_edges();
	if (t == "null") {
		return Variant();
	}
	const Variant v = VariantUtilityFunctions::str_to_var(t);
	if (v.get_type() == Variant::NIL) {
		return t; // not a value Godot reads: it is a word
	}
	return v;
}

String DialoguePreview::_show_value(const Variant &p_value) {
	return VariantUtilityFunctions::var_to_str(p_value).replace("\n", " ");
}

void DialoguePreview::set_resource(const Ref<DialogueResource> &p_resource) {
	if (res == p_resource) {
		return;
	}
	stop();
	res = p_resource;
	_runner_changed();
}

void DialoguePreview::set_value(const String &p_name, const String &p_member, const Variant &p_value) {
	Ref<DialoguePreviewBag> bag = mocks.get(p_name, Variant());
	if (bag.is_null()) {
		bag.instantiate();
		mocks[p_name] = bag;
		context[p_name] = bag;
	}
	bag->values[p_member] = p_value;
}

Error DialoguePreview::play(const String &p_node) {
	ERR_FAIL_COND_V(res.is_null(), ERR_UNCONFIGURED);
	runner->stop();
	log->clear();
	// A bag for each thing the file reads, kept between plays so the values chosen stay.
	HashMap<String, Vector<String>> names;
	collect_names(res->get_tree(), names);
	for (const KeyValue<String, Vector<String>> &kv : names) {
		if (Engine::get_singleton()->has_singleton(kv.key)) {
			continue;
		}
		if (!mocks.has(kv.key)) {
			Ref<DialoguePreviewBag> bag;
			bag.instantiate();
			mocks[kv.key] = bag;
			context[kv.key] = bag;
		}
		Ref<DialoguePreviewBag> bag = mocks[kv.key];
		for (const String &m : kv.value) {
			if (!bag->values.has(m)) {
				bag->values[m] = Variant();
			}
		}
	}
	const String node = p_node.get_slice("#", 0).is_empty() ? String("start") : p_node.get_slice("#", 0);
	started_at = node;
	runner->set_seed(1);
	status->set_text(String());
	const Error err = runner->start(res, node, context);
	if (err != OK) {
		String why = TTR("It could not start.");
		switch (err) {
			case ERR_PARSE_ERROR:
				why = TTR("The file has errors: fix them first (see Problems).");
				break;
			case ERR_DOES_NOT_EXIST:
				why = vformat(TTR("There is no node called `%s`."), node);
				break;
			case ERR_UNAVAILABLE:
				why = vformat(TTR("Every `when` of `%s` is false with the values below."), node);
				break;
			default:
				break;
		}
		status->set_text(why);
	}
	_rebuild_variables();
	return err;
}

void DialoguePreview::stop(const String &p_why) {
	if (runner && runner->is_active()) {
		runner->stop();
		status->set_text(p_why);
	}
}

void DialoguePreview::_runner_changed() {
	if (!runner) {
		return;
	}
	const bool active = runner->is_active();
	for (int i = choice_box->get_child_count() - 1; i >= 0; i--) {
		Node *c = choice_box->get_child(i);
		choice_box->remove_child(c);
		c->queue_free();
	}
	next_button->set_visible(active && runner->can_advance());
	restart_button->set_disabled(res.is_null());
	if (!active) {
		speaker_label->set_text(String());
		text_label->set_text(res.is_null() ? TTR("Open a conversation, then play it from a node's menu or the Play button.") : TTR("Press Play (or choose Play from here on a node) to try the conversation."));
		return;
	}
	speaker_label->set_text(runner->get_speaker());
	text_label->set_text(runner->has_choices() ? String() : runner->get_plain());
	if (runner->has_choices()) {
		const Array choices = runner->get_choices();
		for (int i = 0; i < choices.size(); i++) {
			const Dictionary c = choices[i];
			Button *b = memnew(Button);
			const bool enabled = c.get("enabled", true);
			String label = String(c.get("plain", c.get("text", "")));
			if (label.is_empty()) {
				label = "...";
			}
			if (!enabled) {
				label += "  (" + String(c.get("reason", TTR("locked"))) + ")";
			}
			b->set_text(vformat("%d. %s", i + 1, label));
			b->set_disabled(!enabled);
			b->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
			b->connect(SceneStringName(pressed), callable_mp(this, &DialoguePreview::_choice_pressed).bind(int(c.get("index", i))));
			choice_box->add_child(b);
		}
	}
	_rebuild_variables();
}

void DialoguePreview::_line_started(const Dictionary &p_line) {
	_log_add(String(p_line.get("speaker_name", "")) + ": " + String(p_line.get("plain", "")));
}

void DialoguePreview::_cue(const String &p_name, const Array &p_args) {
	String s = "cue " + p_name;
	for (int i = 0; i < p_args.size(); i++) {
		s += " " + String(p_args[i]);
	}
	_log_add(s);
}

void DialoguePreview::_finished(const String &p_reason) {
	_log_add(vformat(TTR("-- finished (%s)"), p_reason));
}

void DialoguePreview::_error(const String &p_message, const String &p_file, int p_line) {
	status->set_text(vformat("%s%s", p_line > 0 ? vformat("%d: ", p_line) : String(), p_message));
}

void DialoguePreview::_log_add(const String &p_text) {
	log->add_item(p_text);
	log->ensure_current_is_visible();
	log->select(log->get_item_count() - 1);
}

void DialoguePreview::_next_pressed() {
	runner->advance();
}

void DialoguePreview::_choice_pressed(int p_index) {
	runner->choose(p_index);
}

void DialoguePreview::_restart_pressed() {
	play(started_at.is_empty() ? String("start") : started_at);
}

void DialoguePreview::_reset_pressed() {
	runner->stop();
	runner->reset_memory();
	runner->set_variables(Dictionary());
	for (const Variant &k : mocks.keys()) {
		Ref<DialoguePreviewBag> bag = mocks[k];
		if (bag.is_valid()) {
			bag->values.clear();
		}
	}
	log->clear();
	status->set_text(TTR("What was said, chosen and set is forgotten."));
	_rebuild_variables();
	_runner_changed();
}

void DialoguePreview::_variable_edited() {
	if (rebuilding) {
		return;
	}
	TreeItem *item = variables->get_edited();
	if (!item || !item->get_parent() || item->get_parent() == variables->get_root()) {
		return;
	}
	const Variant value = _parse_value(item->get_text(1));
	const String group = item->get_parent()->get_text(0);
	if (item->get_parent()->has_meta("conversation")) {
		runner->set_variable(item->get_text(0), value);
	} else {
		set_value(group, item->get_text(0), value);
	}
	callable_mp(this, &DialoguePreview::_rebuild_variables).call_deferred();
}

void DialoguePreview::_rebuild_variables() {
	rebuilding = true;
	variables->clear();
	TreeItem *root = variables->create_item();
	for (const Variant &k : mocks.keys()) {
		Ref<DialoguePreviewBag> bag = mocks[k];
		if (bag.is_null() || bag->values.is_empty()) {
			continue;
		}
		TreeItem *group = variables->create_item(root);
		group->set_text(0, String(k));
		group->set_selectable(0, false);
		group->set_selectable(1, false);
		const Array keys = bag->values.keys();
		for (int i = 0; i < keys.size(); i++) {
			TreeItem *row = variables->create_item(group);
			row->set_text(0, String(keys[i]));
			row->set_text(1, _show_value(bag->values[keys[i]]));
			row->set_editable(1, true);
			row->set_selectable(0, false);
		}
	}
	const Dictionary vars = runner->get_variables();
	if (!vars.is_empty()) {
		TreeItem *group = variables->create_item(root);
		group->set_text(0, TTR("Conversation"));
		group->set_meta("conversation", true);
		group->set_selectable(0, false);
		group->set_selectable(1, false);
		const Array keys = vars.keys();
		for (int i = 0; i < keys.size(); i++) {
			TreeItem *row = variables->create_item(group);
			row->set_text(0, String(keys[i]));
			row->set_text(1, _show_value(vars[keys[i]]));
			row->set_editable(1, true);
			row->set_selectable(0, false);
		}
	}
	visits->clear();
	if (res.is_valid()) {
		const PackedStringArray nodes = res->get_node_names();
		for (const String &n : nodes) {
			const int count = runner->get_visit_count(n, res);
			if (count > 0) {
				visits->add_item(vformat("%s: %d", n, count));
			}
		}
	}
	rebuilding = false;
}

void DialoguePreview::_pseudo_selected(int p_index) {
	runner->set_pseudo_localisation(p_index);
}

void DialoguePreview::_bind_methods() {
}

DialoguePreview::DialoguePreview() {
	runner = memnew(DialogueRunner);
	runner->set_use_translations(false); // the editor's own language is not the player's
	add_child(runner);
	runner->connect("changed", callable_mp(this, &DialoguePreview::_runner_changed));
	runner->connect("line_started", callable_mp(this, &DialoguePreview::_line_started));
	runner->connect("cue", callable_mp(this, &DialoguePreview::_cue));
	runner->connect("finished", callable_mp(this, &DialoguePreview::_finished));
	runner->connect("error_raised", callable_mp(this, &DialoguePreview::_error));

	HBoxContainer *bar = memnew(HBoxContainer);
	add_child(bar);
	restart_button = memnew(Button);
	restart_button->set_text(TTR("Play again"));
	restart_button->set_tooltip_text(TTR("Start the same node again, keeping what was said and set"));
	restart_button->connect(SceneStringName(pressed), callable_mp(this, &DialoguePreview::_restart_pressed));
	bar->add_child(restart_button);
	Button *reset = memnew(Button);
	reset->set_text(TTR("Forget everything"));
	reset->set_tooltip_text(TTR("Clear what was said, chosen and set, and the values below: a fresh game"));
	reset->connect(SceneStringName(pressed), callable_mp(this, &DialoguePreview::_reset_pressed));
	bar->add_child(reset);
	// Task 759: the same text with accents and extra length, to see what a long translation does to the box.
	OptionButton *pseudo = memnew(OptionButton);
	pseudo->add_item(TTR("Text as written"), 0);
	pseudo->add_item(TTR("Accents"), 1);
	pseudo->add_item(TTR("Long text"), 2);
	pseudo->add_item(TTR("Accents and long text"), 3);
	pseudo->set_tooltip_text(TTR("Pseudo-localisation: shows every line accented and/or lengthened, so a box that would clip a translation shows it now. It applies from the next line."));
	pseudo->connect(SceneStringName(item_selected), callable_mp(this, &DialoguePreview::_pseudo_selected));
	bar->add_child(pseudo);
	status = memnew(Label);
	status->set_h_size_flags(SIZE_EXPAND_FILL);
	status->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	bar->add_child(status);

	HSplitContainer *split = memnew(HSplitContainer);
	split->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(split);

	VBoxContainer *box = memnew(VBoxContainer);
	box->set_h_size_flags(SIZE_EXPAND_FILL);
	box->set_custom_minimum_size(Size2(320, 0));
	split->add_child(box);
	speaker_label = memnew(Label);
	speaker_label->add_theme_color_override(SceneStringName(font_color), Color(0.9, 0.78, 0.4));
	box->add_child(speaker_label);
	text_label = memnew(RichTextLabel);
	text_label->set_fit_content(true);
	text_label->set_custom_minimum_size(Size2(0, 60));
	box->add_child(text_label);
	next_button = memnew(Button);
	next_button->set_text(TTR("Next"));
	next_button->connect(SceneStringName(pressed), callable_mp(this, &DialoguePreview::_next_pressed));
	box->add_child(next_button);
	choice_box = memnew(VBoxContainer);
	box->add_child(choice_box);
	log = memnew(ItemList);
	log->set_v_size_flags(SIZE_EXPAND_FILL);
	log->set_custom_minimum_size(Size2(0, 70));
	log->set_tooltip_text(TTR("The path taken"));
	box->add_child(log);

	VBoxContainer *side = memnew(VBoxContainer);
	side->set_custom_minimum_size(Size2(260, 0));
	split->add_child(side);
	Label *vl = memnew(Label);
	vl->set_text(TTR("Values (type one to change it; 3, true, \"text\")"));
	side->add_child(vl);
	variables = memnew(::Tree);
	variables->set_columns(2);
	variables->set_hide_root(true);
	variables->set_column_titles_visible(true);
	variables->set_column_title(0, TTR("Name"));
	variables->set_column_title(1, TTR("Value"));
	variables->set_v_size_flags(SIZE_EXPAND_FILL);
	variables->connect("item_edited", callable_mp(this, &DialoguePreview::_variable_edited));
	side->add_child(variables);
	Label *tl = memnew(Label);
	tl->set_text(TTR("Visits"));
	side->add_child(tl);
	visits = memnew(ItemList);
	visits->set_custom_minimum_size(Size2(0, 50));
	side->add_child(visits);
	_runner_changed();
}
