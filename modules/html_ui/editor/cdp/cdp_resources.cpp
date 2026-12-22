/**************************************************************************/
/*  cdp_resources.cpp                                                     */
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

#include "../../view/html_view.h"
#include "cdp_domains.h"
#include "cdp_page.h"
#include "cdp_server.h"
#include "cdp_session.h"

#include "core/config/project_settings.h"
#include "core/crypto/crypto_core.h"
#include "core/io/file_access.h"
#include "servers/text/text_server.h"

namespace HtmlUI {

// The files a page loads, as Chrome's Sources and Application panels list them (Page.getResourceTree, Page.getResourceContent), and the fonts
// a node's text is drawn with (CSS.getPlatformFontsForNode). The list is read from the page when asked: the linked style sheets, the <img>,
// <video>, <audio>, <source>, <link> and <script> a document names, and every url() of the style sheets, <style> elements and style attributes,
// resolved as the view resolves them. The engine keeps no such list, so a file the page reaches only from a script or a binding is not on it.
// Only a listed file (and the page) can be read back, so DevTools cannot make the editor read any other file.

static constexpr int64_t MAX_CONTENT_BYTES = 64 * 1024 * 1024;
static constexpr int MAX_RESOURCES = 2000;

struct CdpResource {
	String path; // As the view reads it (res://, user:// or a file system path).
	String url;
	String type; // The protocol's ResourceType.
	String mime;
	int64_t size = -1;
	bool failed = false;
};

static String _file_url(const String &p_file) {
	String path = p_file;
	if (path.begins_with("res://") || path.begins_with("user://")) {
		path = ProjectSettings::get_singleton()->globalize_path(path);
	}
	if (path.begins_with("/")) {
		return "file://" + path.uri_encode().replace("%2F", "/");
	}
	if (path.length() > 2 && path[1] == ':') {
		return "file:///" + path.replace("\\", "/");
	}
	return p_file;
}

static String _extension_type(const String &p_ext, String &r_mime) {
	static const struct {
		const char *ext;
		const char *type;
		const char *mime;
	} types[] = {
		{ "css", "Stylesheet", "text/css" },
		{ "png", "Image", "image/png" },
		{ "jpg", "Image", "image/jpeg" },
		{ "jpeg", "Image", "image/jpeg" },
		{ "gif", "Image", "image/gif" },
		{ "webp", "Image", "image/webp" },
		{ "svg", "Image", "image/svg+xml" },
		{ "bmp", "Image", "image/bmp" },
		{ "avif", "Image", "image/avif" },
		{ "tga", "Image", "image/x-tga" },
		{ "ico", "Image", "image/x-icon" },
		{ "exr", "Image", "image/x-exr" },
		{ "hdr", "Image", "image/vnd.radiance" },
		{ "dds", "Image", "image/vnd.ms-dds" },
		{ "ktx", "Image", "image/ktx" },
		{ "ttf", "Font", "font/ttf" },
		{ "otf", "Font", "font/otf" },
		{ "ttc", "Font", "font/collection" },
		{ "woff", "Font", "font/woff" },
		{ "woff2", "Font", "font/woff2" },
		{ "fontdata", "Font", "application/x-godot-font" },
		{ "mp4", "Media", "video/mp4" },
		{ "webm", "Media", "video/webm" },
		{ "ogv", "Media", "video/ogg" },
		{ "mp3", "Media", "audio/mpeg" },
		{ "ogg", "Media", "audio/ogg" },
		{ "wav", "Media", "audio/wav" },
		{ "opus", "Media", "audio/opus" },
		{ "flac", "Media", "audio/flac" },
		{ "m4a", "Media", "audio/mp4" },
		{ "js", "Script", "text/javascript" },
		{ "gd", "Script", "text/plain" },
		{ "gdb", "Script", "text/plain" },
		{ "json", "Other", "application/json" },
		{ "lottie", "Other", "application/zip" },
		{ "html", "Document", "text/html" },
	};
	const String ext = p_ext.to_lower();
	for (const auto &t : types) {
		if (ext == t.ext) {
			r_mime = t.mime;
			return t.type;
		}
	}
	r_mime = "application/octet-stream";
	return "Other";
}

static bool _is_text_mime(const String &p_mime) {
	return p_mime.begins_with("text/") || p_mime == "application/json" || p_mime == "image/svg+xml";
}

// A url as the page wrote it, as the file it names: against the directory of the file that wrote it. Empty for what is not a file of the project
// (data:, http:, a fragment).
static String _resolve(const String &p_url, const String &p_from_file) {
	String url = p_url.strip_edges();
	if (url.is_empty() || url.begins_with("#") || url.begins_with("data:") || url.begins_with("blob:") || url.begins_with("http:") || url.begins_with("https:") || url.begins_with("javascript:")) {
		return String();
	}
	const int cut = url.find_char('?');
	if (cut >= 0) {
		url = url.left(cut);
	}
	const int hash = url.find_char('#');
	if (hash >= 0) {
		url = url.left(hash);
	}
	if (url.is_empty()) {
		return String();
	}
	if (url.contains("://") || url.begins_with("/")) {
		return url;
	}
	if (p_from_file.is_empty()) {
		return url;
	}
	return p_from_file.get_base_dir().path_join(url).simplify_path();
}

class ResourceList {
	HashSet<String> seen;
	const ResourceGate *gate = nullptr;

public:
	Vector<CdpResource> items;

