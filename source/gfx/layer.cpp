#include "layer.h"
#include <stdio.h>
#include <string.h>
#include <map>
#include <string>
#include "flat_code.h"
Settings gset;
static int tr = 0; // >0: this frame is written to the log
#define T(...) do { if (tr) logline(__VA_ARGS__); } while (0)
static bool ex = false;
// something that may matter on a real card is written to the log, a few times only
#define ONCE(n, ...) do { static int said_; if (said_ < n) { said_++; logline(__VA_ARGS__); } } while (0)
static UINT blocks(D3DFORMAT f, UINT w, UINT h, UINT *rows, UINT *pitch)
{
    UINT bpp = 32; bool dxt = false; UINT bs = 16;
    switch ((DWORD)f) {
    case D3DFMT_DXT1: dxt = true; bs = 8; break; case D3DFMT_DXT2: case D3DFMT_DXT3: case D3DFMT_DXT4: case D3DFMT_DXT5: dxt = true; break;
    case D3DFMT_R8G8B8: bpp = 24; break; case D3DFMT_A8: case D3DFMT_L8: case D3DFMT_P8: case D3DFMT_A4L4: case D3DFMT_R3G3B2: bpp = 8; break;
    case D3DFMT_R5G6B5: case D3DFMT_X1R5G5B5: case D3DFMT_A1R5G5B5: case D3DFMT_A4R4G4B4: case D3DFMT_X4R4G4B4: case D3DFMT_A8R3G3B2: case D3DFMT_A8P8: case D3DFMT_A8L8: case D3DFMT_V8U8: case D3DFMT_L6V5U5: case D3DFMT_D16: case D3DFMT_D16_LOCKABLE: case D3DFMT_D15S1: bpp = 16; break;
    case D3DFMT_Q16W16V16U16: case D3DFMT_A16B16G16R16: bpp = 64; break; default: break; }
    UINT p, r; if (dxt) { p = (w + 3) / 4 * bs; r = (h + 3) / 4; } else { p = w * bpp / 8; r = h; }
    if (rows) *rows = r; if (pitch) *pitch = p; return p * r;
}
static void desc(const D3DSURFACE_DESC &a, d8::D3DSURFACE_DESC *d)
{ d->Format = (d8::D3DFORMAT)a.Format; d->Type = (d8::D3DRESOURCETYPE)a.Type; d->Usage = a.Usage; d->Pool = (d8::D3DPOOL)a.Pool; d->Size = blocks(a.Format, a.Width, a.Height, 0, 0); d->MultiSampleType = (d8::D3DMULTISAMPLE_TYPE)a.MultiSampleType; d->Width = a.Width; d->Height = a.Height; }

// ---- shaders: the old ones miss the lines that say which input is what; those are put in front
struct VS { std::vector<DWORD> decl, code; IDirect3DVertexDeclaration9 *d = 0; IDirect3DVertexShader9 *s = 0; std::vector<DWORD> consts; };
struct PS { IDirect3DPixelShader9 *s; std::vector<DWORD> code; };
static const BYTE use_of[17][2] = { {0,0},{1,0},{2,0},{3,0},{4,0},{10,0},{10,1},{5,0},{5,1},{5,2},{5,3},{5,4},{5,5},{5,6},{5,7},{0,1},{3,1} };
static UINT read_decl(const DWORD *t, std::vector<D3DVERTEXELEMENT9> &e, std::vector<DWORD> *consts, DWORD *mask)
{
    static const BYTE size[8] = { 4, 8, 12, 16, 4, 4, 4, 8 }; const DWORD *b = t; WORD stream = 0, off = 0; *mask = 0;
    for (; *t != 0xFFFFFFFF; t++) {
        DWORD k = *t >> 29;
        if (k == 1) { stream = *t & 15; off = 0; }
        else if (k == 2) {
            if (*t & 0x10000000) { off += ((*t >> 16) & 15) * 4; continue; }
            DWORD ty = (*t >> 16) & 15, r = *t & 31; if (r > 16 || ty > 7) continue;
            D3DVERTEXELEMENT9 v = { stream, off, (BYTE)ty, 0, use_of[r][0], use_of[r][1] }; e.push_back(v); off += size[ty]; *mask |= 1u << r;
        } else if (k == 4) { DWORD n = (*t >> 25) & 15, a = *t & 127; if (consts) { consts->push_back(a); consts->push_back(n); consts->insert(consts->end(), t + 1, t + 1 + n * 4); } t += n * 4; }
        else if (k == 5) t += (*t >> 24) & 31;
    }
    D3DVERTEXELEMENT9 end = D3DDECL_END(); e.push_back(end); return (UINT)(t - b + 1);
}
static UINT code_len(const DWORD *c) { UINT n = 1; while (c[n] != 0x0000FFFF) { if ((c[n] & 0xFFFF) == 0xFFFE) n += (c[n] >> 16) & 0x7FFF; n++; } return n + 1; }

static void save_code(const char *k, size_t i, const DWORD *c, size_t n) { char a[64]; snprintf(a, 64, "%s%02u.code", k, (unsigned)i); FILE *f = fopen(a, "wb"); if (f) { fwrite(c, 4, n, f); fclose(f); } }
// Direct3D 9 wants the fog and the point size written as a whole ("oFog", not "oFog.x"); the value is the same
static void modern_fog(std::vector<DWORD> &c)
{
    static const BYTE src[] = { 0, 1, 2, 2, 3, 2, 1, 1, 2, 2, 2, 2, 2, 2, 1, 1, 1, 2, 3, 1 }; // sources of the instructions 0..19 (mov add sub mad mul rcp rsq dp3 dp4 min max slt sge exp log lit dst lrp frc)
    for (size_t i = 1; i < c.size() && c[i] != 0xFFFF; ) {
        DWORD op = c[i] & 0xFFFF; if (op == 0xFFFE) { i += 1 + ((c[i] >> 16) & 0x7FFF); continue; }
        size_t j = i + 1; while (j < c.size() && (c[j] & 0x80000000)) j++;
        if (op == 0x51) j = i + 6; // constants written in the shader
        else if (op != 0x1F && op < 20 && j > i + 1 && ((c[i + 1] >> 28) & 7) == 4 && (c[i + 1] & 0x7FF) && (c[i + 1] & 0xF0000) != 0xF0000) {
            c[i + 1] |= 0xF0000; bool dot = op == 8 || op == 9 || op == 6 || op == 7 || op == 14 || op == 15 || op == 16;
            size_t at = i + 2; for (int k = 0; !dot && k < src[op] && at < j; k++) { DWORD s = c[at], x = (s >> 16) & 3; c[at] = (s & ~0xFF0000u) | (x * 0x55u) << 16; at += (s & 0x2000) && (c[0] & 0xFFFF) >= 0x200 ? 2 : 1; } }
        // products with a matrix may only name the parts they really write (Windows refuses the shader otherwise; this moves the people)
        if (op >= 0x14 && op <= 0x18) { static const DWORD part[5] = { 0xF0000, 0x70000, 0xF0000, 0x70000, 0x30000 }; c[i + 1] &= ~0xF0000u | part[op - 0x14]; }
        i = j; }
}
struct D3D : Obj<d8::IDirect3D8> { IDirect3D9 *d; IDirect3D9Ex *x = 0;
    ~D3D() { d->Release(); }
    STDMETHOD(RegisterSoftwareDevice)(void *p) { return d->RegisterSoftwareDevice(p); }
    STDMETHOD_(UINT, GetAdapterCount)() { return d->GetAdapterCount(); }
    STDMETHOD(GetAdapterIdentifier)(UINT a, DWORD f, d8::D3DADAPTER_IDENTIFIER8 *o) { D3DADAPTER_IDENTIFIER9 i; HRESULT r = d->GetAdapterIdentifier(a, 0, &i); if (r) return r; memcpy(o->Driver, i.Driver, 512); memcpy(o->Description, i.Description, 512); o->DriverVersion = i.DriverVersion; o->VendorId = i.VendorId; o->DeviceId = i.DeviceId; o->SubSysId = i.SubSysId; o->Revision = i.Revision; o->DeviceIdentifier = i.DeviceIdentifier; o->WHQLLevel = 1; return 0; }
    UINT modes(UINT a, UINT n, D3DDISPLAYMODE *m) { static const D3DFORMAT f[2] = { D3DFMT_X8R8G8B8, D3DFMT_R5G6B5 }; UINT t = 0; for (int i = 0; i < 2; i++) { UINT c = d->GetAdapterModeCount(a, f[i]); if (m && n < t + c) { d->EnumAdapterModes(a, f[i], n - t, m); return 0; } t += c; } return t; }
    STDMETHOD_(UINT, GetAdapterModeCount)(UINT a) { return modes(a, 0, 0); }
    STDMETHOD(EnumAdapterModes)(UINT a, UINT n, d8::D3DDISPLAYMODE *m) { return modes(a, n, (D3DDISPLAYMODE *)m) ? D3DERR_INVALIDCALL : 0; }
    STDMETHOD(GetAdapterDisplayMode)(UINT a, d8::D3DDISPLAYMODE *m) { return d->GetAdapterDisplayMode(a, (D3DDISPLAYMODE *)m); }
    STDMETHOD(CheckDeviceType)(UINT a, d8::D3DDEVTYPE t, d8::D3DFORMAT x1, d8::D3DFORMAT b, WINBOOL w) { return d->CheckDeviceType(a, (D3DDEVTYPE)t, (D3DFORMAT)x1, (D3DFORMAT)b, w); }
    STDMETHOD(CheckDeviceFormat)(UINT a, d8::D3DDEVTYPE t, d8::D3DFORMAT x1, DWORD u, d8::D3DRESOURCETYPE r, d8::D3DFORMAT f) { return d->CheckDeviceFormat(a, (D3DDEVTYPE)t, (D3DFORMAT)x1, u, (D3DRESOURCETYPE)r, (D3DFORMAT)f); }
    STDMETHOD(CheckDeviceMultiSampleType)(UINT a, d8::D3DDEVTYPE t, d8::D3DFORMAT f, WINBOOL w, d8::D3DMULTISAMPLE_TYPE m) { return m ? D3DERR_NOTAVAILABLE : 0; }
    STDMETHOD(CheckDepthStencilMatch)(UINT a, d8::D3DDEVTYPE t, d8::D3DFORMAT x1, d8::D3DFORMAT r, d8::D3DFORMAT z) { return d->CheckDepthStencilMatch(a, (D3DDEVTYPE)t, (D3DFORMAT)x1, (D3DFORMAT)r, (D3DFORMAT)z); }
    STDMETHOD(GetDeviceCaps)(UINT a, d8::D3DDEVTYPE t, d8::D3DCAPS8 *c);
    STDMETHOD_(HMONITOR, GetAdapterMonitor)(UINT a) { return d->GetAdapterMonitor(a); }
    STDMETHOD(CreateDevice)(UINT a, d8::D3DDEVTYPE t, HWND w, DWORD f, d8::D3DPRESENT_PARAMETERS *p, d8::IDirect3DDevice8 **o); };
