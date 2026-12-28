// Runs the shaders of effects.hlsl over the finished 3D world. effects_code.h is that file, compiled.
#include "layer.h"
#include <math.h>
#include <string.h>
#include "effects_code.h"
struct RT { IDirect3DTexture9 *t = 0; IDirect3DSurface9 *s = 0; UINT w = 0, h = 0; };
enum { DEPTH, SHADE, SOFT, LIGHT, BRIGHT, DOWN, UP, RAYS, FINAL, EDGE, SHARP, COPY, COUNT };
struct Effects { IDirect3DDevice9 *d; UINT w, h; bool ok; IDirect3DVertexShader9 *vs = 0; IDirect3DPixelShader9 *ps[COUNT] = {}; IDirect3DVertexDeclaration9 *decl = 0; RT dist, a, b, light, rays, ldr, ldr2, down[6], up[6]; float time = 0; };
static bool make(Effects *e, RT &r, UINT w, UINT h, D3DFORMAT f) { r.w = w < 1 ? 1 : w; r.h = h < 1 ? 1 : h; if (e->d->CreateTexture(r.w, r.h, 1, D3DUSAGE_RENDERTARGET, f, D3DPOOL_DEFAULT, &r.t, 0)) return false; r.t->GetSurfaceLevel(0, &r.s); return true; }
static void drop(RT &r) { if (r.s) r.s->Release(); if (r.t) r.t->Release(); r.s = 0; r.t = 0; }
Effects *fx_new(IDirect3DDevice9 *d, UINT w, UINT h, UINT iw, UINT ih)
{
    Effects *e = new Effects; e->d = d; e->w = w; e->h = h; const DWORD *c[COUNT] = { code_ps_depth, code_ps_shade, code_ps_soft, code_ps_light, code_ps_bright, code_ps_down, code_ps_up, code_ps_rays, code_ps_final, code_ps_edge, code_ps_sharp, code_ps_copy };
    static const D3DVERTEXELEMENT9 el[] = { { 0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0 }, { 0, 12, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0 }, D3DDECL_END() };
    e->ok = !d->CreateVertexShader(code_vs, &e->vs) && !d->CreateVertexDeclaration(el, &e->decl); for (int i = 0; i < COUNT; i++) e->ok = !d->CreatePixelShader(c[i], &e->ps[i]) && e->ok;
    const D3DFORMAT F = D3DFMT_A16B16G16R16F, L = D3DFMT_A8R8G8B8;
    e->ok = e->ok && make(e, e->dist, w / 2, h / 2, D3DFMT_R32F) && make(e, e->a, w / 2, h / 2, L) && make(e, e->b, w / 2, h / 2, L) && make(e, e->light, w, h, F) && make(e, e->rays, w / 4, h / 4, F) && make(e, e->ldr, w, h, L) && make(e, e->ldr2, w, h, L);
    for (int i = 0; i < 6; i++) e->ok = e->ok && make(e, e->down[i], w >> (i + 1), h >> (i + 1), F) && make(e, e->up[i], w >> (i + 1), h >> (i + 1), F);
    logline("gfx: effects %s", e->ok ? "ready" : "not possible on this card, only the picture itself"); return e;
}
void fx_free(Effects *e)
{ drop(e->dist); drop(e->a); drop(e->b); drop(e->light); drop(e->rays); drop(e->ldr); drop(e->ldr2); for (int i = 0; i < 6; i++) { drop(e->down[i]); drop(e->up[i]); } for (int i = 0; i < COUNT; i++) if (e->ps[i]) e->ps[i]->Release(); if (e->vs) e->vs->Release(); if (e->decl) e->decl->Release(); delete e; }
static void tex(IDirect3DDevice9 *d, int s, IDirect3DTexture9 *t, bool smooth)
{ d->SetTexture(s, t); DWORD f = smooth ? D3DTEXF_LINEAR : D3DTEXF_POINT; d->SetSamplerState(s, D3DSAMP_MINFILTER, f); d->SetSamplerState(s, D3DSAMP_MAGFILTER, f); d->SetSamplerState(s, D3DSAMP_MIPFILTER, D3DTEXF_NONE); d->SetSamplerState(s, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(s, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP); d->SetSamplerState(s, D3DSAMP_MAXMIPLEVEL, 0); d->SetSamplerState(s, D3DSAMP_MIPMAPLODBIAS, 0); d->SetSamplerState(s, D3DSAMP_SRGBTEXTURE, 0); }
static void pass(Effects *e, int p, IDirect3DSurface9 *to, UINT w, UINT h, UINT sw, UINT sh)
{
    static const float q[4][5] = { { -1, 1, 0, 0, 0 }, { 1, 1, 0, 1, 0 }, { -1, -1, 0, 0, 1 }, { 1, -1, 0, 1, 1 } }; IDirect3DDevice9 *d = e->d; d->SetRenderTarget(0, to); D3DVIEWPORT9 v = { 0, 0, w, h, 0, 1 }; d->SetViewport(&v);
    float a[4] = { 1.f / w, 1.f / h, 0, 0 }, b[4] = { 1.f / sw, 1.f / sh, (float)sw, (float)sh }; d->SetVertexShaderConstantF(0, a, 1); d->SetPixelShaderConstantF(0, b, 1); d->SetPixelShader(e->ps[p]); d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, 20);
}
static void begin(Effects *e)
{
    IDirect3DDevice9 *d = e->d; d->SetDepthStencilSurface(0); d->SetVertexShader(e->vs); d->SetVertexDeclaration(e->decl); for (int i = 0; i < 8; i++) d->SetTexture(i, 0);
    static const DWORD s[][2] = { { D3DRS_ZENABLE, 0 }, { D3DRS_ZWRITEENABLE, 0 }, { D3DRS_ALPHABLENDENABLE, 0 }, { D3DRS_ALPHATESTENABLE, 0 }, { D3DRS_STENCILENABLE, 0 }, { D3DRS_FOGENABLE, 0 }, { D3DRS_CULLMODE, D3DCULL_NONE }, { D3DRS_COLORWRITEENABLE, 15 }, { D3DRS_SCISSORTESTENABLE, 0 }, { D3DRS_FILLMODE, D3DFILL_SOLID }, { D3DRS_CLIPPLANEENABLE, 0 }, { D3DRS_CLIPPING, 1 }, { D3DRS_SRGBWRITEENABLE, 0 } }; for (auto &x : s) d->SetRenderState((D3DRENDERSTATETYPE)x[0], x[1]);
}
void fx_copy(Effects *e, IDirect3DTexture9 *from, IDirect3DSurface9 *to)
{ if (e->ps[COPY] && e->vs) { begin(e); tex(e->d, 0, from, true); D3DSURFACE_DESC q; to->GetDesc(&q); pass(e, COPY, to, q.Width, q.Height, q.Width, q.Height); e->d->SetTexture(0, 0); } else { IDirect3DSurface9 *s; from->GetSurfaceLevel(0, &s); e->d->StretchRect(s, 0, to, 0, D3DTEXF_LINEAR); s->Release(); } }
void fx_run(Effects *e, IDirect3DTexture9 *color, IDirect3DTexture9 *depth, IDirect3DSurface9 *out, const Frame &f)
{
    IDirect3DDevice9 *d = e->d; if (!e->ok || !depth || !f.have) { fx_copy(e, color, out); return; }
    begin(e); UINT w = e->w, h = e->h; float c[8][4]; memset(c, 0, sizeof c); const D3DMATRIX &P = f.proj, &G = f.gun, &V = f.view; e->time += .013f; if (e->time > 9) e->time = 0;
    c[1][0] = 1 / P._11; c[1][1] = 1 / P._22; c[1][2] = P._33; c[1][3] = P._43; bool gun = f.havegun; c[2][0] = gun ? 1 / G._11 : 1; c[2][1] = gun ? 1 / G._22 : 1; c[2][2] = gun ? G._33 : 1; c[2][3] = gun ? G._43 : -1;
    float far_ = P._43 / (1 - P._33); if (!(far_ > 10 && far_ < 20000)) far_ = 1000; c[3][0] = f.maxz; c[3][1] = gun ? f.gunz : 0; c[3][2] = far_; c[3][3] = e->time;
    float s[3]; for (int i = 0; i < 3; i++) s[i] = -(f.sun[0] * V.m[0][i] + f.sun[1] * V.m[1][i] + f.sun[2] * V.m[2][i]); float n = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]), lum = f.light[0] * .3f + f.light[1] * .6f + f.light[2] * .1f, day = lum * 2.1f; if (day > 1) day = 1;
    // The mission says itself what hangs in its sky. At night nothing shines: no haze around the sun, no rays, no shade. At dawn and dusk there is light from that side, but no sun to see.
    int sky = sky_kind(); float shine = day; if (sky == 3 || (!sky && day < .3f)) shine = 0; else if (sky == 2) { shine = (day - .25f) * 1.4f; if (shine < 0) shine = 0; }
    if (n > .1f && shine > .05f && gset.light) { for (int i = 0; i < 3; i++) c[4][i] = s[i] / n; c[4][3] = shine; }
