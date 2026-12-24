#version 330 core
in vec2 v_texCoord;

uniform sampler2D yTexture;
uniform sampler2D uTexture;
uniform sampler2D vTexture;

out vec4 FragColor;

void main() {
    // 4 点采样（按屏幕空间导数覆盖像素足迹），缩略预览时文字更清晰、闪烁更少
    vec2 dx = dFdx(v_texCoord);
    vec2 dy = dFdy(v_texCoord);
    float ySum = texture(yTexture, v_texCoord + dx * 0.25 + dy * 0.25).r
               + texture(yTexture, v_texCoord + dx * 0.25 - dy * 0.25).r
               + texture(yTexture, v_texCoord - dx * 0.25 + dy * 0.25).r
               + texture(yTexture, v_texCoord - dx * 0.25 - dy * 0.25).r;
    float y = ySum * 0.25;
    // 轻度亮度锐化（与录制端的 Y 平面 unsharp 对应），让缩略预览里的文字边缘更清楚
    float yNeighbor = (texture(yTexture, v_texCoord + dx).r
                     + texture(yTexture, v_texCoord - dx).r
                     + texture(yTexture, v_texCoord + dy).r
                     + texture(yTexture, v_texCoord - dy).r) * 0.25;
    y = clamp(y + 0.40 * (y - yNeighbor), 16.0 / 255.0, 235.0 / 255.0);

    // 解码/色彩转换输出为有限范围（TV range）BT.601 数据：
    // Y ∈ [16, 235]，UV ∈ [16, 240]；直接按 0..1 使用会压缩对比度导致画面发暗，这里展开到全范围
    y = (y - 16.0 / 255.0) * (255.0 / 219.0);
    float u = (texture(uTexture, v_texCoord).r - 128.0 / 255.0) * (255.0 / 224.0);
    float v = (texture(vTexture, v_texCoord).r - 128.0 / 255.0) * (255.0 / 224.0);

    // BT.601 YUV -> RGB
    vec3 rgb;
    rgb.r = y + 1.402 * v;
    rgb.g = y - 0.344136 * u - 0.714136 * v;
    rgb.b = y + 1.772 * u;

    FragColor = vec4(clamp(rgb, 0.0, 1.0), 1.0);
}
