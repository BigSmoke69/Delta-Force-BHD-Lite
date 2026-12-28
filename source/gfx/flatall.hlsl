// flat pictures (screen coordinates) drawn into a target that is larger than the game thinks
float4 k : register(c250); float4 pick : register(c251);
struct O { float4 p : POSITION; float4 d : COLOR0; float4 s : COLOR1; float2 a : TEXCOORD0; float2 b : TEXCOORD1; float2 c : TEXCOORD2; float f : FOG; };
O vf0(
float4 p : POSITION
)
{
    O o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w;
    o.d = 1;
    o.s = 0; o.f = 1;
    float2 u = 0, v = 0;
    o.a = lerp(u, v, pick.x); o.b = lerp(u, v, pick.y); o.c = lerp(u, v, pick.z); return o;
}

O vf1(
float4 p : POSITION
 , float2 u : TEXCOORD0
)
{
    O o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w;
    o.d = 1;
    o.s = 0; o.f = 1;
    float2 v = u;
    o.a = lerp(u, v, pick.x); o.b = lerp(u, v, pick.y); o.c = lerp(u, v, pick.z); return o;
}

O vf2(
float4 p : POSITION
 , float2 u : TEXCOORD0
 , float2 v : TEXCOORD1
)
{
    O o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w;
    o.d = 1;
    o.s = 0; o.f = 1;
    o.a = lerp(u, v, pick.x); o.b = lerp(u, v, pick.y); o.c = lerp(u, v, pick.z); return o;
}

O vf3(
float4 p : POSITION
 , float4 s : COLOR1
)
{
    O o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w;
    o.d = 1;
    o.s = s; o.f = s.a;
    float2 u = 0, v = 0;
    o.a = lerp(u, v, pick.x); o.b = lerp(u, v, pick.y); o.c = lerp(u, v, pick.z); return o;
}

O vf4(
float4 p : POSITION
 , float4 s : COLOR1
 , float2 u : TEXCOORD0
)
{
    O o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w;
    o.d = 1;
    o.s = s; o.f = s.a;
    float2 v = u;
    o.a = lerp(u, v, pick.x); o.b = lerp(u, v, pick.y); o.c = lerp(u, v, pick.z); return o;
}

O vf5(
float4 p : POSITION
 , float4 s : COLOR1
 , float2 u : TEXCOORD0
 , float2 v : TEXCOORD1
)
{
    O o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w;
    o.d = 1;
    o.s = s; o.f = s.a;
    o.a = lerp(u, v, pick.x); o.b = lerp(u, v, pick.y); o.c = lerp(u, v, pick.z); return o;
}

O vf6(
float4 p : POSITION
 , float4 d : COLOR0
)
{
    O o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w;
    o.d = d;
    o.s = 0; o.f = 1;
    float2 u = 0, v = 0;
    o.a = lerp(u, v, pick.x); o.b = lerp(u, v, pick.y); o.c = lerp(u, v, pick.z); return o;
}

O vf7(
float4 p : POSITION
 , float4 d : COLOR0
 , float2 u : TEXCOORD0
)
{
    O o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w;
    o.d = d;
    o.s = 0; o.f = 1;
    float2 v = u;
    o.a = lerp(u, v, pick.x); o.b = lerp(u, v, pick.y); o.c = lerp(u, v, pick.z); return o;
}

O vf8(
float4 p : POSITION
 , float4 d : COLOR0
 , float2 u : TEXCOORD0
 , float2 v : TEXCOORD1
)
{
    O o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w;
    o.d = d;
    o.s = 0; o.f = 1;
    o.a = lerp(u, v, pick.x); o.b = lerp(u, v, pick.y); o.c = lerp(u, v, pick.z); return o;
}

O vf9(
float4 p : POSITION
 , float4 d : COLOR0
 , float4 s : COLOR1
)
{
    O o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w;
    o.d = d;
    o.s = s; o.f = s.a;
    float2 u = 0, v = 0;
    o.a = lerp(u, v, pick.x); o.b = lerp(u, v, pick.y); o.c = lerp(u, v, pick.z); return o;
}

O vf10(
float4 p : POSITION
 , float4 d : COLOR0
 , float4 s : COLOR1
 , float2 u : TEXCOORD0
)
{
    O o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w;
    o.d = d;
    o.s = s; o.f = s.a;
    float2 v = u;
    o.a = lerp(u, v, pick.x); o.b = lerp(u, v, pick.y); o.c = lerp(u, v, pick.z); return o;
}

O vf11(
float4 p : POSITION
 , float4 d : COLOR0
 , float4 s : COLOR1
 , float2 u : TEXCOORD0
 , float2 v : TEXCOORD1
)
{
    O o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w;
    o.d = d;
    o.s = s; o.f = s.a;
    o.a = lerp(u, v, pick.x); o.b = lerp(u, v, pick.y); o.c = lerp(u, v, pick.z); return o;
}

// the same for shapes with three or four pairs (water): everything goes through as it is
struct N3 { float4 p : POSITION; float4 d : COLOR0; float4 s : COLOR1; float4 a : TEXCOORD0; float4 b : TEXCOORD1; float4 c : TEXCOORD2; float f : FOG; };
struct N4 { float4 p : POSITION; float4 d : COLOR0; float4 s : COLOR1; float4 a : TEXCOORD0; float4 b : TEXCOORD1; float4 c : TEXCOORD2; float4 e : TEXCOORD3; float f : FOG; };
N3 vfn3(float4 p : POSITION, float4 d : COLOR0, float4 s : COLOR1, float4 a : TEXCOORD0, float4 b : TEXCOORD1, float4 c : TEXCOORD2)
{ N3 o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w; o.d = d; o.s = s; o.f = s.a; o.a = a; o.b = b; o.c = c; return o; }
N4 vfn4(float4 p : POSITION, float4 d : COLOR0, float4 s : COLOR1, float4 a : TEXCOORD0, float4 b : TEXCOORD1, float4 c : TEXCOORD2, float4 e : TEXCOORD3)
{ N4 o; float w = p.w > 1e-6 ? 1 / p.w : 1; o.p = float4(lerp(p.xy, floor(p.xy + .5), pick.w) * k.xy + k.zw, saturate(p.z), 1) * w; o.d = d; o.s = s; o.f = s.a; o.a = a; o.b = b; o.c = c; o.e = e; return o; }