	explicit ResourceList(const ResourceGate *p_gate) :
			gate(p_gate) {}

	void add(const String &p_url, const String &p_from_file, const char *p_type = nullptr) {
		const String path = _resolve(p_url, p_from_file);
		if (path.is_empty() || seen.has(path) || items.size() >= MAX_RESOURCES) {
			return;
		}
		seen.insert(path);
		CdpResource r;
		r.path = path;
		r.url = _file_url(path);
		r.type = _extension_type(path.get_extension(), r.mime);
		if (p_type && r.type == "Other") {
			r.type = p_type;
		}
		if (gate && !gate->allows_path(path)) {
			// The view does not load a file outside html_ui/security/allowed_roots, so DevTools does not read it either.
			r.failed = true;
		} else if (FileAccess::exists(path)) {
			Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
			r.size = f.is_valid() ? (int64_t)f->get_length() : -1;
			r.failed = f.is_null();
		} else {
			r.failed = true;
		}
		items.push_back(r);
	}

	// Every url(...) of a style sheet's text.
	void add_css_urls(const String &p_text, const String &p_from_file) {
		const int length = p_text.length();
		int i = 0;
		while (i < length) {
			if (p_text[i] == '/' && i + 1 < length && p_text[i + 1] == '*') {
				const int end = p_text.find("*/", i + 2);
				i = end < 0 ? length : end + 2;
				continue;
			}
			if ((p_text[i] == 'u' || p_text[i] == 'U') && i + 3 < length && p_text.substr(i, 4).to_lower() == "url(" && (i == 0 || !(is_ascii_alphanumeric_char(p_text[i - 1]) || p_text[i - 1] == '-' || p_text[i - 1] == '_'))) {
				int j = i + 4;
				while (j < length && (p_text[j] == ' ' || p_text[j] == '\t' || p_text[j] == '\n' || p_text[j] == '\r')) {
					j++;
				}
				String url;
				if (j < length && (p_text[j] == '"' || p_text[j] == '\'')) {
					const char32_t quote = p_text[j++];
					while (j < length && p_text[j] != quote && p_text[j] != '\n') {
						if (p_text[j] == '\\' && j + 1 < length) {
							j++;
						}
						url += p_text[j++];
					}
				} else {
					while (j < length && p_text[j] != ')' && p_text[j] != ' ' && p_text[j] != '\n') {
						url += p_text[j++];
					}
				}
				add(url, p_from_file);
				i = j;
				continue;
			}
			i++;
		}
	}
};

static bool _has_attr(const Dom &p_dom, NodeId p_node, const char *p_name, String &r_value) {
	const String *v = p_dom.get_attribute(p_node, p_name);
	if (!v) {
		return false;
	}
	r_value = *v;
	return true;
}

static void _collect(CdpSession &p_session, ResourceList &r_list, String &r_page_file) {
	CdpPage *page = p_session.get_page();
	HtmlView *view = page->get_view();
	if (!view) {
		return;
	}
	const String page_file = view->get_base_path();
	r_page_file = page_file;
	Dom &dom = view->get_dom();
	Vector<CdpSheet> sheets;
	page->get_sheets(sheets);
	for (const CdpSheet &s : sheets) {
		if (s.kind == CdpSheet::SHEET_USER_AGENT) {
			continue;
		}
		if (s.kind == CdpSheet::SHEET_FILE) {
			r_list.add(s.file, "", "Stylesheet");
		}
		r_list.add_css_urls(s.text, s.file.is_empty() ? page_file : s.file);
	}
	if (!dom.is_alive(dom.get_document())) {
		return;
	}
	static const char *const url_attributes[][2] = {
		{ "img", "src" }, { "input", "src" }, { "video", "src" }, { "video", "poster" }, { "audio", "src" }, { "source", "src" }, { "track", "src" },
		{ "script", "src" }, { "embed", "src" }, { "object", "data" }, { "iframe", "src" }, { "image", "href" }, { "use", "href" }
	};
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type != NODE_ELEMENT) {
			continue;
		}
		const String tag = String(dom.get(n).tag);
		String value;
		for (const auto &ua : url_attributes) {
			if (tag == ua[0] && _has_attr(dom, n, ua[1], value)) {
				r_list.add(value, page_file, tag == "script" ? "Script" : (tag == "audio" || tag == "video" || tag == "source" || tag == "track" ? "Media" : nullptr));
			}
		}
		if (tag == "link" && _has_attr(dom, n, "href", value)) {
			String rel;
			_has_attr(dom, n, "rel", rel);
			rel = rel.to_lower();
			if (rel.contains("icon")) {
				r_list.add(value, page_file, "Image");
			} else if (rel.contains("stylesheet")) {
				// A linked sheet is the sheets' own entry (it may be listed there already, or missing).
				r_list.add(value, page_file, "Stylesheet");
			} else if (rel.contains("preload") || rel.contains("prefetch")) {
				r_list.add(value, page_file);
			}
		}
		if (tag == "img" && _has_attr(dom, n, "srcset", value)) {
			for (const String &candidate : value.split(",", false)) {
				const String url = candidate.strip_edges().get_slicec(' ', 0);
				r_list.add(url, page_file, "Image");
			}
		}
		if (_has_attr(dom, n, "style", value)) {
			r_list.add_css_urls(value, page_file);
		}
	}
}

