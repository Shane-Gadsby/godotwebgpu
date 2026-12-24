extends RefCounted
## The pause menu's tests. Each test_* function gets a fresh game; `ui` is an HtmlUITester over the screen on top of the stack.
##
## What these show of the test API: query and assert_* find and check elements by CSS selector; click, press_action and drag
## act as the player does, on a clock the test owns (a 1.5 s hold takes no time); wait_for runs frames until something is so;
## compare_golden checks a picture. Every call returns true or false, and the reasons are in ui.get_failures().

var failures: PackedStringArray = []
var update_goldens := false
var _stack: HtmlScreenStack
var ui: HtmlUITester


func setup(game: Control, p_update_goldens: bool) -> void:
	failures = []
	update_goldens = p_update_goldens
	_stack = game.get_node("Stack")
	_use(_stack.get_top())


func teardown() -> void:
	ui = null
	_stack = null


## Points `ui` at a screen. The tester takes over that screen's clock, so a transition runs only when the test steps it.
func _use(screen: HtmlView) -> void:
	ui = HtmlUITester.create(screen)
	ui.set_print_failures(false)  # the runner prints them with the test's name
	ui.settle()  # the enter transition


func _check(ok: bool) -> bool:
	if not ok:
		failures.append_array(ui.get_failures())
		ui.clear_failures()
	return ok


func test_menu_lists_four_buttons_and_focuses_resume() -> void:
	_check(ui.assert_exists(".list .btn", 4))
	_check(ui.assert_text("h1", "Paused"))
	_check(ui.assert_focused("#resume"))
	_check(ui.assert_visible("#confirm", false))  # the dialog is closed


func test_quit_asks_before_it_does_anything() -> void:
	_check(ui.click(".danger"))
	_check(ui.assert_visible("#confirm"))
	_check(ui.assert_text("#confirm h2", "Quit to desktop?"))
	# The rest of the page is inert while the dialog is open, and the dialog has the focus.
	_check(ui.assert_focused("#confirm .btn"))
	# Escape cancels it.
	_check(ui.cancel())
	_check(ui.assert_visible("#confirm", false))
	_check(ui.assert_focused(".danger"))  # focus went back to the button that opened it


func test_holding_accept_restarts_and_letting_go_early_does_not() -> void:
	_check(ui.focus(".hold"))
	ui.press_action("ui_accept", 500)  # not long enough: 1.5 s is asked for
	_check(ui.assert_text("#note", ""))
	ui.press_action("ui_accept", 1600)
	_check(ui.assert_text("#note", "Restarted the run."))


func test_settings_opens_on_top_and_back_closes_it() -> void:
	_check(ui.click(".list .btn:nth-child(2)"))
	_check(_stack.get_depth() == 2)
	_use(_stack.get_top())
	_check(ui.assert_text("h1", "Settings"))
	_check(ui.assert_exists("input[type=checkbox]", 4))
	# A checkbox toggles with a click, and its state is the element's.
	_check(ui.assert_attribute(".row:nth-child(1) input", "checked", ""))
	_check(ui.click(".row:nth-child(1) input"))
	_check(not ui.query_selector(".row:nth-child(1) input").checked)
	_stack.pop()
	_check(_stack.get_depth() == 1)


func test_picture_pause_menu() -> void:
	# Golden pictures need a window, the project's own fonts (the theme loads Inter from res://) and a settled page.
	ui.set_update_goldens(update_goldens)
	ui.set_output_dir("res://tests/output")
	_check(ui.compare_golden("res://tests/golden/pause_menu.png", 0.003))
