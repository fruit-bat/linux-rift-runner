#version 450
// The scene, to the window

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_col;

layout(set = 2, binding = 0) uniform sampler2D u_scene;

void main() {
	o_col = vec4(texture(u_scene, v_uv).rgb, 1.0);
}
