// Fuse the encoder's limited-range BT.709 conversion into the last pass.
// No full-size RGBA intermediate or platform RGB conversion. Each 8x8
// workgroup writes whole words, respecting the encoder's two row strides.
layout(std430, binding = 1) writeonly buffer EncoderOutput { uint words[]; } encoder;
shared vec3 yuvTile[64];

vec2 chroma(uint i) {
    return (yuvTile[i].yz + yuvTile[i + 1].yz + yuvTile[i + 8].yz + yuvTile[i + 9].yz) * 0.25;
}

void writeVideoYuv(uvec2 extent, vec3 rgb) {
    uint i = gl_LocalInvocationIndex;
    float y = dot(rgb, vec3(0.2126, 0.7152, 0.0722));
    vec2 uv = vec2(rgb.b - y, rgb.r - y) * vec2(1.0 / 1.8556, 1.0 / 1.5748);
    yuvTile[i] = vec3(y, videoMonitor.swapUV != 0u ? uv.yx : uv);
    barrier();
    uvec2 p = gl_GlobalInvocationID.xy;
    if (any(greaterThanEqual(p, extent))) return;
    uint yBase = p.y * videoMonitor.yStrideWords;
    uint cBase = videoMonitor.cOffsetWords + (p.y >> 1) * videoMonitor.cStrideWords;
#if RAWR_TONEMAP_OUTPUT_RGB10A2
    // P010: two 10-bit samples in the high bits of their 16-bit lanes.
    if ((p.x & 1u) != 0u) return;
    uvec2 luma = uvec2(round(64.0 + 876.0 * vec2(yuvTile[i].x, yuvTile[i + 1].x)));
    encoder.words[yBase + (p.x >> 1)] = (luma.x << 6) | (luma.y << 22);
    if ((p.y & 1u) == 0u) {
        uvec2 c = uvec2(round(512.0 + 896.0 * chroma(i)));
        encoder.words[cBase + (p.x >> 1)] = (c.x << 6) | (c.y << 22);
    }
#else
    if ((p.x & 3u) != 0u) return;
    vec4 luma = vec4(yuvTile[i].x, yuvTile[i + 1].x, yuvTile[i + 2].x, yuvTile[i + 3].x);
    encoder.words[yBase + (p.x >> 2)] = packUnorm4x8((16.0 + 219.0 * luma) / 255.0);
    if ((p.y & 1u) == 0u) {
        vec4 c = vec4(chroma(i), chroma(i + 2));
        encoder.words[cBase + (p.x >> 2)] = packUnorm4x8((128.0 + 224.0 * c) / 255.0);
    }
#endif
}
