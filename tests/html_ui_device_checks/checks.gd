extends RefCounted
## Every hands-on check of the hand-off cards (card 2: phone touch, card 3: gamepads), in the order the cards list them.
## `widget` names the part of the page the step needs: "board" is the drag board pinned at the top, the others sit inside the check.

const CHECKS: Array[Dictionary] = [
	{
		"id": "touch.drag_handoff", "card": 2, "step": 1, "widget": "board",
		"title": "Drag onto the Godot slot",
		"do": "Turn \"emulate mouse from touch\" off at the top. Drag \"Card 1\" from the list onto the Godot button slot under the page.",
		"expect": "The ghost stays under your finger the whole way; the slot reads \"dropped: Card 1\".",
	},
	{
		"id": "touch.pinch", "card": 2, "step": 2, "widget": "pinch",
		"title": "Pinch the panel",
		"do": "Pinch on the panel.",
		"expect": "The panel scales, the browser page itself does not zoom.",
	},
	{
		"id": "touch.pull_refresh", "card": 2, "step": 3, "widget": "",
		"title": "Pull down from the top",
		"do": "Scroll this page to the top, then pull down from the top of the page.",
		"expect": "Nothing happens: no refresh and no refresh spinner (the page keeps the gesture). Nothing at all is a Pass.",
	},
	{
		"id": "touch.edge_swipes", "card": 2, "step": 4, "widget": "",
		"title": "Edge swipes",
		"do": "Swipe in from the left and right edges.",
		"expect": "Nothing happens in the page or the browser: no going back or forward (the page keeps the swipe). With gesture navigation Android's own Back may win; that is a Pass too. Nothing at all is a Pass.",
	},
	{
		"id": "touch.second_finger", "card": 2, "step": 5, "widget": "board",
		"title": "A second finger during a drag",
		"do": "Start a drag with one finger, put a second finger down elsewhere, keep dragging, drop.",
		"expect": "The drag follows the first finger and lands.",
	},
	{
		"id": "touch.palm", "card": 2, "step": 6, "widget": "board",
		"title": "Palm on the edge during a drag",
		"do": "Rest your palm on the screen edge during a drag.",
		"expect": "No stray taps or second drag.",
	},
	{
		"id": "touch.long_press_item", "card": 2, "step": 7, "widget": "hold",
		"title": "Long-press \"Hold me\"",
		"do": "Long-press \"Hold me\".",
		"expect": "No Android selection or callout; after about half a second the item lifts.",
	},
	{
		"id": "touch.long_press_text", "card": 2, "step": 8, "widget": "plain",
		"title": "Long-press the plain paragraph",
		"do": "Long-press the plain paragraph.",
		"expect": "No Android selection handles, callout or menu (the page is drawn on a canvas, and HtmlView selects page text by touch only when its option is on, which is step 10; it is off here).",
	},
	{
		"id": "touch.swipe_feel", "card": 2, "step": 9, "widget": "swipe",
		"title": "Swipes and taps",
		"do": "Swipe the carousel fast and slow; scroll the list with small moves; tap items. Rate swipe feel and tap feel 1-5 below (the page shows the measured speed and distance).",
		"expect": "Taps never start a drag, swipes neither stiff nor jumpy.",
	},
	{
		"id": "touch.text_selection", "card": 2, "step": 10, "widget": "select",
		"title": "Select text by long press (option)",
		"do": "Tap \"Text selection by touch: OFF\" so it reads ON. Long-press a word of the paragraph. Drag the round end handle over the next words, then the start handle back. Tap Select All, then Copy, and paste somewhere (the URL bar). Long-press the grey line (user-select: none), then tap away from the text.",
		"expect": "The word is selected with two handles you can grab easily and a Copy / Select All bar; the page's \"long presses\" counter goes up by one for each press (the page hears the long press first) but no context menu or click follows; the end handle scrolls the page when held near the screen edge; Copy puts the text on the clipboard and ends the selection; the grey line selects nothing; a tap elsewhere ends the selection. With the option OFF (as in step 8) none of this happens.",
	},
	{
		"id": "pad.pickup_drop", "card": 3, "step": 2, "widget": "board",
		"title": "D-pad drag between slots",
		"do": "D-pad to \"Card 1\", press A (Cross), D-pad to slot 3, press A.",
		"expect": "The ghost moves slot by slot and the card lands in slot 3.",
	},
	{
		"id": "pad.stick", "card": 3, "step": 3, "widget": "board",
		"title": "Left stick drag",
		"do": "Same with the left stick.",
		"expect": "One slot per tilt; held, it repeats at a steady speed, never skips.",
	},
	{
		"id": "pad.cancel", "card": 3, "step": 4, "widget": "board",
		"title": "Cancel with B",
		"do": "Pick up a card, press B (Circle).",
		"expect": "The drag is cancelled and the card goes back.",
	},
	{
		"id": "pad.other_pads", "card": 3, "step": 5, "widget": "board",
		"title": "Every other pad",
		"do": "Repeat the three checks above with each other pad.",
		"expect": "Same results. Say which pads you tried in the notes.",
	},
	{
		"id": "pad.steam_deck", "card": 3, "step": 6, "widget": "board",
		"title": "Steam Deck touch pad (optional)",
		"do": "Optional, Steam Deck only: drag a card with the right touch pad as the mouse.",
		"expect": "The drag works as with a mouse.",
	},
]

const CARD_TITLES := {
	2: "Card 2: Razr hands-on touch",
	3: "Card 3: Gamepads on the PC",
}
