// The finishing of the picture. Everything here works on the 3D world only; the HUD is drawn on top afterwards.
sampler2D s0 : register(s0); sampler2D s1 : register(s1); sampler2D s2 : register(s2); sampler2D s3 : register(s3);
float4 px  : register(c0);   // 1/width, 1/height, width, height of what is being drawn
float4 wp  : register(c1);   // world lens: 1/P11, 1/P22, P33, P43
float4 gp  : register(c2);   // the same for the gun in your hands
float4 zr  : register(c3);   // depth range world, depth range gun, view distance, time
float4 sun : register(c4);   // direction to the sun as seen by the camera, strength
float4 sc  : register(c5);   // color of the sun, night (0..1)
float4 on  : register(c6);   // shade, glow, color, sharp
float4 ss  : register(c7);   // where the sun is on the screen (0..1), on screen?, free
struct V { float4 p : POSITION; float2 t : TEXCOORD0; };
V vs(float3 p : POSITION, float2 t : TEXCOORD0, uniform float4 o : register(c0)) { V v; v.p = float4(p.xy + float2(-o.x, o.y), 0, 1); v.t = t; return v; }

float lin(float r) { return r < zr.y ? gp.w / (r / zr.y - gp.z) : wp.w / (r / zr.x - wp.z); }
bool gun(float r) { return r < zr.y; }
float3 pos(float2 t, float z, bool g) { float2 k = g ? gp.xy : wp.xy; return float3((t.x * 2 - 1) * k.x * z, (1 - t.y * 2) * k.y * z, z); }
float raw(float2 t) { return tex2Dlod(s0, float4(t, 0, 0)).r; }
float noise(float2 p) { return frac(52.9829189 * frac(dot(p, float2(.06711056, .00583715)))); }

// 1: distance, half size. r = distance in meters (negative for the gun)
float4 ps_depth(float2 t : TEXCOORD0) : COLOR { float r = raw(t); float z = r >= zr.x * .99999 ? zr.z * 2 : lin(r); return gun(r) ? -z : z; }

