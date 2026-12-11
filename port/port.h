// Shared by the Caesar IV Mac host: what our files add on top of pcrecomp's win32hle layer.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "win32hle.h"

typedef struct { const char *name; uint32_t va; } port_export_t;
typedef struct { const char *name, *path; const port_export_t *exports; } port_dll_t;
extern const port_dll_t port_dlls[];          // the translated DLLs (work/port/gen/tables.c)
uint32_t port_export(const char *name);       // a translated DLL's function, or 0
uint32_t port_proc_address(uint32_t base, uint32_t name);

extern const win32hle_shim port_wide[], port_shell[], port_ole[], port_misc[], port_crt[], port_gdi[], port_audio[], port_user[], port_dinput[];

// strings: a guest UTF-16 string as UTF-8 in this thread's scratch, and back into a guest buffer
char *port_utf8(uint32_t wide, char *out, size_t n);
uint32_t port_narrow(uint32_t wide);          // scratch copy; atoms and NULL pass through
uint32_t port_put_wide(uint32_t dst, uint32_t cap, const char *utf8);   // returns characters written, without the NUL
uint32_t port_wcslen(uint32_t wide);
void port_call(const char *shim);             // run another shim on the current guest frame
void port_log(const char *fmt, ...);
void port_unimplemented(const char *name); void port_backtrace(void);
int  port_trace(const char *topic);           // TRACE=topic,topic... or TRACE=all
