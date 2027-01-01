extends "talk_base.gd"
## Template 2, speech bubbles over the speakers. Tell it where each speaker is and the bubble follows them:
##
##   var bubbles := preload("res://ui_kit/screens/talk_bubbles.gd").new()
##   add_child(bubbles)
##   bubbles.anchor_speaker("marra", $Marra/Head)          # a Node2D, a Node3D (seen through the current camera) or a Control
##   bubbles.reply_anchor = $Player/Head               # optional: the replies appear beside the player, else at the foot of the screen
##   bubbles.play(preload("res://dialogue/marra.talk"), "start", [self])
##
## A speaker with no anchor gets the bubble at the top centre. For barks (a pool, nobody waits) set `auto = true`.
## In 3D the page can also be a panel in the world: `HtmlView3D.get_view()` takes this document and `model = runner`.

## Where the bubble sits above its anchor, in pixels (a Vector2), or in the world (a Vector3) for a Node3D.
var bubble_offset: Variant = Vector2(0, -10)
## Where the replies sit when there is a `reply_anchor`, in pixels or in the world.
var reply_offset: Variant = Vector2(0, -10)
## Speaker id -> node.
var speaker_anchors := {}
## Where the replies appear: a node, or null for the foot of the screen.
var reply_anchor: Object:
	set(value):
		reply_anchor = value
		_place_replies()


func _init() -> void:
	super()
	_use_page(preload("talk_bubbles.html"))


## The node the bubble of this speaker follows.
func anchor_speaker(speaker_id: String, node: Object) -> void:
	speaker_anchors[speaker_id] = node


func _on_line(line: Dictionary) -> void:
	_place_bubble(String(line.get("speaker", "")))


func _on_choices_presented(choices: Array) -> void:
	super(choices)
	_place_replies()


func _place_bubble(speaker_id: String) -> void:
	var bubble := el("bubble")
	if bubble == null:
		return
	var target: Object = speaker_anchors.get(speaker_id)
	if target != null and is_instance_valid(target):
		bubble.remove_attribute("data-free")
		bubble.follow(target, {"offset": bubble_offset, "anchor": "bottom", "edge": "stay", "margin": 12})
	else:
		bubble.stop_following()
		bubble.set_style("translate", "")
		bubble.set_attribute("data-free", "")


func _place_replies() -> void:
	var replies := el("replies")
	if replies == null:
		return
	if reply_anchor != null and is_instance_valid(reply_anchor):
		replies.follow(reply_anchor, {"offset": reply_offset, "anchor": "bottom", "edge": "stay", "margin": 12})
	else:
		replies.stop_following()
		replies.remove_attribute("data-follow")
		replies.set_style("translate", "")
