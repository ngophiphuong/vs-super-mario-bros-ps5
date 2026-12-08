#version 450
// The output picture: the backdrop beside the game, the game picture scaled into its rectangle with the chosen
// filter and CRT-style effect, and the UI layer (premultiplied) on top.
layout(set = 0, binding = 0) uniform sampler2D game;   // RGBA8, linear sampler (nearest uses texelFetch)
layout(set = 0, binding = 1) uniform sampler2D ui;     // premultiplied RGBA8, 1920x1080
layout(set = 0, binding = 2) uniform sampler2D back;   // backdrop RGBA8
layout(push_constant) uniform PC {
    vec4 dst;        // game rectangle in output pixels: x, y, w, h
    vec4 src;        // the part of the game texture shown, in texels: x, y, w, h
    vec2 out_size;   // output pixels
    float strength;  // effect strength (0.6, 1.0, 1.45)
    float back_dim;  // backdrop brightness
    int filter_mode; // 0 nearest, 1 linear, 2 sharp (sharp bilinear)
    int fx;          // 0 none, 1 scanlines, 2 CRT (scanlines + aperture mask + glow), 3 CRT curved
    int ui_on;
    int back_on;
    int srgb_out;    // the swapchain is sRGB: encode before writing
} pc;
layout(location = 0) out vec4 o;

vec3 sample_game(vec2 t, vec2 ts) {
    if (pc.filter_mode == 0) return texelFetch(game, ivec2(clamp(t, vec2(0.0), ts - 1.0)), 0).rgb;
    if (pc.filter_mode == 1) return texture(game, t / ts).rgb;
    vec2 scale = max(floor(pc.dst.zw / pc.src.zw), vec2(1.0));
    vec2 tf = floor(t);
    vec2 cd = fract(t) - 0.5;
    vec2 region = 0.5 - 0.5 / scale;
    vec2 f = (cd - clamp(cd, -region, region)) * scale + 0.5;
    return texture(game, (tf + f) / ts).rgb;
}

void main() {
    vec2 fc = gl_FragCoord.xy;
    vec3 col = vec3(0.0);
    if (pc.back_on != 0) {
        ivec2 bs = textureSize(back, 0);
        ivec2 bp = ivec2(fc / pc.out_size * vec2(bs));
        col = texelFetch(back, clamp(bp, ivec2(0), bs - 1), 0).rgb * pc.back_dim;
    }
    vec2 p = (fc - pc.dst.xy) / pc.dst.zw;
    float vig = 1.0;
    if (pc.fx == 3) {
        vec2 c = p * 2.0 - 1.0;
        c *= 1.0 + vec2(c.y * c.y, c.x * c.x) * 0.045 * pc.strength;
        p = c * 0.5 + 0.5;
        vec2 e = smoothstep(vec2(0.0), vec2(0.02), p) * smoothstep(vec2(0.0), vec2(0.02), 1.0 - p);
        vig = e.x * e.y * (1.0 - 0.18 * pc.strength * dot(c, c) * 0.5);
    }
    if (p.x >= 0.0 && p.y >= 0.0 && p.x < 1.0 && p.y < 1.0) {
        vec2 ts = vec2(textureSize(game, 0));
        vec2 t = pc.src.xy + p * pc.src.zw;
        vec3 g = sample_game(t, ts);
        if (pc.fx >= 1) {
            float lines_px = pc.dst.w / pc.src.w;                   // output pixels per game line
            float d = fract(t.y) - 0.5;
            float beam = exp(-d * d * 10.0);
            float depth = clamp(0.38 * pc.strength, 0.0, 0.7) * clamp((lines_px - 1.5) / 2.0, 0.0, 1.0);
            g *= (1.0 - depth) + depth * beam * 1.35;
        }
        if (pc.fx >= 2) {
            int m = int(fc.x) % 3;
            vec3 mask = vec3(m == 0 ? 1.0 : 0.72, m == 1 ? 1.0 : 0.72, m == 2 ? 1.0 : 0.72);
            g *= mix(vec3(1.0), mask, 0.35 * pc.strength);
            g *= 1.0 + 0.18 * pc.strength;
        }
        col = clamp(g, 0.0, 1.0) * vig;
    }
    if (pc.ui_on != 0) {
        vec4 u = texture(ui, fc / pc.out_size);
        col = col * (1.0 - u.a) + u.rgb;
    }
    if (pc.srgb_out != 0) col = pow(col, vec3(2.2));
    o = vec4(col, 1.0);
}
