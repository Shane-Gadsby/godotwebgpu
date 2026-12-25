/* clang-format off */
#[modes]

mode_default =

#[specializations]

#[vertex]

uniform highp samplerCube source_cube; //texunit:0

/* clang-format on */

#include "../radiance_inc.glsl"

// Reduces the sky's radiance to the nine spherical harmonic coefficients of the light a surface gathers from it, one
// coefficient a vertex, captured with transform feedback. What the scene shader evaluates for a unit normal n is
// c0 + c1 y + c2 z + c3 x + c4 xy + c5 yz + c6 (3z^2 - 1) + c7 xz + c8 (x^2 - y^2).
uniform int face_size;
uniform float source_lod;

out highp vec4 out_coefficient; //tfb:

vec3 texel_direction(int face, vec2 uv) {
	// Any layout of the six faces will do: the same direction is sampled and weighed.
	vec3 direction = vec3(uv, face < 3 ? 1.0 : -1.0);
	int axis = face % 3;
	return axis == 0 ? direction.zxy : (axis == 1 ? direction.yzx : direction.xyz);
}

void main() {
	vec3 sum = vec3(0.0);
	float weight_sum = 0.0;
	// Where the light comes from, weighed by its brightness, to tell how concentrated it is.
	vec3 light_moment = vec3(0.0);
	float light_total = 0.0;
	for (int face = 0; face < 6; face++) {
		for (int y = 0; y < face_size; y++) {
			for (int x = 0; x < face_size; x++) {
				vec2 uv = (vec2(x, y) + 0.5) * (2.0 / float(face_size)) - 1.0;
				vec3 direction = texel_direction(face, uv);
				float length_squared = 1.0 + dot(uv, uv);
				// The solid angle of the texel, to a constant factor.
				float weight = 1.0 / (length_squared * sqrt(length_squared));
				vec3 n = direction * inversesqrt(length_squared);

				// The basis function, times its normalization squared and the cosine lobe's factor over pi.
				float basis = 1.0;
				if (gl_VertexID == 1) {
					basis = 2.0 * n.y;
				} else if (gl_VertexID == 2) {
					basis = 2.0 * n.z;
				} else if (gl_VertexID == 3) {
					basis = 2.0 * n.x;
				} else if (gl_VertexID == 4) {
					basis = 3.75 * n.x * n.y;
				} else if (gl_VertexID == 5) {
					basis = 3.75 * n.y * n.z;
				} else if (gl_VertexID == 6) {
					basis = 0.3125 * (3.0 * n.z * n.z - 1.0);
				} else if (gl_VertexID == 7) {
					basis = 3.75 * n.x * n.z;
				} else if (gl_VertexID == 8) {
					basis = 0.9375 * (n.x * n.x - n.y * n.y);
				}

				vec3 radiance = radiance_decode(textureLod(source_cube, direction, source_lod).rgb);
				sum += radiance * (basis * weight);
				weight_sum += weight;
				float brightness = dot(radiance, vec3(0.2126, 0.7152, 0.0722)) * weight;
				light_moment += n * brightness;
				light_total += brightness;
			}
		}
	}
	// Nine coefficients ring below zero opposite a sun far brighter than the rest of the sky: the far side of a surface
	// would turn black along a hard edge. Such a sky's directional bands are scaled by 0.86, which keeps the lobe of a
	// single light above zero; an even or broadly lit sky (up to 0.6 concentrated) is left exact.
	float window = 1.0;
	if (gl_VertexID > 0) {
		window = mix(1.0, 0.86, smoothstep(0.6, 0.9, length(light_moment) / max(light_total, 1e-6)));
	}
	out_coefficient = vec4(sum * (window / weight_sum), 0.0);
	gl_Position = vec4(0.0);
}

/* clang-format off */
#[fragment]

/* clang-format on */

layout(location = 0) out vec4 frag_color;

void main() {
	frag_color = vec4(0.0);
}
