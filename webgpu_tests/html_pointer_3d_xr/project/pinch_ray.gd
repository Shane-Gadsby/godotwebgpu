extends Node3D
## How a hand-tracking pinch drives an HtmlPointer3D: the node aims along the hand (wrist through the middle finger's knuckle,
## which a pinch does not move) and presses its child pointer while the thumb and index tips are close. HtmlPointer3D has no
## pinch input of its own: its docs say to feed set_pressed() from the pinch, and this is that.
## "never_pinch" (set by the harness's MUTATE=pinch) leaves the press out, so the check that depends on it has to fail.

@export var hand := "right"
## Metres between the thumb and index tips: pressed below the first, released above the second.
@export var pinch_on := 0.025
@export var pinch_off := 0.045
@export var never_pinch := false

var pinched := false
var pinch_distance := -1.0
var tracked := false

@onready var pointer: HtmlPointer3D = $Pointer


func _process(_delta: float) -> void:
	var tracker := XRServer.get_tracker("/user/hand_tracker/%s" % hand) as XRHandTracker
	tracked = tracker != null and tracker.has_tracking_data
	if not tracked:
		pinched = false
		pointer.set_pressed(false)
		return
	var wrist := tracker.get_hand_joint_transform(XRHandTracker.HAND_JOINT_WRIST).origin
	var knuckle := tracker.get_hand_joint_transform(XRHandTracker.HAND_JOINT_MIDDLE_FINGER_PHALANX_PROXIMAL).origin
	var thumb := tracker.get_hand_joint_transform(XRHandTracker.HAND_JOINT_THUMB_TIP).origin
	var index := tracker.get_hand_joint_transform(XRHandTracker.HAND_JOINT_INDEX_FINGER_TIP).origin
	var up := Vector3.UP if absf((knuckle - wrist).normalized().y) < 0.95 else Vector3.BACK
	transform = Transform3D(Basis.looking_at(knuckle - wrist, up), knuckle)
	pinch_distance = thumb.distance_to(index)
	# Hysteresis: a hand does not open and close at one distance, and a noisy tip would otherwise click twice.
	if pinched and pinch_distance > pinch_off:
		pinched = false
	elif not pinched and pinch_distance < pinch_on:
		pinched = true
	pointer.set_pressed(pinched and not never_pinch)
