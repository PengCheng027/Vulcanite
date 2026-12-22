#version 450

// 选中高亮专用片元着色器:
//   - 内部:浅蓝 tint + 半透明 alpha → 与后面的场景混合
//   - 四边:不透明的亮金色边框 → 无论方块原本是绿/蓝/红/粉都能一眼看出被选中
// 需要配合开启 BlendMode::Alpha 的 selection 管线;顶点色 RGB 是内部 tint 色。

layout(location = 0) in vec3 fragColor;
layout(location = 1) in vec2 fragUV;       // 四边形局部 UV,范围 0..1

layout(location = 0) out vec4 outColor;

const float kSelectionAlpha = 0.40;        // 内部 tint 的透明度(0=全透明,1=完全覆盖)

void main() {
    // 到最近边的距离,换算成"屏幕像素"(用导数算,与缩放/方块大小无关)
    vec2 fw = max(fwidth(fragUV), vec2(1e-8));
    vec2 dPx = min(fragUV, 1.0 - fragUV) / fw;
    float edgePx = min(dPx.x, dPx.y);

    // 宽约 2px 的实心边框,在内侧 1.5~2.5px 之间做 1px 的抗锯齿过渡
    float border = 1.0 - smoothstep(1.5, 2.5, edgePx);

    const vec3 kBorderColor = vec3(1.0, 0.64, 0.07);   // 亮金黄(线性值,显示约 #FFD24A)

    vec3 color = mix(fragColor, kBorderColor, border);
    float alpha = mix(kSelectionAlpha, 1.0, border);

    outColor = vec4(color, alpha);
}
