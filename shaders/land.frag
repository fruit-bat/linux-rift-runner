#version 450
// The land (GfxLand_t), in true colour: columns 16 pixels wide, the top of
// each floor and the bottom of each ceiling straight from its left edge to
// its right. Along the surface, a bright rim with a hot edge that glows a
// little; under it rock, lit near the surface and darker deeper down, with
// soft bands of strata and a fine grain. Lit windows in the city glow.

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_col;
layout(location = 1) out vec4 o_glow;

#define COLS 80
#define SECTIONS 8

layout(set = 3, binding = 0) uniform Land {
	vec4 a; // x0, top, bottom, the scene's pixels to a game pixel
	vec4 b; // columns, the game's width, the shake's x and y
	vec4 c; // the first column in the world, the rim's depth, the frame, unused
	vec4 col[COLS];      // floor left, right, ceiling left, right
	vec4 info[COLS];     // section, windows
	vec4 pal[SECTIONS * 4]; // rim, body, dark, window for each section
} u;

float hash(vec2 p) {
	p = fract(p * vec2(443.897, 441.423));
	p += dot(p, p.yx + 19.19);
	return fract((p.x + p.y) * p.x);
}

// Smooth noise, the same every period cells along x, so that it carries on
// across the wrap of the world's x every 4096 pixels
float noise(vec2 p, float period) {
	vec2 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	float x0 = mod(i.x, period), x1 = mod(i.x + 1.0, period);
	return mix(mix(hash(vec2(x0, i.y)), hash(vec2(x1, i.y)), f.x),
		mix(hash(vec2(x0, i.y + 1.0)), hash(vec2(x1, i.y + 1.0)), f.x), f.y);
}

