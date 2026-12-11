#version 460
layout(std430, binding = 15) readonly buffer Pos { vec4 positions[]; };
layout(std140, binding = 2) uniform Xf { mat4 mvp; };
void main()
{
	gl_Position = mvp * positions[gl_VertexID];
}