static Dictionary _frame(CdpSession &p_session) {
	CdpPage *page = p_session.get_page();
	Dictionary frame;
	const String id = p_session.get_server()->get_target_id();
	frame["id"] = id;
	frame["loaderId"] = id;
	frame["url"] = page->get_page_url();
	frame["domainAndRegistry"] = "";
	frame["securityOrigin"] = "file://";
	frame["mimeType"] = "text/html";
	frame["secureContextType"] = "InsecureScheme";
	frame["crossOriginIsolatedContextType"] = "NotIsolated";
	frame["gatedAPIFeatures"] = Array();
	return frame;
}

static void _get_resource_tree(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	ResourceList list(p_session.get_page()->get_view() ? &p_session.get_page()->get_view()->get_resource_gate() : nullptr);
	String page_file;
	_collect(p_session, list, page_file);
	Array resources;
	for (const CdpResource &r : list.items) {
		Dictionary d;
		d["url"] = r.url;
		d["type"] = r.type;
		d["mimeType"] = r.mime;
		if (r.size >= 0) {
			d["contentSize"] = r.size;
		}
		if (r.failed) {
			d["failed"] = true;
		}
		resources.push_back(d);
	}
	Dictionary tree;
	tree["frame"] = _frame(p_session);
	tree["resources"] = resources;
	r_response.result["frameTree"] = tree;
}

