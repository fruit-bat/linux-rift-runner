#version 450
// The scene with its bloom added, and if wanted, the look of a CRT: darker
// between the game's rows of pixels

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_col;

layout(set = 2, binding = 0) uniform sampler2D u_scene;
layout(set = 2, binding = 1) uniform sampler2D u_near;
layout(set = 2, binding = 2) uniform sampler2D u_far;
layout(set = 2, binding = 3) uniform sampler2D u_wide;
layout(set = 3, binding = 0) uniform Composite {
	float glow; // how strong the bloom is
	float crt;  // 0 or 1
	float rows; // the game's rows of pixels
	float pad;
} u;

void main() {
	vec2 uv = v_uv;
	vec3 c = texture(u_scene, uv).rgb;
	vec3 bloom = texture(u_near, uv).rgb * 3.0 + texture(u_far, uv).rgb * 4.0 + texture(u_wide, uv).rgb * 4.0;
	c += bloom * u.glow;
	if (u.crt > 0.5) {
		float row = fract(uv.y * u.rows);
		c *= mix(1.15, 0.55, smoothstep(0.35, 0.95, row));
	}
	o_col = vec4(c, 1.0);
}