static void caps(D3DCAPS9 &c, d8::D3DCAPS8 *o)
{
    memcpy(o, &c, sizeof *o); o->VertexShaderVersion = 0xFFFE0101; o->PixelShaderVersion = 0xFFFF0104; if (o->MaxVertexShaderConst > 256) o->MaxVertexShaderConst = 256; if (o->MaxVertexShaderConst < 96) o->MaxVertexShaderConst = 96;
    o->Caps2 |= 0x80000; o->RasterCaps |= 0x4000; o->MaxPixelShaderValue = 8.f; o->StencilCaps &= 0xFF;
}
HRESULT D3D::GetDeviceCaps(UINT a, d8::D3DDEVTYPE t, d8::D3DCAPS8 *o) { D3DCAPS9 c; HRESULT r = d->GetDeviceCaps(a, (D3DDEVTYPE)t, &c); if (!r) caps(c, o); return r; }

struct Dev : Obj<d8::IDirect3DDevice8> {
    IDirect3DDevice9 *d; D3D *top; Settings &g = gset; UINT w = 0, h = 0, iw = 0, ih = 0; float sc = 1; D3DPRESENT_PARAMETERS pp;
    IDirect3DTexture9 *color = 0, *depth = 0; IDirect3DSurface9 *back = 0; Surf *bb = 0, *zz = 0, *rt = 0, *ds = 0; Effects *fx = 0; bool done3d = false, seen3d = false; Frame fr; IDirect3DSurface9 *hz = 0; IDirect3DStateBlock9 *keep = 0;
    d8::IDirect3DBaseTexture8 *tex[8] = {}; Stage *st[8] = {}; DWORD gamemip[8] = {}; bool big[8] = {}; VB *vb[16] = {}; UINT vbs[16] = {}; IB *ib = 0; UINT base = 0; DWORD vsh = 0, psh = 0; D3DVIEWPORT9 vp; DWORD tss[8][32]; DWORD zbias = 0;
    std::vector<VS *> vs; std::vector<PS *> ps; std::vector<IDirect3DStateBlock9 *> sb; unsigned draws = 0, frame = 0, drawn3d = 0, drawnlate = 0, latez = 0, seg = 0, need = 0; bool inworld = false; DWORD rs_fog = 0, rs_z = 1; bool recording = false;
    HRESULT targets(); void drop(); IDirect3DVertexShader9 *flat[12] = {}, *flatn[2] = {}; UINT rtk = 4; float target_k() { return rt->tex ? (float)rt->tex->k : on_main() && !done3d && !flat2d ? sc : 1; } bool flat_on(); void flat_off() { d->SetVertexShader(0); d->SetFVF(vsh); for (int i = 0; i < 3; i++) if (tss[i][16] == 1) d->SetSamplerState(i, D3DSAMP_MAGFILTER, D3DTEXF_POINT); }
    bool flat2d = true; /* the last frame had no 3D world: menus are drawn at their own size */ IDirect3DSurface9 *spare = 0; UINT spw = 0, sph = 0; std::map<Tex *, int> dumpset; HRESULT lines(D3DPRIMITIVETYPE t, UINT s, UINT c) { // a line of one pixel has to become as thick as the target is larger
        float o[4], f = target_k(); d->GetVertexShaderConstantF(250, o, 1); if (rt->tex) { rt->tex->edged = true; if (gset.trace && !dumpset.count(rt->tex) && dumpset.size() < 30) dumpset[rt->tex] = dumpset.size(); } HRESULT r = 0; int n = (int)f; for (int i = 0; i < 2 * n; i++) { /* a thicker line; the second time mirrored, or two corners of a frame stay open and shadows run out of their picture there */ float a = i % n + .5f, b = i < n ? a : n - a, x[4] = { o[0], o[1], o[2] + a * o[0] / f, o[3] + b * o[1] / f }; d->SetVertexShaderConstantF(250, x, 1); r = d->DrawPrimitive(t, s, c); } return r; }
    void main_done(); IDirect3DSurface9 *depth_for(IDirect3DSurface9 *z, const D3DSURFACE_DESC &t); bool on_main() { return rt == bb; }
    void before(bool rhw_ok = true);
    Dev() { memset(tss, 0, sizeof tss); memset(&fr, 0, sizeof fr); }
    ~Dev() { drop(); d->Release(); }
    STDMETHOD_(ULONG, Release)() { ULONG r = --n; if (!r) delete this; return r; }
    STDMETHOD(TestCooperativeLevel)() { return ex ? 0 : d->TestCooperativeLevel(); }
    STDMETHOD_(UINT, GetAvailableTextureMem)() { UINT m = d->GetAvailableTextureMem(); return m > 1024u << 20 ? 1024u << 20 : m; }
    STDMETHOD(ResourceManagerDiscardBytes)(DWORD) { return 0; }
    STDMETHOD(GetDirect3D)(d8::IDirect3D8 **o) { top->AddRef(); *o = top; return 0; }
    STDMETHOD(GetDeviceCaps)(d8::D3DCAPS8 *o) { D3DCAPS9 c; HRESULT r = d->GetDeviceCaps(&c); if (!r) caps(c, o); return r; }
    STDMETHOD(GetDisplayMode)(d8::D3DDISPLAYMODE *m) { return d->GetDisplayMode(0, (D3DDISPLAYMODE *)m); }
    STDMETHOD(GetCreationParameters)(d8::D3DDEVICE_CREATION_PARAMETERS *p) { return d->GetCreationParameters((D3DDEVICE_CREATION_PARAMETERS *)p); }
    STDMETHOD(SetCursorProperties)(UINT x, UINT y, d8::IDirect3DSurface8 *s) { return d->SetCursorProperties(x, y, ((Surf *)s)->s); }
    STDMETHOD_(void, SetCursorPosition)(UINT x, UINT y, DWORD f) { d->SetCursorPosition(x, y, f); }
    STDMETHOD_(WINBOOL, ShowCursor)(WINBOOL b) { return d->ShowCursor(b); }
    STDMETHOD(CreateAdditionalSwapChain)(d8::D3DPRESENT_PARAMETERS *, d8::IDirect3DSwapChain8 **o) { *o = 0; return D3DERR_INVALIDCALL; }
    STDMETHOD(Reset)(d8::D3DPRESENT_PARAMETERS *p);
    STDMETHOD(Present)(const RECT *a, const RECT *b, HWND w, const RGNDATA *r);
    STDMETHOD(GetBackBuffer)(UINT, d8::D3DBACKBUFFER_TYPE, d8::IDirect3DSurface8 **o) { bb->AddRef(); *o = bb; return 0; }
    STDMETHOD(GetRasterStatus)(d8::D3DRASTER_STATUS *s) { return d->GetRasterStatus(0, (D3DRASTER_STATUS *)s); }
    STDMETHOD_(void, SetGammaRamp)(DWORD f, const d8::D3DGAMMARAMP *r) { d->SetGammaRamp(0, f, (const D3DGAMMARAMP *)r); }
    STDMETHOD_(void, GetGammaRamp)(d8::D3DGAMMARAMP *r) { d->GetGammaRamp(0, (D3DGAMMARAMP *)r); }
    STDMETHOD(CreateTexture)(UINT w, UINT h, UINT l, DWORD u, d8::D3DFORMAT f, d8::D3DPOOL p, d8::IDirect3DTexture8 **o);
    STDMETHOD(CreateVolumeTexture)(UINT w, UINT h, UINT z, UINT l, DWORD u, d8::D3DFORMAT f, d8::D3DPOOL p, d8::IDirect3DVolumeTexture8 **o) { D3DPOOL q = (D3DPOOL)p; if (ex && q == D3DPOOL_MANAGED) { q = D3DPOOL_DEFAULT; u |= D3DUSAGE_DYNAMIC; } Vol *v = new Vol; v->dev = this; HRESULT r = d->CreateVolumeTexture(w, h, z, l, u, (D3DFORMAT)f, q, &v->t, 0); if (r) { v->t = 0; return r; } *o = v; return 0; }
    STDMETHOD(CreateCubeTexture)(UINT s, UINT l, DWORD u, d8::D3DFORMAT f, d8::D3DPOOL p, d8::IDirect3DCubeTexture8 **o) { D3DPOOL q = (D3DPOOL)p; if (ex && q == D3DPOOL_MANAGED) { q = D3DPOOL_DEFAULT; u |= D3DUSAGE_DYNAMIC; } IDirect3DCubeTexture9 *t; HRESULT r = d->CreateCubeTexture(s, l, u, (D3DFORMAT)f, q, &t, 0); if (r) { logline("gfx: cube texture %u, format %x: %08lx", s, f, r); return r; } Cube *c = new Cube; c->dev = this; c->t = t; c->lv.resize(6 * t->GetLevelCount()); *o = c; return 0; }
    STDMETHOD(CreateVertexBuffer)(UINT l, DWORD u, DWORD f, d8::D3DPOOL p, d8::IDirect3DVertexBuffer8 **o) { D3DPOOL q = (D3DPOOL)p; if (ex && q == D3DPOOL_MANAGED) q = D3DPOOL_DEFAULT; IDirect3DVertexBuffer9 *b; HRESULT r = d->CreateVertexBuffer(l, u, f, q, &b, 0); if (r) { logline("gfx: vertex buffer %u %lx: %08lx", l, u, r); return r; } VB *v = new VB; v->dev = this; v->b = b; *o = v; return 0; }
    STDMETHOD(CreateIndexBuffer)(UINT l, DWORD u, d8::D3DFORMAT f, d8::D3DPOOL p, d8::IDirect3DIndexBuffer8 **o) { D3DPOOL q = (D3DPOOL)p; if (ex && q == D3DPOOL_MANAGED) q = D3DPOOL_DEFAULT; IDirect3DIndexBuffer9 *b; HRESULT r = d->CreateIndexBuffer(l, u, (D3DFORMAT)f, q, &b, 0); if (r) { logline("gfx: index buffer %u %lx: %08lx", l, u, r); return r; } IB *v = new IB; v->dev = this; v->b = b; *o = v; return 0; }
    HRESULT wrap(HRESULT r, IDirect3DSurface9 *s, d8::IDirect3DSurface8 **o) { if (r) return r; Surf *x = new Surf; x->dev = this; x->s = s; *o = x; return 0; }
    STDMETHOD(CreateRenderTarget)(UINT w, UINT h, d8::D3DFORMAT f, d8::D3DMULTISAMPLE_TYPE m, WINBOOL l, d8::IDirect3DSurface8 **o) { IDirect3DSurface9 *s = 0; HRESULT r = d->CreateRenderTarget(w, h, (D3DFORMAT)f, D3DMULTISAMPLE_NONE, 0, l, &s, 0); logline("gfx: render target %ux%u: %08lx", w, h, r); return wrap(r, s, o); }
    STDMETHOD(CreateDepthStencilSurface)(UINT w, UINT h, d8::D3DFORMAT f, d8::D3DMULTISAMPLE_TYPE m, d8::IDirect3DSurface8 **o) { IDirect3DSurface9 *s = 0; UINT k = w <= 512 && h <= 512 ? rtk : 1; HRESULT r = d->CreateDepthStencilSurface(w * k, h * k, (D3DFORMAT)f, D3DMULTISAMPLE_NONE, 0, FALSE, &s, 0); if (r) logline("gfx: depth surface %ux%u: %08lx", w, h, r); return wrap(r, s, o); }
    STDMETHOD(CreateImageSurface)(UINT w, UINT h, d8::D3DFORMAT f, d8::IDirect3DSurface8 **o) { IDirect3DSurface9 *s = 0; HRESULT r = d->CreateOffscreenPlainSurface(w, h, (D3DFORMAT)f, f == 20 ? D3DPOOL_SCRATCH : D3DPOOL_SYSTEMMEM, &s, 0); return wrap(r, s, o); }
    STDMETHOD(CopyRects)(d8::IDirect3DSurface8 *a, const RECT *r, UINT n, d8::IDirect3DSurface8 *b, const POINT *p);
    STDMETHOD(UpdateTexture)(d8::IDirect3DBaseTexture8 *a, d8::IDirect3DBaseTexture8 *b);
    STDMETHOD(GetFrontBuffer)(d8::IDirect3DSurface8 *s) { return d->GetFrontBufferData(0, ((Surf *)s)->s); }
    STDMETHOD(SetRenderTarget)(d8::IDirect3DSurface8 *c, d8::IDirect3DSurface8 *z);
    STDMETHOD(GetRenderTarget)(d8::IDirect3DSurface8 **o) { rt->AddRef(); *o = rt; return 0; }
    STDMETHOD(GetDepthStencilSurface)(d8::IDirect3DSurface8 **o) { *o = ds; if (!ds) return D3DERR_NOTFOUND; ds->AddRef(); return 0; }
    STDMETHOD(BeginScene)() { T("BeginScene"); return d->BeginScene(); }
    STDMETHOD(EndScene)() { T("EndScene"); return d->EndScene(); }
    STDMETHOD(Clear)(DWORD n, const d8::D3DRECT *r, DWORD f, d8::D3DCOLOR c, float z, DWORD s) { T("Clear n%lu flags %lx color %08lx z %g main %d", n, f, c, z, on_main()); if (!n && on_main() && (f & 2) && seen3d && !done3d && gset.trace) T("  (depth cleared in the middle)"); float k = target_k(); if (n && r && k != 1) { std::vector<D3DRECT> v(n); for (DWORD i = 0; i < n; i++) { v[i].x1 = (LONG)(r[i].x1 * k); v[i].y1 = (LONG)(r[i].y1 * k); v[i].x2 = (LONG)(r[i].x2 * k); v[i].y2 = (LONG)(r[i].y2 * k); } return d->Clear(n, v.data(), f, c, z, s); } return d->Clear(n, (const D3DRECT *)r, f, c, z, s); }
    STDMETHOD(SetTransform)(d8::D3DTRANSFORMSTATETYPE s, const d8::D3DMATRIX *m) { if (tr && s < 16) logline("SetTransform %d: %g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g %g %g", s, m->_11, m->_12, m->_13, m->_14, m->_21, m->_22, m->_23, m->_24, m->_31, m->_32, m->_33, m->_34, m->_41, m->_42, m->_43, m->_44); if (s == 2 && on_main()) memcpy(&cur_view, m, 64); if (s == 3 && on_main()) memcpy(&cur_proj, m, 64); return d->SetTransform((D3DTRANSFORMSTATETYPE)s, (const D3DMATRIX *)m); }
    D3DMATRIX cur_view, cur_proj; bool hemi[2] = {}, planted = false, ground = false; float lup[3] = {}, ldown[3] = {}, psun[3] = {}, plight[3] = {}, ns[3] = {}, nl[3] = {}; DWORD haze[7] = {}; /* the haze on the ground, for our plants */
    STDMETHOD(GetTransform)(d8::D3DTRANSFORMSTATETYPE s, d8::D3DMATRIX *m) { return d->GetTransform((D3DTRANSFORMSTATETYPE)s, (D3DMATRIX *)m); }
    STDMETHOD(MultiplyTransform)(d8::D3DTRANSFORMSTATETYPE s, const d8::D3DMATRIX *m) { return d->MultiplyTransform((D3DTRANSFORMSTATETYPE)s, (const D3DMATRIX *)m); }
    void viewport() { D3DVIEWPORT9 v = vp; float f = target_k(); if (f != 1) { UINT W = on_main() ? iw : rt->tex ? rt->tex->w * rt->tex->k : 0, H = on_main() ? ih : rt->tex ? rt->tex->h * rt->tex->k : 0; v.X = (DWORD)(v.X * f + .5f); v.Y = (DWORD)(v.Y * f + .5f); v.Width = (DWORD)(vp.Width * f + .5f); v.Height = (DWORD)(vp.Height * f + .5f); if (v.X + v.Width > W) v.Width = W - v.X; if (v.Y + v.Height > H) v.Height = H - v.Y; } d->SetViewport(&v); }
    STDMETHOD(SetViewport)(const d8::D3DVIEWPORT8 *v) { T("SetViewport %lu,%lu %lux%lu z %g..%g", v->X, v->Y, v->Width, v->Height, v->MinZ, v->MaxZ); memcpy(&vp, v, sizeof vp); viewport(); return 0; }
    STDMETHOD(GetViewport)(d8::D3DVIEWPORT8 *v) { memcpy(v, &vp, sizeof vp); return 0; }
    STDMETHOD(SetMaterial)(const d8::D3DMATERIAL8 *m) { return d->SetMaterial((const D3DMATERIAL9 *)m); }
    STDMETHOD(GetMaterial)(d8::D3DMATERIAL8 *m) { return d->GetMaterial((D3DMATERIAL9 *)m); }
#ifdef LIVECOUNT
    #define COUNTLIGHT { static int k, said; static float best[8]; float q = l->Diffuse.r + l->Diffuse.g + l->Diffuse.b; if (l->Type == 3 && on_main() && i < 8 && said < 60 && (q > best[i] * 1.05f || ++k % 40000 == 0)) { if (q > best[i]) best[i] = q; said++; logline("light %lu: %.2f %.2f %.2f towards %.2f %.2f %.2f (3d %d)", i, l->Diffuse.r, l->Diffuse.g, l->Diffuse.b, l->Direction.x, l->Direction.y, l->Direction.z, (int)fr.have); } }
#else
    #define COUNTLIGHT
#endif
    STDMETHOD(SetLight)(DWORD i, const d8::D3DLIGHT8 *l) { COUNTLIGHT T("SetLight %lu type %d dir %g %g %g color %g %g %g", i, l->Type, l->Direction.x, l->Direction.y, l->Direction.z, l->Diffuse.r, l->Diffuse.g, l->Diffuse.b); if (l->Type == 3 && on_main() && !i && l->Diffuse.r + l->Diffuse.g + l->Diffuse.b > fr.light[0] + fr.light[1] + fr.light[2]) { memcpy(fr.sun, &l->Direction, 12); memcpy(fr.light, &l->Diffuse, 12); } if (l->Type == 3 && on_main() && !i && l->Diffuse.r + l->Diffuse.g + l->Diffuse.b > nl[0] + nl[1] + nl[2]) { memcpy(ns, &l->Direction, 12); memcpy(nl, &l->Diffuse, 12); } if (l->Type == 3 && on_main() && (i == 2 || i == 3) && !hemi[i - 2]) { hemi[i - 2] = true; memcpy(l->Direction.y < 0 ? lup : ldown, &l->Diffuse, 12); } return d->SetLight(i, (const D3DLIGHT9 *)l); }
    STDMETHOD(GetLight)(DWORD i, d8::D3DLIGHT8 *l) { return d->GetLight(i, (D3DLIGHT9 *)l); }
    STDMETHOD(LightEnable)(DWORD i, WINBOOL b) { return d->LightEnable(i, b); }
    STDMETHOD(GetLightEnable)(DWORD i, WINBOOL *b) { return d->GetLightEnable(i, b); }
    STDMETHOD(SetClipPlane)(DWORD i, const float *p) { return d->SetClipPlane(i, p); }
    STDMETHOD(GetClipPlane)(DWORD i, float *p) { return d->GetClipPlane(i, p); }
    STDMETHOD(SetRenderState)(d8::D3DRENDERSTATETYPE s, DWORD v);
    STDMETHOD(GetRenderState)(d8::D3DRENDERSTATETYPE s, DWORD *v) { if (s == 47) { *v = zbias; return 0; } return d->GetRenderState((D3DRENDERSTATETYPE)s, v); }
    STDMETHOD(BeginStateBlock)() { recording = true; return d->BeginStateBlock(); }
    STDMETHOD(EndStateBlock)(DWORD *t) { recording = false; IDirect3DStateBlock9 *b = 0; HRESULT r = d->EndStateBlock(&b); if (r) return r; sb.push_back(b); *t = sb.size(); return 0; }
    STDMETHOD(ApplyStateBlock)(DWORD t) { T("ApplyStateBlock %lu", t); return t && t <= sb.size() && sb[t - 1] ? sb[t - 1]->Apply() : D3DERR_INVALIDCALL; }
    STDMETHOD(CaptureStateBlock)(DWORD t) { return t && t <= sb.size() && sb[t - 1] ? sb[t - 1]->Capture() : D3DERR_INVALIDCALL; }
    STDMETHOD(DeleteStateBlock)(DWORD t) { if (t && t <= sb.size() && sb[t - 1]) { sb[t - 1]->Release(); sb[t - 1] = 0; } return 0; }
    STDMETHOD(CreateStateBlock)(d8::D3DSTATEBLOCKTYPE y, DWORD *t) { IDirect3DStateBlock9 *b = 0; HRESULT r = d->CreateStateBlock((D3DSTATEBLOCKTYPE)y, &b); if (r) return r; sb.push_back(b); *t = sb.size(); return 0; }
    STDMETHOD(SetClipStatus)(const d8::D3DCLIPSTATUS8 *c) { return d->SetClipStatus((const D3DCLIPSTATUS9 *)c); }
    STDMETHOD(GetClipStatus)(d8::D3DCLIPSTATUS8 *c) { return d->GetClipStatus((D3DCLIPSTATUS9 *)c); }
    STDMETHOD(GetTexture)(DWORD s, d8::IDirect3DBaseTexture8 **o) { *o = s < 8 ? tex[s] : 0; if (*o) (*o)->AddRef(); return 0; }
    STDMETHOD(SetTexture)(DWORD s, d8::IDirect3DBaseTexture8 *t);
    STDMETHOD(GetTextureStageState)(DWORD s, d8::D3DTEXTURESTAGESTATETYPE t, DWORD *v) { *v = s < 8 && t < 32 ? tss[s][t] : 0; return 0; }
    STDMETHOD(SetTextureStageState)(DWORD s, d8::D3DTEXTURESTAGESTATETYPE t, DWORD v);
    STDMETHOD(ValidateDevice)(DWORD *p) { return d->ValidateDevice(p); }
    STDMETHOD(GetInfo)(DWORD, void *, DWORD) { return S_FALSE; }
    STDMETHOD(SetPaletteEntries)(UINT p, const PALETTEENTRY *e) { return d->SetPaletteEntries(p, e); }
    STDMETHOD(GetPaletteEntries)(UINT p, PALETTEENTRY *e) { return d->GetPaletteEntries(p, e); }
    STDMETHOD(SetCurrentTexturePalette)(UINT p) { return d->SetCurrentTexturePalette(p); }
    STDMETHOD(GetCurrentTexturePalette)(UINT *p) { return d->GetCurrentTexturePalette(p); }
    void probe(const char *w, int t, UINT s, UINT c, int ix) { static std::map<std::string, int> seen; if (on_main() || (vsh & 1) || (vsh & 0xE) != 4 || !vb[0]) return; char k[300]; Tex *a = dynamic_cast<Tex *>(st[0]), *b = dynamic_cast<Tex *>(st[1]); DWORD z, ab, sb_, db, at, fog, cull; d->GetRenderState(D3DRS_ZENABLE, &z); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_SRCBLEND, &sb_); d->GetRenderState(D3DRS_DESTBLEND, &db); d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_FOGENABLE, &fog); d->GetRenderState(D3DRS_CULLMODE, &cull);
        snprintf(k, 300, "%s type %d stride %u fvf %lx tex %dx%d/%dx%d ci %lu %lu op %lu %lu aop %lu ttf %lu addr %lu blend%lu %lu/%lu at%lu fog%lu cull%lu", w, t, vbs[0], vsh, a ? a->w : 0, a ? a->h : 0, b ? b->w : 0, b ? b->h : 0, tss[0][11], tss[1][11], tss[0][1], tss[1][1], tss[0][4], tss[0][24], tss[0][13], ab, sb_, db, at, fog, cull); if (seen[k]++) return;
        float v[4][16] = {}; void *p; if (!ix && !vb[0]->b->Lock(s * vbs[0], vbs[0] * 4, &p, D3DLOCK_READONLY)) { for (int i = 0; i < 4; i++) memcpy(v[i], (BYTE *)p + i * vbs[0], vbs[0] < 64 ? vbs[0] : 64); vb[0]->b->Unlock(); } logline("probe %s n%u", k, c); for (int i = 0; i < 4; i++) logline("    %g %g %g %g | %08lx %08lx | %g %g %g %g", v[i][0], v[i][1], v[i][2], v[i][3], *(DWORD *)&v[i][4], *(DWORD *)&v[i][5], v[i][6], v[i][7], v[i][8], v[i][9]); }
