#version 450
// The stripes of table.frag, scaled by the uniform block of SDL slot 0.
layout(location = 0) out vec4 o;
layout(std140, set = 3, binding = 0) uniform U { vec4 tint; };
void main()
{
    const vec4 c[4] = vec4[4](vec4(1, 0, 0, 1), vec4(0, 1, 0, 1), vec4(0, 0, 1, 1), vec4(1, 1, 0, 1));
    o = c[int(gl_FragCoord.x) / 32 & 3] * tint;
}
