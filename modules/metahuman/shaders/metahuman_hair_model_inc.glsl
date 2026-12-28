// The one hair model of MetaHuman hair: the ribbons, the shell (metahuman_shaders.h, HAIR_BSDF) and the strand
// pass (metahuman_strand_resolve.glsl) all take it from here, so keep it to what both GLSL and Godot's shading
// language read. SCsub turns it into metahuman_hair_model.gen.h for the importer.
//
// Written from the published papers, each named where its formula is:
//   Marschner, Jensen, Cammarano, Worley and Hanrahan, "Light Scattering from Human Hair Fibers", SIGGRAPH 2003.
//   d'Eon, Francois, Hill, Letteri and Aubry, "An Energy-Conserving Hair Reflectance Model", EGSR 2011.
//   Zinke, Yuksel, Weber and Keyser, "Dual Scattering Approximation for Fast Multiple Scattering in Hair",
//     ACM Transactions on Graphics 27(3), SIGGRAPH 2008.
//   Karis, "Physically Based Hair Shading in Unreal", SIGGRAPH 2016 course notes.

// Marschner's M_p: a normalised Gaussian of the half angle about the lobe's shift.
float hair_gaussian(float x, float width) {
	float s = x / width;
	return exp(-0.5 * s * s) / (width * sqrt(2.0 * PI));
}

// Schlick's Fresnel for an index of refraction of 1.55.
float hair_fresnel(float cosine) {
	const float f0 = 0.04652;
	float m = 1.0 - clamp(cosine, 0.0, 1.0);
	return f0 + (1.0 - f0) * m * m * m * m * m;
}

// The average share of the light one fibre sends on, forward (Zinke's a_f: TT, its Fresnel passages and its
// absorption) at the difference angle's cosine.
vec3 hair_forward_attenuation(vec3 color, float cos_d) {
	float f = hair_fresnel(cos_d);
	return min((1.0 - f) * (1.0 - f) * pow(color, vec3(0.5 / cos_d)), vec3(0.98));
}

// How many hairs towards a light are worth counting: beyond these less than a fiftieth of the light is left,
// shadowed (exp(-n)) or forward scattered (a_f^n).
float hair_count_enough(vec3 color) {
	vec3 a = hair_forward_attenuation(color, 1.0);
	return clamp(-4.0 / log(clamp(max(a.r, max(a.g, a.b)), 0.01, 0.95)), 8.0, 32.0);
}