// Rock d pixels under the surface, at world x wx
// style: the section, for those drawn their own way (ridges, fortress)
vec3 rock(vec3 body, vec3 dark, float d, float y, float wx, float aa, bool plain, int style) {
	float t = clamp(d / 170.0, 0.0, 1.0);
	vec3 c = mix(body * 1.25, dark * 0.6, t);
	vec2 p = vec2(wx, y);
	vec3 plainc = c;
	if (!plain) {
		// Strata every 16 rows or so, as on the Pico, but bent and folded,
		// each layer its own shade, with a lit lip under each dark seam
		bool masonry = style == 4;
		if (masonry) {
			// The fortress: dressed stone blocks in courses, each its own
			// shade, lit along the top and left, shadowed under and right,
			// with dark mortar between and a little weathering
			float row = floor(y / 8.0);
			float bx = wx + mod(row, 2.0) * 8.0;
			vec2 f = vec2(mod(bx, 16.0), mod(y, 8.0));
			float hb = hash(vec2(mod(floor(bx / 16.0), 256.0), row) + 91.0);
			c *= 0.82 + 0.3 * hb;
			float lit = (1.0 - smoothstep(0.8, 2.2, f.y)) * 0.22 + (1.0 - smoothstep(0.8, 2.2, f.x)) * 0.12;
			float shade = (1.0 - smoothstep(0.8, 2.2, 8.0 - f.y)) * 0.25 + (1.0 - smoothstep(0.8, 2.2, 16.0 - f.x)) * 0.15;
			c *= 1.0 + lit - shade;
			float m = min(min(f.x, 16.0 - f.x), min(f.y, 8.0 - f.y));
			c = mix(c, dark * 0.45, 1.0 - smoothstep(0.5 - aa, 0.5 + aa, m));
			c *= 0.9 + 0.16 * noise(p / 4.0, 1024.0);
		}
		else if (style == 0) {
			// No strata: broad mottled patches instead
			c *= 0.88 + 0.24 * noise(p / 32.0, 128.0) + 0.08 * noise(p / 8.0 + 30.0, 512.0);
		}
		else {
			float yw = y + 7.0 * noise(vec2(wx / 64.0, 0.5), 64.0) + 2.5 * noise(vec2(wx / 16.0, 3.5), 256.0);
			float layer = floor(yw / 16.0), m = mod(yw, 16.0);
			c *= 0.84 + 0.3 * hash(vec2(layer, 5.0));
			float thick = 1.5 + 2.5 * noise(vec2(wx / 32.0, layer * 3.0 + 9.0), 128.0);
			float seam = smoothstep(-aa, aa, m) * (1.0 - smoothstep(thick - aa, thick + aa, m));
			float lip = smoothstep(thick - aa, thick + aa, m) * (1.0 - smoothstep(thick + 1.0 - aa, thick + 1.0 + aa, m));
			c = mix(c, dark * 0.7, seam * 0.75);
			c *= 1.0 + 0.2 * lip;
		}

		plainc = c; // before cracks and boulders, for fossils to take its colour
		// Cracks: thin dark lines that wander through the rock, here and there
		float q = noise(p / 32.0, 128.0) + 0.5 * noise(p / 16.0 + 40.0, 256.0);
		float crack = 1.0 - smoothstep(0.0, 0.03, abs(q - 0.8));
		crack *= smoothstep(0.55, 0.7, noise(p / 64.0 + 7.0, 64.0)) * smoothstep(6.0, 14.0, d);
		c *= 1.0 - (masonry ? 0.3 : 0.55) * crack;

		// Boulders set in the rock, lit from the top left
		vec2 cell = floor(p / 32.0);
		float wcx = mod(cell.x, 128.0);
		float hb = hash(vec2(wcx, cell.y) + 21.0);
		if (hb < 0.2 && d > 10.0 && !masonry) {
			vec2 at = (cell + 0.25 + 0.5 * vec2(hash(vec2(wcx, cell.y) + 3.0), hash(vec2(wcx, cell.y) + 8.0))) * 32.0;
			float r = 3.0 + 4.0 * hash(vec2(wcx, cell.y) + 13.0);
			vec2 n = (p - at) / vec2(r * 1.3, r);
			// Knobbly, not round
			float ang = atan(n.y, n.x);
			n *= 1.0 + 0.18 * sin(ang * 3.0 + hb * 60.0) + 0.1 * sin(ang * 5.0 + hb * 90.0);
			float l = dot(n, n);
			if (l < 1.3) {
				vec3 nn = vec3(n, sqrt(max(0.0, 1.0 - l)));
				float lit = max(0.0, dot(nn, normalize(vec3(-0.5, -0.7, 0.6))));
				vec3 stone = mix(body, dark, 0.2 + 1.5 * hb) * (0.7 + 0.5 * lit);
				float inside = 1.0 - smoothstep(1.0 - 2.0 * aa / r, 1.0, l);
				// A dark ring where the boulder meets the rock round it
				float ring = smoothstep(0.8, 1.0, l) * (1.0 - smoothstep(1.0, 1.3, l));
				c = mix(c * (1.0 - 0.3 * ring), stone, inside);
			}
		}
	}
	// Now and then a fossil: an ammonite, or the bones of a fish
	if (!plain && d > 22.0 && style != 4) {
		vec2 fc = floor(p / 64.0);
		float fx = mod(fc.x, 64.0);
		float hf = hash(vec2(fx, fc.y) + 51.0);
		if (hf < 0.07) {
			vec2 at = (fc + 0.3 + 0.4 * vec2(hash(vec2(fx, fc.y) + 57.0), hash(vec2(fx, fc.y) + 61.0))) * 64.0;
			float ang = hash(vec2(fx, fc.y) + 67.0) * 6.2832;
			vec2 v = p - at;
			v = mat2(cos(ang), -sin(ang), sin(ang), cos(ang)) * v;
			vec3 bone = mix(body * 1.2, vec3(0.93, 0.87, 0.74), 0.5);
			if (hf < 0.04) {
				// Ammonite, as cut through: a shell coiled as a logarithmic spiral,
				// its outer edge growing as it winds out to the opening, where it
				// steps back to the whorl inside. Dark lines between the whorls,
				// and wavy septa across each whorl between its chambers. The last
				// part of the outer whorl, where the animal lived, has none.
				const float TAU = 6.2832, K = 0.13;
				float R = 14.0 + 7.0 * hash(vec2(fx, fc.y) + 71.0);
				if (hash(vec2(fx, fc.y) + 79.0) < 0.5) v.y = -v.y;
				float r = max(length(v), 1e-3);
				float th = mod(atan(v.y, v.x), TAU);
				float sp = (th - TAU) - log(r / R) / K; // 0 on the outer edge, more inward
				float w = sp / TAU, n = floor(w), fw = fract(w);
				float e = R * exp(K * (th - TAU)) - r;   // pixels inside the outer edge
				float inside = smoothstep(-aa, aa, e);
				// The opening: a straight edge along th = 0, out from the whorl inside
				float lip = R * exp(-K * TAU);
				if (r > lip - 1.0 && r < R + 1.0) {
					float sd = (TAU - th < th) ? (TAU - th) * r : -th * r;
					if (abs(sd) < 2.0) inside = smoothstep(-aa, aa, sd) * smoothstep(-aa, aa, R - r);
				}
				float ww = r * (1.0 - exp(-K * TAU)); // a whorl's width here, in pixels
				// In the soil's own colour, a touch darker like the boulders, with dark lines
				vec3 sh = plainc * 0.94;
				sh *= mix(1.0, 0.92, clamp(w / 2.5, 0.0, 1.0));
				const float N = 9.0;
				float ph = th * N / TAU + 0.25 * sin(fw * TAU) + 0.5 * fw + n * 0.5;
				sh *= 0.94 + 0.12 * hash(vec2(n, floor(ph)) + 83.0);
				float wl = 1.0 - smoothstep(0.25, 0.25 + 2.0 * aa, min(fw, 1.0 - fw) * ww);
				if (n < 0.5 && fw < 0.5) wl = 0.0;
				float fp = fract(ph);
				float septa = 1.0 - smoothstep(0.2, 0.2 + 2.0 * aa, min(fp, 1.0 - fp) * TAU / N * r);
				if ((n < 0.5 && th > TAU * 0.7) || n > 1.5) septa = 0.0;
				if (n > 1.5) wl *= smoothstep(1.5, 3.0, ww);
				// A dark line round the outside of the shell, and across its opening
				float outer = 1.0 - smoothstep(0.35, 0.35 + 2.0 * aa, e);
				if (r > lip - 1.0 && th > TAU - 0.5) outer = max(outer, 1.0 - smoothstep(0.35, 0.35 + 2.0 * aa, (TAU - th) * r));
				sh *= 1.0 - 0.28 * max(max(wl, septa), outer);
				sh *= 1.05 - 0.25 * dot(v / R, vec2(0.6, 0.7));
				float ring = (1.0 - inside) * (1.0 - smoothstep(0.0, 2.5, -e));
				c = mix(c * (1.0 - 0.22 * ring), sh, inside);
			}
			else {
				// A fish: skull, spine, ribs and tail, pressed into the rock
				float L = 12.0 + 6.0 * hash(vec2(fx, fc.y) + 73.0);
				float m = 0.0;
				m = max(m, step(abs(v.y), 0.7) * step(abs(v.x), L));
				float rh = 5.5 * (1.0 - pow(v.x / L, 2.0));
				if (v.x > -L * 0.7 && v.x < L * 0.6) m = max(m, step(mod(v.x, 2.6), 0.8) * step(abs(v.y), rh));
				m = max(m, 1.0 - smoothstep(2.6, 3.2, length(v - vec2(L + 2.0, 0.0))));
				float tx = -L - v.x;
				m = max(m, 0.8 * step(0.0, tx) * (1.0 - smoothstep(4.5, 5.5, tx)) * (1.0 - smoothstep(tx * 0.9 - 0.5, tx * 0.9 + 0.5, abs(v.y))));
				// a darker hollow round it, as it lies in the stone
				float hollow = 1.0 - smoothstep(0.7, 1.0, length(v / vec2(L + 6.0, 7.0)));
				c *= 1.0 - 0.25 * hollow;
				c = mix(c, bone, m * 0.9);
			}
		}
	}
	// A grain at two sizes
	float grain = 0.6 * noise(p / 2.0, 2048.0) + 0.4 * noise(p / 8.0, 512.0);
	return c * (0.88 + 0.2 * grain);
}

