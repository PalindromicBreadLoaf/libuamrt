#version 460
layout(location = 0) in vec4 c;
layout(location = 0) out vec4 o0;
void main()
{
	o0 = c;
	gl_FragDepth = c.z * 0.5;
}
