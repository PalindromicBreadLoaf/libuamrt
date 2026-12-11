#version 460
layout(local_size_x = 64) in;
layout(std140, binding = 1) uniform U1 { uvec4 a; };
layout(std140, binding = 9) uniform U9 { uvec4 b; };
layout(std430, binding = 0) buffer Out { uint v[]; };
void main()
{
	uint i = gl_GlobalInvocationID.x;
	v[i] = a.x + b.y + gl_NumWorkGroups.x + gl_WorkGroupSize.x;
}
