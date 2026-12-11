/**************************************************************************/
/*  html_ui_resource_format.cpp                                           */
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

#include "html_ui_resource_format.h"

#include "css_style_sheet.h"
#include "html_document.h"

#include "core/io/file_access.h"

Ref<Resource> ResourceFormatLoaderHtmlUI::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	if (r_error) {
		*r_error = ERR_FILE_CANT_OPEN;
	}
	if (!FileAccess::exists(p_path)) {
		if (r_error) {
			*r_error = ERR_FILE_NOT_FOUND;
		}
		return Ref<Resource>();
	}
	const String text = FileAccess::get_file_as_string(p_path);
	Ref<Resource> result;
	if (p_path.has_extension("css")) {
		Ref<CssStyleSheet> sheet;
		sheet.instantiate();
		// No set_path_cache() here: ResourceLoader sets the path itself, and Resource::set_path() returns early when the path
		// is already that value, which left the sheet out of ResourceCache (so the editor never found it to reload it when
		// the .css changed on disk). CssStyleSheet::get_data() follows the path.
		sheet->set_source(text);
		result = sheet;
	} else {
		Ref<HtmlDocument> doc;
		doc.instantiate();
		doc->set_source(text);
		result = doc;
	}
	if (r_error) {
		*r_error = OK;
	}
	return result;
}

void ResourceFormatLoaderHtmlUI::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("html");
	p_extensions->push_back("css");
}

bool ResourceFormatLoaderHtmlUI::handles_type(const String &p_type) const {
	return p_type == "HtmlDocument" || p_type == "CssStyleSheet";
}

String ResourceFormatLoaderHtmlUI::get_resource_type(const String &p_path) const {
	if (p_path.has_extension("html")) {
		return "HtmlDocument";
	}
	if (p_path.has_extension("css")) {
		return "CssStyleSheet";
	}
	return "";
}

Error ResourceFormatSaverHtmlUI::save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags) {
	String source;
	Ref<HtmlDocument> doc = p_resource;
	Ref<CssStyleSheet> sheet = p_resource;
	if (doc.is_valid()) {
		source = doc->get_source();
	} else if (sheet.is_valid()) {
		source = sheet->get_source();
	} else {
		return ERR_INVALID_PARAMETER;
	}
	Error err;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Cannot save '%s'.", p_path));
	file->store_string(source);
	if (file->get_error() != OK && file->get_error() != ERR_FILE_EOF) {
		return ERR_CANT_CREATE;
	}
	return OK;
}

void ResourceFormatSaverHtmlUI::get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const {
	if (Object::cast_to<HtmlDocument>(*p_resource)) {
		p_extensions->push_back("html");
	} else if (Object::cast_to<CssStyleSheet>(*p_resource)) {
		p_extensions->push_back("css");
	}
}

bool ResourceFormatSaverHtmlUI::recognize(const Ref<Resource> &p_resource) const {
	return Object::cast_to<HtmlDocument>(*p_resource) || Object::cast_to<CssStyleSheet>(*p_resource);
}
