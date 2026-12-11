#version 460
layout(location = 0) flat in int i;
layout(location = 0) out vec4 o;
const vec4 lut[8] = vec4[](vec4(0.12,0.7,0.33,1), vec4(0.9,0.41,0.05,0.8), vec4(0.27,0.61,0.94,0.3), vec4(0.73,0.19,0.58,0.6), vec4(0.44,0.88,0.11,0.2), vec4(0.06,0.35,0.79,0.9), vec4(0.97,0.52,0.24,0.4), vec4(0.31,0.08,0.67,0.7));
void main()
{
	o = lut[i & 7];
}
