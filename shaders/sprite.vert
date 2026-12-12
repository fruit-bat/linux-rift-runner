#version 450
// Quads in the game's pixels, to the scene, shaken unless fixed (par.z)

layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_col;
layout(location = 3) in vec4 a_par;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_col;
layout(location = 2) out vec4 v_par;

layout(set = 1, binding = 0) uniform View {
	vec2 scale;
	vec2 offset;
	vec2 shake; // in game pixels
	vec2 pad;
} view;

void main() {
	v_uv = a_uv;
	v_col = a_col;
	v_par = a_par;
	vec2 p = a_pos + view.shake * (1.0 - a_par.z);
	gl_Position = vec4(p * view.scale + view.offset, 0.0, 1.0);
}
