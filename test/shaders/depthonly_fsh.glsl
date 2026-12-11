#version 460
layout(location = 0) in vec4 c;
void main()
{
	gl_FragDepth = c.z;
}
