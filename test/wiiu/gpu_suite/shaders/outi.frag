#version 450
layout(location = 0) in vec4 vColor;
layout(location = 0) out ivec4 outColor;
layout(set = 3, binding = 0) uniform Tint { vec4 tint; };
void main() {
    outColor = ivec4(vColor * tint);
}