#ifdef LIVECOUNT
    UINT cprim = 0;
#endif
    void pre(const char *what, UINT n);
    STDMETHOD(DrawPrimitive)(d8::D3DPRIMITIVETYPE t, UINT s, UINT c) { pre("DP", c); if (gset.trace) probe("DP", t, s, c, 0); bool f = flat_on(); HRESULT r = f && (t == 2 || t == 3) ? lines((D3DPRIMITIVETYPE)t, s, c) : d->DrawPrimitive((D3DPRIMITIVETYPE)t, s, c); if (f) flat_off(); return r; }
    STDMETHOD(DrawIndexedPrimitive)(d8::D3DPRIMITIVETYPE t, UINT m, UINT n, UINT s, UINT c) { pre("DIP", c); if (gset.trace) probe("DIP", t, s, c, 1); bool f = flat_on(); HRESULT r = d->DrawIndexedPrimitive((D3DPRIMITIVETYPE)t, base, m, n, s, c); if (f) flat_off(); return r; }
    STDMETHOD(DrawPrimitiveUP)(d8::D3DPRIMITIVETYPE t, UINT c, const void *v, UINT s) { pre("DPUP", c); bool f = flat_on(); HRESULT r = d->DrawPrimitiveUP((D3DPRIMITIVETYPE)t, c, v, s); if (vb[0]) { vb[0] = 0; vbs[0] = 0; } if (f) flat_off(); return r; }
    STDMETHOD(DrawIndexedPrimitiveUP)(d8::D3DPRIMITIVETYPE t, UINT m, UINT n, UINT c, const void *i, d8::D3DFORMAT f, const void *v, UINT s) { pre("DIPUP", c); bool fl = flat_on(); HRESULT r = d->DrawIndexedPrimitiveUP((D3DPRIMITIVETYPE)t, m, n, c, i, (D3DFORMAT)f, v, s); vb[0] = 0; ib = 0; if (fl) flat_off(); return r; }
    STDMETHOD(ProcessVertices)(UINT a, UINT b, UINT c, d8::IDirect3DVertexBuffer8 *o, DWORD f) { return d->ProcessVertices(a, b, c, ((VB *)o)->b, 0, f); }
    STDMETHOD(CreateVertexShader)(const DWORD *decl, const DWORD *f, DWORD *h, DWORD u);
    STDMETHOD(SetVertexShader)(DWORD h);
    STDMETHOD(GetVertexShader)(DWORD *h) { *h = vsh; return 0; }
    STDMETHOD(DeleteVertexShader)(DWORD h) { DWORD i = h >> 1; if (!(h & 1) || i >= vs.size() || !vs[i]) return D3DERR_INVALIDCALL; if (vs[i]->d) vs[i]->d->Release(); if (vs[i]->s) vs[i]->s->Release(); delete vs[i]; vs[i] = 0; return 0; }
    STDMETHOD(SetVertexShaderConstant)(DWORD r, const void *p, DWORD n) { return d->SetVertexShaderConstantF(r, (const float *)p, n); }
    STDMETHOD(GetVertexShaderConstant)(DWORD r, void *p, DWORD n) { return d->GetVertexShaderConstantF(r, (float *)p, n); }
    HRESULT give(std::vector<DWORD> &v, void *p, DWORD *n) { DWORD b = v.size() * 4; if (!p) { *n = b; return 0; } if (*n < b) { *n = b; return D3DERR_MOREDATA; } memcpy(p, v.data(), b); *n = b; return 0; }
    STDMETHOD(GetVertexShaderDeclaration)(DWORD h, void *p, DWORD *n) { return give(vs[h >> 1]->decl, p, n); }
    STDMETHOD(GetVertexShaderFunction)(DWORD h, void *p, DWORD *n) { return give(vs[h >> 1]->code, p, n); }
    STDMETHOD(SetStreamSource)(UINT s, d8::IDirect3DVertexBuffer8 *b, UINT z) { if (s < 16) { vb[s] = (VB *)b; vbs[s] = z; } return d->SetStreamSource(s, b ? ((VB *)b)->b : 0, 0, z); }
    STDMETHOD(GetStreamSource)(UINT s, d8::IDirect3DVertexBuffer8 **o, UINT *z) { *o = vb[s]; *z = vbs[s]; if (*o) (*o)->AddRef(); return 0; }
    STDMETHOD(SetIndices)(d8::IDirect3DIndexBuffer8 *b, UINT v) { ib = (IB *)b; base = v; return d->SetIndices(b ? ib->b : 0); }
    STDMETHOD(GetIndices)(d8::IDirect3DIndexBuffer8 **o, UINT *v) { *o = ib; *v = base; if (ib) ib->AddRef(); return 0; }
    STDMETHOD(CreatePixelShader)(const DWORD *f, DWORD *h) { IDirect3DPixelShader9 *s = 0; if (gset.trace) save_code("ps", ps.size(), f, code_len(f)); HRESULT r = d->CreatePixelShader(f, &s); if (r) { logline("gfx: pixel shader %u (%08lx): %08lx", (unsigned)ps.size(), f[0], r); return r; } PS *p = new PS; p->s = s; p->code.assign(f, f + code_len(f)); ps.push_back(p); *h = ps.size(); return 0; }
    STDMETHOD(SetPixelShader)(DWORD h) { psh = h; return d->SetPixelShader(h && h <= ps.size() && ps[h - 1] ? ps[h - 1]->s : 0); }
    STDMETHOD(GetPixelShader)(DWORD *h) { *h = psh; return 0; }
    STDMETHOD(DeletePixelShader)(DWORD h) { if (h && h <= ps.size() && ps[h - 1]) { ps[h - 1]->s->Release(); delete ps[h - 1]; ps[h - 1] = 0; } return 0; }
    STDMETHOD(SetPixelShaderConstant)(DWORD r, const void *p, DWORD n) { return d->SetPixelShaderConstantF(r, (const float *)p, n); }
    STDMETHOD(GetPixelShaderConstant)(DWORD r, void *p, DWORD n) { return d->GetPixelShaderConstantF(r, (float *)p, n); }
    STDMETHOD(GetPixelShaderFunction)(DWORD h, void *p, DWORD *n) { return give(ps[h - 1]->code, p, n); }
    STDMETHOD(DrawRectPatch)(UINT, const float *, const d8::D3DRECTPATCH_INFO *) { return D3DERR_INVALIDCALL; }
    STDMETHOD(DrawTriPatch)(UINT, const float *, const d8::D3DTRIPATCH_INFO *) { return D3DERR_INVALIDCALL; }
    STDMETHOD(DeletePatch)(UINT) { return 0; }
};
template<class I> HRESULT Res<I>::GetDevice(d8::IDirect3DDevice8 **o) { this->dev->AddRef(); *o = this->dev; return 0; }
HRESULT Surf::GetDevice(d8::IDirect3DDevice8 **o) { dev->AddRef(); *o = dev; return 0; }
HRESULT Surf::GetDesc(d8::D3DSURFACE_DESC *d) { if (tex) return tex->GetLevelDesc(level, d); D3DSURFACE_DESC a; HRESULT r = s->GetDesc(&a); if (!r) { desc(a, d); if (this == dev->bb || this == dev->zz) { d->Width = dev->w; d->Height = dev->h; if (this == dev->zz) d->Format = d8::D3DFMT_D24S8; } } return r; }
HRESULT Surf::LockRect(d8::D3DLOCKED_RECT *l, const RECT *r, DWORD f) { if (this == dev->bb) ONCE(5, "gfx: the game wants to read the screen itself"); return tex ? tex->LockRect(level, l, r, f) : s->LockRect((D3DLOCKED_RECT *)l, r, f); }
HRESULT Surf::UnlockRect() { return tex ? tex->UnlockRect(level) : s->UnlockRect(); }

