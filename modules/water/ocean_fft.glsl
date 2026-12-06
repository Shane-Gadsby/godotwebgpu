#[compute]

#version 450

#VERSION_DEFINES

// The ocean's spectral simulation: Tessendorf's FFT waves. One workgroup transforms one row (MODE_ROWS) or one column
// (MODE_COLS) of one cascade in shared memory, so two dispatches make the whole inverse 2D transform.
//
// MODE_ROWS evolves the initial spectrum h0 to the current time (h(k, t) = h0(k) e^{i w t} + conj(h0(-k)) e^{-i w t}),
// derives the eight fields below from it and transforms each row. MODE_COLS transforms the columns and writes what the
// water shader reads: the displacement and the slopes, with a foam mask the Jacobian of the displacement feeds.
// LOG2N (7, 8 or 9) is the transform size, one variant each.
//
// The eight real fields are packed two to a complex transform (A = F1 + i F2 and so on), which works because every one
// of them has a Hermitian spectrum: the real part of the result is the first field and the imaginary part the second.
//   F1 height              F2 displacement x     F3 displacement z    F4 slope x (dh/dx)
//   F5 slope z (dh/dz)     F6 dDx/dx             F7 dDz/dz            F8 dDx/dz
// See webgpu_notes/TASKS.md section 2.78.

#define PI 3.14159265359

#ifndef LOG2N
#define LOG2N 8
#endif

#define N (1u << LOG2N)
#define HALF (N >> 1u)

layout(local_size_x = HALF, local_size_y = 1, local_size_z = 1) in;

layout(push_constant, std430) uniform Params {
	vec4 tile_length; // Meters per cascade tile.
	float time; // Seconds, already wrapped to the loop period.
	float choppiness;
	float foam_bias;
	float foam_gain;
	float foam_decay; // Factor the foam keeps from the last frame.
	float pad0;
	float pad1;
	float pad2;
}
params;

#ifdef MODE_ROWS
layout(set = 0, binding = 0, rgba32f) uniform restrict readonly image2DArray h0_tex; // xy: h0(k), z: angular frequency.
layout(set = 0, binding = 1, rgba32f) uniform restrict writeonly image2DArray inter_tex; // Two layers per cascade.
#else
layout(set = 0, binding = 0, rgba32f) uniform restrict readonly image2DArray inter_tex;
layout(set = 0, binding = 1, rgba16f) uniform restrict writeonly image2DArray disp_tex; // xyz: displacement.
layout(set = 0, binding = 2, rgba16f) uniform restrict image2DArray norm_tex; // xy: slope, z: foam, w: Jacobian.
#endif

shared vec2 sh[4][N];

vec2 cmul(vec2 a, vec2 b) {
	return vec2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x);
}

uint bit_reverse(uint x) {
	return bitfieldReverse(x) >> (32u - LOG2N);
}

// The in place radix 2 inverse transform of the four lines in shared memory, entered in bit reversed order.
void fft_shared(uint t) {
	for (uint s = 1u; s <= LOG2N; s++) {
		uint m = 1u << s;
		uint half_m = m >> 1u;
		uint k = t & (half_m - 1u);
		uint j = ((t >> (s - 1u)) << s) + k;
		float a = 2.0 * PI * float(k) / float(m);
		vec2 w = vec2(cos(a), sin(a));
		for (int f = 0; f < 4; f++) {
			vec2 u = sh[f][j];
			vec2 v = cmul(w, sh[f][j + half_m]);
			sh[f][j] = u + v;
			sh[f][j + half_m] = u - v;
		}
		barrier();
	}
}

void main() {
	uint t = gl_LocalInvocationID.x;
	uint line = gl_WorkGroupID.x;
	int cas = int(gl_WorkGroupID.y);

#ifdef MODE_ROWS
	float tile = params.tile_length[cas];
	int zi = int(line) < int(HALF) ? int(line) : int(line) - int(N);
	for (uint e = 0u; e < 2u; e++) {
		uint x = t + e * HALF;
		int xi = int(x) < int(HALF) ? int(x) : int(x) - int(N);
		vec4 a = imageLoad(h0_tex, ivec3(int(x), int(line), cas));
		vec4 b = imageLoad(h0_tex, ivec3(int((N - x) & (N - 1u)), int((N - line) & (N - 1u)), cas));
		float phase = -a.z * params.time; // h0(k) travels along +k.
		vec2 ph = vec2(cos(phase), sin(phase));
		vec2 h = cmul(a.xy, ph) + cmul(vec2(b.x, -b.y), vec2(ph.x, -ph.y));

		float kx = 2.0 * PI * float(xi) / tile;
		float kz = 2.0 * PI * float(zi) / tile;
		float k = max(sqrt(kx * kx + kz * kz), 1e-6);
		vec2 mih = vec2(h.y, -h.x); // -i * h
		vec2 ih = vec2(-h.y, h.x); // i * h
		vec2 f1 = h;
		vec2 f2 = mih * (kx / k);
		vec2 f3 = mih * (kz / k);
		vec2 f4 = ih * kx;
		vec2 f5 = ih * kz;
		vec2 f6 = h * (kx * kx / k);
		vec2 f7 = h * (kz * kz / k);
		vec2 f8 = h * (kx * kz / k);
		uint r = bit_reverse(x);
		sh[0][r] = f1 + vec2(-f2.y, f2.x);
		sh[1][r] = f3 + vec2(-f4.y, f4.x);
		sh[2][r] = f5 + vec2(-f6.y, f6.x);
		sh[3][r] = f7 + vec2(-f8.y, f8.x);
	}
	barrier();
	fft_shared(t);
	for (uint e = 0u; e < 2u; e++) {
		uint x = t + e * HALF;
		imageStore(inter_tex, ivec3(int(x), int(line), cas * 2), vec4(sh[0][x], sh[1][x]));
		imageStore(inter_tex, ivec3(int(x), int(line), cas * 2 + 1), vec4(sh[2][x], sh[3][x]));
	}
#else
	for (uint e = 0u; e < 2u; e++) {
		uint y = t + e * HALF;
		vec4 p0 = imageLoad(inter_tex, ivec3(int(line), int(y), cas * 2));
		vec4 p1 = imageLoad(inter_tex, ivec3(int(line), int(y), cas * 2 + 1));
		uint r = bit_reverse(y);
		sh[0][r] = p0.xy;
		sh[1][r] = p0.zw;
		sh[2][r] = p1.xy;
		sh[3][r] = p1.zw;
	}
	barrier();
	fft_shared(t);
	for (uint e = 0u; e < 2u; e++) {
		uint y = t + e * HALF;
		float height = sh[0][y].x;
		float dx = sh[0][y].y;
		float dz = sh[1][y].x;
		float slope_x = sh[1][y].y;
		float slope_z = sh[2][y].x;
		float ddx_dx = sh[2][y].y;
		float ddz_dz = sh[3][y].x;
		float ddx_dz = sh[3][y].y;
		float l = params.choppiness;
		float jac = (1.0 + l * ddx_dx) * (1.0 + l * ddz_dz) - l * l * ddx_dz * ddx_dz;
		ivec3 px = ivec3(int(line), int(y), cas);
		float foam = max(imageLoad(norm_tex, px).z * params.foam_decay, max(params.foam_bias - jac, 0.0) * params.foam_gain);
		imageStore(disp_tex, px, vec4(l * dx, height, l * dz, 0.0));
		imageStore(norm_tex, px, vec4(slope_x, slope_z, foam, jac));
	}
#endif
}
