// The game talks to Direct3D 8 (from 2000). This layer answers those calls and does the work with Direct3D 9,
// so that the picture can be finished with real shaders (see effects.cpp). Own code, written for this project.
#pragma once
#include <windows.h>
#include <d3d9.h>
#undef D3D_SDK_VERSION
#undef D3DCS_ALL
#undef D3DSTREAMSOURCE_INDEXEDDATA
#pragma GCC diagnostic ignored "-Wnon-virtual-dtor"
namespace d8 {
#include <d3d8.h>
}
#include <vector>
extern "C" void logline(const char *f, ...);
struct Dev; struct Tex;
#ifdef LIVECOUNT
#include <set>
extern std::set<void *> alive[4]; // test version: every object that still exists (0 textures, 1 vertex, 2 index buffers, 3 surfaces)
#define BORN(k, p) alive[k].insert((void *)(p))
#define GONE(k, p) alive[k].erase((void *)(p))
#else
#define BORN(k, p)
#define GONE(k, p)
#endif
template<class I> struct Obj : I { ULONG n = 1; Dev *dev; virtual ~Obj() {} // the destructor comes after all methods of the interface
    STDMETHOD(QueryInterface)(REFIID, void **o) { *o = this; this->AddRef(); return 0; }
    STDMETHOD_(ULONG, AddRef)() { return ++n; }
    STDMETHOD_(ULONG, Release)() { ULONG r = --n; if (!r) delete this; return r; } };
template<class I> struct Res : Obj<I> {
    virtual IDirect3DResource9 *res() = 0;
    STDMETHOD(GetDevice)(d8::IDirect3DDevice8 **o);
    STDMETHOD(SetPrivateData)(REFGUID g, const void *d, DWORD s, DWORD f) { return res()->SetPrivateData(g, d, s, f); }
    STDMETHOD(GetPrivateData)(REFGUID g, void *d, DWORD *s) { return res()->GetPrivateData(g, d, s); }
    STDMETHOD(FreePrivateData)(REFGUID g) { return res()->FreePrivateData(g); }
    STDMETHOD_(DWORD, SetPriority)(DWORD p) { return res()->SetPriority(p); }
    STDMETHOD_(DWORD, GetPriority)() { return res()->GetPriority(); }
    STDMETHOD_(void, PreLoad)() { res()->PreLoad(); } };
struct Surf : Obj<d8::IDirect3DSurface8> { IDirect3DSurface9 *s; IUnknown *owner = 0; Tex *tex = 0; int level = 0; Surf() { BORN(3, this); } ~Surf() { GONE(3, this); if (s) s->Release(); }
    STDMETHOD_(ULONG, AddRef)() { return owner ? owner->AddRef() : ++n; }
    STDMETHOD_(ULONG, Release)() { if (owner) return owner->Release(); ULONG r = --n; if (!r) delete this; return r; }
    STDMETHOD(GetDevice)(d8::IDirect3DDevice8 **o);
    STDMETHOD(SetPrivateData)(REFGUID g, const void *d, DWORD z, DWORD f) { return s->SetPrivateData(g, d, z, f); }
    STDMETHOD(GetPrivateData)(REFGUID g, void *d, DWORD *z) { return s->GetPrivateData(g, d, z); }
    STDMETHOD(FreePrivateData)(REFGUID g) { return s->FreePrivateData(g); }
    STDMETHOD(GetContainer)(REFIID, void **o) { *o = 0; if (!owner) return E_NOINTERFACE; owner->AddRef(); *o = owner; return 0; }
    STDMETHOD(GetDesc)(d8::D3DSURFACE_DESC *d);
    STDMETHOD(LockRect)(d8::D3DLOCKED_RECT *l, const RECT *r, DWORD f);
    STDMETHOD(UnlockRect)(); };
struct Dev;
template<class I, d8::D3DRESOURCETYPE K> struct BaseTex : Res<I> {
    STDMETHOD_(d8::D3DRESOURCETYPE, GetType)() { return K; }
    virtual IDirect3DBaseTexture9 *base() = 0; IDirect3DResource9 *res() { return base(); }
    STDMETHOD_(DWORD, SetLOD)(DWORD v) { return base()->SetLOD(v); }
    STDMETHOD_(DWORD, GetLOD)() { return base()->GetLOD(); }
    STDMETHOD_(DWORD, GetLevelCount)() { return base()->GetLevelCount(); } };
// common part, so that a stage can hold any kind
struct Stage { virtual IDirect3DBaseTexture9 *use() = 0; };
struct Tex : BaseTex<d8::IDirect3DTexture8, d8::D3DRTYPE_TEXTURE>, Stage { IDirect3DTexture9 *t; IDirect3DTexture9 *sys = 0; bool dirty = false, sent = false, waiting = false /* its copy goes as soon as loading is done */, edged = false; /* edged: has a border line, so no smaller versions of it */ int locks = 0; DWORD usage = 0, lod = 0; D3DPOOL pool8; UINT w, h, k = 1; /* k: how many times larger it really is */ D3DFORMAT fmt; std::vector<Surf *> lv;
    ~Tex(); IDirect3DBaseTexture9 *base() { return t; } IDirect3DBaseTexture9 *use(); void need();
    STDMETHOD_(DWORD, SetLOD)(DWORD v); STDMETHOD_(DWORD, GetLOD)() { return lod; }
    STDMETHOD(GetLevelDesc)(UINT l, d8::D3DSURFACE_DESC *d); STDMETHOD(GetSurfaceLevel)(UINT l, d8::IDirect3DSurface8 **o);
    STDMETHOD(LockRect)(UINT l, d8::D3DLOCKED_RECT *o, const RECT *r, DWORD f); STDMETHOD(UnlockRect)(UINT l); STDMETHOD(AddDirtyRect)(const RECT *r) { return t->AddDirtyRect(r); } };
