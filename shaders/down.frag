#version 450
// Shrinks a texture: the average of 4x4 bilinear taps, so nothing a few of
// the source's texels across is missed

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_col;

layout(set = 2, binding = 0) uniform sampler2D u_src;
layout(set = 3, binding = 0) uniform Down {
	vec2 texel; // a texel of the source
	vec2 spread; // texels between taps
} u;

void main() {
	vec3 sum = vec3(0.0);
	for (int y = 0; y < 4; ++y) {
		for (int x = 0; x < 4; ++x) {
			vec2 o = (vec2(x, y) - 1.5) * u.spread * u.texel;
			sum += texture(u_src, v_uv + o).rgb;
		}
	}
	o_col = vec4(sum / 16.0, 1.0);
}
