#version 460
layout(triangles) in;
layout(triangle_strip, max_vertices = 6) out;
layout(location = 0) in vec4 c[];
layout(location = 0) out vec4 oc;
void main()
{
	for (int k = 0; k < 2; k ++)
	{
		for (int i = 0; i < 3; i ++)
		{
			gl_Position = gl_in[i].gl_Position + vec4(k, 0, 0, 0);
			oc = c[i];
			gl_Layer = k;
			EmitVertex();
		}
		EndPrimitive();
	}
}
