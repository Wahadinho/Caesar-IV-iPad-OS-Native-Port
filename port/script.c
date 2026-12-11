// The game's script server (ScriptServer.dll, .NET): an object that accepts its setup and has no scripts yet.
// IScriptServer is IDispatch plus EnableDebugging, SetScriptFolder, AddReferencedAssembly, ClearLoadedAssemblies, CreateScript.
#include "port.h"
static uint32_t the;
static void s_QueryInterface(void) { uint32_t d = MEM32(A32(1)); port_log("script server: QueryInterface %08X", d); MEM32(A32(2)) = A32(0); RET(0, 3); }
static void s_one(void) { RET(1, 1); }
static void s_todo(void) { port_unimplemented(g_cur_import); hle_fatal("%s is not written yet", g_cur_import); }
static void s_EnableDebugging(void) { RET(0, 2); }
static void s_SetScriptFolder(void) { char b[600]; port_log("script server: folder %s", port_utf8(A32(1), b, sizeof b)); RET(0, 2); }
static void s_AddReferencedAssembly(void) { char b[600]; port_log("script server: uses %s", port_utf8(A32(1), b, sizeof b)); RET(0, 2); }
static void s_Clear(void) { RET(0, 1); }
static void s_CreateScript(void) { char a[300]; port_log("script server: CreateScript(%s) refused, scripts are not connected yet", port_utf8(A32(1), a, sizeof a)); RET(0x80004005u, 5); }
static const win32hle_shim T[] = { { "Script.QueryInterface", s_QueryInterface }, { "Script.AddRef", s_one }, { "Script.Release", s_one }, { "Script.GetTypeInfoCount", s_todo }, { "Script.GetTypeInfo", s_todo }, { "Script.GetIDsOfNames", s_todo }, { "Script.Invoke", s_todo },
    { "Script.EnableDebugging", s_EnableDebugging }, { "Script.SetScriptFolder", s_SetScriptFolder }, { "Script.AddReferencedAssembly", s_AddReferencedAssembly }, { "Script.ClearLoadedAssemblies", s_Clear }, { "Script.CreateScript", s_CreateScript }, { "Script.slot12", s_todo }, { "Script.slot13", s_todo }, { 0, 0 } };
static uint32_t create(const uint8_t *iid, uint32_t *out) { (void)iid; if (!the) the = hle_com_new(hle_com_vtable(T), 16); *out = the; return 0; }
void port_script_init(void) { static const uint8_t C[16] = { 0xFF, 0x4A, 0x22, 0x45, 0x11, 0xD8, 0xC2, 0x4F, 0xAD, 0xB2, 0x64, 0x5C, 0xEA, 0x44, 0x41, 0x35 }; hle_com_register_class(C, create); }
