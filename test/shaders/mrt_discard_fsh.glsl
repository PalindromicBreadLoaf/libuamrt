#version 460
layout(location = 0) in vec4 c;
layout(location = 0) out vec4 o0;
layout(location = 1) out vec4 o1;
layout(location = 2) out vec4 o2;
void main()
{
	if (c.a < 0.5)
		discard;
	o0 = c; o1 = c.bgra; o2 = vec4(gl_FragCoord.xy, 0, 1);
}
