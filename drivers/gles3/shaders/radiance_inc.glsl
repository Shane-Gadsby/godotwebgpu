// The sky radiance cubemaps and the reflection probes hold linear light with no exposure, white balance or tone curve:
// the scene shader applies those once, to the lit result. Where the device can't render to a float format they are
// 10 bits a channel, the square root of up to RADIANCE_ENCODED_RANGE (Config::radiance).

#ifdef RADIANCE_ENCODED

#define RADIANCE_ENCODED_RANGE 16.0

vec3 radiance_encode(vec3 color) {
	return sqrt(clamp(color / RADIANCE_ENCODED_RANGE, vec3(0.0), vec3(1.0)));
}

vec3 radiance_decode(vec3 stored) {
	return stored * stored * RADIANCE_ENCODED_RANGE;
}

#else

vec3 radiance_encode(vec3 color) {
	// Below the largest value of R11F_G11F_B10F, so that nothing is stored as infinity.
	return clamp(color, vec3(0.0), vec3(64000.0));
}

vec3 radiance_decode(vec3 stored) {
	return stored;
}

#endif // RADIANCE_ENCODED