static void _get_resource_content(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const String url = cdp_get_string(p_params, "url");
	if (url.is_empty()) {
		r_response.fail_params("url is required");
		return;
	}
	CdpPage *page = p_session.get_page();
	ResourceList list(page->get_view() ? &page->get_view()->get_resource_gate() : nullptr);
	String page_file;
	_collect(p_session, list, page_file);
	String path;
	String mime;
	if (url == page->get_page_url() && !page_file.is_empty()) {
		// The document itself, as the screen has its text now.
		r_response.result["content"] = page->get_file_text(page_file);
		r_response.result["base64Encoded"] = false;
		return;
	}
	for (const CdpResource &r : list.items) {
		if (r.url == url && !r.failed) {
			path = r.path;
			mime = r.mime;
			break;
		}
	}
	if (path.is_empty()) {
		r_response.fail(CDP_ERROR_SERVER, "No resource with given URL found");
		return;
	}
	if (path.get_extension().to_lower() == "css") {
		// A style sheet is read as the screen has it: an unsaved edit is in it.
		r_response.result["content"] = page->get_file_text(path);
		r_response.result["base64Encoded"] = false;
		return;
	}
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	if (f.is_null()) {
		r_response.fail(CDP_ERROR_SERVER, "The resource could not be read");
		return;
	}
	if ((int64_t)f->get_length() > MAX_CONTENT_BYTES) {
		r_response.fail(CDP_ERROR_SERVER, "The resource is too large to send");
		return;
	}
	const Vector<uint8_t> bytes = f->get_buffer(f->get_length());
	if (_is_text_mime(mime)) {
		r_response.result["content"] = String::utf8((const char *)bytes.ptr(), bytes.size());
		r_response.result["base64Encoded"] = false;
	} else {
		r_response.result["content"] = CryptoCore::b64_encode_str(bytes.ptr(), bytes.size());
		r_response.result["base64Encoded"] = true;
	}
}

// The fonts the text directly in an element is drawn with: each character goes to the first font of its style's chain that has a glyph for it.
static void _get_platform_fonts(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!cdp_node_param(p_session, p_params, node, r_response)) {
		return;
	}
	HtmlView *view = p_session.get_page()->get_view();
	Dom &dom = view->get_dom();
	Array fonts;
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	const ComputedStyle *style = dom.get(node).type == NODE_ELEMENT ? view->get_style_result().get(dom, node) : nullptr;
	if (!ts || !style) {
		r_response.result["fonts"] = fonts;
		return;
	}
	struct Used {
		RID rid;
		int64_t glyphs = 0;
	};
	Vector<Used> used;
	int examined = 0;
	for (NodeId c = dom.get(node).first_child; c != INVALID_NODE && examined < 20000; c = dom.get(c).next_sibling) {
		if (dom.get(c).type != NODE_TEXT || dom.get(c).internal) {
			continue;
		}
		// Runs of white space are one glyph, and none at the ends of the text, as the layout shows them.
		String text = dom.get_display_text(c).strip_edges();
		bool space = false;
		for (int i = 0; i < text.length() && examined < 20000; i++) {
			const char32_t ch = text[i];
			if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') {
				if (space) {
					continue;
				}
				space = true;
			} else {
				space = false;
			}
			examined++;
			const Ref<Font> chain = FontResolver::resolve_for_char(*style, ch);
			if (chain.is_null()) {
				continue;
			}
			const TypedArray<RID> rids = chain->get_rids();
			RID found;
			for (int r = 0; r < rids.size(); r++) {
				if (ts->font_has_char(rids[r], ch)) {
					found = rids[r];
					break;
				}
			}
			if (!found.is_valid()) {
				continue;
			}
			bool added = false;
			for (Used &u : used) {
				if (u.rid == found) {
					u.glyphs++;
					added = true;
					break;
				}
			}
			if (!added) {
				Used u;
				u.rid = found;
				u.glyphs = 1;
				used.push_back(u);
			}
		}
	}
	for (const Used &u : used) {
		Dictionary f;
		const String family = ts->font_get_name(u.rid);
		const String style_name = ts->font_get_style_name(u.rid);
		f["familyName"] = family;
		f["postScriptName"] = style_name.is_empty() ? family.replace(" ", "") : family.replace(" ", "") + "-" + style_name.replace(" ", "");
		f["isCustomFont"] = FontResolver::is_face_font(u.rid);
		f["glyphCount"] = u.glyphs;
		fonts.push_back(f);
	}
	r_response.result["fonts"] = fonts;
}

void cdp_register_resources(CdpMethodTable &r_methods) {
	r_methods["Page.getResourceTree"] = _get_resource_tree;
	r_methods["Page.getResourceContent"] = _get_resource_content;
	r_methods["CSS.getPlatformFontsForNode"] = _get_platform_fonts;
}

} // namespace HtmlUI
