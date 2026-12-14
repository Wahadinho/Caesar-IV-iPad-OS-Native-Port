"""Write work/port/gen/d3d9_gen.inc: every Direct3D 9 method as a converter from the game's 32-bit call to mtld3d's
64-bit one. Arguments: u number, f float, p pointer to plain data (the structures without pointers have the same layout
in both), o interface in, O<kind> interface out (b = whichever texture it is). `!name` is written by hand in d3d9.c.
A leading v or f in the result column means no result or a float. Counts and kinds are checked against mtld3d's Rust."""
import os, re, sys
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'third_party/mtld3d/windows/types/src/')
RES = 'GetDevice Odev;SetPrivateData p p u u;GetPrivateData p p p;FreePrivateData p;SetPriority u;GetPriority;PreLoad >v;GetType;'
TEX = RES + 'SetLOD u;GetLOD;GetLevelCount;SetAutoGenFilterType u;GetAutoGenFilterType;GenerateMipSubLevels >v;'
SPEC = {
 'd3d': ('direct3d9.rs', 'IDirect3D9Vtbl', 'RegisterSoftwareDevice p;GetAdapterCount;GetAdapterIdentifier u u p;!GetAdapterModeCount u u;!EnumAdapterModes u u u p;!GetAdapterDisplayMode u p;CheckDeviceType u u u u u;CheckDeviceFormat u u u u u u;CheckDeviceMultiSampleType u u u u u p;CheckDepthStencilMatch u u u u u;CheckDeviceFormatConversion u u u u;GetDeviceCaps u u p;!GetAdapterMonitor u;!CreateDevice u u p u p p'),
 'dev': ('device.rs', 'IDirect3DDevice9Vtbl', '''TestCooperativeLevel;GetAvailableTextureMem;EvictManagedResources;GetDirect3D Od3d;GetDeviceCaps p;GetDisplayMode u p;!GetCreationParameters p;SetCursorProperties u u o;SetCursorPosition u u u >v;ShowCursor u;
 !CreateAdditionalSwapChain p p;GetSwapChain u Oswap;GetNumberOfSwapChains;!Reset p;!Present p p p p;GetBackBuffer u u u Osurf;GetRasterStatus u p;SetDialogBoxMode u;SetGammaRamp u u p >v;GetGammaRamp u p >v;
 CreateTexture u u u u u u Otex p;CreateVolumeTexture u u u u u u u Ovoltex p;CreateCubeTexture u u u u u Ocube p;CreateVertexBuffer u u u u Ovb p;CreateIndexBuffer u u u u Oib p;CreateRenderTarget u u u u u u Osurf p;CreateDepthStencilSurface u u u u u u Osurf p;
 UpdateSurface o p o p;UpdateTexture o o;GetRenderTargetData o o;GetFrontBufferData u o;StretchRect o p o p u;ColorFill o p u;CreateOffscreenPlainSurface u u u u Osurf p;SetRenderTarget u o;GetRenderTarget u Osurf;SetDepthStencilSurface o;GetDepthStencilSurface Osurf;
 BeginScene;EndScene;Clear u p u u f u;SetTransform u p;GetTransform u p;MultiplyTransform u p;SetViewport p;GetViewport p;SetMaterial p;GetMaterial p;SetLight u p;GetLight u p;LightEnable u u;GetLightEnable u p;SetClipPlane u p;GetClipPlane u p;
 SetRenderState u u;GetRenderState u p;CreateStateBlock u Osb;BeginStateBlock;EndStateBlock Osb;SetClipStatus p;GetClipStatus p;GetTexture u Ob;SetTexture u o;GetTextureStageState u u p;SetTextureStageState u u u;GetSamplerState u u p;SetSamplerState u u u;
 ValidateDevice p;SetPaletteEntries u p;GetPaletteEntries u p;SetCurrentTexturePalette u;GetCurrentTexturePalette p;SetScissorRect p;GetScissorRect p;SetSoftwareVertexProcessing u;GetSoftwareVertexProcessing;SetNPatchMode f;GetNPatchMode >f;
 DrawPrimitive u u u;DrawIndexedPrimitive u u u u u u;DrawPrimitiveUP u u p u;DrawIndexedPrimitiveUP u u u u p u p u;ProcessVertices u u u o o u;CreateVertexDeclaration p Odecl;SetVertexDeclaration o;GetVertexDeclaration Odecl;SetFVF u;GetFVF p;
 CreateVertexShader p Ovs;SetVertexShader o;GetVertexShader Ovs;SetVertexShaderConstantF u p u;GetVertexShaderConstantF u p u;SetVertexShaderConstantI u p u;GetVertexShaderConstantI u p u;SetVertexShaderConstantB u p u;GetVertexShaderConstantB u p u;
 SetStreamSource u o u u;GetStreamSource u Ovb p p;SetStreamSourceFreq u u;GetStreamSourceFreq u p;SetIndices o;GetIndices Oib;CreatePixelShader p Ops;SetPixelShader o;GetPixelShader Ops;SetPixelShaderConstantF u p u;GetPixelShaderConstantF u p u;
 SetPixelShaderConstantI u p u;GetPixelShaderConstantI u p u;SetPixelShaderConstantB u p u;GetPixelShaderConstantB u p u;DrawRectPatch u p p;DrawTriPatch u p p;DeletePatch u;CreateQuery u Oquery'''),
 'tex': ('device.rs', 'IDirect3DTexture9Vtbl', TEX + 'GetLevelDesc u p;GetSurfaceLevel u Osurf;!LockRect u p p u;UnlockRect u;AddDirtyRect p'),
 'voltex': ('device.rs', 'IDirect3DVolumeTexture9Vtbl', TEX + 'GetLevelDesc u p;GetVolumeLevel u Ovol;!LockBox u p p u;UnlockBox u;AddDirtyBox p'),
 'vol': ('device.rs', 'IDirect3DVolume9Vtbl', 'GetDevice Odev;SetPrivateData p p u u;GetPrivateData p p p;FreePrivateData p;!GetContainer p p;GetDesc p;!LockBox p p u;UnlockBox'),
 'cube': ('device.rs', 'IDirect3DCubeTexture9Vtbl', TEX + 'GetLevelDesc u p;GetCubeMapSurface u u Osurf;!LockRect u u p p u;UnlockRect u u;AddDirtyRect u p'),
 'surf': ('device.rs', 'IDirect3DSurface9Vtbl', RES + '!GetContainer p p;GetDesc p;!LockRect p p u;UnlockRect;!GetDC p;!ReleaseDC p'),
 'vb': ('vertex_buffer.rs', 'IDirect3DVertexBuffer9Vtbl', RES + '!Lock u u p u;Unlock;GetDesc p'),
 'ib': ('index_buffer.rs', 'IDirect3DIndexBuffer9Vtbl', RES + '!Lock u u p u;Unlock;GetDesc p'),
 'vs': ('device.rs', 'IDirect3DVertexShader9Vtbl', 'GetDevice Odev;GetFunction p p'),
 'ps': ('device.rs', 'IDirect3DPixelShader9Vtbl', 'GetDevice Odev;GetFunction p p'),
 'sb': ('device.rs', 'IDirect3DStateBlock9Vtbl', 'GetDevice Odev;Capture;Apply'),
 'query': ('device.rs', 'IDirect3DQuery9Vtbl', 'GetDevice Odev;GetType;GetDataSize;Issue u;GetData p u u'),
 'decl': ('vertex_decl.rs', 'IDirect3DVertexDeclaration9Vtbl', 'GetDevice Odev;GetDeclaration p p'),
 'swap': ('device.rs', 'IDirect3DSwapChain9Vtbl', '!Present p p p p u;GetFrontBufferData o;GetBackBuffer u u Osurf;GetRasterStatus p;GetDisplayMode p;GetDevice Odev;!GetPresentParameters p'),
}
def rust(file, name):
    s = open(R + file).read(); i = s.index(f'pub struct {name} {{'); s = s[i:s.index('\n}', i)]
    out = []
    for m in re.finditer(r'pub (\w+):\s*unsafe extern "system" fn\((.*?)\)\s*(->\s*[^,\n]+)?,', s, re.S):
        a = [x.strip() for x in m[2].split(',') if x.strip()][1:]
        out.append((m[1], ['O' if x == '*mut *mut c_void' else 'p' if x.startswith('*') or x == 'usize' else 'f' if x == 'f32' else 'u' for x in a], (m[3] or '-> v').replace('->', '').strip()))
    return out