float3 at(float2 t) { float z = tex2Dlod(s0, float4(t, 0, 0)).r; bool g = z < 0; return pos(t, abs(z), g); }
// 2: soft shade in corners (x) and small shadows away from the sun (y)
float4 ps_shade(float2 t : TEXCOORD0, float2 vp : VPOS) : COLOR
{
    float zz = tex2Dlod(s0, float4(t, 0, 0)).r; bool g = zz < 0; float z = abs(zz);
    if (z > zr.z * .6) return float4(1, 1, 1, 1);
    float3 P = pos(t, z, g), a = at(t + float2(px.x, 0)) - P, b = P - at(t - float2(px.x, 0)), c = at(t + float2(0, px.y)) - P, d = P - at(t - float2(0, px.y));
    float3 X = abs(a.z) < abs(b.z) ? a : b, Y = abs(c.z) < abs(d.z) ? c : d, N = normalize(cross(Y, X)); if (dot(N, P) > 0) N = -N;
    float R = g ? .07 : 1.1 + z * .012, n = noise(vp), an = n * 6.2831853, sum = 0; float2 k = R / z / (g ? gp.xy : wp.xy) * .5; k = min(k, .22); float2 q; float s_, c_;
    P += N * z * .0012;
    [unroll] for (int i = 0; i < 14; i++) {
        float r = (i + n) / 14; sincos(an + i * 2.3999632, s_, c_); q = float2(c_, s_) * r * k; float3 v = at(t + q) - P; float l = dot(v, v);
        sum += saturate(dot(N, v) / sqrt(l + 1e-6) - .08) * saturate(1 - l / (R * R));
    }
    float ao = saturate(1 - sum * (g ? .15 : .19)); float sh = 1;
    if (!g && z < 70 && sun.w > 0) {
        float L = .9 + z * .02; float3 S = sun.xyz * L / 9; float3 Q = P + N * (.02 + z * .002) + S * n; float hit = 0;
        [unroll] for (int j = 0; j < 9; j++) { float2 u = float2(Q.x / (wp.x * Q.z), -Q.y / (wp.y * Q.z)) * .5 + .5; float w = tex2Dlod(s0, float4(u, 0, 0)).r; float e = Q.z - w; if (w > 0 && e > .02 + z * .004 && e < .55 + z * .02) hit = max(hit, 1 - j / 10.); Q += S; }
        sh = 1 - hit * saturate(dot(N, sun.xyz) * 4) * saturate(1.4 - z / 50) ;
    }
    return float4(ao, sh, 1, 1);
}
// 3: take the grain out of it, but keep edges
float4 ps_soft(float2 t : TEXCOORD0) : COLOR
{
    float z = tex2Dlod(s0, float4(t, 0, 0)).r, w = 0; float2 s = 0;
    [unroll] for (int i = -3; i <= 3; i++) { float2 u = t + px.xy * i * ss.zw; float k = exp(-i * i * .16) * saturate(1 - abs(tex2Dlod(s0, float4(u, 0, 0)).r - z) / (abs(z) * .04 + .02)); s += tex2Dlod(s1, float4(u, 0, 0)).rg * k; w += k; }
    return float4(s / max(w, 1e-4), 1, 1);
}
// 4: light: shade, sun haze in the distance
float4 ps_light(float2 t : TEXCOORD0) : COLOR
{
    float3 c = tex2Dlod(s1, float4(t, 0, 0)).rgb; c = pow(abs(c), 2.2); float r = raw(t); bool sky = r >= zr.x * .99999; float z = sky ? zr.z : lin(r); bool g = gun(r);
    float2 a = tex2Dlod(s2, float4(t, 0, 0)).rg; float l = dot(c, float3(.3, .6, .1));
    if (!sky && on.x > 0) { float ao = lerp(1, a.x, 1 - l * .3); c *= lerp(ao, 1, c * .25); c *= lerp(float3(.44, .48, .57), 1, a.y); }
    if (sun.w > 0 && !g && on.z > 0) { float3 v = normalize(pos(t, 1, false)); float m = saturate(dot(v, sun.xyz)); float h = 1 - exp(-z / zr.z * 1.6); c += sc.rgb * sun.w * h * (pow(m, 6) * .08 + pow(m, 40) * .07) * (sky ? .45 : 1); }
    return float4(c, 1);
}
// 5: what is bright enough to glow; smaller and smaller, then back
float4 ps_bright(float2 t : TEXCOORD0) : COLOR
{
    float3 c = 0; float w = 0; float2 o[4] = { {-1,-1},{1,-1},{-1,1},{1,1} };
    [unroll] for (int i = 0; i < 4; i++) { float3 x = tex2Dlod(s0, float4(t + o[i] * px.xy * .5, 0, 0)).rgb; float k = 1 / (1 + max(x.r, max(x.g, x.b))); c += x * k; w += k; }
    c /= w; float m = max(c.r, max(c.g, c.b)); return float4(c * saturate((m - .55) / .5) * saturate(m), 1);
}
float4 ps_down(float2 t : TEXCOORD0) : COLOR { float2 h = px.xy * .5; float3 c = tex2Dlod(s0, float4(t, 0, 0)).rgb * 4; c += tex2Dlod(s0, float4(t - h, 0, 0)).rgb + tex2Dlod(s0, float4(t + h, 0, 0)).rgb + tex2Dlod(s0, float4(t + float2(h.x, -h.y), 0, 0)).rgb + tex2Dlod(s0, float4(t + float2(-h.x, h.y), 0, 0)).rgb; return float4(c / 8, 1); }
float4 ps_up(float2 t : TEXCOORD0) : COLOR
{ float2 h = px.xy; float3 c = 0; c += tex2Dlod(s0, float4(t + float2(-h.x * 2, 0), 0, 0)).rgb + tex2Dlod(s0, float4(t + float2(h.x * 2, 0), 0, 0)).rgb + tex2Dlod(s0, float4(t + float2(0, h.y * 2), 0, 0)).rgb + tex2Dlod(s0, float4(t + float2(0, -h.y * 2), 0, 0)).rgb;
  c += 2 * (tex2Dlod(s0, float4(t + float2(-h.x, h.y), 0, 0)).rgb + tex2Dlod(s0, float4(t + h, 0, 0)).rgb + tex2Dlod(s0, float4(t + float2(h.x, -h.y), 0, 0)).rgb + tex2Dlod(s0, float4(t - h, 0, 0)).rgb); return float4(c / 12 * .8 + tex2Dlod(s1, float4(t, 0, 0)).rgb, 1); }
