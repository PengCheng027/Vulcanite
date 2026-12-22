#version 450

layout(binding = 0) uniform uniformBufferObject {
    mat4 viewProject;
} ubo;

layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec2 inUV;
layout(location = 2) in int  inEntityId;

layout(location = 0) out vec2 fragUV;
layout(location = 1) flat out uint fragEntityId;

void main() {
    fragUV = inUV;
    fragEntityId = uint(inEntityId);
    gl_Position = ubo.viewProject * vec4(inPosition, 0.0, 1.0);
}