snake = lambda n: re.sub('_', '', n).lower()
out = ['enum { ' + ', '.join(f'K_{k}' for k in SPEC) + ', K_count };']
tables = []; total = 0
for kind, (file, rname, spec) in SPEC.items():
    ms = [x.split() for x in re.split(r';', spec.replace('\n', ' ')) if x.strip()]; ru = rust(file, rname)
    assert len(ms) + 3 == len(ru), (kind, len(ms) + 3, len(ru))
    ent = [f'{{ "{kind}.QueryInterface", m_QueryInterface }}', f'{{ "{kind}.AddRef", m_AddRef }}', f'{{ "{kind}.Release", m_Release }}']
    for slot, (m, (rn, ra, rr)) in enumerate(zip(ms, ru[3:]), 3):
        name, args = m[0], m[1:]; res = 'h'; hand = name[0] == '!'; name = name.lstrip('!'); total += 1
        if args and args[-1][0] == '>': res = args.pop()[1]
        assert snake(rn) == snake(name) or snake(rn).replace('autogen', 'autogen') == snake(name), (kind, name, rn)
        assert len(args) == len(ra), (kind, name, args, ra)
        for a, b in zip(args, ra): assert (a[0] == b) or (a == 'o' and b == 'p') or (a == 'p' and b == 'O' and hand) or (a == 'p' and b == 'O' and name == 'GetDC') or (a == 'p' and b == 'p'), (kind, name, args, ra)
        assert (res == 'v') == (rr == 'v') and (res == 'f') == (rr == 'f32'), (kind, name, rr)
        fn = f'm_{kind}_{name}'; ent.append(f'{{ "{kind}.{name}", {fn} }}')
        if hand: out.append(f'static void {fn}(void);'); out.append(f'enum {{ S_{kind}_{name} = {slot} }};'); continue
        T = {'u': 'uint32_t', 'f': 'float', 'p': 'void *', 'o': 'void *', 'O': 'void **'}
        sig = ', '.join(['void *'] + [T[a[0]] for a in args]); rt = {'h': 'uint32_t', 'v': 'void', 'f': 'float'}[res]
        pre, post, call = [], [], ['self']
        for i, a in enumerate(args, 1):
            if a == 'u': call.append(f'A32({i})')
            elif a == 'f': call.append(f'AF({i})')
            elif a == 'p': call.append(f'APTR({i})')
            elif a == 'o': call.append(f'host_of(A32({i}))')
            else: pre.append(f'void *o{i} = NULL; uint32_t g{i} = A32({i});'); call.append(f'g{i} ? &o{i} : NULL'); post.append(f'if (g{i}) MEM32(g{i}) = (int32_t)r < 0 ? 0 : wrap(o{i}, {"tex_kind(o%d)" % i if a == "Ob" else "K_" + a[1:]});')
        n = len(args) + 1; c = f'(({rt} (*)({sig}))VT(self, {slot}))({", ".join(call)})'
        body = ' '.join(pre) + (f' {c}; uint32_t r = 0;' if res == 'v' else f' double d = {c}; uint32_t r = 0;' if res == 'f' else f' uint32_t r = {c};') + ' ' + ' '.join(post)
        tail = f'fp_push(d); RETV({n});' if res == 'f' else (f'port_draws++; ' if kind == 'dev' and name.startswith('Draw') else '') + f'CHECK("{kind}.{name}", r); RET(r, {n});' if rr == 'i32' else f'RET(r, {n});'
        out.append(f'static void {fn}(void) {{ COUNTED(K_{kind}, {slot}); void *self = this_host(); {body} AFTER(K_{kind}, {slot}); {tail} }}')
    tables.append(f'static const win32hle_shim V_{kind}[] = {{ {", ".join(ent)}, {{ 0, 0 }} }};')
tables.append('static const win32hle_shim *const V_all[] = { ' + ', '.join(f'V_{k}' for k in SPEC) + ' };\nstatic const char *const K_name[] = { ' + ', '.join(f'"{k}"' for k in SPEC) + ' };')
open(sys.argv[1], 'w').write('\n'.join(out + tables) + '\n'); print('Direct3D 9:', total, 'methods on', len(SPEC), 'interfaces match mtld3d')
