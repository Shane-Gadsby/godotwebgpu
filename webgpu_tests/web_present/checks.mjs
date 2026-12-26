// The pixels both run.mjs (web) and compare.mjs (native) look at, in the 640x360 picture of ./project.
const RED = [255, 0, 0];
const GREEN = [0, 255, 0];
const BLUE = [0, 0, 255];
const YELLOW = [255, 255, 0];
const CYAN = [0, 255, 255];
const WHITE = [255, 255, 255];
const BACK = [26, 26, 26];

// The clipped yellow square (200,10 60x20) and the SCREEN_UV and FRAGCOORD strips (blue on top, cyan below) of
// _build_screen_space().
const SCREEN_SPACE = [
	[15, 15, BLUE],
	[230, 20, YELLOW],
	[230, 34, BACK],
	[430, 8, BLUE],
	[430, 28, CYAN],
	[510, 8, BLUE],
	[510, 28, CYAN],
];

export const PROBES = {
	// The near red box covers the middle, the far green one shows beside it, a small white one is above.
	direct3d: [[320, 180, RED], [270, 180, GREEN], [320, 93, WHITE], ...SCREEN_SPACE],
	direct2d: [[160, 180, RED], [480, 180, GREEN], ...SCREEN_SPACE],
};
// The same 2D scene in a viewport on part of the window (main.gd's RECT), 40 px right and 10 px down.
export const RECT = { x: 40, y: 10, width: 560, height: 320 };
PROBES.directrect = PROBES.direct2d.map(([x, y, c]) => [x + RECT.x, y + RECT.y, c]);

export function checkProbes(check, label, shot, probes) {
	for (const [x, y, want] of probes) {
		const i = (y * shot.width + x) * 4;
		const got = [shot.data[i], shot.data[i + 1], shot.data[i + 2]];
		check(got.every((v, k) => Math.abs(v - want[k]) < 40), `${label}: pixel ${x},${y} is ${got} (want ${want})`);
	}
}

// With p_region, only that part: outside it an ordinary viewport clears to black and a direct one leaves the window alone.
export function compare(check, label, a, b, region = null) {
	let differ = 0;
	for (let i = 0; i < a.width * a.height * 4; i += 4) {
		const x = (i / 4) % a.width;
		const y = Math.floor(i / 4 / a.width);
		if (region && (x < region.x || y < region.y || x >= region.x + region.width || y >= region.y + region.height)) {
			continue;
		}
		if (Math.max(...[0, 1, 2].map((k) => Math.abs(a.data[i + k] - b.data[i + k]))) > 2) {
			differ++;
		}
	}
	check(a.width === b.width && a.height === b.height && differ === 0, `${label}: ${differ} pixels differ`);
}
