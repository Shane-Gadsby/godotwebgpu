/**************************************************************************/
/*  lang_emmet.cpp                                                        */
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

#include "lang_emmet.h"

#include "../style/style_engine.h"
#include "lang_catalog.h"
#include "lang_completion.h"
#include "lang_values.h"

#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

namespace HtmlUI {

namespace {

// ==== HTML: the words ====

struct NameDef {
	const char *name;
	const char *abbreviation;
};

// A name that stands for an abbreviation of its own: a tag with attributes to fill in (a -> a[href]), a tag under another name (bq),
// a tag with a type (input:t) or a few elements at once (ul+). Written in the abbreviation syntax itself.
const NameDef HTML_SNIPPETS[] = {
	{ "!", "html:5" },
	{ "html:5", "{<!DOCTYPE html>}+html[lang=en]>(head>meta[charset=utf-8]+title)+body" },
	{ "html:xml", "html[xmlns=http://www.w3.org/1999/xhtml]" },
	{ "a", "a[href]" },
	{ "a:link", "a[href=http://]" },
	{ "a:blank", "a[href=http:// target=_blank rel=noopener]" },
	{ "a:mail", "a[href=mailto:]" },
	{ "a:tel", "a[href=tel:+]" },
	{ "abbr", "abbr[title]" },
	{ "area", "area[shape coords href alt]" },
	{ "area:d", "area[shape=default]" },
	{ "area:c", "area[shape=circle]" },
	{ "area:r", "area[shape=rect]" },
	{ "area:p", "area[shape=poly]" },
	{ "base", "base[href]" },
	{ "bdo", "bdo[dir]" },
	{ "bdo:r", "bdo[dir=rtl]" },
	{ "bdo:l", "bdo[dir=ltr]" },
	{ "del", "del[datetime]" },
	{ "ins", "ins[datetime]" },
	{ "link", "link[rel=stylesheet href]" },
	{ "link:css", "link[href=style.css]" },
	{ "link:print", "link[href=print.css media=print]" },
	{ "link:favicon", "link[rel='shortcut icon' type=image/x-icon href=favicon.ico]" },
	{ "link:touch", "link[rel=apple-touch-icon href=favicon.png]" },
	{ "link:rss", "link[rel=alternate type=application/rss+xml title=RSS href=rss.xml]" },
	{ "link:atom", "link[rel=alternate type=application/atom+xml title=Atom href=atom.xml]" },
	{ "meta:utf", "meta[http-equiv=Content-Type content='text/html;charset=UTF-8']" },
	{ "meta:vp", "meta[name=viewport content='width=device-width, initial-scale=1.0']" },
	{ "meta:compat", "meta[http-equiv=X-UA-Compatible content='IE=edge']" },
	{ "meta:edge", "meta[http-equiv=X-UA-Compatible content='IE=edge']" },
	{ "script:src", "script[src]" },
	{ "img", "img[src alt]" },
	{ "img:s", "img[srcset src alt]" },
	{ "img:z", "img[sizes srcset src alt]" },
	{ "source", "source" },
	{ "src", "source" },
	{ "src:sc", "source[src type]" },
	{ "src:s", "source[srcset]" },
	{ "src:t", "source[srcset type=image/]" },
	{ "src:z", "source[sizes srcset]" },
	{ "src:m", "source[media srcset]" },
	{ "iframe", "iframe[src]" },
	{ "embed", "embed[src type]" },
	{ "object", "object[data type]" },
	{ "param", "param[name value]" },
	{ "map", "map[name]" },
	{ "form", "form[action]" },
	{ "form:get", "form[action method=get]" },
	{ "form:post", "form[action method=post]" },
	{ "label", "label[for]" },
	{ "input", "input[type=text]" },
	{ "inp", "input[name id]" },
	{ "input:h", "input[type=hidden name]" },
	{ "input:hidden", "input[type=hidden name]" },
	{ "input:t", "inp[type=text]" },
	{ "input:text", "inp[type=text]" },
	{ "input:search", "inp[type=search]" },
	{ "input:email", "inp[type=email]" },
	{ "input:url", "inp[type=url]" },
	{ "input:p", "inp[type=password]" },
	{ "input:password", "inp[type=password]" },
	{ "input:datetime", "inp[type=datetime]" },
	{ "input:date", "inp[type=date]" },
	{ "input:datetime-local", "inp[type=datetime-local]" },
	{ "input:month", "inp[type=month]" },
	{ "input:week", "inp[type=week]" },
	{ "input:time", "inp[type=time]" },
	{ "input:tel", "inp[type=tel]" },
	{ "input:number", "inp[type=number]" },
	{ "input:color", "inp[type=color]" },
	{ "input:c", "inp[type=checkbox]" },
	{ "input:checkbox", "inp[type=checkbox]" },
	{ "input:r", "inp[type=radio]" },
	{ "input:radio", "inp[type=radio]" },
	{ "input:range", "inp[type=range]" },
	{ "input:f", "inp[type=file]" },
	{ "input:file", "inp[type=file]" },
	{ "input:s", "input[type=submit value]" },
	{ "input:submit", "input[type=submit value]" },
	{ "input:i", "input[type=image src alt]" },
	{ "input:image", "input[type=image src alt]" },
	{ "input:b", "input[type=button value]" },
	{ "input:button", "input[type=button value]" },
	{ "input:reset", "input[type=reset value]" },
	{ "select", "select[name id]" },
	{ "select:d", "select[disabled.]" },
	{ "select:disabled", "select[disabled.]" },
	{ "option", "option[value]" },
	{ "textarea", "textarea[name id cols=30 rows=10]" },
	{ "btn:s", "button[type=submit]" },
	{ "button:s", "button[type=submit]" },
	{ "button:submit", "button[type=submit]" },
	{ "btn:r", "button[type=reset]" },
	{ "button:r", "button[type=reset]" },
	{ "button:reset", "button[type=reset]" },
	{ "btn:d", "button[disabled.]" },
	{ "button:d", "button[disabled.]" },
	{ "button:disabled", "button[disabled.]" },
	{ "fst:d", "fieldset[disabled.]" },
	{ "fset:d", "fieldset[disabled.]" },
	{ "fieldset:d", "fieldset[disabled.]" },
	{ "fieldset:disabled", "fieldset[disabled.]" },
	{ "video", "video[src]" },
	{ "audio", "audio[src]" },
	{ "bq", "blockquote" },
	{ "fig", "figure" },
	{ "figc", "figcaption" },
	{ "pic", "picture" },
	{ "ifr", "iframe[src]" },
	{ "emb", "embed[src type]" },
	{ "obj", "object[data type]" },
	{ "cap", "caption" },
	{ "colg", "colgroup" },
	{ "fst", "fieldset" },
	{ "fset", "fieldset" },
	{ "btn", "button" },
	{ "optg", "optgroup" },
	{ "opt", "option[value]" },
	{ "tarea", "textarea[name id cols=30 rows=10]" },
	{ "leg", "legend" },
	{ "sect", "section" },
	{ "art", "article" },
	{ "hdr", "header" },
	{ "ftr", "footer" },
	{ "adr", "address" },
	{ "dlg", "dialog" },
	{ "str", "strong" },
	{ "prog", "progress" },
	{ "mn", "main" },
	{ "tem", "template" },
	{ "out", "output" },
	{ "det", "details" },
	{ "datal", "datalist" },
	{ "ol+", "ol>li" },
	{ "ul+", "ul>li" },
	{ "dl+", "dl>dt+dd" },
	{ "map+", "map>area" },
	{ "table+", "table>tr>td" },
	{ "colgroup+", "colgroup>col" },
	{ "tr+", "tr>td" },
	{ "select+", "select>option" },
	{ "optgroup+", "optgroup>option" },
};

const char *const INLINE_ELEMENTS[] = {
	"a", "abbr", "acronym", "applet", "b", "basefont", "bdo", "big", "br", "button", "cite", "code", "del", "dfn", "em", "font", "i", "iframe", "img", "input", "ins", "kbd", "label", "map", "object", "q", "s", "samp", "select", "small", "span", "strike", "strong", "sub", "sup", "textarea", "tt", "u", "var", "audio", "video"
};

const char *const VOID_ELEMENTS[] = {
	"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr"
};

const char *const BOOLEAN_ATTRIBUTES[] = {
	"allowfullscreen", "async", "autofocus", "autoplay", "checked", "controls", "default", "defer", "disabled", "formnovalidate", "hidden", "inert", "ismap", "itemscope", "loop", "multiple", "muted", "nomodule", "novalidate", "open", "playsinline", "readonly", "required", "reversed", "selected"
};

struct ImplicitDef {
	const char *parent;
	const char *child;
};

const ImplicitDef IMPLICIT_CHILDREN[] = {
	{ "p", "span" }, { "ul", "li" }, { "ol", "li" }, { "table", "tr" }, { "tr", "td" }, { "tbody", "tr" }, { "thead", "tr" }, { "tfoot", "tr" }, { "colgroup", "col" }, { "select", "option" }, { "optgroup", "option" }, { "audio", "source" }, { "video", "source" }, { "object", "param" }, { "map", "area" }, { "dl", "dt" }, { "menu", "li" }
};

template <typename T, size_t N>
bool in_list(const T (&p_list)[N], const String &p_name) {
	for (size_t i = 0; i < N; i++) {
		if (p_name == p_list[i]) {
			return true;
		}
	}
	return false;
}

const NameDef *find_snippet(const String &p_name) {
	for (const NameDef &d : HTML_SNIPPETS) {
		if (p_name == d.name) {
			return &d;
		}
	}
	return nullptr;
}

String implicit_tag(const String &p_parent) {
	for (const ImplicitDef &d : IMPLICIT_CHILDREN) {
		if (p_parent == d.parent) {
			return d.child;
		}
	}
	if (in_list(INLINE_ELEMENTS, p_parent)) {
		return "span";
	}
	return "div";
}

// ==== HTML: the lorem ipsum words ====

const char *const LOREM_WORDS[] = {
	"exercitationem", "perferendis", "perspiciatis", "laborum", "eveniet", "sunt", "iure", "nobis", "eum", "cum", "officiis", "excepturi", "odio", "consectetur", "quasi", "aut", "quisquam", "vel", "eligendi", "itaque", "non", "odit", "tempore", "quaerat", "dignissimos", "facilis", "neque", "nihil", "expedita", "vitae", "vero", "ipsum", "nisi", "animi", "cumque", "pariatur", "velit", "modi", "natus", "iusto", "eaque", "sequi", "illo", "sed", "ex", "ratione", "tenetur", "scelerisque", "ullam", "dolores", "quibusdam", "delectus", "molestias", "nesciunt", "quidem", "repellat", "similique", "ducimus", "quae", "commodi", "reprehenderit", "voluptatibus", "totam", "veritatis", "magnam", "culpa", "explicabo", "assumenda", "inventore", "deleniti", "provident", "laboriosam", "doloribus", "voluptates", "corporis", "necessitatibus", "magni", "ipsa", "adipisci", "minima", "libero", "rerum", "recusandae", "soluta", "dolore", "mollitia", "maiores", "enim", "est", "quo", "temporibus", "numquam", "porro", "debitis", "praesentium", "accusantium", "laudantium", "tempora", "ad", "ab", "id", "eos", "ut"
};

// The first words are always the classic ones; the rest come from a generator seeded by the repetition, so every copy differs and
// every run gives the same text.
// `lorem` followed by a language code (`loremfr`, `loremru10`) fills with the common words of that language instead of Latin ones. The
// lists are everyday words, written for this editor; they are not a translation of anything.
struct LoremLanguage {
	const char *code;
	const char *words; // Separated by spaces.
};

const LoremLanguage LOREM_LANGUAGES[] = {
	{ "de", "der die und in den von zu das mit sich des auf für ist im dem nicht ein eine als auch es an werden aus er hat dass sie nach wird bei einer um am sind noch wie einem über einen so zum war haben nur oder aber vor zur bis mehr durch man sein wurde sei hier dann immer kann gibt zeit jahre land haus stadt wasser leben arbeit kinder frage weg" }, // codespell:ignore als,vor,ist,sie,oder
	{ "es", "de la que el en y a los del se las por un para con no una su al lo como más pero sus le ya o este sí porque esta entre cuando muy sin sobre también me hasta hay donde quien desde todo nos durante todos uno les ni contra otros ese eso ante ellos esto antes algunos qué unos yo otro otras otra tanto esa estos mucho nada muchos cual poco ella estar estas algunas algo" },
	{ "fr", "de la le et les des en un du une que est pour qui dans par plus pas au sur ne se ce il sont ou avec son aux cette mais comme on fait être ses tout nous elle leur sans deux aussi peut après ainsi très même entre sous ville temps monde pays jour année vie homme travail" }, // codespell:ignore vie
	{ "it", "di e il la che in per un è del non le si da con i una su come più ma al dei della lo anche ha sono gli nel alla o questo tutto se loro fra tra dopo molto già ancora solo casa tempo anno città mondo vita lavoro uomo giorno parte paese" },
	{ "pt", "de a o que e do da em um para é com não uma os no se na por mais as dos como mas foi ao ele das tem seu sua ou ser quando muito nos já está eu também só pelo pela até isso ela entre era depois sem mesmo aos ter seus quem nas me esse eles você tinha foram essa num nem suas meu minha numa pelos elas havia seja qual será nós" }, // codespell:ignore ser,eles,meu
	{ "nl", "de van het een en in is dat op te zijn voor met die niet aan er om ook als bij dan maar uit nog naar over door tot ze dit wat kan werd hun meer jaar tijd land stad huis water leven werk kinderen vraag weg" }, // codespell:ignore als
	{ "ru", "и в не на я что он с как а то все она так его но да ты к у же вы за бы по только её мне было вот от меня ещё нет о из ему теперь когда даже ну вдруг ли если уже или ни быть был него до вас опять уж вам ведь там потом себя ничего ей может они тут где есть надо ней для мы тебя их чем была сам чтоб без будто чего раз тоже себе под будет тогда кто этот того потому этого какой совсем ним здесь этом один почти мой тем чтобы нее сейчас были куда зачем всех никогда можно при наконец два об другой хоть после над больше тот через эти нас про них какая много разве три эту моя впрочем хорошо свою этой перед иногда лучше чуть том нельзя такой им более всегда конечно всю между" },
};

// The language a `lorem<code>` name asks for, or -1.
int lorem_language_index(const String &p_code) {
	for (int i = 0; i < int(sizeof(LOREM_LANGUAGES) / sizeof(LOREM_LANGUAGES[0])); i++) {
		if (p_code == LOREM_LANGUAGES[i].code) {
			return i;
		}
	}
	return -1;
}

String lorem_text(int p_count, int p_seed, int p_language = -1) {
	static const char *const OPENING[] = { "lorem", "ipsum", "dolor", "sit", "amet", "consectetur", "adipisicing", "elit" };
	Vector<String> language_words;
	if (p_language >= 0) {
		language_words = String(LOREM_LANGUAGES[p_language].words).split(" ", false);
	}
	Vector<String> words;
	uint32_t state = 12345u + uint32_t(p_seed) * 2654435761u;
	const bool classic = p_language < 0;
	for (int i = 0; i < p_count; i++) {
		if (classic && p_seed == 0 && i < 8) {
			words.push_back(OPENING[i]);
			continue;
		}
		state = state * 1664525u + 1013904223u;
		if (classic) {
			words.push_back(LOREM_WORDS[(state >> 16) % (sizeof(LOREM_WORDS) / sizeof(LOREM_WORDS[0]))]);
		} else {
			words.push_back(language_words[(state >> 16) % language_words.size()]);
		}
	}
	// Sentences of 5 to 12 words; the last one ends in a full stop, a long one has a comma in the middle.
	String out;
	int sentence_start = 0;
	int length = p_seed == 0 && classic ? 8 : 5 + int((state >> 8) % 8);
	for (int i = 0; i < words.size(); i++) {
		String w = words[i];
		if (i == sentence_start) {
			w = w.substr(0, 1).to_upper() + w.substr(1);
		}
		out += (i > 0 ? " " : "") + w;
		const bool last = i == words.size() - 1;
		if (last || i - sentence_start + 1 >= length) {
			out += ".";
			sentence_start = i + 1;
			state = state * 1664525u + 1013904223u;
			length = 5 + int((state >> 8) % 8);
		} else if (i - sentence_start == length / 2 && length > 8 && (p_seed != 0 || i >= 8 || !classic)) {
			out += ",";
		}
	}
	return out;
}

// ==== HTML: parsing ====

struct Attr {
	String name; // Raw: may have $ numbering and escapes.
	String value;
	bool has_value = false;
	bool boolean = false;
};

struct PNode {
	enum Kind : uint8_t {
		ELEMENT,
		GROUP,
		TEXT,
	};
	Kind kind = ELEMENT;
	String name;
	Vector<Attr> attrs;
	String text;
	bool has_text = false;
	int lorem = -1; // Words, for a lorem text node.
	int lorem_language = -1; // Index in LOREM_LANGUAGES; -1 is Latin.
	Vector<int> children;
	int parent = -1;
	int repeat = 1;
	bool has_repeat = false;
	bool repeat_lines = false;
	bool self_close = false;
};

struct PTree {
	Vector<PNode> nodes;
	int root = -1;
	String error;
	int error_at = -1;
};

bool is_alpha_char(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool is_digit_char(char32_t c) {
	return c >= '0' && c <= '9';
}

bool is_space_char(char32_t c) {
	return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

const int MAX_REPEAT = 500;
const int MAX_NODES = 4000;

class HtmlParser {
	const String &s;
	PTree &tree;
	int i = 0;
	int made = 0;

	int fail(const String &p_message) {
		if (tree.error.is_empty()) {
			tree.error = p_message;
			tree.error_at = i;
		}
		return -1;
	}

	int new_node(PNode::Kind p_kind) {
		PNode n;
		n.kind = p_kind;
		tree.nodes.push_back(n);
		made++;
		return tree.nodes.size() - 1;
	}

	void add_child(int p_parent, int p_child) {
		tree.nodes.write[p_parent].children.push_back(p_child);
		tree.nodes.write[p_child].parent = p_parent;
	}

	// A name, id or class: letters, digits, - _ : $ numbering ($, $$, $@-3, $#) and escapes.
	String scan_word() {
		const int start = i;
		while (i < s.length()) {
			const char32_t c = s[i];
			if (c == '\\' && i + 1 < s.length()) {
				i += 2;
			} else if (c == '$') {
				while (i < s.length() && s[i] == '$') {
					i++;
				}
				if (i < s.length() && s[i] == '#' && s[i - 1] == '$') {
					i++;
				} else if (i < s.length() && s[i] == '@') {
					i++;
					if (i < s.length() && s[i] == '-') {
						i++;
					}
					while (i < s.length() && is_digit_char(s[i])) {
						i++;
					}
				}
			} else if (is_alpha_char(c) || is_digit_char(c) || c == '-' || c == '_' || c == ':' || c >= 128) {
				i++;
			} else {
				break;
			}
		}
		return s.substr(start, i - start);
	}

	// {...} with nested braces ({{ }} of a binding) and escapes: the text between the outer braces, raw.
	bool scan_braces(String &r_text) {
		int depth = 0;
		const int start = i + 1;
		while (i < s.length()) {
			const char32_t c = s[i];
			if (c == '\\') {
				i += 2;
				continue;
			}
			if (c == '{') {
				depth++;
			} else if (c == '}') {
				depth--;
				if (depth == 0) {
					r_text = s.substr(start, i - start);
					i++;
					return true;
				}
			}
			i++;
		}
		fail("unclosed {");
		return false;
	}

	bool scan_attributes(PNode &r_node) {
		i++; // [
		while (true) {
			while (i < s.length() && is_space_char(s[i])) {
				i++;
			}
			if (i >= s.length()) {
				fail("unclosed [");
				return false;
			}
			if (s[i] == ']') {
				i++;
				return true;
			}
			Attr a;
			const int name_start = i;
			while (i < s.length() && !is_space_char(s[i]) && s[i] != '=' && s[i] != ']') {
				i += s[i] == '\\' ? 2 : 1;
			}
			a.name = s.substr(name_start, MIN(i, s.length()) - name_start);
			if (a.name.is_empty()) {
				fail("an attribute needs a name");
				return false;
			}
			if (a.name.length() > 1 && a.name.ends_with(".")) {
				a.name = a.name.left(a.name.length() - 1);
				a.boolean = true;
			}
			if (i < s.length() && s[i] == '=') {
				i++;
				a.has_value = true;
				if (i < s.length() && (s[i] == '"' || s[i] == '\'')) {
					const char32_t quote = s[i++];
					const int value_start = i;
					while (i < s.length() && s[i] != quote) {
						i += s[i] == '\\' ? 2 : 1;
					}
					if (i >= s.length()) {
						fail("unclosed quote");
						return false;
					}
					a.value = s.substr(value_start, i - value_start);
					i++;
				} else if (i < s.length() && s[i] == '{') {
					if (!scan_braces(a.value)) {
						return false;
					}
				} else {
					const int value_start = i;
					while (i < s.length() && !is_space_char(s[i]) && s[i] != ']') {
						i += s[i] == '\\' ? 2 : 1;
					}
					a.value = s.substr(value_start, MIN(i, s.length()) - value_start);
				}
			}
			set_attribute(r_node, a);
		}
	}

	static void set_attribute(PNode &r_node, const Attr &p_attr) {
		for (int k = 0; k < r_node.attrs.size(); k++) {
			if (r_node.attrs[k].name == p_attr.name) {
				if (p_attr.name == "class" && r_node.attrs[k].has_value && p_attr.has_value) {
					r_node.attrs.write[k].value += " " + p_attr.value;
				} else {
					r_node.attrs.write[k] = p_attr;
				}
				return;
			}
		}
		r_node.attrs.push_back(p_attr);
	}

	bool scan_multiplier(PNode &r_node) {
		i++; // *
		const int start = i;
		while (i < s.length() && is_digit_char(s[i])) {
			i++;
		}
		r_node.has_repeat = true;
		if (i == start) {
			r_node.repeat_lines = true;
			return true;
		}
		const int count = s.substr(start, i - start).to_int();
		if (count > MAX_REPEAT) {
			fail("too many copies");
			return false;
		}
		r_node.repeat = count;
		return true;
	}

	int parse_element() {
		const int start = i;
		const int n = new_node(PNode::ELEMENT);
		PNode node;
		node.name = scan_word();
		if (!node.name.is_empty() && is_digit_char(node.name[0])) {
			return fail("a tag name does not start with a digit");
		}
		// lorem and lipsum, with the number of words, are text.
		if ((node.name.begins_with("lorem") || node.name.begins_with("lipsum")) && (i >= s.length() || !(s[i] == '#' || s[i] == '.' || s[i] == '['))) {
			String rest = node.name.begins_with("lorem") ? node.name.substr(5) : node.name.substr(6);
			// A language code (`loremfr`) may come before the number of words.
			int language = -1;
			if (rest.length() >= 2 && is_alpha_char(rest[0]) && is_alpha_char(rest[1])) {
				language = lorem_language_index(rest.left(2));
				if (language >= 0) {
					rest = rest.substr(2);
				}
			}
			bool digits = true;
			for (int k = 0; k < rest.length(); k++) {
				digits = digits && is_digit_char(rest[k]);
			}
			if (digits) {
				node.kind = PNode::TEXT;
				node.lorem = rest.is_empty() ? 30 : MIN(rest.to_int(), 1000);
				node.lorem_language = language;
				node.name = String();
			}
		}
		bool has_class_or_id = false;
		while (node.kind == PNode::ELEMENT && i < s.length()) {
			const char32_t c = s[i];
			if (c == '#' || c == '.') {
				i++;
				const String word = scan_word();
				if (word.is_empty()) {
					return fail(c == '#' ? "an id needs a name" : "a class needs a name");
				}
				Attr a;
				a.name = c == '#' ? "id" : "class";
				a.value = word;
				a.has_value = true;
				set_attribute(node, a);
				has_class_or_id = true;
			} else if (c == '[') {
				if (!scan_attributes(node)) {
					return -1;
				}
				has_class_or_id = true;
			} else if (c == '{') {
				String text;
				if (!scan_braces(text)) {
					return -1;
				}
				node.text += text;
				node.has_text = true;
			} else {
				break;
			}
		}
		if (i < s.length() && s[i] == '/' && node.kind == PNode::ELEMENT) {
			i++;
			node.self_close = true;
		}
		if (i == start) {
			return fail("expected an element");
		}
		if (node.kind == PNode::ELEMENT && node.name.is_empty() && !has_class_or_id && node.has_text && node.attrs.is_empty()) {
			node.kind = PNode::TEXT;
		}
		if (i < s.length() && s[i] == '*') {
			if (!scan_multiplier(node)) {
				return -1;
			}
		}
		tree.nodes.write[n] = node;
		return n;
	}

	int parse_item(int p_depth) {
		if (made > MAX_NODES) {
			return fail("too large");
		}
		if (i >= s.length()) {
			return fail("expected an element");
		}
		if (s[i] == '(') {
			if (p_depth > 6) {
				return fail("groups nested too deep");
			}
			i++;
			const int g = parse_sequence(p_depth + 1, ')');
			if (g < 0) {
				return -1;
			}
			i++; // )
			if (i < s.length() && s[i] == '*') {
				PNode n = tree.nodes[g];
				if (!scan_multiplier(n)) {
					return -1;
				}
				tree.nodes.write[g] = n;
			}
			return g;
		}
		return parse_element();
	}

	int parse_sequence(int p_depth, char32_t p_stop) {
		const int group = new_node(PNode::GROUP);
		int parent = group;
		while (true) {
			const int item = parse_item(p_depth);
			if (item < 0) {
				return -1;
			}
			add_child(parent, item);
			if (i >= s.length()) {
				if (p_stop) {
					return fail("unclosed (");
				}
				break;
			}
			const char32_t c = s[i];
			if (p_stop && c == p_stop) {
				break;
			}
			if (c == '+') {
				i++;
			} else if (c == '>') {
				i++;
				if (tree.nodes[item].kind == PNode::TEXT) {
					return fail("text has no children");
				}
				parent = item;
			} else if (c == '^') {
				while (i < s.length() && s[i] == '^') {
					i++;
					if (parent != group) {
						parent = tree.nodes[parent].parent;
					}
				}
				if (i < s.length() && s[i] == '+') {
					i++;
				}
			} else {
				return fail(vformat("unexpected \"%s\"", String::chr(c)));
			}
		}
		return group;
	}

public:
	HtmlParser(const String &p_text, PTree &r_tree) :
			s(p_text), tree(r_tree) {}

	bool parse() {
		tree.root = parse_sequence(0, 0);
		return tree.root >= 0;
	}
};

} // namespace

namespace {

// ==== HTML: expanding ====

struct XNode {
	bool is_text = false;
	String name;
	Vector<Attr> attrs; // Resolved.
	Vector<String> lines; // A text node's lines.
	Vector<XNode> children;
	bool is_void = false;
	bool self_close = false;
	bool empty_block = false; // An empty <body>: its own line to type on.
	bool own_line = false; // A text node (a comment of the `c` filter) that never shares a line.
};

struct Ctx {
	int index = 0;
	int count = 1;
	String wrap;
	bool has_wrap = false;
};

String resolve_numbers(const String &p_raw, const Ctx &p_ctx, const String &p_wrap_all) {
	String out;
	const int n = p_raw.length();
	int i = 0;
	while (i < n) {
		const char32_t c = p_raw[i];
		if (c == '\\' && i + 1 < n) {
			out += p_raw[i + 1];
			i += 2;
			continue;
		}
		if (c != '$') {
			out += c;
			i++;
			continue;
		}
		int run = 0;
		while (i < n && p_raw[i] == '$') {
			run++;
			i++;
		}
		if (run == 1 && i < n && p_raw[i] == '#') {
			out += p_ctx.has_wrap ? p_ctx.wrap : p_wrap_all;
			i++;
			continue;
		}
		bool reverse = false;
		int base = 1;
		if (i < n && p_raw[i] == '@') {
			i++;
			if (i < n && p_raw[i] == '-') {
				reverse = true;
				i++;
			}
			const int start = i;
			while (i < n && is_digit_char(p_raw[i])) {
				i++;
			}
			if (i > start) {
				base = p_raw.substr(start, i - start).to_int();
			}
		}
		const int value = reverse ? base + (p_ctx.count - 1 - p_ctx.index) : base + p_ctx.index;
		String number = itos(value);
		while (number.length() < run) {
			number = "0" + number;
		}
		out += number;
	}
	return out;
}

Vector<String> split_lines(const String &p_text) {
	Vector<String> lines;
	for (const String &l : p_text.replace("\r", "").split("\n", true)) {
		lines.push_back(l);
	}
	return lines;
}

// The lines of a wrapped block without the indentation they all share.
Vector<String> dedent(const Vector<String> &p_lines) {
	int common = -1;
	for (const String &l : p_lines) {
		if (l.strip_edges().is_empty()) {
			continue;
		}
		int k = 0;
		while (k < l.length() && (l[k] == ' ' || l[k] == '\t')) {
			k++;
		}
		common = common < 0 ? k : MIN(common, k);
	}
	Vector<String> out;
	for (const String &l : p_lines) {
		out.push_back(l.strip_edges().is_empty() ? String() : l.substr(MAX(common, 0)).strip_edges(false, true));
	}
	while (!out.is_empty() && out[0].is_empty()) {
		out.remove_at(0);
	}
	while (!out.is_empty() && out[out.size() - 1].is_empty()) {
		out.resize(out.size() - 1);
	}
	return out;
}

class Expander {
public:
	const PTree &tree;
	const LangEmmetOptions &options;
	String snippet_key;
	int snippet_depth = 0;
	bool wrapping = false;
	String wrap_all;
	Vector<String> wrap_lines;
	int wrap_target = -1;
	bool wrap_by_dollar = false;
	int budget = MAX_NODES;
	String error;

	Expander(const PTree &p_tree, const LangEmmetOptions &p_options) :
			tree(p_tree), options(p_options) {}

	int deepest_last(int p_node) const {
		int n = p_node;
		while (!tree.nodes[n].children.is_empty()) {
			n = tree.nodes[n].children[tree.nodes[n].children.size() - 1];
		}
		while (n >= 0 && tree.nodes[n].kind != PNode::ELEMENT) {
			n = tree.nodes[n].parent;
		}
		return n;
	}

	int find_starred(int p_node) const {
		const PNode &n = tree.nodes[p_node];
		if (n.repeat_lines) {
			return p_node;
		}
		for (const int c : n.children) {
			const int found = find_starred(c);
			if (found >= 0) {
				return found;
			}
		}
		return -1;
	}

	bool uses_wrap_marker(int p_node) const {
		const PNode &n = tree.nodes[p_node];
		if (n.text.contains("$#") || n.name.contains("$#")) {
			return true;
		}
		for (const Attr &a : n.attrs) {
			if (a.value.contains("$#")) {
				return true;
			}
		}
		for (const int c : n.children) {
			if (uses_wrap_marker(c)) {
				return true;
			}
		}
		return false;
	}

	void set_wrap(const String &p_content) {
		wrapping = true;
		wrap_all = p_content;
		wrap_by_dollar = uses_wrap_marker(tree.root);
		const int starred = find_starred(tree.root);
		Vector<String> lines;
		for (const String &l : split_lines(p_content)) {
			if (!l.strip_edges().is_empty()) {
				lines.push_back(l.strip_edges());
			}
		}
		if (lines.is_empty()) {
			lines.push_back(String());
		}
		wrap_lines = lines;
		if (!wrap_by_dollar) {
			wrap_target = deepest_last(starred >= 0 ? starred : tree.root);
		}
	}

	// A snippet's own abbreviation, expanded with its tag name taken as it is.
	Vector<XNode> expand_snippet(const String &p_key, const String &p_abbreviation, int p_depth) {
		PTree sub_tree;
		HtmlParser parser(p_abbreviation, sub_tree);
		Vector<XNode> out;
		if (!parser.parse()) {
			return out;
		}
		Expander sub(sub_tree, options);
		sub.snippet_key = p_key;
		sub.snippet_depth = p_depth;
		sub.budget = budget;
		Ctx ctx;
		out = sub.expand_children(sub_tree.root, ctx, String());
		return out;
	}

	String implicit_name(const String &p_parent_name) const {
		if (p_parent_name.is_empty() && snippet_depth == 0) {
			return options.parent_tag.is_empty() ? String("div") : implicit_tag(options.parent_tag);
		}
		return implicit_tag(p_parent_name);
	}

	static void merge_attribute(Vector<Attr> &r_attrs, const Attr &p_attr) {
		for (int k = 0; k < r_attrs.size(); k++) {
			if (r_attrs[k].name == p_attr.name) {
				r_attrs.write[k] = p_attr;
				return;
			}
		}
		r_attrs.push_back(p_attr);
	}

	void expand_node(int p_node, const Ctx &p_ctx, const String &p_parent_name, Vector<XNode> &r_out) {
		const PNode &n = tree.nodes[p_node];
		int reps = n.repeat;
		if (n.repeat_lines) {
			if (!wrapping) {
				error = "a * needs a number";
				return;
			}
			reps = wrap_lines.size();
		}
		for (int r = 0; r < reps; r++) {
			if (--budget < 0) {
				error = "too large";
				return;
			}
			Ctx c = p_ctx;
			if (n.has_repeat) {
				c.index = r;
				c.count = reps;
				if (n.repeat_lines) {
					c.wrap = wrap_lines[r];
					c.has_wrap = true;
				}
			}
			switch (n.kind) {
				case PNode::GROUP: {
					for (const int child : n.children) {
						expand_node(child, c, p_parent_name, r_out);
					}
				} break;
				case PNode::TEXT: {
					XNode x;
					x.is_text = true;
					const String text = n.lorem >= 0 ? lorem_text(n.lorem, c.index, n.lorem_language) : resolve_numbers(n.text, c, wrap_all);
					x.lines = split_lines(text);
					r_out.push_back(x);
				} break;
				case PNode::ELEMENT: {
					expand_element(p_node, c, p_parent_name, r_out);
				} break;
			}
			if (!error.is_empty()) {
				return;
			}
		}
	}

	Vector<XNode> expand_children(int p_node, const Ctx &p_ctx, const String &p_parent_name) {
		Vector<XNode> out;
		for (const int child : tree.nodes[p_node].children) {
			expand_node(child, p_ctx, p_parent_name, out);
			if (!error.is_empty()) {
				break;
			}
		}
		return out;
	}

	void expand_element(int p_node, const Ctx &p_ctx, const String &p_parent_name, Vector<XNode> &r_out) {
		const PNode &n = tree.nodes[p_node];
		String name = resolve_numbers(n.name, p_ctx, wrap_all);
		if (name.is_empty()) {
			name = implicit_name(p_parent_name);
		}
		XNode x;
		x.name = name;
		const NameDef *snippet = snippet_depth < 5 && name != snippet_key ? find_snippet(name) : nullptr;
		if (snippet) {
			Vector<XNode> base = expand_snippet(name, snippet->abbreviation, snippet_depth + 1);
			if (base.size() == 1 && !base[0].is_text) {
				x = base[0];
			} else {
				r_out.append_array(base);
				return;
			}
		} else {
			if (options.snapshot.is_valid()) {
				if (const LangComponentInfo *component = options.snapshot->find_component(name)) {
					for (const String &prop : component->props) {
						Attr a;
						a.name = prop;
						a.has_value = true;
						merge_attribute(x.attrs, a);
					}
				}
			}
			for (const LangElementInfo &e : LangCatalog::get_elements()) {
				if (e.name == name) {
					for (const LangNameDoc &a : e.attributes) {
						if (!a.flag) {
							Attr attr;
							attr.name = a.name;
							attr.has_value = true;
							merge_attribute(x.attrs, attr);
							break;
						}
					}
				}
			}
		}
		x.is_void = in_list(VOID_ELEMENTS, x.name);
		x.self_close = n.self_close;
		x.empty_block = x.name == "body";
		for (const Attr &a : n.attrs) {
			Attr resolved;
			resolved.name = resolve_numbers(a.name, p_ctx, wrap_all);
			resolved.value = resolve_numbers(a.value, p_ctx, wrap_all).replace("\n", " ");
			resolved.has_value = a.has_value;
			resolved.boolean = a.boolean;
			merge_attribute(x.attrs, resolved);
		}
		const bool user_content = n.has_text || !n.children.is_empty() || p_node == wrap_target;
		if (user_content) {
			x.children.clear();
		}
		if (n.has_text) {
			XNode t;
			t.is_text = true;
			t.lines = split_lines(resolve_numbers(n.text, p_ctx, wrap_all));
			x.children.push_back(t);
		}
		if (!n.children.is_empty()) {
			x.children.append_array(expand_children(p_node, p_ctx, x.name));
		}
		if (p_node == wrap_target) {
			XNode t;
			t.is_text = true;
			t.lines = p_ctx.has_wrap ? split_lines(p_ctx.wrap) : dedent(split_lines(wrap_all));
			x.children.push_back(t);
		}
		r_out.push_back(x);
	}
};

// ==== HTML: filters ====

// `ul>li.item*3|c|bem`: what follows a `|` outside brackets, braces and quotes is a filter, applied to the expansion in order.
bool split_filters(const String &p_abbreviation, String &r_abbreviation, Vector<String> &r_filters, String &r_error) {
	int depth = 0;
	char32_t quote = 0;
	int bar = -1;
	for (int i = 0; i < p_abbreviation.length(); i++) {
		const char32_t c = p_abbreviation[i];
		if (c == '\\') {
			i++;
		} else if (quote) {
			if (c == quote) {
				quote = 0;
			}
		} else if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '[' || c == '{') {
			depth++;
		} else if (c == ']' || c == '}') {
			depth--;
		} else if (c == '|' && depth <= 0) {
			bar = i;
			break;
		}
	}
	if (bar < 0) {
		r_abbreviation = p_abbreviation;
		return true;
	}
	r_abbreviation = p_abbreviation.left(bar);
	for (const String &raw : p_abbreviation.substr(bar + 1).split("|", true)) {
		const String name = raw.strip_edges();
		if (name != "c" && name != "bem") {
			r_error = name.is_empty() ? String("a | needs a filter after it") : vformat("unknown filter \"%s\"", name);
			return false;
		}
		r_filters.push_back(name);
	}
	return true;
}

int find_attribute(const XNode &p_node, const String &p_name) {
	for (int i = 0; i < p_node.attrs.size(); i++) {
		if (p_node.attrs[i].name == p_name) {
			return i;
		}
	}
	return -1;
}

// The `bem` filter: a class that starts with `-` is an element of the nearest block above (`--` of the block above that), one that starts
// with `_` a modifier of the element's own first class (or of the nearest block when it has none), and a plain class opens a block
// for what is inside. `.b>.-e._m` is `class="b"` > `class="b__e b__e_m"`.
void apply_bem(Vector<XNode> &r_nodes, const Vector<String> &p_blocks) {
	for (XNode &node : r_nodes) {
		if (node.is_text) {
			continue;
		}
		Vector<String> blocks = p_blocks;
		const int at = find_attribute(node, "class");
		if (at >= 0 && node.attrs[at].has_value) {
			String own;
			String opened;
			Vector<String> classes;
			Vector<String> modifiers;
			for (const String &token : node.attrs[at].value.split(" ", false)) {
				if (token.begins_with("-")) {
					int dashes = 0;
					while (dashes < token.length() && token[dashes] == '-') {
						dashes++;
					}
					const String name = token.substr(dashes);
					const int level = blocks.size() - dashes;
					const String resolved = name.is_empty() ? token : (level >= 0 ? blocks[level] + "__" + name : name);
					classes.push_back(resolved);
					if (own.is_empty()) {
						own = resolved;
					}
				} else if (token.begins_with("_") && token.length() > 1) {
					modifiers.push_back(token);
				} else {
					classes.push_back(token);
					if (own.is_empty()) {
						own = token;
					}
					if (opened.is_empty()) {
						opened = token;
					}
				}
			}
			if (!modifiers.is_empty()) {
				String base = own;
				if (base.is_empty() && !blocks.is_empty()) {
					base = blocks[blocks.size() - 1];
					classes.push_back(base);
				}
				for (const String &m : modifiers) {
					classes.push_back(base + m);
				}
			}
			node.attrs.write[at].value = String(" ").join(classes);
			if (!opened.is_empty()) {
				blocks.push_back(opened);
			}
		}
		apply_bem(node.children, blocks);
	}
}

// The `c` filter: a comment after each element that has an id or a class, which says which it was: `<!-- /#main.page -->`.
void apply_comments(Vector<XNode> &r_nodes) {
	Vector<XNode> out;
	for (XNode &node : r_nodes) {
		if (!node.is_text) {
			apply_comments(node.children);
		}
		out.push_back(node);
		if (node.is_text || node.is_void || node.self_close) {
			continue;
		}
		String label;
		const int id = find_attribute(node, "id");
		if (id >= 0 && !node.attrs[id].value.is_empty()) {
			label += "#" + node.attrs[id].value;
		}
		const int klass = find_attribute(node, "class");
		if (klass >= 0 && !node.attrs[klass].value.strip_edges().is_empty()) {
			label += "." + String(".").join(node.attrs[klass].value.split(" ", false));
		}
		if (label.is_empty()) {
			continue;
		}
		XNode comment;
		comment.is_text = true;
		comment.own_line = true;
		comment.lines.push_back("<!-- /" + label + " -->");
		out.push_back(comment);
	}
	r_nodes = out;
}

// ==== HTML: writing ====

bool is_inline_name(const String &p_name) {
	return in_list(INLINE_ELEMENTS, p_name);
}

bool is_boolean_attribute(const String &p_name) {
	return in_list(BOOLEAN_ATTRIBUTES, p_name);
}

bool is_inline_flow(const XNode &p_node) {
	if (p_node.is_text) {
		return p_node.lines.size() <= 1 && !p_node.own_line;
	}
	if (!is_inline_name(p_node.name)) {
		return false;
	}
	for (const XNode &c : p_node.children) {
		if (!is_inline_flow(c)) {
			return false;
		}
	}
	return true;
}

class Writer {
public:
	String out;
	Vector<int> stops;
	String indent;

	String pad(int p_level) const { return indent.repeat(p_level); }

	void write_node(const XNode &p_node, int p_level) {
		if (p_node.is_text) {
			for (int i = 0; i < p_node.lines.size(); i++) {
				if (i > 0) {
					out += "\n" + pad(p_level);
				}
				out += p_node.lines[i];
			}
			return;
		}
		out += "<" + p_node.name;
		for (const Attr &a : p_node.attrs) {
			const bool boolean = a.boolean || (!a.has_value && is_boolean_attribute(a.name));
			out += " " + a.name;
			if (boolean && a.value.is_empty()) {
				continue;
			}
			out += "=\"";
			if (a.value.is_empty()) {
				stops.push_back(out.length());
			} else {
				out += a.value.replace("\"", "&quot;");
			}
			out += "\"";
		}
		if (p_node.self_close) {
			out += " />";
			return;
		}
		out += ">";
		if (p_node.is_void) {
			return;
		}
		bool flat = true;
		for (const XNode &c : p_node.children) {
			flat = flat && is_inline_flow(c);
		}
		if (p_node.children.is_empty()) {
			if (p_node.empty_block) {
				out += "\n" + pad(p_level + 1);
				stops.push_back(out.length());
				out += "\n" + pad(p_level);
			} else {
				stops.push_back(out.length());
			}
		} else if (flat) {
			for (const XNode &c : p_node.children) {
				write_node(c, p_level + 1);
			}
		} else {
			for (const XNode &c : p_node.children) {
				out += "\n" + pad(p_level + 1);
				write_node(c, p_level + 1);
			}
			out += "\n" + pad(p_level);
		}
		out += "</" + p_node.name + ">";
	}

	void write_list(const Vector<XNode> &p_nodes) {
		bool flat = true;
		for (const XNode &c : p_nodes) {
			flat = flat && is_inline_flow(c);
		}
		for (int i = 0; i < p_nodes.size(); i++) {
			if (i > 0 && !flat) {
				out += "\n";
			}
			write_node(p_nodes[i], 0);
		}
	}
};

LangSnippet snippet_from(const String &p_text, const Vector<int> &p_stops) {
	LangSnippet s;
	s.text = p_text;
	if (!p_stops.is_empty()) {
		for (int i = 0; i < p_stops.size() - 1; i++) {
			LangSnippetField f;
			f.ranges.push_back(LangRange(p_stops[i], p_stops[i]));
			s.fields.push_back(f);
		}
		s.exit = p_stops[p_stops.size() - 1];
	}
	return s;
}

} // namespace

LangEmmetResult lang_emmet_expand_html(const String &p_abbreviation, const LangEmmetOptions &p_options, const String *p_wrap_content) {
	LangEmmetResult result;
	String abbreviation = p_abbreviation;
	if (abbreviation.is_empty()) {
		result.error = "empty";
		return result;
	}
	if (abbreviation == "!") {
		abbreviation = "html:5";
	} else if (abbreviation.ends_with("+") && find_snippet(abbreviation)) {
		abbreviation = find_snippet(abbreviation)->abbreviation;
	}
	Vector<String> filters;
	{
		String without_filters;
		if (!split_filters(abbreviation, without_filters, filters, result.error)) {
			return result;
		}
		abbreviation = without_filters;
		if (abbreviation.is_empty()) {
			result.error = "empty";
			return result;
		}
	}
	PTree tree;
	HtmlParser parser(abbreviation, tree);
	if (!parser.parse()) {
		result.error = tree.error;
		return result;
	}
	Expander expander(tree, p_options);
	if (p_wrap_content) {
		expander.set_wrap(*p_wrap_content);
	}
	Ctx ctx;
	Vector<XNode> nodes = expander.expand_children(tree.root, ctx, String());
	if (!expander.error.is_empty()) {
		result.error = expander.error;
		return result;
	}
	if (nodes.is_empty()) {
		result.error = "nothing to write";
		return result;
	}
	for (const String &filter : filters) {
		if (filter == "bem") {
			apply_bem(nodes, Vector<String>());
		} else if (filter == "c") {
			apply_comments(nodes);
		}
	}
	Writer writer;
	writer.indent = p_options.indent;
	writer.write_list(nodes);
	result.snippet = snippet_from(writer.out, writer.stops);
	result.ok = true;
	return result;
}

// ==== CSS ====

namespace {

struct CssAbbreviation {
	const char *abbreviation;
	const char *property;
};

const CssAbbreviation CSS_ABBREVIATIONS[] = {
	{ "ai", "align-items" },
	{ "ac", "align-content" },
	{ "as", "align-self" },
	{ "anim", "animation" },
	{ "animdel", "animation-delay" },
	{ "animdir", "animation-direction" },
	{ "animdur", "animation-duration" },
	{ "animfm", "animation-fill-mode" },
	{ "animic", "animation-iteration-count" },
	{ "animn", "animation-name" },
	{ "animps", "animation-play-state" },
	{ "animtf", "animation-timing-function" },
	{ "bg", "background" },
	{ "bga", "background-attachment" },
	{ "bgc", "background-color" },
	{ "bgcp", "background-clip" },
	{ "bgi", "background-image" },
	{ "bgo", "background-origin" },
	{ "bgp", "background-position" },
	{ "bgr", "background-repeat" },
	{ "bgsz", "background-size" },
	{ "bd", "border" },
	{ "bdt", "border-top" },
	{ "bdr", "border-right" },
	{ "bdb", "border-bottom" },
	{ "bdl", "border-left" },
	{ "bdc", "border-color" },
	{ "bds", "border-style" },
	{ "bdw", "border-width" },
	{ "bdrs", "border-radius" },
	{ "bdrad", "border-radius" },
	{ "bdcl", "border-collapse" },
	{ "bdsp", "border-spacing" },
	{ "bxsh", "box-shadow" },
	{ "bxz", "box-sizing" },
	{ "b", "bottom" },
	{ "c", "color" },
	{ "cl", "clear" },
	{ "cnt", "content" },
	{ "cur", "cursor" },
	{ "cp", "clip" },
	{ "d", "display" },
	{ "fl", "float" },
	{ "f", "font" },
	{ "ff", "font-family" },
	{ "fs", "font-style" },
	{ "fw", "font-weight" },
	{ "fz", "font-size" },
	{ "fv", "font-variant" },
	{ "fx", "flex" },
	{ "fxb", "flex-basis" },
	{ "fxd", "flex-direction" },
	{ "fxf", "flex-flow" },
	{ "fxg", "flex-grow" },
	{ "fxsh", "flex-shrink" },
	{ "fxw", "flex-wrap" },
	{ "gtc", "grid-template-columns" },
	{ "gtr", "grid-template-rows" },
	{ "gta", "grid-template-areas" },
	{ "gac", "grid-auto-columns" },
	{ "gar", "grid-auto-rows" },
	{ "gaf", "grid-auto-flow" },
	{ "gc", "grid-column" },
	{ "gr", "grid-row" },
	{ "h", "height" },
	{ "jc", "justify-content" },
	{ "ji", "justify-items" },
	{ "js", "justify-self" },
	{ "l", "left" },
	{ "lh", "line-height" },
	{ "lis", "list-style" },
	{ "lisp", "list-style-position" },
	{ "list", "list-style-type" },
	{ "lts", "letter-spacing" },
	{ "m", "margin" },
	{ "mt", "margin-top" },
	{ "mr", "margin-right" },
	{ "mb", "margin-bottom" },
	{ "ml", "margin-left" },
	{ "maxh", "max-height" },
	{ "maxw", "max-width" },
	{ "minh", "min-height" },
	{ "minw", "min-width" },
	{ "op", "opacity" },
	{ "ord", "order" },
	{ "ov", "overflow" },
	{ "ovx", "overflow-x" },
	{ "ovy", "overflow-y" },
	{ "ol", "outline" },
	{ "olc", "outline-color" },
	{ "olo", "outline-offset" },
	{ "ols", "outline-style" },
	{ "olw", "outline-width" },
	{ "p", "padding" },
	{ "pt", "padding-top" },
	{ "pr", "padding-right" },
	{ "pb", "padding-bottom" },
	{ "pl", "padding-left" },
	{ "pos", "position" },
	{ "pe", "pointer-events" },
	{ "q", "quotes" },
	{ "r", "right" },
	{ "rsz", "resize" },
	{ "t", "top" },
	{ "ta", "text-align" },
	{ "td", "text-decoration" },
	{ "ti", "text-indent" },
	{ "tov", "text-overflow" },
	{ "tsh", "text-shadow" },
	{ "tt", "text-transform" },
	{ "trf", "transform" },
	{ "trfo", "transform-origin" },
	{ "trs", "transition" },
	{ "trsde", "transition-delay" },
	{ "trsdu", "transition-duration" },
	{ "trsp", "transition-property" },
	{ "trstf", "transition-timing-function" },
	{ "us", "user-select" },
	{ "v", "visibility" },
	{ "va", "vertical-align" },
	{ "w", "width" },
	{ "ws", "white-space" },
	{ "wob", "word-break" },
	{ "wow", "word-wrap" },
	{ "z", "z-index" },
	{ "zm", "zoom" },
};

// Properties a bare number is written for without a unit.
const char *const UNITLESS_PROPERTIES[] = {
	"opacity", "z-index", "font-weight", "order", "flex", "flex-grow", "flex-shrink", "zoom", "orphans", "widows", "column-count", "tab-size", "animation-iteration-count", "aspect-ratio", "scale"
};

// The properties people reach for first, which settle a tie between two abbreviations that fit equally.
const char *const COMMON_PROPERTIES[] = {
	"margin", "padding", "width", "height", "display", "position", "color", "background", "border", "font-size", "font-weight", "font-family", "text-align", "line-height", "opacity", "overflow", "z-index", "top", "left", "right", "bottom", "flex", "gap", "justify-content", "align-items", "cursor", "transform", "transition", "box-shadow", "border-radius", "content"
};

struct PropertyList {
	HashSet<String> names;
	Vector<String> ordered;
};

const PropertyList &property_list() {
	static Mutex build_lock; // Built by whichever thread asks first; held to the end, so nobody reads half.
	MutexLock lock(build_lock);
	static PropertyList list;
	if (list.ordered.is_empty()) {
		for (const StringName &name : css_get_supported_properties()) {
			const String n = name;
			list.names.insert(n);
			list.ordered.push_back(n);
		}
	}
	return list;
}

bool is_vendor_property(const String &p_name) {
	return p_name.begins_with("-webkit-") || p_name.begins_with("-moz-") || p_name.begins_with("-ms-") || p_name.begins_with("-o-");
}

// How well p_abbreviation stands for p_word: its letters in order, the first the word's first, those that start a part of a hyphenated
// word and those that follow each other counting for more; -1 when it does not.
int fuzzy_score(const String &p_abbreviation, const String &p_word) {
	const int m = p_abbreviation.length();
	const int n = p_word.length();
	if (m == 0 || m > n || p_abbreviation[0] != p_word[0]) {
		return -1;
	}
	const int NEG = -1000000;
	Vector<int> previous;
	previous.resize(n);
	previous.fill(NEG);
	previous.write[0] = 3;
	for (int i = 1; i < m; i++) {
		Vector<int> current;
		current.resize(n);
		current.fill(NEG);
		for (int j = i; j < n; j++) {
			if (p_word[j] != p_abbreviation[i]) {
				continue;
			}
			for (int k = i - 1; k < j; k++) {
				if (previous[k] == NEG) {
					continue;
				}
				const int gain = k == j - 1 ? 2 : (p_word[j - 1] == '-' ? 3 : 1);
				current.write[j] = MAX(current[j], previous[k] + gain);
			}
		}
		previous = current;
	}
	int best = NEG;
	for (int j = 0; j < n; j++) {
		best = MAX(best, previous[j]);
	}
	return best == NEG ? -1 : best * 10 - (n - m);
}

String table_property(const String &p_abbreviation) {
	for (const CssAbbreviation &a : CSS_ABBREVIATIONS) {
		if (p_abbreviation == a.abbreviation) {
			return property_list().names.has(a.property) ? String(a.property) : String();
		}
	}
	return String();
}

String fuzzy_property(const String &p_abbreviation) {
	if (p_abbreviation.length() < 2) {
		return String();
	}
	const PropertyList &list = property_list();
	String best;
	int best_score = -1;
	int best_common = 1000;
	for (const String &name : list.ordered) {
		if (is_vendor_property(name) || (name.begins_with("-godot-") && !p_abbreviation.begins_with("-"))) {
			continue;
		}
		const int score = fuzzy_score(p_abbreviation, name);
		if (score < 0) {
			continue;
		}
		int common = 1000;
		for (size_t k = 0; k < sizeof(COMMON_PROPERTIES) / sizeof(COMMON_PROPERTIES[0]); k++) {
			if (name == COMMON_PROPERTIES[k]) {
				common = int(k);
			}
		}
		if (score > best_score || (score == best_score && common < best_common)) {
			best = name;
			best_score = score;
			best_common = common;
		}
	}
	return best;
}

String resolve_keyword(const String &p_property, const String &p_word) {
	if (p_word.is_empty()) {
		return String();
	}
	const LangPropertyValues &values = LangValues::get_property(p_property);
	for (const String &k : values.keywords) {
		if (k == p_word) {
			return k;
		}
	}
	if (values.has(VALUE_COLOR) && LangValues::is_color_keyword(p_word)) {
		return p_word;
	}
	String best;
	int best_score = -1;
	for (const String &k : values.keywords) {
		if (k.begins_with("-")) {
			continue;
		}
		const int score = fuzzy_score(p_word, k);
		if (score > best_score) {
			best = k;
			best_score = score;
		}
	}
	return best;
}

String hex_color(const String &p_digits) {
	String d = p_digits.to_lower();
	if (d.is_empty()) {
		return "#000";
	}
	if (d.length() == 1) {
		return "#" + d.repeat(3);
	}
	if (d.length() == 2) {
		return "#" + d.repeat(3);
	}
	if (d.length() == 3 || d.length() == 6) {
		return "#" + d;
	}
	String out;
	while (out.length() < 6) {
		out += d;
	}
	return "#" + out.left(6);
}

struct CssResolution {
	String property;
	String values; // What follows the property, in the abbreviation's own words.
};

CssResolution resolve_css_head(const String &p_head, const String &p_rest, bool p_allow_keyword_split) {
	CssResolution r;
	const PropertyList &list = property_list();
	if (list.names.has(p_head)) {
		r.property = p_head;
		r.values = p_rest;
		return r;
	}
	const String table = table_property(p_head);
	if (!table.is_empty()) {
		r.property = table;
		r.values = p_rest;
		return r;
	}
	const int hyphen = p_head.find("-");
	if (hyphen > 0) {
		const String key = p_head.left(hyphen);
		String p = list.names.has(key) ? key : table_property(key);
		if (p.is_empty()) {
			p = fuzzy_property(key);
		}
		if (!p.is_empty()) {
			r.property = p;
			r.values = p_head.substr(hyphen) + p_rest;
			return r;
		}
	}
	if (p_allow_keyword_split && hyphen < 0) {
		for (int pass = 0; pass < 2; pass++) {
			for (int k = p_head.length() - 1; k >= 1; k--) {
				const String key = p_head.left(k);
				const String word = p_head.substr(k);
				String p = list.names.has(key) ? key : table_property(key);
				if (p.is_empty() && pass == 1) {
					p = fuzzy_property(key);
				}
				if (!p.is_empty() && !resolve_keyword(p, word).is_empty()) {
					r.property = p;
					r.values = word + p_rest;
					return r;
				}
			}
			if (pass == 0) {
				const String whole = fuzzy_property(p_head);
				if (!whole.is_empty()) {
					r.property = whole;
					r.values = p_rest;
					return r;
				}
			}
		}
	}
	const String whole = fuzzy_property(p_head);
	if (!whole.is_empty()) {
		r.property = whole;
		r.values = p_rest;
	}
	return r;
}

String format_css_number(const String &p_number, const String &p_unit, const String &p_property) {
	String number = p_number;
	if (number.begins_with(".")) {
		number = "0" + number;
	} else if (number.begins_with("-.")) {
		number = "-0" + number.substr(1);
	}
	if (!p_unit.is_empty()) {
		String unit = p_unit;
		if (unit == "p") {
			unit = "%";
		} else if (unit == "e") {
			unit = "em";
		} else if (unit == "x") {
			unit = "ex";
		}
		return number + unit;
	}
	if (number.to_float() == 0.0) {
		return "0";
	}
	const bool fraction = number.contains(".");
	if (in_list(UNITLESS_PROPERTIES, p_property)) {
		return number;
	}
	if (p_property == "line-height" && fraction) {
		return number;
	}
	if (LangValues::get_property(p_property).has(VALUE_LENGTH)) {
		return number + (fraction ? "em" : "px");
	}
	return number;
}

// The letters (and the hyphens between letters) the abbreviation starts with: the property, or the property and a keyword.
int css_head_end(const String &p_abbreviation) {
	const int n = p_abbreviation.length();
	int end = 0;
	while (end < n && (is_alpha_char(p_abbreviation[end]) || (p_abbreviation[end] == '-' && end + 1 < n && is_alpha_char(p_abbreviation[end + 1])))) {
		end++;
	}
	return end;
}

} // namespace

String lang_emmet_css_property(const String &p_abbreviation) {
	const int head_end = css_head_end(p_abbreviation);
	return resolve_css_head(p_abbreviation.left(head_end), p_abbreviation.substr(head_end), false).property;
}

namespace {

// ==== CSS: at-rules and wrapping ====

// An at-rule abbreviation (`@m`) and what it stands for. In the text, `[[words]]` is a stop with those words selected, `|` an empty
// stop and `{BODY}` where the rules or declarations of the block go: a stop, or the wrapped text. The last stop is where the caret ends.
struct CssAtRule {
	const char *abbreviations; // Separated by spaces.
	const char *text;
};

const CssAtRule CSS_AT_RULES[] = {
	{ "@i @import", "@import url(|);" },
	{ "@m @mq @media", "@media [[screen]] {\n\t{BODY}\n}" },
	{ "@f @ff @font-face", "@font-face {\n\tfont-family: [[name]];\n\tsrc: url(|);\n}" },
	{ "@kf @keyframes", "@keyframes [[name]] {\n\tfrom {\n\t\t|\n\t}\n\tto {\n\t\t\n\t}\n}" },
	{ "@s @supports", "@supports ([[display: grid]]) {\n\t{BODY}\n}" },
	{ "@c @container", "@container ([[min-width: 400px]]) {\n\t{BODY}\n}" },
	{ "@l @layer", "@layer [[name]] {\n\t{BODY}\n}" },
};

const CssAtRule *find_css_at_rule(const String &p_abbreviation) {
	for (const CssAtRule &rule : CSS_AT_RULES) {
		for (const String &name : String(rule.abbreviations).split(" ", false)) {
			if (name == p_abbreviation) {
				return &rule;
			}
		}
	}
	return nullptr;
}

// The snippet of a CssAtRule or a selector rule's text: p_wrap, when given, replaces {BODY}, indented under the block.
LangSnippet css_block_snippet(const String &p_text, const String *p_wrap) {
	String out;
	Vector<int> ends;
	Vector<int> begins;
	int i = 0;
	const int n = p_text.length();
	while (i < n) {
		if (p_text.substr(i, 6) == "{BODY}") {
			if (p_wrap) {
				Vector<String> lines = dedent(split_lines(*p_wrap));
				for (int k = 0; k < lines.size(); k++) {
					out += (k > 0 ? (lines[k].is_empty() ? String("\n") : String("\n\t")) : String()) + lines[k];
				}
			} else {
				begins.push_back(out.length());
				ends.push_back(out.length());
			}
			i += 6;
		} else if (p_text.substr(i, 2) == "[[") {
			const int close = p_text.find("]]", i + 2);
			const String words = p_text.substr(i + 2, close - i - 2);
			begins.push_back(out.length());
			out += words;
			ends.push_back(out.length());
			i = close + 2;
		} else if (p_text[i] == '|') {
			begins.push_back(out.length());
			ends.push_back(out.length());
			i++;
		} else {
			out += p_text[i];
			i++;
		}
	}
	if (p_wrap && !begins.is_empty()) {
		// The wrapped text is the body, so the caret ends after the block.
		begins.push_back(out.length());
		ends.push_back(out.length());
	}
	LangSnippet snippet;
	snippet.text = out;
	for (int k = 0; k < begins.size() - 1; k++) {
		LangSnippetField f;
		f.ranges.push_back(LangRange(begins[k], ends[k]));
		snippet.fields.push_back(f);
	}
	if (!begins.is_empty()) {
		snippet.exit = ends[ends.size() - 1];
	}
	return snippet;
}

} // namespace

LangEmmetResult lang_emmet_expand_css(const String &p_abbreviation, const LangEmmetOptions &p_options, const String *p_wrap_content) {
	LangEmmetResult result;
	const String abbreviation = p_abbreviation.strip_edges();
	if (abbreviation.begins_with("@")) {
		// An at-rule: an abbreviation, or its name and a prelude of the author's (`@media (min-width: 600px)`).
		if (const CssAtRule *rule = find_css_at_rule(abbreviation)) {
			result.snippet = css_block_snippet(rule->text, p_wrap_content);
			result.ok = true;
			return result;
		}
		const int space = abbreviation.find(" ");
		if (space > 1 && p_wrap_content) {
			const CssAtRule *rule = find_css_at_rule(abbreviation.left(space));
			const String name = abbreviation.substr(1, space - 1);
			if (rule || name == "media" || name == "supports" || name == "container" || name == "layer") {
				result.snippet = css_block_snippet(abbreviation + " {\n\t{BODY}\n}", p_wrap_content);
				result.ok = true;
				return result;
			}
		}
		result.error = "not an at-rule abbreviation";
		return result;
	}
	if (p_wrap_content) {
		// Wrapping text in a rule: the abbreviation is its selector, as far as it is made of selector characters.
		if (abbreviation.is_empty()) {
			result.error = "empty";
			return result;
		}
		for (int k = 0; k < abbreviation.length(); k++) {
			const char32_t c = abbreviation[k];
			if (!(is_alpha_char(c) || is_digit_char(c) || String("-_.#>+~*:, &").find(String::chr(c)) >= 0)) {
				result.error = vformat("unexpected \"%s\" in a selector", String::chr(c));
				return result;
			}
		}
		result.snippet = css_block_snippet(abbreviation + " {\n\t{BODY}\n}", p_wrap_content);
		result.ok = true;
		return result;
	}
	const int head_end = css_head_end(abbreviation);
	if (head_end == 0) {
		result.error = "a property abbreviation starts with a letter";
		return result;
	}
	String head = abbreviation.left(head_end);
	String rest = abbreviation.substr(head_end);
	if (rest.begins_with(":")) {
		rest = rest.substr(1);
	}
	const CssResolution resolved = resolve_css_head(head, rest, true);
	if (resolved.property.is_empty()) {
		result.error = "no property";
		return result;
	}
	const String property = resolved.property;
	const String text = resolved.values.begins_with(":") ? resolved.values.substr(1) : resolved.values;

	// The values: numbers, colours and words, set apart by - (a - that does not follow a value, or follows the separator, is a minus).
	Vector<String> values;
	bool important = false;
	int i = 0;
	const int len = text.length();
	bool after_value = false;
	while (i < len) {
		const char32_t c = text[i];
		if (c == '!') {
			important = true;
			i++;
			continue;
		}
		bool negative = false;
		if (c == '-') {
			if (after_value) {
				i++;
				after_value = false;
				continue;
			}
			if (i + 1 < len && (is_digit_char(text[i + 1]) || text[i + 1] == '.')) {
				negative = true;
				i++;
			} else {
				i++;
				continue;
			}
		}
		const char32_t d = i < len ? text[i] : 0;
		if (d == '#') {
			i++;
			const int start = i;
			while (i < len && ((text[i] >= '0' && text[i] <= '9') || (text[i] >= 'a' && text[i] <= 'f') || (text[i] >= 'A' && text[i] <= 'F'))) {
				i++;
			}
			const String digits = text.substr(start, i - start);
			if (i + 1 < len && text[i] == '.' && is_digit_char(text[i + 1]) && (digits.length() == 3 || digits.length() == 6 || digits.length() == 1 || digits.length() == 2)) {
				const int alpha_start = i;
				i++;
				while (i < len && is_digit_char(text[i])) {
					i++;
				}
				const String hex = hex_color(digits).substr(1);
				String full = hex;
				if (full.length() == 3) {
					full = String::chr(full[0]).repeat(2) + String::chr(full[1]).repeat(2) + String::chr(full[2]).repeat(2);
				}
				String alpha = text.substr(alpha_start, i - alpha_start);
				alpha = "0" + alpha;
				values.push_back(vformat("rgba(%d, %d, %d, %s)", full.substr(0, 2).hex_to_int(), full.substr(2, 2).hex_to_int(), full.substr(4, 2).hex_to_int(), alpha));
			} else {
				values.push_back(hex_color(digits));
			}
		} else if (is_digit_char(d) || (d == '.' && i + 1 < len && is_digit_char(text[i + 1]))) {
			const int start = i;
			while (i < len && is_digit_char(text[i])) {
				i++;
			}
			if (i < len && text[i] == '.' && i + 1 < len && is_digit_char(text[i + 1])) {
				i++;
				while (i < len && is_digit_char(text[i])) {
					i++;
				}
			}
			const String number = (negative ? "-" : "") + text.substr(start, i - start);
			String unit;
			if (i < len && text[i] == '%') {
				unit = "%";
				i++;
			} else {
				const int unit_start = i;
				while (i < len && is_alpha_char(text[i])) {
					i++;
				}
				unit = text.substr(unit_start, i - unit_start);
			}
			values.push_back(format_css_number(number, unit, property));
		} else if (is_alpha_char(d)) {
			const int start = i;
			while (i < len && is_alpha_char(text[i])) {
				i++;
			}
			const String word = text.substr(start, i - start);
			const String keyword = resolve_keyword(property, word);
			values.push_back(keyword.is_empty() ? word : keyword);
		} else {
			result.error = vformat("unexpected \"%s\"", String::chr(d));
			return result;
		}
		after_value = true;
	}

	String out = property + ":";
	Vector<int> stops;
	String default_value;
	if (values.is_empty()) {
		if (property == "border" || property.begins_with("border-top") || property.begins_with("border-right") || property.begins_with("border-bottom") || property.begins_with("border-left") || property == "outline") {
			if (!property.contains("-radius") && !property.contains("-color") && !property.contains("-style") && !property.contains("-width") && !property.contains("-collapse") && !property.contains("-spacing")) {
				default_value = "1px solid #000";
			}
		} else if (property == "background-image") {
			default_value = "url(|)";
		}
	}
	if (!default_value.is_empty()) {
		out += " ";
		const int bar = default_value.find("|");
		if (bar >= 0) {
			out += default_value.left(bar);
			stops.push_back(out.length());
			out += default_value.substr(bar + 1);
		} else {
			out += default_value;
		}
	} else if (values.is_empty()) {
		out += " ";
		stops.push_back(out.length());
	} else {
		out += " " + String(" ").join(values);
	}
	if (important) {
		out += " !important";
	}
	out += ";";
	result.snippet = snippet_from(out, stops);
	result.ok = true;
	(void)p_options;
	return result;
}

// ==== Where an abbreviation is ====

namespace {

bool is_word_char(char32_t c) {
	return is_alpha_char(c) || is_digit_char(c) || c == '-' || c == '_';
}

bool is_html_abbreviation_char(char32_t c) {
	return is_alpha_char(c) || is_digit_char(c) || c == '-' || c == '_' || c == ':' || c == '.' || c == '#' || c == '$' || c == '@' || c == '*' || c == '+' || c == '^' || c == '>' || c == '!' || c == '|' || c >= 128;
}

// The start of the abbreviation that ends at p_caret, on the caret's line; -1 when there is none.
int find_html_start(const String &p_text, int p_caret) {
	int line_start = p_caret;
	while (line_start > 0 && p_text[line_start - 1] != '\n') {
		line_start--;
	}
	int i = p_caret;
	while (i > line_start) {
		const char32_t c = p_text[i - 1];
		if (c == ']' || c == '}' || c == ')') {
			const char32_t open = c == ']' ? '[' : (c == '}' ? '{' : '(');
			int depth = 0;
			int k = i - 1;
			bool found = false;
			while (k >= line_start) {
				if (p_text[k] == c) {
					depth++;
				} else if (p_text[k] == open) {
					depth--;
					if (depth == 0) {
						found = true;
						break;
					}
				}
				k--;
			}
			if (!found) {
				break;
			}
			i = k;
			continue;
		}
		if (c == '>') {
			// The end of a tag ends the search; the > of an abbreviation has no < in front of it before another >.
			int k = i - 1;
			bool tag_end = false;
			while (k > line_start) {
				k--;
				if (p_text[k] == '<') {
					tag_end = true;
					break;
				}
				if (p_text[k] == '>') {
					break;
				}
			}
			if (tag_end) {
				break;
			}
			i--;
			continue;
		}
		if (c == '(' || c == '<' || !is_html_abbreviation_char(c)) {
			break;
		}
		i--;
	}
	return i < p_caret ? i : -1;
}

bool html_is_known_word(const String &p_word, const Ref<ProjectIndexSnapshot> &p_snapshot) {
	if (find_snippet(p_word)) {
		return true;
	}
	if (p_word.begins_with("lorem") || p_word.begins_with("lipsum")) {
		// lorem, lorem20, loremfr, loremfr20.
		String rest = p_word.substr(p_word.begins_with("lorem") ? 5 : 6);
		if (rest.length() >= 2 && lorem_language_index(rest.left(2)) >= 0) {
			rest = rest.substr(2);
		}
		bool digits = true;
		for (int k = 0; k < rest.length(); k++) {
			digits = digits && is_digit_char(rest[k]);
		}
		if (digits) {
			return true;
		}
	}
	for (const String &t : lang_get_standard_tags()) {
		if (t == p_word) {
			return true;
		}
	}
	if (p_snapshot.is_valid() && p_snapshot->find_component(p_word)) {
		return true;
	}
	for (const LangElementInfo &e : LangCatalog::get_elements()) {
		if (e.name == p_word) {
			return true;
		}
	}
	return false;
}

} // namespace

uint32_t lang_template_context_at(const LangDocument &p_document, int p_offset) {
	const LangPositionInfo info = p_document.query_position(CLAMP(p_offset, 0, p_document.get_text().length()));
	switch (info.context) {
		case CONTEXT_HTML_TEXT:
			return p_document.get_file_kind() == FILE_HTML && info.region_kind == REGION_HTML ? uint32_t(TEMPLATE_HTML) : 0;
		case CONTEXT_CSS_TOP_LEVEL:
		case CONTEXT_CSS_SELECTOR:
			return TEMPLATE_CSS_SHEET;
		case CONTEXT_CSS_BLOCK:
		case CONTEXT_CSS_PROPERTY_NAME:
			return TEMPLATE_CSS_BLOCK;
		default:
			return 0;
	}
}

Vector<String> lang_emmet_html_names() {
	Vector<String> out;
	for (const NameDef &d : HTML_SNIPPETS) {
		out.push_back(d.name);
	}
	return out;
}

LangEmmetMatch lang_emmet_find(const LangDocument &p_document, int p_offset, const Ref<ProjectIndexSnapshot> &p_snapshot) {
	LangEmmetMatch match;
	const String &text = p_document.get_text();
	p_offset = CLAMP(p_offset, 0, text.length());
	if (p_offset < text.length() && is_word_char(text[p_offset])) {
		return match; // The caret is inside a word.
	}
	const LangPositionInfo info = p_document.query_position(p_offset);
	if (info.context == CONTEXT_HTML_TEXT && p_document.get_file_kind() == FILE_HTML && info.region_kind == REGION_HTML) {
		const int start = find_html_start(text, p_offset);
		if (start < 0) {
			return match;
		}
		const char32_t first = text[start];
		if (first == '>' || first == '+' || first == '^' || first == '*' || first == '/' || first == ':' || first == '-' || is_digit_char(first)) {
			return match;
		}
		match.found = true;
		match.css = false;
		match.range = LangRange(start, p_offset);
		match.abbreviation = text.substr(start, p_offset - start);
		match.parent_tag = info.tag;
		match.known = html_is_known_word(match.abbreviation, p_snapshot);
		for (int i = 0; i < match.abbreviation.length(); i++) {
			if (String(">+^*.#[{($|").find(String::chr(match.abbreviation[i])) >= 0) {
				match.syntax = true;
			}
		}
		int k = start;
		while (k > 0 && (text[k - 1] == ' ' || text[k - 1] == '\t')) {
			k--;
		}
		match.at_start = k == 0 || text[k - 1] == '\n' || text[k - 1] == '>';
		return match;
	}
	if ((info.context == CONTEXT_CSS_TOP_LEVEL || info.context == CONTEXT_CSS_AT_RULE_NAME || info.context == CONTEXT_CSS_BLOCK || info.context == CONTEXT_CSS_PROPERTY_NAME) && p_document.get_file_kind() != FILE_UNKNOWN) {
		// An at-rule abbreviation: `@m` between the rules of a sheet, or inside a rule that nests.
		int at = p_offset;
		while (at > 0 && (is_alpha_char(text[at - 1]) || text[at - 1] == '-')) {
			at--;
		}
		if (at > 0 && at < p_offset && text[at - 1] == '@') {
			const String word = text.substr(at - 1, p_offset - at + 1);
			if (find_css_at_rule(word)) {
				match.found = true;
				match.css = true;
				match.range = LangRange(at - 1, p_offset);
				match.abbreviation = word;
				match.at_start = true;
				match.syntax = false;
				match.known = true;
				return match;
			}
		}
	}
	if (info.context == CONTEXT_CSS_BLOCK || info.context == CONTEXT_CSS_PROPERTY_NAME) {
		int i = p_offset;
		while (i > 0 && (is_alpha_char(text[i - 1]) || is_digit_char(text[i - 1]) || text[i - 1] == '-' || text[i - 1] == '.' || text[i - 1] == '#' || text[i - 1] == '%' || text[i - 1] == '!' || text[i - 1] == ':')) {
			i--;
		}
		if (i == p_offset || !(is_alpha_char(text[i]) || text[i] == '-')) {
			return match;
		}
		match.found = true;
		match.css = true;
		match.range = LangRange(i, p_offset);
		match.abbreviation = text.substr(i, p_offset - i);
		match.at_start = true;
		bool bare = true;
		for (int k = 0; k < match.abbreviation.length(); k++) {
			bare = bare && (is_alpha_char(match.abbreviation[k]) || match.abbreviation[k] == '-');
		}
		match.syntax = !bare;
		match.known = property_list().names.has(match.abbreviation) || !table_property(match.abbreviation).is_empty();
		return match;
	}
	return match;
}

} // namespace HtmlUI
