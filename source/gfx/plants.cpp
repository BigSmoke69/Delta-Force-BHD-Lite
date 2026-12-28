// Grass, ferns, bushes and trees of our own, drawn right after the ground. plants.dat (made by Tools\plants) says what stands where.
#include "layer.h"
#include "plants_code.h"
#include <math.h>
#include <stdio.h>
#include <algorithm>
#ifdef LIVECOUNT
enum { LIVE = 1 };
#else
enum { LIVE = 0 };
#endif
#pragma pack(push, 1)
struct PTex { char name[16]; UINT w, h, mips, fmt, off, size; };
struct PSpec { char name[16]; UINT voff, nv, ioff, ni, groups; UINT g[3][3]; float far_, sway, tint, cell, radius, height; };
struct PLand { UINT hoff, coff; int ox, oy, wx, wy; int t[256]; };
struct PMis { char name[8]; UINT land; int x0, y0, w, h; UINT goff, poff, pn, coff, cn; float view, water; };
struct PCell { UINT spec, first, count; float x, y, z, r; };
struct PInst { float x, y, z, s; BYTE rot, rnd, li, pad; BYTE b, g, r, a; };
#pragma pack(pop)
struct Slot { int cx, cy; IDirect3DVertexBuffer9 *vb; UINT n[4]; float y; };
static struct { FILE *f; char path[MAX_PATH]; bool tried, ok; std::vector<PTex> tex; std::vector<PSpec> spec; std::vector<PLand> land; std::vector<PMis> mis; } P;
static struct { int mis = -1; std::vector<short> h; std::vector<WORD> c; std::vector<BYTE> g; std::vector<PCell> cells; PLand l; PMis m; } M; // the mission
static struct { IDirect3DDevice9 *d; std::vector<IDirect3DTexture9 *> tex; IDirect3DVertexBuffer9 *vb, *inst; IDirect3DIndexBuffer9 *ib; std::vector<UINT> vbase; IDirect3DVertexDeclaration9 *decl; IDirect3DVertexShader9 *vs; IDirect3DPixelShader9 *ps; std::vector<Slot> slot; int mis; bool bad; IDirect3DStateBlock9 *keep; } G;
enum { SIDE = 25 }; // the squares of grass around you: SIDE x SIDE of 16 meters, each with its own place in the table
static UINT tick;
// How far each kind goes. At the highest setting the grass is there for more than 100 meters; it gets thinner on the way (every tuft has a rank: the last ones stop first), with the tufts that stay a bit larger.
static float reach(int k, float far_) { if (gset.plants < 2) return far_ > 500 ? far_ : far_ * .72f; return k < 2 ? 155.f : k < 4 ? 175.f : far_ > 500 ? far_ : far_ * 1.5f; }
static float thin() { return gset.plants > 1 ? .4f : 0; }
static bool rd(UINT off, void *to, size_t n) { return !fseek(P.f, off, SEEK_SET) && fread(to, 1, n, P.f) == n; }
static bool openfile()
{
    if (P.tried) return P.ok; P.tried = true; HMODULE m = 0; GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&openfile, &m); GetModuleFileNameA(m, P.path, MAX_PATH); char *s = strrchr(P.path, '\\'); if (!s) return false; strcpy(s + 1, "plants.dat");
    P.f = fopen(P.path, "rb"); if (!P.f) { logline("plants: no plants.dat, so no extra plants"); return false; }
    UINT h[6]; if (!rd(0, h, 24) || h[0] != 0x50444842 || h[1] != 1 || h[2] > 64 || h[3] > 64 || h[4] > 16 || h[5] > 64) { logline("plants: plants.dat is of another version"); fclose(P.f); return false; }
    P.tex.resize(h[2]); P.spec.resize(h[3]); P.land.resize(h[4]); P.mis.resize(h[5]);
    P.ok = fread(P.tex.data(), sizeof(PTex), h[2], P.f) == h[2] && fread(P.spec.data(), sizeof(PSpec), h[3], P.f) == h[3] && fread(P.land.data(), sizeof(PLand), h[4], P.f) == h[4] && fread(P.mis.data(), sizeof(PMis), h[5], P.f) == h[5]; return P.ok;
}
extern "C" const char *mission_name(void);
extern "C" void plants_mission(const char *file) // the game opens the picture or the file of a mission
{
    if (!gset.on || !gset.plants) return; const char *s = strrchr(file, '\\'); s = s ? s + 1 : file;
    if (!_strnicmp(s, "mnurelod", 8)) { M.mis = -1; M.cells.clear(); return; } // back to the menu
    if (_strnicmp(s, "SPBHD_", 6) || !openfile()) return; int k = -1; for (size_t i = 0; i < P.mis.size(); i++) if (!_strnicmp(P.mis[i].name, s + 6, 2) && s[8] == '.') k = (int)i;
    if (k == M.mis) return; M.mis = -1; M.cells.clear(); if (k < 0) return; const PMis &m = P.mis[k]; M.m = m; M.l = P.land[m.land]; UINT n = 1024 * 1024;
    M.h.resize(n); M.c.resize(n); M.g.resize((m.w / 2) * (m.h / 2)); M.cells.resize(m.cn);
    if (!rd(M.l.hoff, M.h.data(), n * 2) || !rd(M.l.coff, M.c.data(), n * 2) || !rd(m.goff, M.g.data(), M.g.size()) || !rd(m.coff, M.cells.data(), m.cn * sizeof(PCell))) { logline("plants: could not read mission %s", m.name); return; }
    M.mis = k; logline("plants: mission %s, %u plants and %u m2 for grass", m.name, m.pn, (unsigned)M.g.size() * 4);
}
static int place(int x, int w) { int a = (x >> 9) - M.l.ox, b = (w >> 9) - M.l.oy; if (a & M.l.wx) a = ~(a >> 31); if (b & M.l.wy) b = ~(b >> 31); int t = M.l.t[(b & 15) * 16 + (a & 15)] - 1; if (t < 0) return -1; return ((w & 511) + ((t & 1) ? 512 : 0)) * 1024 + (x & 511) + ((t & 2) ? 512 : 0); }
static float height(float x, float w) { int i = (int)floorf(x), j = (int)floorf(w); float fx = x - i, fw = w - j; int a = place(i, j), b = place(i + 1, j), c = place(i, j + 1), e = place(i + 1, j + 1); if ((a | b | c | e) < 0) return -9999; return ((M.h[a] * (1 - fx) + M.h[b] * fx) * (1 - fw) + (M.h[c] * (1 - fx) + M.h[e] * fx) * fw) / 256.f; }
extern "C" void plants_free(void)
{
    for (auto t : G.tex) if (t) t->Release(); G.tex.clear(); for (auto &s : G.slot) if (s.vb) s.vb->Release(); G.slot.clear();
    #define R(x) if (x) { x->Release(); x = 0; }
    R(G.vb) R(G.inst) R(G.ib) R(G.decl) R(G.vs) R(G.ps) R(G.keep) G.vbase.clear(); G.d = 0; G.mis = -1; G.bad = false;
}
template<class B> static bool fill(IDirect3DDevice9 *d, B *b, const void *p, UINT n) { void *q; if (b->Lock(0, n, &q, 0)) return false; memcpy(q, p, n); b->Unlock(); return true; }
static bool ready(IDirect3DDevice9 *d)
{
    if (G.d != d) {
        plants_free(); G.d = d; G.bad = true; D3DCAPS9 c; d->GetDeviceCaps(&c); if (c.VertexShaderVersion < D3DVS_VERSION(3, 0) || c.PixelShaderVersion < D3DPS_VERSION(3, 0)) { logline("plants: this video card is too old for them"); return false; }
        HRESULT e = d->CreateVertexShader((const DWORD *)code_vsplant, &G.vs), e2 = d->CreatePixelShader((const DWORD *)code_psplant, &G.ps); if (e || e2) { logline("plants: shaders %08lx %08lx", e, e2); return false; }
        const D3DVERTEXELEMENT9 el[] = { { 0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0 }, { 0, 12, D3DDECLTYPE_UBYTE4N, 0, D3DDECLUSAGE_NORMAL, 0 }, { 0, 16, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0 }, { 0, 24, D3DDECLTYPE_UBYTE4N, 0, D3DDECLUSAGE_COLOR, 0 },
            { 1, 0, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 1 }, { 1, 16, D3DDECLTYPE_UBYTE4N, 0, D3DDECLUSAGE_TEXCOORD, 2 }, { 1, 20, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 1 }, D3DDECL_END() };
        if ((e = d->CreateVertexDeclaration(el, &G.decl))) { logline("plants: declaration %08lx", e); return false; }
        UINT nv = 0, ni = 0; for (auto &s : P.spec) { nv += s.nv; ni += s.ni; } std::vector<BYTE> v(nv * 28), x(ni * 2); UINT a = 0, b = 0; for (auto &s : P.spec) { G.vbase.push_back(a); G.vbase.push_back(b); if (!rd(s.voff, &v[a * 28], s.nv * 28) || !rd(s.ioff, &x[b * 2], s.ni * 2)) return false; a += s.nv; b += s.ni; }
        if (d->CreateVertexBuffer(nv * 28, D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &G.vb, 0) || d->CreateIndexBuffer(ni * 2, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &G.ib, 0) || !fill(d, G.vb, v.data(), nv * 28) || !fill(d, G.ib, x.data(), ni * 2)) { logline("plants: no memory for the models"); return false; }
        for (auto &t : P.tex) { IDirect3DTexture9 *s = 0, *o = 0; D3DFORMAT f = t.fmt ? D3DFMT_DXT5 : D3DFMT_DXT1; std::vector<BYTE> q(t.size); if (!rd(t.off, q.data(), t.size) || d->CreateTexture(t.w, t.h, t.mips, 0, f, D3DPOOL_SYSTEMMEM, &s, 0) || d->CreateTexture(t.w, t.h, t.mips, 0, f, D3DPOOL_DEFAULT, &o, 0)) { logline("plants: no memory for the picture %s", t.name); if (s) s->Release(); return false; }
            UINT at = 0; for (UINT l = 0; l < t.mips; l++) { UINT w = std::max<UINT>(1u, t.w >> l), h = std::max<UINT>(1u, t.h >> l), pb = std::max<UINT>(1u, (w + 3) / 4) * (t.fmt ? 16 : 8), rows = std::max<UINT>(1u, (h + 3) / 4); D3DLOCKED_RECT r; if (!s->LockRect(l, &r, 0, 0)) { for (UINT y = 0; y < rows; y++) memcpy((BYTE *)r.pBits + y * r.Pitch, &q[at + y * pb], pb); s->UnlockRect(l); } at += pb * rows; } d->UpdateTexture(s, o); s->Release(); G.tex.push_back(o); }
        d->CreateStateBlock(D3DSBT_ALL, &G.keep); G.slot.resize(SIDE * SIDE); for (auto &s : G.slot) { memset(&s, 0, sizeof s); s.cx = s.cy = -1; } G.bad = false; logline("plants: ready, %u kinds", (unsigned)P.spec.size());
    }
    if (G.bad) return false;
    if (G.mis != M.mis) { G.mis = M.mis; R(G.inst) for (auto &s : G.slot) s.cx = -1; UINT n = M.m.pn * sizeof(PInst); if (n) { std::vector<BYTE> q(n); if (!rd(M.m.poff, q.data(), n) || d->CreateVertexBuffer(n, D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &G.inst, 0) || !fill(d, G.inst, q.data(), n)) { logline("plants: no memory for the plants"); R(G.inst) } } }
    return true;
}
static UINT hsh(UINT a) { a ^= a >> 16; a *= 0x7feb352d; a ^= a >> 15; a *= 0x846ca68b; return a ^ (a >> 16); }
enum { PER = 640 };
static void grow(Slot &s, int cx, int cy) // fills one square of 16 x 16 metres with grass
{
    static PInst o[4][PER]; UINT n[4] = {}, all = 0; int gw = M.m.w / 2; float sy = 0; UINT ny = 0;
    for (int i = 0; i < 64; i++) { int gx = cx * 8 + (i & 7), gy = cy * 8 + (i >> 3); BYTE v = M.g[gy * gw + gx]; UINT r = hsh(gx * 7919 + gy * 104729 + 17); float want = (v & 63) / 63.f * (gset.plants > 1 ? 9.6f : 4.4f); UINT k = (UINT)want + ((r & 1023) < (want - (UINT)want) * 1023 ? 1 : 0); int kind = (v >> 6) & 3; if (kind > 1 && k > 1) k = (k * 2 + 2) / 3;
        for (UINT q = 0; q < k && all < PER; q++) { r = hsh(r + q * 0x9e3779b9u + 1); UINT r2 = hsh(r); float x = M.m.x0 + (gx + (r & 1023) / 1024.f) * 2, y = M.m.y0 + (gy + ((r >> 10) & 1023) / 1024.f) * 2, z = height(x, -y); if (z < -999) continue; int c = place((int)floorf(x), (int)floorf(-y)); WORD cc = c < 0 ? 0x8410 : M.c[c]; int kk = kind; if (((r2 >> 24) & 15) == 0) kk ^= 1; if (kk > 1 && ((r2 >> 28) & 3) == 0) kk &= 1;
            PInst &p = o[kk][n[kk]++]; all++; p.x = -y; p.y = z - .07f; p.z = x; p.s = .72f + ((r >> 20) & 255) / 255.f * .55f; p.rot = r2 & 255; p.rnd = (r2 >> 8) & 255; p.li = (r2 >> 16) & 255; p.pad = 0; p.r = ((cc >> 11) & 31) * 255 / 31; p.g = ((cc >> 5) & 63) * 255 / 63; p.b = (cc & 31) * 255 / 31; p.a = 255; sy += z; ny++; } }
    for (int k = 0; k < 4; k++) for (UINT i = 0; i < n[k]; i++) { UINT j = i + hsh(cx * 31 + cy * 17 + i * 7 + k) % (n[k] - i); if (j != i) std::swap(o[k][i], o[k][j]); o[k][i].pad = (BYTE)(i * 255 / n[k]); }
    s.cx = cx; s.cy = cy; memcpy(s.n, n, sizeof n); s.y = ny ? sy / ny : 0; if (!all) return;
    if (!s.vb && G.d->CreateVertexBuffer(PER * sizeof(PInst), D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC, 0, D3DPOOL_DEFAULT, &s.vb, 0)) { s.vb = 0; memset(s.n, 0, sizeof s.n); return; }
    BYTE *p; if (s.vb->Lock(0, 0, (void **)&p, D3DLOCK_DISCARD)) { memset(s.n, 0, sizeof s.n); return; } for (int k = 0; k < 4; k++) { memcpy(p, o[k], n[k] * sizeof(PInst)); p += n[k] * sizeof(PInst); } s.vb->Unlock();
}
struct Fr { float p[6][4]; bool in(float x, float y, float z, float r) const { for (int i = 0; i < 5; i++) if (p[i][0] * x + p[i][1] * y + p[i][2] * z + p[i][3] < -r) return false; return true; } };
static UINT drawn;
static void many(int spec, IDirect3DVertexBuffer9 *vb, UINT first, UINT count, bool &set)
{
    IDirect3DDevice9 *d = G.d; const PSpec &s = P.spec[spec]; d->SetStreamSourceFreq(0, (1u << 30) | count); d->SetStreamSource(1, vb, first * sizeof(PInst), sizeof(PInst)); d->SetStreamSourceFreq(1, D3DSTREAMSOURCE_INSTANCEDATA | 1u); (void)set;
    for (UINT g = 0; g < s.groups; g++) { d->SetTexture(0, G.tex[s.g[g][0]]); d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, G.vbase[spec * 2], 0, s.nv, G.vbase[spec * 2 + 1] + s.g[g][1], s.g[g][2] / 3); drawn += s.g[g][2] / 3 * count; }
}
void plants_draw(IDirect3DDevice9 *d, const D3DMATRIX &view, const D3DMATRIX &proj, const float *sun, const float *light, const float *up, const float *down, const DWORD *haze)
{
    static UINT asked; if (asked++ % 64 == 0) plants_mission(mission_name()); // also right when a mission starts without a loading picture, such as a saved game
    if (M.mis < 0 || !openfile() || (G.d == d && G.bad) || !ready(d)) return; tick++; drawn = 0;
    G.keep->Capture(); D3DMATRIX m; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { m.m[j][i] = 0; for (int k = 0; k < 4; k++) m.m[j][i] += view.m[i][k] * proj.m[k][j]; } // turned, the way the shader wants it
    float cam[4]; for (int i = 0; i < 3; i++) cam[i] = -(view.m[3][0] * view.m[i][0] + view.m[3][1] * view.m[i][1] + view.m[3][2] * view.m[i][2]);
    static LARGE_INTEGER f0, t0; LARGE_INTEGER t; if (!f0.QuadPart) { QueryPerformanceFrequency(&f0); QueryPerformanceCounter(&t0); } QueryPerformanceCounter(&t); cam[3] = (float)fmod((t.QuadPart - t0.QuadPart) / (double)f0.QuadPart, 3600.0);
    Fr fr; for (int k = 0; k < 4; k++) { fr.p[0][k] = m.m[3][k] + m.m[0][k]; fr.p[1][k] = m.m[3][k] - m.m[0][k]; fr.p[2][k] = m.m[3][k] + m.m[1][k]; fr.p[3][k] = m.m[3][k] - m.m[1][k]; fr.p[4][k] = m.m[2][k]; } for (auto &p : fr.p) { float l = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]); if (l > 0) for (int k = 0; k < 4; k++) p[k] /= l; }
    DWORD on = haze[0], col = haze[1], fs = haze[2], fe = haze[3], fd = haze[4], vm = haze[5], tm = haze[6];
    if (gset.trace) { static int said; DWORD c2, s2, e2; d->GetRenderState(D3DRS_FOGCOLOR, &c2); d->GetRenderState(D3DRS_FOGSTART, &s2); d->GetRenderState(D3DRS_FOGEND, &e2); if (said++ < 40 && said > 37) logline("plants: haze after the ground: color %06lx %g..%g", c2 & 0xffffff, *(float *)&s2, *(float *)&e2); }
    float a = *(float *)&fs, b = *(float *)&fe, de = *(float *)&fd; DWORD mode = tm ? tm : vm; float fog[4] = { a, b > a ? 1 / (b - a) : 1, de, on ? (float)mode : 0 }, fc[8] = { ((col >> 16) & 255) / 255.f, ((col >> 8) & 255) / 255.f, (col & 255) / 255.f, 1, .42f, 0, 0, 0 };
    if (gset.trace) { static int said; if (said++ < 40 && said > 37) logline("plants: camera %.1f %.1f %.1f, fog %lu mode %lu/%lu %g..%g density %g color %06lx, sun %g %g %g light %g %g %g up %g %g %g down %g %g %g", cam[0], cam[1], cam[2], on, vm, tm, a, b, de, col & 0xffffff, sun[0], sun[1], sun[2], light[0], light[1], light[2], up[0], up[1], up[2], down[0], down[1], down[2]); }
    float K = 2.1f, c[8][4] = { { cam[0], cam[1], cam[2], cam[3] }, { -sun[0], -sun[1], -sun[2], 1 }, { light[0] * K, light[1] * K, light[2] * K, 0 }, { up[0] * K, up[1] * K, up[2] * K, 0 }, { down[0] * K, down[1] * K, down[2] * K, 0 }, { fog[0], fog[1], fog[2], fog[3] }, {}, { .8f, .6f, thin(), thin() } };
    d->SetVertexDeclaration(G.decl); d->SetVertexShader(G.vs); d->SetPixelShader(G.ps); d->SetVertexShaderConstantF(0, &m.m[0][0], 4); d->SetVertexShaderConstantF(4, c[0], 8); d->SetPixelShaderConstantF(0, fc, 2); d->SetStreamSource(0, G.vb, 0, 28); d->SetIndices(G.ib);
    static const DWORD rs[][2] = { { D3DRS_ZENABLE, 1 }, { D3DRS_ZWRITEENABLE, 1 }, { D3DRS_ZFUNC, D3DCMP_LESSEQUAL }, { D3DRS_ALPHABLENDENABLE, 0 }, { D3DRS_ALPHATESTENABLE, 0 }, { D3DRS_CULLMODE, D3DCULL_NONE }, { D3DRS_FOGENABLE, 0 }, { D3DRS_STENCILENABLE, 0 }, { D3DRS_COLORWRITEENABLE, 15 }, { D3DRS_FILLMODE, D3DFILL_SOLID }, { D3DRS_CLIPPLANEENABLE, 0 }, { D3DRS_SCISSORTESTENABLE, 0 }, { D3DRS_SRGBWRITEENABLE, 0 }, { D3DRS_DEPTHBIAS, 0 }, { D3DRS_SLOPESCALEDEPTHBIAS, 0 } }; for (auto &r : rs) d->SetRenderState((D3DRENDERSTATETYPE)r[0], r[1]);
    static const DWORD ss[][2] = { { D3DSAMP_ADDRESSU, 1 }, { D3DSAMP_ADDRESSV, 1 }, { D3DSAMP_MAGFILTER, 2 }, { D3DSAMP_MINFILTER, 3 }, { D3DSAMP_MIPFILTER, 2 }, { D3DSAMP_MAXANISOTROPY, 4 }, { D3DSAMP_MIPMAPLODBIAS, 0 }, { D3DSAMP_MAXMIPLEVEL, 0 }, { D3DSAMP_SRGBTEXTURE, 0 } }; for (auto &r : ss) d->SetSamplerState(0, (D3DSAMPLERSTATETYPE)r[0], r[1]);
    float view_ = on && mode == 3 && b > 60 ? b * 1.02f : 900.f; float gx = cam[2], gy = -cam[0]; bool set = false; // the game's own directions
    // grass: the squares around you
    float far_ = std::min(std::max(reach(0, P.spec[0].far_), reach(2, P.spec[2].far_)), view_); int R0 = std::min((int)(far_ / 16) + 1, SIDE / 2), ax = (int)floorf((gx - M.m.x0) / 16), ay = (int)floorf((gy - M.m.y0) / 16), nx = M.m.w / 16, ny = M.m.h / 16, made = 0; std::vector<std::pair<float, Slot *>> vis;
    for (int j = -R0; j <= R0; j++) for (int i = -R0; i <= R0; i++) { int cx = ax + i, cy = ay + j; if (cx < 0 || cy < 0 || cx >= nx || cy >= ny) continue; float X = M.m.x0 + cx * 16 + 8, Y = M.m.y0 + cy * 16 + 8, dx = X - gx, dy = Y - gy, e = sqrtf(dx * dx + dy * dy) - 11.4f; if (e > far_) continue;
        Slot &s = G.slot[(cy % SIDE) * SIDE + cx % SIDE]; if (s.cx != cx || s.cy != cy) { if (made > 12 && tick > 3 && e > 24) continue; grow(s, cx, cy); made++; }
        if (s.n[0] + s.n[1] + s.n[2] + s.n[3] && fr.in(-Y, s.y, X, 14)) vis.push_back({ std::max(e, 0.f), &s }); }
    for (int k = 0; k < 4; k++) { const PSpec &s = P.spec[k]; float F = std::min(reach(k, s.far_), view_), kd[4] = { F, s.sway, s.tint, .30f }; d->SetVertexShaderConstantF(10, kd, 1);
        for (auto &v : vis) if (UINT n = v.second->n[k]) { if (v.first >= F) continue; if (thin() > 0) { float part = (1 - v.first / F) / thin(); if (part < 1) n = std::min(n, (UINT)(n * part) + 2); } UINT f1 = 0; for (int z = 0; z < k; z++) f1 += v.second->n[z]; many(k, v.second->vb, f1, n, set); } }
    // the rest
    int last = -1; if (G.inst) for (size_t i = 0; i < M.cells.size(); i++) { const PCell &e = M.cells[i]; const PSpec &s = P.spec[e.spec]; float dx = e.x - cam[0], dz = e.z - cam[2], fd2 = std::min(reach(e.spec, s.far_), view_); if (dx * dx + dz * dz > (fd2 + e.r) * (fd2 + e.r) || !fr.in(e.x, e.y, e.z, e.r)) continue;
        if (last != (int)e.spec) { float kd[4] = { fd2, s.sway, s.tint, s.far_ > 500 ? .06f : .22f }; d->SetVertexShaderConstantF(10, kd, 1); last = e.spec; } many(e.spec, G.inst, e.first, e.count, set); }
    d->SetStreamSourceFreq(0, 1); d->SetStreamSourceFreq(1, 1); d->SetStreamSource(1, 0, 0, 0); G.keep->Apply(); if (gset.trace || LIVE) { static int said; if (said++ % 8 == 4 && said < 400) logline("plants: %u squares of grass, %u shapes", (unsigned)vis.size(), drawn); }
}
