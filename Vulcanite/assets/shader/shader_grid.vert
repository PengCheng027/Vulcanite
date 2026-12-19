#version 450

layout(binding = 0) uniform uniformBufferObject {
    mat4 viewProject;
} ubo;

layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec3 inColor;
layout(location = 2) in vec2 inUV;    // 模式标记:网格背景 UV=0;对焦框 UV.x∈[1,2] 且携带框内局部坐标

layout(location = 0) out vec2 fragWorldPos;
layout(location = 1) out vec3 fragColor;
layout(location = 2) out vec2 fragUV;

void main() {
    fragWorldPos = inPosition;                 // 世界坐标 → 片元(用于程序化网格)
    fragColor    = inColor;                    // 背景色(来自 DrawQuad 的 color 参数)
    fragUV       = inUV;                       // 片元据此区分"网格背景"与"对焦框"
    gl_Position  = ubo.viewProject * vec4(inPosition, 0.0, 1.0);
}
