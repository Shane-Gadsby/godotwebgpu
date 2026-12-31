extends Node3D
# The main view has a material with subsurface scattering, so its opaque surfaces need separate specular. "Once" is a viewport that is drawn
# a single time, in the first frame; "Clear" has a transparent background, which turns subsurface scattering (and separate specular) off.
var frames := 0
func _ready() -> void:
	print("MAIN ready")
func _process(_d: float) -> void:
	frames += 1
	if frames == 120:
		print("MAIN done")
