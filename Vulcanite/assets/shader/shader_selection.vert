#version 450

// 选中高亮:与 shader_base.vert 相同的顶点处理(场景相机 UBO + 世界坐标顶点)
layout(binding = 0) uniform uniformBufferObject {
    mat4 viewProject;
} ubo;

layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec3 inColor;
layout(location = 2) in vec2 inUV;       // 占位:保持与 Renderer2D::Vertex 的 28 字节 stride 一致

layout(location = 0) out vec3 fragColor;
layout(location = 1) out vec2 fragUV;

void main() {
    gl_Position = ubo.viewProject * vec4(inPosition, 0.0, 1.0);
    fragColor = inColor;
    fragUV = inUV;             // 局部 UV(0..1):片元着色器用它算到最近边的距离 → 画边框
}
