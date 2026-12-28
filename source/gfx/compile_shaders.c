#include <windows.h>
#include <d3dcompiler.h>
#include <stdio.h>
int main(int n, char **a)
{
    HMODULE m = LoadLibraryA("d3dcompiler_47.dll"); HRESULT (WINAPI *c)(const void *, SIZE_T, const char *, const D3D_SHADER_MACRO *, ID3DInclude *, const char *, const char *, UINT, UINT, ID3DBlob **, ID3DBlob **) = (void *)GetProcAddress(m, "D3DCompile");
    static char s[200000]; FILE *f = fopen(a[1], "rb"), *o = fopen(a[2], "wb"); size_t l = fread(s, 1, sizeof s, f); int bad = 0;
    for (int i = 3; i < n; i++) { ID3DBlob *b = 0, *e = 0; HRESULT r = c(s, l, a[1], 0, 0, a[i], a[i][0] == 'v' ? a[i][1] == 'f' ? "vs_2_0" : "vs_3_0" : "ps_3_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &e); if (e) printf("%s: %s\n", a[i], (char *)e->lpVtbl->GetBufferPointer(e)); if (r) { bad++; continue; }
        DWORD *p = b->lpVtbl->GetBufferPointer(b); unsigned k = b->lpVtbl->GetBufferSize(b) / 4; fprintf(o, "static const DWORD code_%s[] = {", a[i]); for (unsigned j = 0; j < k; j++) fprintf(o, "%s0x%lx,", j % 24 ? "" : "\n", p[j]); fprintf(o, "};\n"); printf("%s ok %u\n", a[i], k); }
    fclose(o); return bad;
}
