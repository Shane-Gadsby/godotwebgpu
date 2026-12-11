#pragma once

#include "core/io/resource.h"

// A `.html` file as a text resource. HtmlView.document loads it and re-applies it whenever `changed` is emitted
// (the editor does that when the file is reloaded from disk).
class HtmlDocument : public Resource {
	GDCLASS(HtmlDocument, Resource);

	String source;

protected:
	static void _bind_methods();

public:
	void set_source(const String &p_source);
	String get_source() const { return source; }
};
