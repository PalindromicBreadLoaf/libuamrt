#version 460
layout(binding = 4) uniform sampler2D texs[4];
layout(binding = 12) uniform sampler2DShadow shadow;
layout(location = 0) in vec2 uv;
layout(location = 1) flat in int idx;
layout(location = 0) out vec4 col;
void main()
{
	col = texture(texs[idx], uv) * texture(shadow, vec3(uv, 0.5)) + textureLod(texs[1], uv, 2.0) + texelFetch(texs[2], ivec2(uv), 0);
	col.x += float(textureSize(texs[3], 0).x);
}
