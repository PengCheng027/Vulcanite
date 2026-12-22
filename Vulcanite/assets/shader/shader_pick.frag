#version 450

// GPU 拾取的片元着色器:只输出实体序号(不输出颜色)。
// 附件格式为 R32_UINT,因此 out 类型是 uint,且管线不能开启混合。

layout(location = 0) in vec2 fragUV;
layout(location = 1) flat in uint fragEntityId;

layout(location = 0) out uint outEntityId;

void main() {
    // UV 目前仅占位:当前 SpriteRendererComponent 还没有贴图。
    // 以后 Sprite 支持纹理后,在这里采样纹理做 alpha 判定:
    //   if (texture(uTexture, fragUV).a < 0.5) discard;   // 透明像素不写 ID → 穿透到下层
    outEntityId = fragEntityId;
}
