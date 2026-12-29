#version 450
layout(location = 0) in vec4 vColor;
layout(location = 0) out vec4 outColor0;
layout(location = 1) out vec4 outColor1;
layout(location = 2) out vec4 outColor2;
layout(location = 3) out vec4 outColor3;
layout(set = 3, binding = 0) uniform Tint { vec4 tint; };
void main() {
    vec3 t = vColor.rgb * tint.rgb;
    outColor0 = vec4(t, 1.0);
    outColor1 = vec4(t.brg, 1.0);
    outColor2 = vec4(t.gbr, 1.0);
    outColor3 = vec4(t.rrb, 1.0);
}
