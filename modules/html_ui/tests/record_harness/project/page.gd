class_name RecordPage
extends RefCounted

# The behaviour of ui.html, wired by script: Open shows the dialog, OK writes a greeting and hides it. The game and the replay in the
# editor plugin both call wire(), so the recorded script is replayed against the same page the game runs.

static func wire(view: HtmlView) -> void:
	var open = view.query_selector("#open")
	if open:
		open.add_event_listener("click", func(_e): view.get_element_by_id("dlg").set_style("display", "block"))
	# A test may change the page (rename the field, drop the data-test): the handler copes with what is left.
	var ok = view.query_selector("[data-test=ok]")
	if ok:
		ok.add_event_listener("click", func(_e):
			var field = view.get_element_by_id("nm")
			view.get_element_by_id("out").text_content = "Hello " + (str(field.value) if field else "?")
			view.get_element_by_id("dlg").set_style("display", "none"))
