#version 450

layout(location = 0) in vec2 fragWorldPos;
layout(location = 1) in vec3 fragColor;
layout(location = 2) in vec2 fragUV;

layout(location = 0) out vec4 outColor;

// 目标:一格在屏幕上约 40 像素(再量化到 1/2/5 × 10^n 的整齐档位)
const float kTargetCellPixel = 40.0;

// 返回到最近网格线的覆盖率(0..1);widthPixel 是线宽(像素)
float GridLine(vec2 worldPos, float step, float widthPixel) {
    vec2 coord = worldPos / step;
    vec2 deriv = fwidth(coord);
    vec2 grid  = abs(fract(coord - 0.5) - 0.5) / deriv;   // 到最近网格线的"像素距离"
    float dist = min(grid.x, grid.y);
    return 1.0 - clamp(dist / widthPixel, 0.0, 1.0);
}

// ===== 老式相机对焦框 =====
// 矩形遮罩:p 在 center±halfSize 内为 1,边缘用 feather 抗锯齿
float BoxMask(vec2 p, vec2 center, vec2 halfSize, vec2 feather) {
    vec2 d = abs(p - center) - halfSize;
    vec2 m = smoothstep(-feather, feather, d);
    return 1.0 - max(m.x, m.y);
}

// FocusFrame:p ∈ [-1,1] 为对焦框内的局部坐标(图形上下左右对称)
float FocusFrame(vec2 p, vec2 feather) {
    vec2 q = abs(p);                       // 利用对称性:只构造右上角,四个角自动都有

    const float kHalf = 0.86;              // 括号外沿
    const float kArm  = 0.42;              // 括号臂长
    const float kT    = 0.055;             // 线宽(框 120px 时约 2~3px)

    // 右上角 L 形括号:横臂 + 竖臂
    float hArm = BoxMask(q, vec2(kHalf - kArm * 0.5, kHalf), vec2(kArm * 0.5, kT), feather);
    float vArm = BoxMask(q, vec2(kHalf, kHalf - kArm * 0.5), vec2(kT, kArm * 0.5), feather);

    // 中心十字
    float crossH = BoxMask(p, vec2(0.0, 0.0), vec2(0.20, kT * 0.8), feather);
    float crossV = BoxMask(p, vec2(0.0, 0.0), vec2(kT * 0.8, 0.20), feather);

    // 中心小圆点
    float fw = max(feather.x, feather.y);
    float dotM = 1.0 - smoothstep(0.06 - fw, 0.06 + fw, length(p));

    return max(max(hArm, vArm), max(max(crossH, crossV), dotM));
}

void main() {
    // ===== 对焦框模式:fragUV.x ∈ [1, 2] =====
    // 由 DrawQuadTexture(uv0=(1,0), uv1=(2,1)) 标记;网格背景用普通 DrawQuad,UV 为 0。
    // 注意:阈值不能取 1.0 —— 对焦框最左边一列的 UV.x 正好是 1.0,插值的浮点误差会让它
    // 偶发落进网格分支(该 Quad 的顶点色是白色 → 左边缘出现一条亮竖线)。
    // 取 0.5 作阈值,离 0(网格)和 1(对焦框)都留有余量。
    if (fragUV.x > 0.5) {
        vec2 p = vec2((fragUV.x - 1.0) * 2.0 - 1.0,   // 框内 [-1,1](左 → 右)
                      fragUV.y * 2.0 - 1.0);          // (上 → 下)
        vec2 feather = fwidth(p) * 0.75;              // 抗锯齿宽度约 0.75px
        float m = FocusFrame(p, feather);

        const vec3 kFrameColor = vec3(0.78, 0.76, 0.66);   // 暖白(线性值)
        outColor = vec4(kFrameColor, m * 0.9);             // alpha 叠加在场景之上
        return;
    }

    // ===== 网格背景模式 =====
    // 每像素对应的世界单位(屏幕空间导数,与缩放级别无关)
    float worldPerPixel = max(fwidth(fragWorldPos.x), fwidth(fragWorldPos.y));
    worldPerPixel = max(worldPerPixel, 1e-8);

    // 自适应网格间距:让一格保持约 kTargetCellPixel 像素。
    // 缩放时 rawStep 连续变化,再量化到 1/2/5 × 10^n 的档位,
    // 于是格子总在约 16~40 像素之间,不会太密也不会太稀。
    float rawStep  = worldPerPixel * kTargetCellPixel;
    float exponent = floor(log(rawStep) / log(10.0));
    float base     = pow(10.0, exponent);
    float norm     = rawStep / base;                    // ∈ [1, 10)
    float step     = norm < 2.0 ? base : (norm < 5.0 ? base * 2.0 : base * 5.0);

    // 颜色按线性空间给(渲染目标是 sRGB 附件,shader 不做 gamma,硬件会编码)
    const vec3 kMinorColor = vec3(0.032, 0.035, 0.042);   // 次网格
    const vec3 kMajorColor = vec3(0.052, 0.056, 0.068);   // 主网格

    float minor = GridLine(fragWorldPos, step, 1.0);
    float major = GridLine(fragWorldPos, step * 5.0, 1.5);

    vec3 color = mix(fragColor, kMinorColor, minor);
    color = mix(color, kMajorColor, major);

    outColor = vec4(color, 1.0);
}
