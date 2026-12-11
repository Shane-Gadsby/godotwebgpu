#include "html_document.h"

void HtmlDocument::set_source(const String &p_source) {
	if (source == p_source) {
		return;
	}
	source = p_source;
	emit_changed();
}

void HtmlDocument::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_source", "source"), &HtmlDocument::set_source);
	ClassDB::bind_method(D_METHOD("get_source"), &HtmlDocument::get_source);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "source", PROPERTY_HINT_MULTILINE_TEXT), "set_source", "get_source");
}
