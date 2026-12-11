#version 460
layout(local_size_x = 32, local_size_y = 2) in;
layout(std430, binding = 3) buffer Counters { uint counter; uint data[]; };
shared uint s_sum;
void main()
{
	if (gl_LocalInvocationIndex == 0)
		s_sum = 0;
	barrier();
	atomicAdd(s_sum, gl_LocalInvocationIndex);
	barrier();
	if (gl_LocalInvocationIndex == 0)
		data[gl_WorkGroupID.x] = s_sum + atomicAdd(counter, 1) + uint(data.length());
}
