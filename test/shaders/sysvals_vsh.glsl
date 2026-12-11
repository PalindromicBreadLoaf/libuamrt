#version 460
layout(location = 0) in vec4 pos;
layout(location = 0) out vec4 c;
void main()
{
	gl_Position = pos;
	c = vec4(gl_BaseVertex, gl_BaseInstance, gl_DrawID, gl_VertexID);
}