struct Cube : BaseTex<d8::IDirect3DCubeTexture8, d8::D3DRTYPE_CUBETEXTURE>, Stage { IDirect3DCubeTexture9 *t; std::vector<Surf *> lv; ~Cube(); IDirect3DBaseTexture9 *base() { return t; } IDirect3DBaseTexture9 *use() { return t; }
    STDMETHOD(GetLevelDesc)(UINT l, d8::D3DSURFACE_DESC *d); STDMETHOD(GetCubeMapSurface)(d8::D3DCUBEMAP_FACES f, UINT l, d8::IDirect3DSurface8 **o);
    STDMETHOD(LockRect)(d8::D3DCUBEMAP_FACES f, UINT l, d8::D3DLOCKED_RECT *o, const RECT *r, DWORD g) { return t->LockRect((D3DCUBEMAP_FACES)f, l, (D3DLOCKED_RECT *)o, r, g); }
    STDMETHOD(UnlockRect)(d8::D3DCUBEMAP_FACES f, UINT l) { return t->UnlockRect((D3DCUBEMAP_FACES)f, l); } STDMETHOD(AddDirtyRect)(d8::D3DCUBEMAP_FACES f, const RECT *r) { return t->AddDirtyRect((D3DCUBEMAP_FACES)f, r); } };
struct Vol : BaseTex<d8::IDirect3DVolumeTexture8, d8::D3DRTYPE_VOLUMETEXTURE>, Stage { IDirect3DVolumeTexture9 *t; ~Vol() { t->Release(); } IDirect3DBaseTexture9 *base() { return t; } IDirect3DBaseTexture9 *use() { return t; }
    STDMETHOD(GetLevelDesc)(UINT l, d8::D3DVOLUME_DESC *d); STDMETHOD(GetVolumeLevel)(UINT, d8::IDirect3DVolume8 **) { return E_NOTIMPL; }
    STDMETHOD(LockBox)(UINT l, d8::D3DLOCKED_BOX *o, const d8::D3DBOX *b, DWORD f) { return t->LockBox(l, (D3DLOCKED_BOX *)o, (const D3DBOX *)b, f); } STDMETHOD(UnlockBox)(UINT l) { return t->UnlockBox(l); } STDMETHOD(AddDirtyBox)(const d8::D3DBOX *b) { return t->AddDirtyBox((const D3DBOX *)b); } };
struct VB : Res<d8::IDirect3DVertexBuffer8> { IDirect3DVertexBuffer9 *b; VB() { BORN(1, this); } ~VB() { GONE(1, this); b->Release(); } IDirect3DResource9 *res() { return b; } STDMETHOD_(d8::D3DRESOURCETYPE, GetType)() { return d8::D3DRTYPE_VERTEXBUFFER; }
    STDMETHOD(Lock)(UINT o, UINT s, BYTE **p, DWORD f) { return b->Lock(o, s, (void **)p, f); } STDMETHOD(Unlock)() { return b->Unlock(); } STDMETHOD(GetDesc)(d8::D3DVERTEXBUFFER_DESC *d) { return b->GetDesc((D3DVERTEXBUFFER_DESC *)d); } };
struct IB : Res<d8::IDirect3DIndexBuffer8> { IDirect3DIndexBuffer9 *b; IB() { BORN(2, this); } ~IB() { GONE(2, this); b->Release(); } IDirect3DResource9 *res() { return b; } STDMETHOD_(d8::D3DRESOURCETYPE, GetType)() { return d8::D3DRTYPE_INDEXBUFFER; }
    STDMETHOD(Lock)(UINT o, UINT s, BYTE **p, DWORD f) { return b->Lock(o, s, (void **)p, f); } STDMETHOD(Unlock)() { return b->Unlock(); } STDMETHOD(GetDesc)(d8::D3DINDEXBUFFER_DESC *d) { return b->GetDesc((D3DINDEXBUFFER_DESC *)d); } };
struct Settings { int on, light, ao, bloom, look, sharp, smooth, scale, trace, ground, plants; }; extern Settings gset;
struct Effects; Effects *fx_new(IDirect3DDevice9 *d, UINT w, UINT h, UINT iw, UINT ih); void fx_free(Effects *);
extern "C" int sky_kind(void); // what hangs in the sky of this mission: 1 = sun, 2 = nothing (dawn, dusk), 3 = moon (night), 0 = don't know
struct Frame { D3DMATRIX proj, view, gun; bool have, havegun; float maxz, gunz, sun[3], light[3]; };
void fx_run(Effects *e, IDirect3DTexture9 *color, IDirect3DTexture9 *depth, IDirect3DSurface9 *out, const Frame &f);
void fx_copy(Effects *e, IDirect3DTexture9 *from, IDirect3DSurface9 *to);

// plants.cpp
extern "C" void plants_free(void); extern "C" void plants_mission(const char *file); void plants_draw(IDirect3DDevice9 *d, const D3DMATRIX &view, const D3DMATRIX &proj, const float *sun, const float *light, const float *up, const float *down, const DWORD *haze);
