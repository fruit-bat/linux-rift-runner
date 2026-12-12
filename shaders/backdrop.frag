#version 450
// What is behind everything (GfxBackdrop_t): three layers of stars, and in
// front of them three layers of hills in the section's colour, each further
// layer slower, smaller and darker. Worked out for every pixel of the scene,
// so it is as sharp as the screen and scrolls smoothly.

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_col;
layout(location = 1) out vec4 o_glow;

layout(set = 3, binding = 0) uniform Backdrop {
	vec4 a;    // scroll, top, bottom, the scene's pixels to a game pixel
	vec4 b;    // the game's width, the frame, hills (0 or 1), the shake's x
	vec4 hill; // the nearest hills' colour, and the shake's y
	vec4 span; // the hills only between x from and to, unused, unused
} u;

float hash(vec2 p) {
	p = fract(p * vec2(443.897, 441.423));
	p += dot(p, p.yx + 19.19);
	return fract((p.x + p.y) * p.x);
}

float hash1(float x) {
	return hash(vec2(x, x * 0.37 + 11.0));
}

// A layer of stars, cell pixels apart on average, of which density have one
float stars(vec2 g, float speed, float cell, float density, float radius, float seed, float aa) {
	vec2 p = vec2(g.x + u.a.x * speed, g.y);
	vec2 c = floor(p / cell);
	float h = hash(c + seed);
	if (h > density) return 0.0;
	vec2 at = (c + 0.2 + 0.6 * vec2(hash(c + seed + 7.1), hash(c + seed + 3.3))) * cell;
	float d = length(p - at);
	float twinkle = 0.7 + 0.3 * sin(u.b.y * (0.03 + h * 0.12) + h * 40.0);
	return twinkle * (1.0 - smoothstep(radius - aa, radius + aa, d));
}

// Jagged hills: peaks every w pixels or so, with smaller ones between
float ridge(float x, float w, float seed) {
	float i = floor(x / w), f = fract(x / w);
	return mix(hash1(i + seed), hash1(i + 1.0 + seed), f);
}

float smooth1(float x, float seed) {
	float i = floor(x), f = fract(x);
	return mix(hash1(i + seed), hash1(i + 1.0 + seed), f * f * (3.0 - 2.0 * f));
}

// The broad shape of the hills, which the light falls on
float shape(float x, float w, float seed) {
	return 0.62 * ridge(x, w, seed) + 0.3 * ridge(x, w * 0.37, seed + 13.0);
}

// The shape, with crags on it, each smaller and finer
float height(float x, float w, float seed) {
	float h = shape(x, w, seed), a = 0.08, s = w * 0.15;
	for (int o = 0; o < 2; ++o) {
		h += a * (ridge(x, s, seed + 20.0 + float(o) * 7.0) - 0.5);
		a *= 0.5;
		s *= 0.5;
	}
	return h;
}

void main() {
	vec2 g = v_uv * vec2(u.b.x, 480.0);
	float top = u.a.y, bottom = u.a.z;
	if (g.y < top || g.y >= bottom) discard;
	// Shaken with everything else
	g -= vec2(u.b.w, u.hill.w);
	// A pixel of the scene, in game pixels, for smooth edges
	float aa = 0.5 / u.a.w;
	vec3 c = vec3(0.0);
	vec3 hc = u.hill.rgb;
	// Faded in over a few columns at the join with a section without hills
	float span = smoothstep(u.span.x - 40.0, u.span.x + 8.0, g.x) * (1.0 - smoothstep(u.span.y - 8.0, u.span.y + 40.0, g.x));
	bool hills = u.b.z > 0.5 && span > 0.0;

	// A glow along the horizon, in the hills' colour
	if (hills) c += span * hc * 0.18 * smoothstep(bottom - 260.0, bottom, g.y);

	c += vec3(0.35, 0.4, 0.8) * stars(g, 0.05, 11.0, 0.22, 0.45, 1.0, aa);
	c += vec3(0.7, 0.72, 0.9) * stars(g, 0.12, 21.0, 0.28, 0.7, 2.0, aa);
	c += vec3(1.0) * stars(g, 0.28, 37.0, 0.32, 1.0, 3.0, aa);

	if (hills) {
		// From the furthest: how fast, how wide the peaks, how high, how dark
		const vec4 layer[3] = vec4[](
			vec4(0.16, 96.0, 150.0, 0.32),
			vec4(0.30, 66.0, 115.0, 0.58),
			vec4(0.50, 46.0, 90.0, 1.0)
		);
		for (int i = 0; i < 3; ++i) {
			float x = g.x + u.a.x * layer[i].x;
			float hn = height(x, layer[i].y, float(i) * 31.0);
			float h = 12.0 + hn * layer[i].z;
			float edge = bottom - h;
			float inside = smoothstep(edge - aa, edge + aa, g.y);
			if (inside <= 0.0) continue;
			float seed = float(i) * 31.0, w = layer[i].y, amp = layer[i].z;
			float dd = g.y - edge;
			// Lit along the top, darker further down
			float depth = clamp(dd / 140.0, 0.0, 1.0);
			vec3 col = hc * layer[i].w * mix(1.0, 0.5, depth);
			// Faces: lit where the hill climbs to the right (the light is on the
			// left), in shadow where it falls. Spurs wander down from the peaks.
			float sx = x + (smooth1(dd / 14.0 + x / 37.0, seed + 5.0) - 0.5) * dd * 0.9;
			float slope = (shape(sx + 1.5, w, seed) - shape(sx - 1.5, w, seed)) * amp / 3.0;
			float face = clamp(slope * 1.6, -1.0, 1.0) * mix(1.0, 0.35, depth);
			col *= 1.0 + 0.28 * face;
			// Gullies running down the faces
			float gully = smooth1(x / 2.3, seed + 9.0) * smooth1(x / 7.0 + dd / 60.0, seed + 17.0);
			col *= 1.0 - 0.22 * gully * (1.0 - depth);
			// Snow on the tallest peaks, ragged along its foot
			float cap = max(0.0, hn - 0.66) * amp * (0.5 + 0.9 * smooth1(x / 3.0, seed + 23.0));
			float snow = (1.0 - smoothstep(cap - 1.0, cap + 1.0, dd)) * smoothstep(0.0, 1.5, cap);
			vec3 white = mix(hc, vec3(1.0), 0.6) * mix(0.55, 1.0, layer[i].w) * (1.0 + 0.2 * face);
			col = mix(col, white, snow * 0.75);
			col *= 1.0 + 0.5 * (1.0 - smoothstep(0.0, 2.0, dd)) * layer[i].w;
			// The further hills fade into the glow of the horizon at their feet
			float haze = (2.0 - float(i)) * 0.18 * smoothstep(bottom - 120.0, bottom, g.y);
			col = mix(col, hc * 0.3, haze);
			c = mix(c, col, inside * span);
		}
	}
	o_col = vec4(c, 1.0);
	o_glow = vec4(0.0, 0.0, 0.0, 1.0);
}
