#version 450
// Four vertical stripes from a constant array.
layout(location = 0) out vec4 o;
void main()
{
    const vec4 c[4] = vec4[4](vec4(1, 0, 0, 1), vec4(0, 1, 0, 1), vec4(0, 0, 1, 1), vec4(1, 1, 0, 1));
    o = c[int(gl_FragCoord.x) / 32 & 3];
}
