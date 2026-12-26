#version 450
// Full-screen triangle from a constant array, next to the uniform block of SDL slot 0.
layout(std140, set = 1, binding = 0) uniform U { vec4 scale; };
void main()
{
    const vec2 p[3] = vec2[3](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
    gl_Position = vec4(p[gl_VertexIndex] * scale.xy, 0.5, 1.0);
}