// An icicle hanging below a ceiling: its colour and cover, below pixels down
vec4 icicle(vec3 rim, float below, float wx, float aa) {
	float ic = floor(wx / 8.0), ip = mod(wx, 8.0);
	float wc = mod(ic, 512.0);
	float ih = hash(vec2(wc, 17.0));
	float il = 3.0 + 22.0 * pow(hash(vec2(wc, 19.0)), 2.0);
	if (ih < 0.3 || below > il) return vec4(0.0);
	below = max(below, 0.0);
	float at = 2.5 + 3.0 * hash(vec2(wc, 23.0));
	float hw = (1.6 + 1.0 * ih) * (1.0 - below / il);
	float cov = 1.0 - smoothstep(hw - aa, hw + aa, abs(ip - at));
	float tb = below / il;
	vec3 col = mix(rim, vec3(1.0), 0.25 + 0.45 * tb);
	col *= 0.85 + 0.3 * (1.0 - smoothstep(0.0, hw, abs(ip - at + hw * 0.4)));
	return vec4(col, cov * mix(0.95, 0.7, tb));
}

void main() {
	vec2 g = v_uv * vec2(u.b.y, 480.0);
	if (g.y < u.a.y || g.y >= u.a.z) discard;
	g -= u.b.zw;
	float lx = g.x - u.a.x;
	int i = int(floor(lx / 16.0));
	if (i < 0 || i >= int(u.b.x)) discard;
	float f = fract(lx / 16.0);
	vec4 k = u.col[i];
	float aa = 0.5 / u.a.w;
	// Where one section's rock meets the next the seam wanders and leans, like
	// one rock laid against another, rather than a straight line down. Next to
	// buildings it stays straight.
	int s = int(u.info[i].x);
	int last = int(u.b.x) - 1;
	float off = 20.0 * (noise(vec2(g.y / 30.0, 3.0), 4096.0) - 0.5) + 6.0 * (noise(vec2(g.y / 7.0, 9.0), 4096.0) - 0.5) + (g.y - 300.0) * 0.3;
	float pos = lx + off;
	int j = clamp(int(floor(pos / 16.0)), 0, last);
	int sj = int(u.info[j].x);
	bool city = u.info[i].y > 0.5 || u.info[j].y > 0.5;
	float blend = 0.0;
	int s2 = s;
	if (!city) {
		// Blended with the other side across a pixel, so the seam is smooth
		s = sj;
		float e = fract(pos / 16.0) * 16.0;
		float edge = min(e, 16.0 - e);
		int k2 = clamp(e < 8.0 ? j - 1 : j + 1, 0, last);
		s2 = int(u.info[k2].x);
		blend = s2 != s ? 0.5 * (1.0 - smoothstep(0.0, 2.0 * aa, edge)) : 0.0;
	}
	vec3 rim = mix(u.pal[s * 4].rgb, u.pal[s2 * 4].rgb, blend);
	vec3 body = mix(u.pal[s * 4 + 1].rgb, u.pal[s2 * 4 + 1].rgb, blend);
	vec3 dark = mix(u.pal[s * 4 + 2].rgb, u.pal[s2 * 4 + 2].rgb, blend);
	vec3 win = u.pal[int(u.info[i].x) * 4 + 3].rgb;
	float rd = u.c.y;
	float wx = mod(u.c.x, 256.0) * 16.0 + lx;

	// How far into the floor and the ceiling, along the surface's normal
	float fy = mix(k.x, k.y, f), cy = mix(k.z, k.w, f);
	if (s == 4) {
		// Battlements along the fortress's flat tops, and under its flat
		// ceilings: notches cut a little way in, so nothing stands out
		// past where the ship would hit
		float px = mod(wx, 16.0);
		float notch = smoothstep(5.0 - aa, 5.0 + aa, px) * (1.0 - smoothstep(11.0 - aa, 11.0 + aa, px));
		if (k.x == k.y) fy += 5.0 * notch;
		if (k.z == k.w) cy -= 5.0 * notch;
	}
	float fs = (k.y - k.x) / 16.0, cs = (k.w - k.z) / 16.0;
	float df = (g.y - fy) / sqrt(1.0 + fs * fs);
	float dc = (cy - g.y) / sqrt(1.0 + cs * cs);
	float d = max(df, dc);
	// Icicles hanging from the caverns' ceilings, into the open
	vec4 ice = vec4(0.0);
	if (s == 1 && dc >= df && d < aa) ice = icicle(rim, g.y - cy, wx, aa);
	if (d < -aa) {
		if (ice.a <= 0.0) discard;
		o_col = ice;
		o_glow = vec4(ice.rgb * 0.3, ice.a);
		return;
	}
	bool floor_ = df >= dc;
	float depth = floor_ ? g.y - fy : cy - g.y; // straight down, as the Pico's rim

	vec3 c;
	float glow = 0.0;
	bool windows = floor_ && u.info[i].y > 0.5 && k.x == k.y;
	// The rock under the rim
	vec3 r = rock(body, dark, max(depth - rd, 0.0), g.y, wx, aa, windows, s);
	// Near the surface, lit where the floor climbs towards the light on
	// the left and shaded where it falls away
	// (the slope blended with the next column's, so there are no seams)
	if (floor_) {
		int n = int(u.b.x) - 1;
		int j = f < 0.5 ? max(i - 1, 0) : min(i + 1, n);
		vec4 kj = u.col[j];
		float sj = (kj.y - kj.x) / 16.0;
		float sl = mix(fs, sj, abs(f - 0.5));
		r *= 1.0 - 0.25 * clamp(sl, -1.0, 1.0) * (1.0 - smoothstep(0.0, 60.0, depth - rd));
	}

	// The rim (grass, on the first section): its foot ragged, in tufts that
	// hang into the rock, and fading into it over a few pixels. Roofs in the
	// city stay straight.
	float foot = rd;
	if (!windows && s != 4) foot = rd * (0.55 + 0.5 * noise(vec2(wx / 4.0, 1.5), 1024.0) + 0.45 * pow(noise(vec2(wx / 1.5, 4.5), 4096.0), 3.0) * 2.0);
	if (s == 1) {
		// In the caverns the rim hangs into the rock as long icicles
		float ic = floor(wx / 4.0), ip = mod(wx, 4.0);
		float ih = hash(vec2(mod(ic, 1024.0), floor_ ? 2.0 : 3.0));
		float il = rd * (0.4 + 2.6 * ih * ih);
		float tri = 1.0 - abs(ip - 2.0) / 2.0;
		foot = max(foot * 0.7, rd * 0.5 + il * tri);
	}
	float soft = windows ? aa : 1.5;
	float t = smoothstep(foot - soft, foot + soft, depth);
	float e = clamp(depth / max(foot, 1.0), 0.0, 1.0);
	// Hot along the very top, then its own colour, with blades in it
	vec3 rc = mix(mix(rim, vec3(1.0), 0.4), rim, smoothstep(0.0, 0.6, e));
	if (!windows && s != 4) rc *= 0.82 + 0.3 * noise(vec2(wx / 1.2, depth / 5.0), 4096.0);
	rc *= mix(1.0, 0.75, e);
	c = mix(rc, r, t);
	glow = 0.35 * (1.0 - e) * (1.0 - t);

	if (windows && depth >= rd) {
		// Rows of windows down a building, lit or not as on the Pico
		float wy = g.y - fy - rd - 6.0;
		float px = f * 16.0;
		if (wy >= 0.0 && mod(wy, 16.0) < 6.0 && px >= 4.0 && px < 12.0) {
			uint cc = uint(u.c.x) + uint(i);
			uint h = cc * 7u + uint(floor(wy / 16.0)) * 13u;
			bool lit = ((h * 2654435761u) >> 29) < 6u;
			// Lit warmer in the middle of the pane
			float mid = 1.0 - 0.35 * length(vec2(px - 8.0, mod(wy, 16.0) - 3.0) / vec2(4.0, 3.0));
			c = lit ? win * (0.85 + 0.3 * mid) : dark * 0.7;
			glow = lit ? 0.5 : 0.0;
		}
	}
	if (s == 4 && !windows) {
		// Arrow slits, here and there, lit from inside: each in the middle of
		// a column, so a wall's edge never cuts one, and clear of the top
		vec2 sc = floor(vec2(wx, g.y) / vec2(32.0, 36.0));
		float hs = hash(vec2(mod(sc.x, 128.0), sc.y) + 101.0);
		float mid = sc.y * 36.0 + 18.0;
		float clear = floor_ ? (mid - 9.0) - fy : cy - (mid + 9.0);
		if (hs < 0.3 && clear > rd + 3.0) {
			vec2 sp = vec2(mod(wx, 32.0) - 8.0, g.y - mid);
			// A tall narrow slot with a rounded top
			vec2 q = vec2(abs(sp.x), sp.y + 5.5);
			float sd = q.y < 0.0 ? length(q) - 1.9 : max(q.x - 1.9, q.y - 12.5);
			float in_ = 1.0 - smoothstep(-aa, aa, sd);
			float edge = 1.0 - smoothstep(0.0, 1.5, sd);
			vec3 light = mix(rim, vec3(1.0), 0.45) * (0.88 + 0.12 * sin(u.c.z * 0.05 + hs * 40.0));
			light *= 0.85 + 0.15 * smoothstep(-6.0, 6.0, sp.y);
			c = mix(c * (1.0 - 0.45 * edge), light, in_);
			glow = max(glow, 0.8 * in_);
		}
	}
	float a = smoothstep(-aa, aa, d);
	// Where the ceiling's edge fades out, the icicles carry on under it
	if (ice.a > 0.0) {
		float ia = ice.a * (1.0 - a);
		float oa = a + ia;
		c = (c * a + ice.rgb * ia) / oa;
		glow = (glow * a + 0.3 * ia) / oa;
		a = oa;
	}
	o_col = vec4(c, a);
	o_glow = vec4(c * glow, a);
}
