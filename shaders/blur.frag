#version 450
// A gaussian blur one way, 9 taps of weights from Pascal's triangle

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_col;

layout(set = 2, binding = 0) uniform sampler2D u_src;
layout(set = 3, binding = 0) uniform Blur {
	vec2 step; // a texel, along the way to blur
	vec2 pad;
} u;

void main() {
	const float w[5] = float[](70.0, 56.0, 28.0, 8.0, 1.0);
	vec3 sum = texture(u_src, v_uv).rgb * w[0];
	for (int i = 1; i < 5; ++i) {
		sum += texture(u_src, v_uv + u.step * float(i)).rgb * w[i];
		sum += texture(u_src, v_uv - u.step * float(i)).rgb * w[i];
	}
	o_col = vec4(sum / 256.0, 1.0);
}