// 6: rays of light when you look towards the sun
float4 ps_rays(float2 t : TEXCOORD0, float2 vp : VPOS) : COLOR
{
    float2 d = (ss.xy - t) / 24, u = t + d * noise(vp); float s = 0, w = 1; [unroll] for (int i = 0; i < 24; i++) { float z = tex2Dlod(s0, float4(u, 0, 0)).r; float2 e = (u - ss.xy) * float2(px.z * px.y, 1); s += (z > zr.z ? 1 : 0) * w * exp(-dot(e, e) * 7); w *= .955; u += d; }
    return float4(s / 24 * sc.rgb, 1);
}
// 7: colors like a film from that time: soft highlights, a bit of contrast, warm light and cool shadows
float3 film(float3 x) { return saturate((x * (2.51 * x + .03)) / (x * (2.43 * x + .59) + .14)); }
float4 ps_final(float2 t : TEXCOORD0, float2 vp : VPOS) : COLOR
{
    float3 c = tex2Dlod(s0, float4(t, 0, 0)).rgb; if (on.y > 0) { c += tex2Dlod(s1, float4(t, 0, 0)).rgb * .11; c += tex2Dlod(s2, float4(t, 0, 0)).rgb * sun.w * ss.z * .3; } // the game has its own glare on top of this
    if (on.z > 0) {
        float3 f = pow(film(c * .78), 1 / 2.2), o = pow(saturate(c), 1 / 2.2); float dark = smoothstep(.03, .36, dot(o, float3(.299, .587, .114))); float3 x = lerp(o, f, .78 * dark); float l = dot(x, float3(.299, .587, .114)); // what is dark stays as visible as it was
        x = lerp(l, x, .93 - sc.a * .08); x *= lerp(1, lerp(float3(.95, .99, 1.045), float3(1.02, 1.0, .97), smoothstep(.08, .72, l)), dark);
        float2 e = t - .5; x *= 1 - dot(e, e) * .34 * dark; float g = noise(vp + zr.w * 61.7) - .5; x += g * .014 * (1 - l); c = x;
    } else c = pow(saturate(c), 1 / 2.2);
    c += (noise(vp.yx + 17) - .5) / 255; return float4(c, dot(c, float3(.299, .587, .114)));
}
// 8: smooth edges (looks for edges in brightness and blends along them), then sharpen what is not an edge
float lum(float2 t) { return tex2Dlod(s0, float4(t, 0, 0)).a; }
float4 ps_edge(float2 t : TEXCOORD0) : COLOR
{
    float4 m = tex2Dlod(s0, float4(t, 0, 0)); float n = lum(t + float2(0, -px.y)), s = lum(t + float2(0, px.y)), e = lum(t + float2(px.x, 0)), w = lum(t + float2(-px.x, 0)); float hi = max(m.a, max(max(n, s), max(e, w))), lo = min(m.a, min(min(n, s), min(e, w))), r = hi - lo;
    if (r < max(.035, hi * .11)) return m;
    float nw = lum(t + float2(-px.x, -px.y)), ne = lum(t + float2(px.x, -px.y)), sw = lum(t + float2(-px.x, px.y)), se = lum(t + px.xy);
    float h = abs(nw + ne - 2 * n) + 2 * abs(w + e - 2 * m.a) + abs(sw + se - 2 * s); float v = abs(nw + sw - 2 * w) + 2 * abs(n + s - 2 * m.a) + abs(ne + se - 2 * e); // which way the edge runs
    bool hor = abs(nw + sw - 2 * w) + 2 * abs(n + s - 2 * m.a) + abs(ne + se - 2 * e) >= abs(nw + ne - 2 * n) + 2 * abs(w + e - 2 * m.a) + abs(sw + se - 2 * s);
    float a = hor ? n : w, b = hor ? s : e, ga = abs(a - m.a), gb = abs(b - m.a); float st = hor ? px.y : px.x; float side = ga >= gb ? -1 : 1, la = .5 * ((ga >= gb ? a : b) + m.a), gs = .25 * max(ga, gb);
    float2 o = hor ? float2(0, side * px.y * .5) : float2(side * px.x * .5, 0), k = hor ? float2(px.x, 0) : float2(0, px.y), p1 = t + o - k, p2 = t + o + k; float d1 = lum(p1) - la, d2 = lum(p2) - la; bool f1 = abs(d1) >= gs, f2 = abs(d2) >= gs;
    [unroll] for (int i = 0; i < 9; i++) { float q = i < 3 ? 1 : i < 6 ? 2 : 4; if (!f1) { p1 -= k * q; d1 = lum(p1) - la; f1 = abs(d1) >= gs; } if (!f2) { p2 += k * q; d2 = lum(p2) - la; f2 = abs(d2) >= gs; } }
    float x1 = hor ? t.x - p1.x : t.y - p1.y, x2 = hor ? p2.x - t.x : p2.y - t.y; bool near1 = x1 < x2; float off = -min(x1, x2) / (x1 + x2) + .5; if (((near1 ? d1 : d2) < 0) == (m.a - la < 0)) off = 0;
    float sub = saturate(abs((2 * (n + s + e + w) + nw + ne + sw + se) / 12 - m.a) / r); sub = sub * sub * (3 - 2 * sub); off = max(off, sub * sub * .6); return tex2Dlod(s0, float4(t + (hor ? float2(0, off * side * st) : float2(off * side * st, 0)), 0, 0));
}
float4 ps_sharp(float2 t : TEXCOORD0) : COLOR
{
    float3 c = tex2Dlod(s0, float4(t, 0, 0)).rgb; if (on.w <= 0) return float4(c, 1);
    float3 n = tex2Dlod(s0, float4(t + float2(0, -px.y), 0, 0)).rgb, s = tex2Dlod(s0, float4(t + float2(0, px.y), 0, 0)).rgb, e = tex2Dlod(s0, float4(t + float2(px.x, 0), 0, 0)).rgb, w = tex2Dlod(s0, float4(t + float2(-px.x, 0), 0, 0)).rgb;
    float3 lo = min(c, min(min(n, s), min(e, w))), hi = max(c, max(max(n, s), max(e, w))); float3 a = sqrt(saturate(min(lo, 1 - hi) / max(hi, 1e-4))); float k = -.125 * on.w * a.g; return float4(saturate((c + (n + s + e + w) * k) / (1 + 4 * k)), 1);
}
float4 ps_copy(float2 t : TEXCOORD0) : COLOR { return tex2Dlod(s0, float4(t, 0, 0)); }