#ifdef LIVECOUNT
    { static int k; if (++k % 20 == 0 && k < 1200) logline("sky %d, light %.3f %.3f %.3f, day %.2f, shine %.2f, sun at %.2f %.2f %.2f (right, up, ahead)", sky, f.light[0], f.light[1], f.light[2], day, shine, s[0] / n, s[1] / n, s[2] / n); }
#endif
    float m = f.light[0]; if (f.light[1] > m) m = f.light[1]; if (f.light[2] > m) m = f.light[2]; for (int i = 0; i < 3; i++) c[5][i] = m > 0 ? powf(f.light[i] / m, 2.2f) : 0; c[5][3] = 1 - day;
    c[6][0] = gset.ao; c[6][1] = gset.bloom; c[6][2] = gset.look; c[6][3] = gset.sharp * .55f; bool rays = false; if (sky != 2 && c[4][3] > .3f && c[4][2] > .1f && gset.bloom) { float x = c[4][0] / c[4][2] / c[1][0] * .5f + .5f, y = -c[4][1] / c[4][2] / c[1][1] * .5f + .5f, o = fmaxf(fmaxf(-x, x - 1), fmaxf(-y, y - 1)); o = 1 - fmaxf(o, 0) * 2.5f; if (o > 0) { rays = true; c[7][0] = x; c[7][1] = y; c[7][2] = o; } }
    d->SetPixelShaderConstantF(1, c[1], 7); UINT w2 = e->dist.w, h2 = e->dist.h; tex(d, 0, depth, false); pass(e, DEPTH, e->dist.s, w2, h2, w2, h2);
    if (gset.ao) {
        tex(d, 0, e->dist.t, false); pass(e, SHADE, e->a.s, w2, h2, w2, h2); float k[4] = { c[7][0], c[7][1], 1, 0 }; tex(d, 1, e->a.t, false); d->SetPixelShaderConstantF(7, k, 1); pass(e, SOFT, e->b.s, w2, h2, w2, h2); k[2] = 0; k[3] = 1; tex(d, 1, e->b.t, false); d->SetPixelShaderConstantF(7, k, 1); pass(e, SOFT, e->a.s, w2, h2, w2, h2); d->SetPixelShaderConstantF(7, c[7], 1); }
    tex(d, 0, depth, false); tex(d, 1, color, true); tex(d, 2, e->a.t, true); pass(e, LIGHT, e->light.s, w, h, w, h); d->SetTexture(2, 0); d->SetTexture(1, 0);
    if (gset.bloom) {
        tex(d, 0, e->light.t, true); pass(e, BRIGHT, e->down[0].s, e->down[0].w, e->down[0].h, w, h); for (int i = 1; i < 6; i++) { tex(d, 0, e->down[i - 1].t, true); pass(e, DOWN, e->down[i].s, e->down[i].w, e->down[i].h, e->down[i - 1].w, e->down[i - 1].h); }
        for (int i = 4; i >= 0; i--) { RT &from = i == 4 ? e->down[5] : e->up[i + 1]; tex(d, 0, from.t, true); tex(d, 1, e->down[i].t, true); pass(e, UP, e->up[i].s, e->up[i].w, e->up[i].h, from.w, from.h); }
        if (rays) { tex(d, 0, e->dist.t, false); pass(e, RAYS, e->rays.s, e->rays.w, e->rays.h, w2, h2); } }
    tex(d, 0, e->light.t, true); tex(d, 1, e->up[0].t, true); tex(d, 2, rays ? e->rays.t : 0, true); pass(e, FINAL, e->ldr.s, w, h, w, h); d->SetTexture(1, 0); d->SetTexture(2, 0); IDirect3DTexture9 *last = e->ldr.t;
    if (gset.smooth) { tex(d, 0, last, true); pass(e, EDGE, e->ldr2.s, w, h, w, h); last = e->ldr2.t; }
    tex(d, 0, last, true); pass(e, SHARP, out, w, h, w, h); d->SetTexture(0, 0);
}
