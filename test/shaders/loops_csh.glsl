#version 460
layout(local_size_x = 64) in;
layout(std430, binding = 0) buffer B { float v[]; };
float scratch[64];
void main()
{
	uint i = gl_GlobalInvocationID.x;
	for (int k = 0; k < 64; k ++)
		scratch[k] = v[(i + k) % 1024];
	float acc = 0;
	for (int a = 0; a < 8; a ++)
		for (int b = 0; b < 8; b ++)
			for (int c = 0; c < 8; c ++)
				for (int d = 0; d < 8; d ++)
					if (scratch[(a*8+b+c+d) & 63] > 0.5)
						for (int e = 0; e < int(v[e]); e ++)
							acc += scratch[(a + b * c + d * e) & 63];
	v[i] = acc / float(v[i] == 0 ? 1 : int(v[i]));
}