// ---- textures: the game writes into normal memory, the graphics card gets its own copy
static void forget(Tex *t); Tex::~Tex() { GONE(0, this); if (waiting) forget(this); for (size_t i = 0; i < lv.size(); i++) if (lv[i]) { lv[i]->owner = 0; delete lv[i]; } for (int i = 0; i < 8; i++) if (dev->tex[i] == (d8::IDirect3DBaseTexture8 *)this) { dev->tex[i] = 0; dev->st[i] = 0; dev->d->SetTexture(i, 0); } if (t) t->Release(); if (sys) sys->Release(); }
#ifdef LIVECOUNT
enum { LIVE = 1 };
#else
enum { LIVE = 0 };
#endif
static unsigned relocks;
// Every picture has a copy in the game's own 2 GB until it's drawn for the first time; right after loading that's 600 MB. When nothing was
// loaded for 30 frames, the complete ones go to the graphics card and their copies are freed, a few per frame.
static std::vector<Tex *> fresh; static int quiet;
static void settle(int budget)
{
    if (++quiet <= 30 || fresh.empty()) return;
    static int said, n; static double mb;
    while (!fresh.empty() && budget > 0) {
        Tex *t = fresh.back(); fresh.pop_back(); t->waiting = false; UINT l = t->t->GetLevelCount(); if (!t->sys || !t->dirty || t->locks != (int)l) continue; // drawn already, or not a picture that was written once from start to end
        int b = blocks(t->fmt, t->w, t->h, 0, 0) * 4 / 3; t->use(); budget -= b; n++; mb += b / 1048576.; }
    if (fresh.empty() && n) { if (said++ < 12) logline("gfx: %d pictures went to the graphics card, %.0f MB of memory free again", n, mb); n = 0; mb = 0; }
}
static void forget(Tex *t) { for (size_t i = 0; i < fresh.size(); i++) if (fresh[i] == t) { fresh[i] = fresh.back(); fresh.pop_back(); return; } }
void Tex::need() { if (!sys && pool8 == D3DPOOL_MANAGED && ex) { dev->d->CreateTexture(w, h, t->GetLevelCount(), 0, fmt, D3DPOOL_SYSTEMMEM, &sys, 0); if (relocks++ < 20) logline("gfx: texture %ux%u written again after use (%d)", w, h, locks); } }
IDirect3DBaseTexture9 *Tex::use() { if (dirty) { dirty = false; HRESULT r = dev->d->UpdateTexture(sys, t); if (r) logline("gfx: texture copy failed %08lx (%ux%u)", r, w, h); sent = true; if (locks <= (int)t->GetLevelCount() && w * h > 256 * 256) { sys->Release(); sys = 0; for (size_t i = 0; i < lv.size(); i++) if (lv[i] && lv[i]->s) { lv[i]->s->Release(); lv[i]->s = 0; } } } return t; }
DWORD Tex::SetLOD(DWORD v) { DWORD o = lod; lod = v; if (!ex) t->SetLOD(v); return o; }
HRESULT Tex::GetLevelDesc(UINT l, d8::D3DSURFACE_DESC *d) { D3DSURFACE_DESC a; HRESULT r = t->GetLevelDesc(l, &a); if (!r) { a.Width /= k; a.Height /= k; desc(a, d); d->Pool = (d8::D3DPOOL)pool8; d->Usage = usage; } return r; }
HRESULT Tex::GetSurfaceLevel(UINT l, d8::IDirect3DSurface8 **o)
{
    if (l >= lv.size()) return D3DERR_INVALIDCALL;
    if (!lv[l]) { Surf *x = new Surf; x->dev = dev; x->s = 0; x->owner = (d8::IDirect3DTexture8 *)this; x->tex = this; x->level = l; if (!(pool8 == D3DPOOL_MANAGED && ex)) t->GetSurfaceLevel(l, &x->s); lv[l] = x; }
    lv[l]->AddRef(); *o = lv[l]; return 0;
}
HRESULT Tex::LockRect(UINT l, d8::D3DLOCKED_RECT *o, const RECT *r, DWORD f)
{
    need(); if (sent && sys) locks++; else if (!sent) locks++;
    if (waiting) { quiet = 0; if (LIVE && locks > (int)t->GetLevelCount()) ONCE(40, "gfx: %ux%u format %x level %u opened again before use (%d of %u, flags %lx)", w, h, fmt, l, locks, (unsigned)t->GetLevelCount(), f); }
    IDirect3DTexture9 *x = sys ? sys : t; if (!sys && pool8 != D3DPOOL_DEFAULT) f &= ~0u; if (sys) f &= ~D3DLOCK_DISCARD;
    HRESULT e = x->LockRect(l, (D3DLOCKED_RECT *)o, r, f); if (e) logline("gfx: lock %ux%u level %u flags %lx: %08lx", w, h, l, f, e); if (sys && !(f & D3DLOCK_READONLY)) dirty = true; return e;
}
HRESULT Tex::UnlockRect(UINT l) { return (sys ? sys : t)->UnlockRect(l); }
Cube::~Cube() { for (size_t i = 0; i < lv.size(); i++) if (lv[i]) { lv[i]->owner = 0; delete lv[i]; } for (int i = 0; i < 8; i++) if (dev->tex[i] == (d8::IDirect3DBaseTexture8 *)this) { dev->tex[i] = 0; dev->st[i] = 0; dev->d->SetTexture(i, 0); } t->Release(); }
HRESULT Cube::GetLevelDesc(UINT l, d8::D3DSURFACE_DESC *d) { D3DSURFACE_DESC a; HRESULT r = t->GetLevelDesc(l, &a); if (!r) desc(a, d); return r; }
HRESULT Cube::GetCubeMapSurface(d8::D3DCUBEMAP_FACES f, UINT l, d8::IDirect3DSurface8 **o) { size_t k = f * t->GetLevelCount() + l; if (k >= lv.size()) return D3DERR_INVALIDCALL; if (!lv[k]) { Surf *x = new Surf; x->dev = dev; x->owner = (d8::IDirect3DCubeTexture8 *)this; t->GetCubeMapSurface((D3DCUBEMAP_FACES)f, l, &x->s); lv[k] = x; } lv[k]->AddRef(); *o = lv[k]; return 0; }
HRESULT Vol::GetLevelDesc(UINT l, d8::D3DVOLUME_DESC *d) { D3DVOLUME_DESC a; HRESULT r = t->GetLevelDesc(l, &a); if (!r) { d->Format = (d8::D3DFORMAT)a.Format; d->Type = (d8::D3DRESOURCETYPE)a.Type; d->Usage = a.Usage; d->Pool = (d8::D3DPOOL)a.Pool; d->Width = a.Width; d->Height = a.Height; d->Depth = a.Depth; d->Size = a.Depth * blocks(a.Format, a.Width, a.Height, 0, 0); } return r; }
// a 32-bit game has 2 GB for everything; when that gets tight, the ground stays at its own size
static bool room() { MEMORYSTATUSEX m = { sizeof m }; GlobalMemoryStatusEx(&m); bool ok = m.ullAvailVirtual > 552u << 20; if (!ok) ONCE(1, "gfx: memory is getting tight (%u MB left), smaller ground pictures", (unsigned)(m.ullAvailVirtual >> 20)); return ok; }
HRESULT Dev::CreateTexture(UINT w, UINT h, UINT l, DWORD u, d8::D3DFORMAT f, d8::D3DPOOL p, d8::IDirect3DTexture8 **o)
{
    D3DPOOL q = (D3DPOOL)p; bool split = ex && q == D3DPOOL_MANAGED; Tex *t = new Tex; BORN(0, t); t->dev = this; t->t = 0; bool target = u & D3DUSAGE_RENDERTARGET; if (target && w <= 512 && h <= 512 && w >= 32) t->k = room() ? rtk : 1; if (target && gset.trace) logline("gfx: target texture %ux%u, %u levels, x%u", w, h, l, t->k); HRESULT r = d->CreateTexture(w * t->k, h * t->k, t->k > 1 && l == 1 ? 0 : l, t->k > 1 && l == 1 ? u | D3DUSAGE_AUTOGENMIPMAP : u, (D3DFORMAT)f, split ? D3DPOOL_DEFAULT : q, &t->t, 0);
    if (!r && split) r = d->CreateTexture(w, h, l, 0, (D3DFORMAT)f, D3DPOOL_SYSTEMMEM, &t->sys, 0);
    if (r) { logline("gfx: texture %ux%u levels %u usage %lx format %x pool %d: %08lx", w, h, l, u, f, p, r); delete t; return r; }
    t->pool8 = q; t->usage = u; t->w = w; t->h = h; t->fmt = (D3DFORMAT)f; t->lv.resize(t->t->GetLevelCount()); if (split && w * h > 256 * 256 && t->t->GetLevelCount() > 1) { t->waiting = true; fresh.push_back(t); quiet = 0; } *o = t; return 0;
}
static Stage *stage_of(d8::IDirect3DBaseTexture8 *t) { if (!t) return 0; switch (t->GetType()) { case d8::D3DRTYPE_TEXTURE: return static_cast<Tex *>(static_cast<d8::IDirect3DTexture8 *>(t)); case d8::D3DRTYPE_CUBETEXTURE: return static_cast<Cube *>(static_cast<d8::IDirect3DCubeTexture8 *>(t)); default: return static_cast<Vol *>(static_cast<d8::IDirect3DVolumeTexture8 *>(t)); } }
HRESULT Dev::SetTexture(DWORD s, d8::IDirect3DBaseTexture8 *t)
{
    if (s >= 8) return D3DERR_INVALIDCALL;
    tex[s] = t; st[s] = stage_of(t); if (ex && t) { DWORD m = t->GetLOD(); if (m < gamemip[s]) m = gamemip[s]; d->SetSamplerState(s, D3DSAMP_MAXMIPLEVEL, m); }
    if (t && t->GetType() == d8::D3DRTYPE_TEXTURE && static_cast<Tex *>(st[s])->k > 1) d->SetSamplerState(s, D3DSAMP_MIPFILTER, static_cast<Tex *>(st[s])->edged ? D3DTEXF_NONE : D3DTEXF_LINEAR), big[s] = true; else if (big[s]) { big[s] = false; d->SetSamplerState(s, D3DSAMP_MIPFILTER, tss[s][18] == 1 ? 2 : tss[s][18]); }
    return d->SetTexture(s, st[s] ? st[s]->use() : 0);
}
HRESULT Dev::UpdateTexture(d8::IDirect3DBaseTexture8 *a, d8::IDirect3DBaseTexture8 *b) { Stage *x = stage_of(a), *y = stage_of(b); if (!x || !y) return D3DERR_INVALIDCALL; return d->UpdateTexture(x->use(), y->use()); }
HRESULT Dev::SetTextureStageState(DWORD s, d8::D3DTEXTURESTAGESTATETYPE t, DWORD v)
{
    if (s >= 8 || t >= 32) return D3DERR_INVALIDCALL;
    tss[s][t] = v;
    switch ((int)t) {
    case 13: return d->SetSamplerState(s, D3DSAMP_ADDRESSU, v); case 14: return d->SetSamplerState(s, D3DSAMP_ADDRESSV, v); case 25: return d->SetSamplerState(s, D3DSAMP_ADDRESSW, v);
    case 15: return d->SetSamplerState(s, D3DSAMP_BORDERCOLOR, v); case 16: return d->SetSamplerState(s, D3DSAMP_MAGFILTER, v > 2 ? (v == 3 ? D3DTEXF_ANISOTROPIC : D3DTEXF_LINEAR) : v);
    case 17: d->SetSamplerState(s, D3DSAMP_MAXANISOTROPY, 16); return d->SetSamplerState(s, D3DSAMP_MINFILTER, v == 2 ? D3DTEXF_ANISOTROPIC : v > 3 ? D3DTEXF_LINEAR : v); // slanted surfaces stay sharp
    case 18: if (big[s]) return 0; return d->SetSamplerState(s, D3DSAMP_MIPFILTER, v == 1 ? D3DTEXF_LINEAR : v); case 19: return d->SetSamplerState(s, D3DSAMP_MIPMAPLODBIAS, v);
    case 20: gamemip[s] = v; return d->SetSamplerState(s, D3DSAMP_MAXMIPLEVEL, v); case 21: return 0;
    default: return d->SetTextureStageState(s, (D3DTEXTURESTAGESTATETYPE)t, v); }
}
HRESULT Dev::SetRenderState(d8::D3DRENDERSTATETYPE s, DWORD v)
{
    switch ((int)s) {
    case 47: { zbias = v; float f = v * -5e-6f; return d->SetRenderState(D3DRS_DEPTHBIAS, *(DWORD *)&f); }
    case 10: case 30: case 153: case 164: return 0; case 40: return d->SetRenderState(D3DRS_ANTIALIASEDLINEENABLE, v);
    case 7: rs_z = v; break; case 28: rs_fog = v; break; }
    return d->SetRenderState((D3DRENDERSTATETYPE)s, v);
}
HRESULT Dev::CreateVertexShader(const DWORD *decl, const DWORD *f, DWORD *h, DWORD u)
{
    VS *v = new VS; std::vector<D3DVERTEXELEMENT9> e; DWORD mask; UINT n = read_decl(decl, e, &v->consts, &mask); v->decl.assign(decl, decl + n);
    HRESULT r = d->CreateVertexDeclaration(e.data(), &v->d);
    if (!r && f) {
        UINT l = code_len(f); v->code.assign(f, f + l); std::vector<DWORD> c; c.push_back(0xFFFE0101);
        for (DWORD k = 0; k < 17; k++) if (mask >> k & 1 && k < 16) { c.push_back(0x1F); c.push_back(0x80000000 | use_of[k][0] | (DWORD)use_of[k][1] << 16); c.push_back(0x900F0000 | k); }
        c.insert(c.end(), f + 1, f + l); modern_fog(c); if (gset.trace) save_code("vs", vs.size(), c.data(), c.size()); r = d->CreateVertexShader(c.data(), &v->s);
    }
    if (r) logline("gfx: vertex shader %u (%08lx, inputs %lx, %u constants): %08lx", (unsigned)vs.size(), f ? f[0] : 0, mask, (unsigned)v->consts.size(), r);
    if (r) { delete v; return r; }
    *h = vs.size() * 2 + 1; if (vs.empty()) { vs.push_back(0); *h = 3; } vs.push_back(v); return 0;
}
HRESULT Dev::SetVertexShader(DWORD h)
{
    vsh = h;
    if (!(h & 1)) { d->SetVertexShader(0); return d->SetFVF(h); }
    DWORD i = h >> 1; if (i >= vs.size() || !vs[i]) return D3DERR_INVALIDCALL; VS *v = vs[i];
    d->SetVertexDeclaration(v->d); HRESULT r = d->SetVertexShader(v->s);
    for (size_t k = 0; k + 1 < v->consts.size(); k += 2 + v->consts[k + 1] * 4) d->SetVertexShaderConstantF(v->consts[k], (const float *)&v->consts[k + 2], v->consts[k + 1]);
    return r;
}
bool Dev::flat_on()
{
    if ((vsh & 1) || (vsh & 0xE) != 4) return false; float f = target_k(); if (f == 1) return false;
    int t = (vsh >> 8) & 15, r_ = t; if (!((tss[0][11] | tss[1][11] | tss[2][11]) & 7) || (tss[0][1] != 1 && tss[1][1] == 1 && !(tss[0][11] & 7))) r_ = t > 1 ? 1 : t; /* the unused second position holds rubbish: don't read it */ int i = (vsh & 0x40 ? 6 : 0) + (vsh & 0x80 ? 3 : 0) + (r_ > 2 ? 2 : r_); bool many = t >= 3 && (vsh & 0xC0) == 0xC0 && flatn[t > 3]; if (!many && !flat[i]) return false; if (t >= 3 && !many) ONCE(3, "gfx: flat shape %lx with %d coordinates", vsh, t);
    float W = on_main() ? iw : rt->tex->w * rt->tex->k, H = on_main() ? ih : rt->tex->h * rt->tex->k, o = on_main() ? .5f * f - .5f : -.5f, c[8] = { 2 * f / W, -2 * f / H, o * 2 / W - 1, 1 - o * 2 / H, (tss[0][11] & 7) ? 1.f : 0.f, (tss[1][11] & 7) ? 1.f : 0.f, (tss[2][11] & 7) ? 1.f : 0.f, on_main() ? 0.f : 1.f };
    // the card may only skip this shader for "already on screen" points, so they are declared as ordinary ones
    static std::map<DWORD, IDirect3DVertexDeclaration9 *> decl; IDirect3DVertexDeclaration9 *&x = decl[vsh];
    if (!x) { std::vector<D3DVERTEXELEMENT9> e; WORD at = 16; D3DVERTEXELEMENT9 v = { 0, 0, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_POSITION, 0 }; e.push_back(v); if (vsh & 0x20) at += 4;
        for (int k = 0; k < 2; k++) if (vsh & (0x40 << k)) { D3DVERTEXELEMENT9 y = { 0, at, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, (BYTE)k }; e.push_back(y); at += 4; }
        for (int k = 0; k < t; k++) { static const BYTE n[4] = { 2, 3, 4, 1 }; int m = n[(vsh >> (16 + k * 2)) & 3]; D3DVERTEXELEMENT9 y = { 0, at, (BYTE)(m - 1), 0, D3DDECLUSAGE_TEXCOORD, (BYTE)k }; e.push_back(y); at += m * 4; }
        D3DVERTEXELEMENT9 z = D3DDECL_END(); e.push_back(z); if (d->CreateVertexDeclaration(e.data(), &x)) return false; }
    for (int k = 0; k < 3; k++) if (tss[k][16] == 1) d->SetSamplerState(k, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    d->SetVertexDeclaration(x); d->SetVertexShader(many ? flatn[t > 3] : flat[i]); d->SetVertexShaderConstantF(250, c, 2); return true;
}
void Dev::pre(const char *what, UINT n)
{
    draws++;
#ifdef LIVECOUNT
    cprim += n;
#endif
    if (on_main()) {
        // The HUD is flat, plain and without fog. Other flat things (water!) belong to the world.
        bool flat3 = !(vsh & 1) && (vsh & 0xE) == 4, hud = flat3 && vsh == 0x2c4 && !psh && !rs_fog;
        if (!hud) {
            if (done3d && !flat2d && vp.Width > w / 2 && rs_z) { // a part of the world after the HUD had begun: back to the world, finish again later, and remember it for the next frames
                drawnlate++; need = seg; done3d = false; d->SetRenderTarget(0, bb->s); d->SetDepthStencilSurface(zz->s); viewport(); }
            if (!flat3) { if (!done3d) { drawn3d++; if (vp.Width > w / 2) { if (vp.MaxZ < .5f) { fr.gun = cur_proj; fr.gunz = vp.MaxZ; fr.havegun = true; } else if (cur_proj._34 == 1) { fr.proj = cur_proj; fr.view = cur_view; fr.maxz = vp.MaxZ; fr.have = true; } } } else if (rs_z) latez++; }
            if (vsh == 0x242 && !done3d && vp.Width > w / 2 && vp.MaxZ > .5f) { if (!ground) { static const D3DRENDERSTATETYPE k[7] = { D3DRS_FOGENABLE, D3DRS_FOGCOLOR, D3DRS_FOGSTART, D3DRS_FOGEND, D3DRS_FOGDENSITY, D3DRS_FOGVERTEXMODE, D3DRS_FOGTABLEMODE }; for (int i = 0; i < 7; i++) d->GetRenderState(k[i], &haze[i]); } ground = true; } else if (ground && !planted && !done3d && vsh != 0x242 && vp.Width > w / 2 && vp.MaxZ > .5f && fr.have) { planted = true; if (gset.plants) { plants_draw(d, fr.view, fr.proj, psun, plight, lup, ldown, haze); } }
            inworld = true;
        } else if (drawn3d > 3 && !flat2d) { if (inworld) seg++; inworld = false; if (!done3d && seg > need) main_done(); }
    }
    for (int i = 0; i < 4; i++) if (tex[i]) { Tex *t = dynamic_cast<Tex *>(st[i]); if (t && t->dirty) d->SetTexture(i, t->use()); }
    if (tr) { DWORD z, zw, ab, sb_, db, at, fog, li; d->GetRenderState(D3DRS_ZENABLE, &z); d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_SRCBLEND, &sb_); d->GetRenderState(D3DRS_DESTBLEND, &db); d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_FOGENABLE, &fog); d->GetRenderState(D3DRS_LIGHTING, &li);
        Tex *t = dynamic_cast<Tex *>(st[0]), *t1 = dynamic_cast<Tex *>(st[1]); logline("%s %u vs %lx ps %lu tex %ux%u/%ux%u z%lu w%lu blend%lu %lu/%lu at%lu fog%lu light%lu main%d", what, n, vsh, psh, t ? t->w : 0, t ? t->h : 0, t1 ? t1->w : 0, t1 ? t1->h : 0, z, zw, ab, sb_, db, at, fog, li, on_main()); }
}
static void copy_mem(IDirect3DSurface9 *a, const RECT &r, IDirect3DSurface9 *b, LONG x, LONG y, D3DFORMAT f)
{
    D3DLOCKED_RECT la, lb; if (a->LockRect(&la, 0, D3DLOCK_READONLY)) return; if (b->LockRect(&lb, 0, 0)) { a->UnlockRect(); return; }
    UINT rows, pitch, off, o2, k = (f == D3DFMT_DXT1 || (f >= D3DFMT_DXT2 && f <= D3DFMT_DXT5)) ? 4 : 1; blocks(f, r.right - r.left, r.bottom - r.top, &rows, &pitch); blocks(f, r.left, 1, 0, &off); blocks(f, x, 1, 0, &o2);
    for (UINT i = 0; i < rows; i++) memcpy((BYTE *)lb.pBits + (y / k + i) * lb.Pitch + o2, (BYTE *)la.pBits + (r.top / k + i) * la.Pitch + off, pitch);
    b->UnlockRect(); a->UnlockRect();
}
HRESULT Dev::CopyRects(d8::IDirect3DSurface8 *a8, const RECT *rc, UINT n, d8::IDirect3DSurface8 *b8, const POINT *p)
{
    Surf *a = (Surf *)a8, *b = (Surf *)b8; IDirect3DSurface9 *x = a->s, *y = b->s, *tx = 0, *ty = 0, *tmp = 0, *small_ = 0; HRESULT r = 0;
    if (a->tex && !a->s) { a->tex->need(); (a->tex->sys ? a->tex->sys : a->tex->t)->GetSurfaceLevel(a->level, &tx); x = tx; }
    if (b->tex && !b->s) { b->tex->need(); (b->tex->sys ? b->tex->sys : b->tex->t)->GetSurfaceLevel(b->level, &ty); y = ty; b->tex->dirty = b->tex->sys != 0; b->tex->locks += 99; }
    UINT ka = a->tex && a->tex->k > 1 ? a->tex->k : 1, kb = b->tex && b->tex->k > 1 ? b->tex->k : 1; // pictures that we made larger than the game knows
    D3DSURFACE_DESC da, db; x->GetDesc(&da); y->GetDesc(&db); RECT all = { 0, 0, (LONG)(da.Width / ka), (LONG)(da.Height / ka) }; if (!n || !rc) { n = 1; rc = &all; }
    T("CopyRects %ux%u pool %d -> %ux%u pool %d (%u)", da.Width, da.Height, da.Pool, db.Width, db.Height, db.Pool, n);
    static int said; if (said < 8 && da.Pool == D3DPOOL_DEFAULT) { said++; logline("gfx: copy %ux%u usage %lx pool %d -> %ux%u usage %lx pool %d", da.Width, da.Height, da.Usage, da.Pool, db.Width, db.Height, db.Usage, db.Pool); }
    if (da.Pool == D3DPOOL_DEFAULT && db.Pool != D3DPOOL_DEFAULT) { // from the screen
        if (a == bb && done3d) { x = back; D3DSURFACE_DESC q; x->GetDesc(&q); da.Width = q.Width; da.Height = q.Height; } else if (a == bb && sc != 1 && !flat2d) { fx_copy(fx, color, back); x = back; D3DSURFACE_DESC q; x->GetDesc(&q); da.Width = q.Width; da.Height = q.Height; }
        for (; ka > 1 && !r; ka /= 2) { IDirect3DSurface9 *o = small_; small_ = 0; r = d->CreateRenderTarget(da.Width /= 2, da.Height /= 2, da.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &small_, 0); if (!r) r = d->StretchRect(x, 0, small_, 0, D3DTEXF_LINEAR); if (!r) x = small_; if (o) o->Release(); } // back to the size the game asked for (the picture of a saved game)
        if (!r) r = d->CreateOffscreenPlainSurface(da.Width, da.Height, da.Format, D3DPOOL_SYSTEMMEM, &tmp, 0); if (!r) r = d->GetRenderTargetData(x, tmp); if (!r) x = tmp; da.Pool = D3DPOOL_SYSTEMMEM; }
    for (UINT i = 0; i < n && !r; i++) { POINT q = { rc[i].left, rc[i].top }; if (p) q = p[i]; else if (rc == &all) q.x = q.y = 0;
        if (db.Pool != D3DPOOL_DEFAULT) { // never write past the end, whatever the game asks for
            RECT c = rc[i]; c.right = std::min<LONG>(c.right, da.Width); c.bottom = std::min<LONG>(c.bottom, da.Height); c.right = std::min<LONG>(c.right, c.left + (LONG)db.Width - q.x); c.bottom = std::min<LONG>(c.bottom, c.top + (LONG)db.Height - q.y);
            if (c.left >= 0 && c.top >= 0 && q.x >= 0 && q.y >= 0 && c.right > c.left && c.bottom > c.top) copy_mem(x, c, y, q.x, q.y, da.Format); }
        else if (da.Pool == D3DPOOL_SYSTEMMEM) r = d->UpdateSurface(x, &rc[i], y, &q);
        else { RECT s = rc[i], t = { q.x * (LONG)kb, q.y * (LONG)kb, (q.x + s.right - s.left) * (LONG)kb, (q.y + s.bottom - s.top) * (LONG)kb }; s.left *= ka; s.right *= ka; s.top *= ka; s.bottom *= ka; ONCE(5, "gfx: screen copy %ldx%ld to usage %lx", s.right - s.left, s.bottom - s.top, db.Usage); if (a == bb && rc != &all && !flat2d && !done3d) { s.left *= sc; s.right *= sc; s.top *= sc; s.bottom *= sc; } if (a == bb && rc == &all && sc != 1 && !flat2d) { t.right = db.Width; t.bottom = db.Height; } r = d->StretchRect(x, &s, y, &t, sc != 1 ? D3DTEXF_LINEAR : D3DTEXF_NONE); } }
    if (tmp) tmp->Release(); if (small_) small_->Release(); if (tx) tx->Release(); if (ty) ty->Release(); static int bad; if (r && bad++ < 10) logline("gfx: copy failed %08lx (pools %d %d)", r, da.Pool, db.Pool); return r;
}
IDirect3DSurface9 *Dev::depth_for(IDirect3DSurface9 *z, const D3DSURFACE_DESC &t) // Direct3D 9 needs a depth buffer that is at least as large as the target
{
    D3DSURFACE_DESC q; z->GetDesc(&q); if (q.Width >= t.Width && q.Height >= t.Height) return z;
    if (!spare || spw < t.Width || sph < t.Height) { if (spare) spare->Release(); spare = 0; if (spw < t.Width) spw = t.Width; if (sph < t.Height) sph = t.Height; HRESULT r = d->CreateDepthStencilSurface(spw, sph, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &spare, 0); logline("gfx: larger depth for a target of %ux%u (was %ux%u): %08lx", t.Width, t.Height, q.Width, q.Height, r); if (r) { spare = 0; spw = sph = 0; return 0; } }
    return spare;
}
HRESULT Dev::SetRenderTarget(d8::IDirect3DSurface8 *c, d8::IDirect3DSurface8 *z)
{
    if (c) rt = (Surf *)c; ds = (Surf *)z; D3DSURFACE_DESC q; rt->s->GetDesc(&q); if (gset.trace && rt->tex && !dumpset.count(rt->tex) && dumpset.size() < 90) { int k = dumpset.size(); dumpset[rt->tex] = k; } T("SetRenderTarget main%d %ux%u ds%d", on_main(), q.Width, q.Height, ds != 0);
    bool hud = on_main() && done3d; HRESULT r = d->SetRenderTarget(0, hud ? back : rt->s); if (!r) r = d->SetDepthStencilSurface(ds ? hud ? hz : depth_for(ds->s, q) : 0); if (on_main()) { q.Width = w; q.Height = h; } else if (rt->tex) { q.Width /= rt->tex->k; q.Height /= rt->tex->k; }
    vp.X = vp.Y = 0; vp.Width = q.Width; vp.Height = q.Height; vp.MinZ = 0; vp.MaxZ = 1; if (!r) viewport(); if (r) logline("gfx: render target: %08lx", r); return r;
}
void Dev::drop() { plants_free(); if (fx) fx_free(fx); fx = 0; if (bb) { bb->s->Release(); bb->s = 0; delete bb; bb = 0; } if (zz) { if (zz->s) zz->s->Release(); zz->s = 0; delete zz; zz = 0; } if (color) color->Release(); if (depth) depth->Release(); if (back) back->Release(); if (hz) hz->Release(); if (keep) keep->Release(); if (spare) spare->Release(); spare = 0; spw = sph = 0; hz = 0; keep = 0; color = depth = 0; back = 0; }
HRESULT Dev::targets()
{
    w = pp.BackBufferWidth; h = pp.BackBufferHeight; sc = gset.on ? gset.scale / 100.f : 1; iw = (UINT)(w * sc); ih = (UINT)(h * sc); HRESULT r = d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back);
    if (!r) r = d->CreateTexture(iw, ih, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &color, 0); if (r) return r;
    bb = new Surf; bb->dev = this; color->GetSurfaceLevel(0, &bb->s); zz = new Surf; zz->dev = this; zz->s = 0;
    r = d->CreateTexture(iw, ih, 1, D3DUSAGE_DEPTHSTENCIL, (D3DFORMAT)MAKEFOURCC('I','N','T','Z'), D3DPOOL_DEFAULT, &depth, 0);
    if (!r) depth->GetSurfaceLevel(0, &zz->s); else { logline("gfx: no readable depth (%08lx)", r); depth = 0; r = d->CreateDepthStencilSurface(iw, ih, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &zz->s, 0); }
    d->CreateDepthStencilSurface(w, h, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &hz, 0); static const DWORD *const fc[12] = { code_vf0, code_vf1, code_vf2, code_vf3, code_vf4, code_vf5, code_vf6, code_vf7, code_vf8, code_vf9, code_vf10, code_vf11 }; for (int i = 0; i < 12; i++) if (!flat[i]) d->CreateVertexShader(fc[i], &flat[i]); if (!flatn[0]) d->CreateVertexShader(code_vfn3, &flatn[0]); if (!flatn[1]) d->CreateVertexShader(code_vfn4, &flatn[1]); rtk = gset.ground < 1 ? 1 : gset.ground > 4 ? 4 : gset.ground; fx = fx_new(d, w, h, iw, ih); rt = bb; ds = zz; d->SetRenderTarget(0, bb->s); d->SetDepthStencilSurface(zz->s); vp.X = vp.Y = 0; vp.Width = w; vp.Height = h; vp.MinZ = 0; vp.MaxZ = 1; viewport(); done3d = false;
    d->Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1, 0); logline("gfx: picture %ux%u, drawn at %ux%u: %08lx", w, h, iw, ih, r); return r;
}
static void params(const d8::D3DPRESENT_PARAMETERS *p, D3DPRESENT_PARAMETERS &q, HWND w)
{
    memset(&q, 0, sizeof q); q.BackBufferWidth = p->BackBufferWidth; q.BackBufferHeight = p->BackBufferHeight; q.BackBufferFormat = p->BackBufferFormat == 21 || p->BackBufferFormat == 22 ? D3DFMT_X8R8G8B8 : (D3DFORMAT)p->BackBufferFormat; q.BackBufferCount = p->BackBufferCount ? p->BackBufferCount : 1;
    q.SwapEffect = D3DSWAPEFFECT_DISCARD; q.hDeviceWindow = p->hDeviceWindow ? p->hDeviceWindow : w; q.Windowed = p->Windowed; q.EnableAutoDepthStencil = FALSE; q.FullScreen_RefreshRateInHz = p->Windowed ? 0 : p->FullScreen_RefreshRateInHz;
    q.PresentationInterval = p->FullScreen_PresentationInterval == 0x80000000 || p->Windowed ? D3DPRESENT_INTERVAL_IMMEDIATE : p->FullScreen_PresentationInterval;
    if (!q.BackBufferWidth) { RECT r; GetClientRect(q.hDeviceWindow, &r); q.BackBufferWidth = r.right; q.BackBufferHeight = r.bottom; }
}
HRESULT D3D::CreateDevice(UINT a, d8::D3DDEVTYPE t, HWND w, DWORD f, d8::D3DPRESENT_PARAMETERS *p, d8::IDirect3DDevice8 **o)
{
    Dev *v = new Dev; v->dev = v; params(p, v->pp, w); HRESULT r = E_FAIL; IDirect3DDevice9Ex *dx = 0; f = (f & ~(D3DCREATE_MIXED_VERTEXPROCESSING | D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_PUREDEVICE)) | D3DCREATE_HARDWARE_VERTEXPROCESSING ;
    if (x) { D3DDISPLAYMODEEX m = { sizeof m, v->pp.BackBufferWidth, v->pp.BackBufferHeight, v->pp.FullScreen_RefreshRateInHz, v->pp.BackBufferFormat, D3DSCANLINEORDERING_PROGRESSIVE }; r = x->CreateDeviceEx(a, (D3DDEVTYPE)t, w, f, &v->pp, v->pp.Windowed ? 0 : &m, &dx); v->d = dx; ex = !r; if (r) logline("gfx: extended device: %08lx", r); }
    if (r) r = d->CreateDevice(a, (D3DDEVTYPE)t, w, f, &v->pp, &v->d);
    if (r) { logline("gfx: device: %08lx", r); v->d = 0; return r; } // (left alone: nothing to clean up)
    v->top = this; AddRef(); r = v->targets(); if (r && gset.scale > 100) { logline("gfx: not enough room for %d%%, using 100%%", gset.scale); gset.scale = 100; v->drop(); r = v->targets(); } if (r) return r;
    for (int i = 0; i < 8; i++) for (int k = 1; k < 29; k++) { static const DWORD def[29] = { 0,1,2,1,1,2,1,0,0,0,0,0,0,1,1,0,1,1,0,0,0,1,0,0,0,1,1,1,1 }; v->tss[i][k] = k == 11 ? i : k == 1 && i == 0 ? 4 : k == 4 && i == 0 ? 2 : def[k]; }
    if (dx) dx->SetMaximumFrameLatency(2); p->BackBufferWidth = v->pp.BackBufferWidth; p->BackBufferHeight = v->pp.BackBufferHeight; *o = v; return 0;
}
HRESULT Dev::Reset(d8::D3DPRESENT_PARAMETERS *p) { D3DPRESENT_PARAMETERS q; params(p, q, pp.hDeviceWindow); drop(); d->SetRenderTarget(0, 0); d->SetDepthStencilSurface(0); HRESULT r; if (ex) { D3DDISPLAYMODEEX m = { sizeof m, q.BackBufferWidth, q.BackBufferHeight, q.FullScreen_RefreshRateInHz, q.BackBufferFormat, D3DSCANLINEORDERING_PROGRESSIVE }; r = ((IDirect3DDevice9Ex *)d)->ResetEx(&q, q.Windowed ? 0 : &m); } else r = d->Reset(&q); logline("gfx: reset: %08lx", r); if (r) return r; pp = q; return targets(); }
static void dump(Dev *v, Tex *t, int i) // for testing: what is in this target
{ IDirect3DSurface9 *a = 0, *b = 0; t->t->GetSurfaceLevel(0, &a); D3DSURFACE_DESC q; a->GetDesc(&q); v->d->CreateOffscreenPlainSurface(q.Width, q.Height, q.Format, D3DPOOL_SYSTEMMEM, &b, 0); v->d->GetRenderTargetData(a, b); D3DLOCKED_RECT l; if (!b->LockRect(&l, 0, 0)) { char n[64]; snprintf(n, 64, "dump%02d_%u.raw", i, q.Width); FILE *f = fopen(n, "wb"); for (UINT y = 0; y < q.Height; y++) fwrite((BYTE *)l.pBits + y * l.Pitch, 4, q.Width, f); fclose(f); b->UnlockRect(); } b->Release(); a->Release(); }
void Dev::main_done() // the world is ready, the HUD comes next: finish the picture and let the HUD draw on the real screen
{
    if (done3d) return;
    T("== world done, %u draws", drawn3d); if (keep) keep->Capture(); else d->CreateStateBlock(D3DSBT_ALL, &keep);
    if (gset.look | gset.ao | gset.bloom | gset.sharp | gset.smooth) fx_run(fx, color, depth, back, fr); else fx_copy(fx, color, back);
    done3d = true; d->SetRenderTarget(0, back); d->SetDepthStencilSurface(hz); D3DVIEWPORT9 v = { 0, 0, w, h, 0, 1 }; d->SetViewport(&v); d->Clear(0, 0, D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1, 0); if (keep) keep->Apply(); viewport();
}
HRESULT Dev::Present(const RECT *a, const RECT *b, HWND wnd, const RGNDATA *r)
{
    T("Present"); Surf *ort = rt, *ods = ds; rt = bb;
    if (drawnlate) ONCE(12, "gfx: a part of the world came after the HUD (%u times, %u small ones), frame %u", drawnlate, latez, frame);
    if (!done3d && need && drawn3d > 3 && !flat2d) need = seg ? seg - 1 : 0; seg = 0; inworld = false;
    if (!done3d) { if (drawn3d > 3 && !flat2d) main_done(); else if (flat2d && sc != 1) { RECT q = { 0, 0, (LONG)w, (LONG)h }; HRESULT c = d->StretchRect(bb->s, &q, back, 0, D3DTEXF_NONE); if (c) ONCE(3, "gfx: menu copy %08lx", c); } else { if (keep) keep->Capture(); else d->CreateStateBlock(D3DSBT_ALL, &keep); fx_copy(fx, color, back); if (keep) keep->Apply(); } }
#ifdef LIVECOUNT
    { static UINT k, a, b; a += draws; b += cprim; cprim = 0; if (++k % 4 == 0) { if (b > 40000) logline("work: %u draws, %u shapes in a picture", a / 4, b / 4); a = b = 0; } }
#endif
    HRESULT e = d->Present(0, 0, wnd, 0); frame++; settle(16 << 20); static bool dumped; static int left = 0, once = 0; if (gset.trace && drawn3d > 5 && ++once == 25) left = 1; tr = left > 0; if (left > 0) left--; if (left == 0 && once >= 27 && !dumped && gset.trace) { for (auto &x : dumpset) dump(this, x.first, x.second); dumped = true; } if (tr) logline("---- frame %u, %u draws before", frame, draws); draws = 0; if (nl[0] + nl[1] + nl[2] > 0) { memcpy(psun, ns, 12); memcpy(plight, nl, 12); nl[0] = nl[1] = nl[2] = 0; } planted = ground = hemi[0] = hemi[1] = false; flat2d = drawn3d <= 3; drawn3d = drawnlate = latez = 0; done3d = false; fr.havegun = fr.have = false; fr.light[0] = fr.light[1] = fr.light[2] = 0;
    rt = ort; ds = ods; D3DSURFACE_DESC q; rt->s->GetDesc(&q); d->SetRenderTarget(0, rt->s); d->SetDepthStencilSurface(ds ? depth_for(ds->s, q) : 0); viewport(); return FAILED(e) ? e : 0; // (Windows also has "fine, but nobody sees it": the old game would take that for an error)
}
extern "C" void *gfx_create(void)
{
    HMODULE m = LoadLibraryA("d3d9.dll"); if (!m) return 0; HRESULT (WINAPI *cx)(UINT, IDirect3D9Ex **) = (HRESULT (WINAPI *)(UINT, IDirect3D9Ex **))GetProcAddress(m, "Direct3DCreate9Ex"); IDirect3D9 *(WINAPI *c)(UINT) = (IDirect3D9 *(WINAPI *)(UINT))GetProcAddress(m, "Direct3DCreate9");
    D3D *t = new D3D; t->dev = 0; t->d = 0; if (cx && !cx(32, &t->x)) t->d = t->x; else { t->x = 0; if (c) t->d = c(32); } if (!t->d) return 0; logline("gfx: own graphics layer on (%s)", t->x ? "extended" : "normal"); return (d8::IDirect3D8 *)t;
}
extern "C" void gfx_settings(const char *ini)
{
    #define G(n, d) (int)GetPrivateProfileIntA("Graphics", n, d, ini)
    gset.on = G("Shaders", 1); gset.light = G("Light", 1); gset.ao = G("Shade", 1); gset.bloom = G("Glow", 1); gset.look = G("Color", 1); gset.sharp = G("Sharp", 1); gset.smooth = G("Smooth", 1); gset.scale = G("Scale", 100); if (gset.scale < 100) gset.scale = 100; if (gset.scale > 200) gset.scale = 200; gset.trace = G("Trace", 0); gset.ground = G("Ground", 4); gset.plants = G("Plants", 2);
}
extern "C" int gset_on(void) { return gset.on; }
#ifdef LIVECOUNT
std::set<void *> alive[4];
extern "C" void count_alive(void)
{
    double m[4] = {}; int own = 0; std::map<std::string, int> kinds;
    for (void *p : alive[0]) { Tex *t = (Tex *)p; if (!t->t) continue; for (UINT l = 0; l < t->t->GetLevelCount(); l++) { D3DSURFACE_DESC q; t->t->GetLevelDesc(l, &q); UINT b = blocks(q.Format, q.Width, q.Height, 0, 0); m[0] += b; if (t->sys) m[1] += b; } if (t->sys) own++; }
    static int listed; if (alive[0].size() > 400 && !fresh.size() && listed++ < 2) { for (void *p : alive[0]) { Tex *t = (Tex *)p; if (t->sys && t->w * t->h > 256 * 256) { char k[80]; snprintf(k, 80, "%ux%u format %x, %d levels, %s%s", t->w, t->h, t->fmt, (int)t->t->GetLevelCount(), t->dirty ? "not drawn yet" : "drawn", t->locks > (int)t->t->GetLevelCount() ? ", written more than once" : t->locks < (int)t->t->GetLevelCount() ? ", not complete" : ""); kinds[k]++; } } for (auto &x : kinds) logline("  copy kept: %4d x %s", x.second, x.first.c_str()); }
    for (void *p : alive[1]) { D3DVERTEXBUFFER_DESC q; ((VB *)p)->b->GetDesc(&q); m[2] += q.Size; } for (void *p : alive[2]) { D3DINDEXBUFFER_DESC q; ((IB *)p)->b->GetDesc(&q); m[3] += q.Size; }
    logline("alive: %d textures %.0f MB (%d with a copy, %.0f MB), %d vertex buffers %.1f MB, %d index buffers %.1f MB, %d surfaces", (int)alive[0].size(), m[0] / 1048576, own, m[1] / 1048576, (int)alive[1].size(), m[2] / 1048576, (int)alive[2].size(), m[3] / 1048576, (int)alive[3].size());
}
#endif