// What one light from l adds towards v for a fibre along u (root to tip), with n hairs between the fibre and
// the light (0: nothing in the way), to be multiplied by the light's color and energy, PI included, as a
// Godot light() has them in LIGHT_COLOR. The hair's own shadow is in it. r_scale scales the first highlight,
// scatter is the artist's scale on the light scattered between fibres, light_variance widens the longitudinal
// lobes for a light with a size. direct_tt is the unshadowed light through the fibre, part of the result.
vec3 hair_scattering(vec3 u, vec3 l, vec3 v, vec3 color, float p_roughness, float r_scale, float p_scatter, float n, float light_variance, out vec3 direct_tt) {
	float sin_i = clamp(dot(u, l), -1.0, 1.0);
	float sin_r = clamp(dot(u, v), -1.0, 1.0);
	float theta_i = asin(sin_i);
	float theta_r = asin(sin_r);
	float theta_h = 0.5 * (theta_i + theta_r);
	float cos_d = max(cos(0.5 * (theta_r - theta_i)), 0.1);
	// The relative azimuth, from both directions projected on the normal plane.
	vec3 across_i = l - sin_i * u;
	vec3 across_r = v - sin_r * u;
	float cos_phi = clamp(dot(across_i, across_r) / sqrt(max(dot(across_i, across_i) * dot(across_r, across_r), 1e-6)), -1.0, 1.0);
	float cos_half_phi = sqrt(0.5 + 0.5 * cos_phi);

	// Marschner table 1: R shifts 5 to 10 degrees to the root and is 5 to 10 wide; TT shifts by minus half of
	// that and is half as wide; TRT by minus three halves and is twice as wide. Gaussians convolve by adding
	// their variances (d'Eon on M_p).
	float shift = radians(-7.5);
	float width = radians(mix(5.0, 10.0, clamp(p_roughness, 0.0, 1.0)));
	width = sqrt(width * width + light_variance);

	// R (Karis, slide 20).
	float n_r = 0.25 * cos_half_phi * hair_fresnel(sqrt(clamp(0.5 + 0.5 * dot(l, v), 0.0, 1.0))) * r_scale;

	// TT (Karis, slides 25 to 29).
	float eta_prime = 1.19 / cos_d + 0.36 * cos_d;
	float a = 1.0 / eta_prime;
	float h_tt = (1.0 + a * (0.6 - 0.8 * cos_phi)) * cos_half_phi;
	float f_tt = hair_fresnel(cos_d * sqrt(clamp(1.0 - h_tt * h_tt, 0.0, 1.0)));
	vec3 t_tt = pow(color, vec3(sqrt(clamp(1.0 - h_tt * h_tt * a * a, 0.0, 1.0)) / (2.0 * cos_d)));
	vec3 n_tt = (1.0 - f_tt) * (1.0 - f_tt) * exp(-3.65 * cos_phi - 3.98) * t_tt;

	// TRT (Karis, slide 32).
	const float h_trt = 0.8660254;
	float f_trt = hair_fresnel(cos_d * sqrt(1.0 - h_trt * h_trt));
	vec3 n_trt = (1.0 - f_trt) * (1.0 - f_trt) * f_trt * exp(17.0 * cos_phi - 16.78) * pow(color, vec3(0.8 / cos_d));

	// A fibre gives back no more than it receives. Over the whole sphere these lobes add up to about
	// 1.9 sqrt(color) (TT) and 0.25 color (TRT) on top of R's 0.12 (integrated numerically; more than 1 from a
	// color of about 0.3 up). Both are scaled by one factor for all channels, which keeps their color, and
	// which is 1 for dark hair. The 0.35 sqrt(color) is the room the term below for unshadowed hair takes.
	float brightest = max(color.r, max(color.g, color.b));
	float root = sqrt(brightest);
	float conserve = min(1.0, (0.88 - root * p_scatter) / max(1.9 * root + 0.25 * brightest, 1e-4));
	n_tt *= conserve;
	n_trt *= conserve;

	// Marschner's equations 1 and 8: the lobes over cos^2 theta_d, under the light's cos theta_i.
	float projected = cos(theta_i) / (cos_d * cos_d);
	vec3 tt = hair_gaussian(theta_h + 0.5 * shift, 0.5 * width) * n_tt * projected;
	vec3 single_lobes = (hair_gaussian(theta_h - shift, width) * n_r + hair_gaussian(theta_h + 1.5 * shift, 2.0 * width) * n_trt) * projected + tt;

	// The share of the light that reaches the fibre with no hair in the way (Lokovic and Veach, "Deep Shadow
	// Maps", 2000).
	float unshadowed = exp(-n);
	direct_tt = tt * unshadowed;
	vec3 result = single_lobes * unshadowed;

	// Zinke's global multiple scattering: what came forward through n hairs keeps a_f of each (their d_f 0.7)
	// and has spread by the width of each, longitudinally.
	vec3 forward_attenuation = hair_forward_attenuation(color, cos_d);
	vec3 through = 0.7 * pow(forward_attenuation, vec3(n));
	if (n > 0.01) {
		float spread = n * 0.25 * width * width;
		vec3 scattered = (hair_gaussian(theta_h - shift, sqrt(width * width + spread)) * n_r +
								 hair_gaussian(theta_h + 0.5 * shift, sqrt(0.25 * width * width + spread)) * n_tt +
								 hair_gaussian(theta_h + 1.5 * shift, sqrt(4.0 * width * width + spread)) * n_trt) *
				projected;
		result += (1.0 - unshadowed) * through * scattered;
	}

	// Zinke's local multiple scattering: the light the hairs behind send back, after one or three backward
	// events among any number of forward ones (A_1 and A_3, their equations for A_b). a_b is R and TRT. The
	// lobe holds twice A_b as the single lobes hold twice their share (Marschner's M_p over the half angle): a Gaussian of twice the width over the back half of the azimuth.
	float f_d = hair_fresnel(cos_d);
	vec3 backward_attenuation = vec3(f_d) + (1.0 - f_d) * (1.0 - f_d) * f_d * pow(color, vec3(1.6 / cos_d));
	vec3 forward_squared = forward_attenuation * forward_attenuation;
	vec3 rest = max(vec3(1.0) - forward_squared, vec3(0.05));
	vec3 backscatter = backward_attenuation * forward_squared / rest * (vec3(1.0) + backward_attenuation * backward_attenuation / (rest * rest));
	vec3 local = 0.7 * backscatter * hair_gaussian(theta_h, 2.0 * width) * projected * ((1.0 + cos_phi) / (2.0 * PI)) *
			(vec3(unshadowed) + (1.0 - unshadowed) * through) * (p_scatter / 0.35);

	// With less than one hair in the way there is not yet a volume to scatter in: blend from Karis's stand-in
	// (slide 39), a normal made up from the view and the fibre and a color that saturates in shadow.
	vec3 stand_in = vec3(0.0);
	if (n < 1.0) {
		vec3 normal = v - u * sin_r;
		normal *= inversesqrt(max(dot(normal, normal), 1e-8));
		float luma = max(dot(color, vec3(0.2126, 0.7152, 0.0722)), 1e-5);
		// Under the light's cos theta_i as the lobes are, the more the lighter the hair: a grazing light on light
		// hair would otherwise come back as more than arrived.
		stand_in = sqrt(color) * max(dot(normal, l) + 1.0, 0.0) / (4.0 * PI) * mix(1.0, cos(theta_i), root) *
				pow(color / luma, vec3(1.0 - clamp(unshadowed, 0.0, 0.999))) * p_scatter * unshadowed;
	}
	return result + mix(stand_in, local, clamp(n, 0.0, 1.0));
}
