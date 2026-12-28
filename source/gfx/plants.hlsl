// Our own plants: one model, drawn many times. Everything that differs per plant comes from the second stream.
float4x4 vp : register(c0); float4 cam : register(c4); /* w = seconds */ float4 sun : register(c5); /* towards the sun; w = brightness */ float4 suncol : register(c6); float4 up : register(c7); float4 down : register(c8);
float4 fog : register(c9); /* start, 1/(end-start), density, kind */ float4 kind : register(c10); /* far, sway, ground color, size of the fading zone */ float4 wind : register(c11); /* wind; grass: how much sooner the last tufts stop, how much larger the far ones are */
struct VI { float3 p : POSITION; float4 n : NORMAL; float2 uv : TEXCOORD0; float4 c : COLOR0; float4 at : TEXCOORD1; float4 r : TEXCOORD2; float4 g : COLOR1; };
struct VO { float4 p : POSITION; float2 uv : TEXCOORD0; float4 c : TEXCOORD1; float4 e : TEXCOORD2; /* ground color, how much of it */ };
VO vsplant(VI i)
{
    VO o; float s, c; sincos(i.r.x * 6.2831853, s, c); float d = distance(cam.xz, i.at.xz), far = kind.x * (.86 + .14 * i.r.y) * (1 - wind.z * i.r.w), k = saturate((far - d) / (far * kind.w)); float big = kind.w > .28 ? 1 + wind.w * saturate((d - 40) / 90) : 1;
    float room = kind.w > .1 && kind.w < .28 && abs(cam.y - i.at.y) < 3.2 ? lerp(.22, 1, saturate((d - .35) / .95)) : 1; // a bush that you walk into makes room, so it never fills the screen
    float3 q = i.p * i.at.w * room * big * float3(.55 + .45 * k, k, .55 + .45 * k); q = float3(q.x * c - q.z * s, q.y, q.x * s + q.z * c); float3 n = i.n.xyz * 2 - 1; n = float3(n.x * c - n.z * s, n.y, n.x * s + n.z * c);
    float3 w = i.at.xyz + q; float t = cam.w, f = i.n.w * kind.y * i.at.w;
    float gust = .55 + .45 * sin(t * .55 + dot(i.at.xz, float2(.021, .034))) ; float a = sin(t * 1.55 + dot(w.xz, float2(.31, .23)) + i.r.y * 3) + .45 * sin(t * 3.7 + dot(w.xz, float2(.9, 1.3)) + i.r.y * 6.28);
    w.xz += wind.xy * f * (gust * 1.7 + a * (.35 + .65 * gust)); w.y -= f * .35 * abs(a) * gust; w.xz += float2(sin(t * 5.1 + w.y * 4 + w.x * 3), cos(t * 4.6 + w.y * 5 + w.z * 3)) * f * .10;
    float2 off = w.xz - cam.xz; float near = saturate(1 - length(off) / 1.1) * saturate(2.4 - i.at.w * 1.2) * i.n.w * (cam.y - i.at.y < 3 ? 1 : 0); w.xz += normalize(off + .001) * near * .55; w.y -= near * .3 * q.y; // plants give way when you walk through them
    o.p = mul(float4(w, 1), vp); o.uv = i.uv;
    float l = .40 + .60 * saturate(dot(n, sun.xyz) * .75 + .25); float3 li = lerp(down.xyz, up.xyz, n.y * .5 + .5) + suncol.xyz * l; float3 tint = lerp(float3(1, 1, 1), i.g.rgb * 2.1, kind.z) * (.82 + .36 * i.r.z);
    float e = length(w - cam.xyz), h = 1; if (fog.w > 2.5) h = saturate((e - fog.x) * fog.y); else if (fog.w > 1.5) h = 1 - exp(-fog.z * fog.z * e * e); else if (fog.w > .5) h = 1 - exp(-fog.z * e); else h = 0;
    o.c = float4(li * tint * i.c.rgb, h); o.e = float4(i.g.rgb * 1.12 / max(tint, .2), kind.z > .4 ? saturate(1 - i.n.w * 2.4) * .85 : saturate(1 - i.n.w * 9) * kind.z * 2); return o;
}
sampler s0 : register(s0); float4 fogcol : register(c0); float4 par : register(c1); /* cut-off */
float4 psplant(VO i) : COLOR { float4 t = tex2D(s0, i.uv); clip(t.a - par.x); return float4(lerp(lerp(t.rgb, i.e.rgb, i.e.a) * i.c.rgb, fogcol.rgb, i.c.a), 1); } // the foot of the grass takes the color of the ground, so you don't see where it starts
