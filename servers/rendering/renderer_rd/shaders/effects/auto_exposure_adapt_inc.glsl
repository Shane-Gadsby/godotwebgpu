// Auto exposure's adaptation of the metered luminance from the previous frame's value toward this frame's target,
// shared by every metering mode (luminance_reduce.glsl, luminance_reduce_raster.glsl, camera_metering.glsl; the
// Compatibility renderer has a copy in drivers/gles3/shaders/effects/auto_exposure.glsl). rate is the share of the
// remaining difference closed this frame (auto_exposure_speed times the frame's time). up_stops and down_stops are
// auto_exposure_speed_up and _down times the frame's time: at 0 or more, that direction moves by at most that many
// stops instead (up: toward a brighter scene), so it ignores how far apart the two are; below 0 it uses rate.
#define AUTO_EXPOSURE_FLOOR 2.44140625e-4 // 2^-12: a black frame's luminance, finite in log2 and quick to leave.

float auto_exposure_adapt(float prev, float target, float rate, float up_stops, float down_stops) {
	float limit = target > prev ? up_stops : down_stops;
	if (limit < 0.0) {
		return prev + (target - prev) * rate;
	}
	float from = max(prev, AUTO_EXPOSURE_FLOOR);
	float stops = log2(max(target, AUTO_EXPOSURE_FLOOR) / from);
	return from * exp2(clamp(stops, -limit, limit));
}
