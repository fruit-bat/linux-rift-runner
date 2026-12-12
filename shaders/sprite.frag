#version 450
// A texel of the atlas tinted by the colour, or with a flash (par.x) all the
// colour, keeping the texel's shape. What glows (par.y) is also drawn into
// the glow target, to be blurred into the bloom; anything drawn over it
// without glowing hides it there too. Text with soft edges (par.w) is
// filtered, the atlas being sampled as pixels.

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_col;
layout(location = 2) in vec4 v_par;

layout(location = 0) out vec4 o_col;
layout(location = 1) out vec4 o_glow;

layout(set = 2, binding = 0) uniform sampler2D u_atlas;

void main() {
	vec4 t;
	if (v_par.w > 0.5) {
		// Between the four nearest texels
		vec2 p = v_uv * vec2(textureSize(u_atlas, 0)) - 0.5;
		ivec2 i = ivec2(floor(p));
		vec2 f = p - vec2(i);
		vec4 a = mix(texelFetch(u_atlas, i, 0), texelFetch(u_atlas, i + ivec2(1, 0), 0), f.x);
		vec4 b = mix(texelFetch(u_atlas, i + ivec2(0, 1), 0), texelFetch(u_atlas, i + ivec2(1, 1), 0), f.x);
		t = mix(a, b, f.y);
	}
	else {
		t = texture(u_atlas, v_uv);
	}
	if (t.a <= 0.0) discard;
	vec3 c = mix(t.rgb * v_col.rgb, v_col.rgb, v_par.x);
	float a = t.a * v_col.a;
	o_col = vec4(c, a);
	o_glow = vec4(c * v_par.y, a);
}
