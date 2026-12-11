#pragma once

#include "../dom/html_dom.h"

#include "core/object/ref_counted.h"
#include "core/variant/typed_array.h"

class HtmlView;
class HtmlEvent;

// A script handle to one element of an HtmlView's DOM: (view, node index, generation). The DOM has no Object per element, so
// handles are created lazily and cached per node (the same element gives the same handle while a script holds it), and
// every method checks that the element is still alive.
class HtmlElement : public RefCounted {
	GDCLASS(HtmlElement, RefCounted);

	friend class HtmlView;

	ObjectID view_id;
	HtmlUI::NodeId node = HtmlUI::INVALID_NODE;
	uint32_t generation = 0;
	uint32_t epoch = 0;

	HtmlView *_view() const; // nullptr when the view or the element is gone
	Ref<HtmlElement> _wrap(HtmlUI::NodeId p_node) const;
	String _class_string() const;
	void _set_classes(const Vector<String> &p_classes);

protected:
	static void _bind_methods();

public:
	HtmlUI::NodeId get_node() const { return node; }
	uint32_t get_generation() const { return generation; }

	bool is_valid() const;
	String get_tag_name() const;
	String get_id() const;

	String get_attribute(const String &p_name) const;
	void set_attribute(const String &p_name, const String &p_value);
	void remove_attribute(const String &p_name);
	bool has_attribute(const String &p_name) const;

	void add_class(const String &p_class);
	void remove_class(const String &p_class);
	bool toggle_class(const String &p_class, const Variant &p_force = Variant());
	bool has_class(const String &p_class) const;

	void set_text_content(const String &p_text);
	String get_text_content() const;
	void set_inner_html(const String &p_html);
	String get_inner_html() const;
	String get_outer_html() const;

	void set_style(const String &p_property, const String &p_value);
	String get_style(const String &p_property) const;
	String get_computed_style(const String &p_property) const;

	Ref<HtmlElement> get_parent() const;
	TypedArray<HtmlElement> get_children() const;
	int get_child_count() const;
	Ref<HtmlElement> get_first_child() const;
	Ref<HtmlElement> get_last_child() const;
	Ref<HtmlElement> get_next_sibling() const;
	Ref<HtmlElement> get_previous_sibling() const;
	void append_child(const Ref<HtmlElement> &p_child);
	void insert_before(const Ref<HtmlElement> &p_child, const Ref<HtmlElement> &p_reference);
	void remove();

	Ref<HtmlElement> query_selector(const String &p_selectors) const;
	TypedArray<HtmlElement> query_selector_all(const String &p_selectors) const;
	bool matches(const String &p_selector) const;
	Ref<HtmlElement> closest(const String &p_selector) const;

	void add_event_listener(const String &p_type, const Callable &p_callback, bool p_capture = false);
	void remove_event_listener(const String &p_type, const Callable &p_callback, bool p_capture = false);
	bool dispatch_event(const Ref<HtmlEvent> &p_event);

	Rect2 get_bounding_rect() const;
	void focus();
	void blur();
	void click();
	void scroll_into_view();

	~HtmlElement();
};
