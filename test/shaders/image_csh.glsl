#version 460
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 2, rgba8) uniform readonly image2D src;
layout(binding = 5, rgba8) uniform writeonly image2D dst;
layout(binding = 7, r32ui) uniform uimage2D counts;
void main()
{
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	imageStore(dst, p, imageLoad(src, p).bgra);
	imageAtomicAdd(counts, p % imageSize(counts), 1u);
}
