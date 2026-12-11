// Minimal macOS host for lifted code: registers, the 4 GB guest window, and named import stubs.
#pragma once
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "recomp_types.h"
void eh32_standalone_init(void);
int native32_cxx_raise(uint32_t n, uint32_t args);
#define ARG(i) MEM32(g_esp + 4 + 4 * (i))
#define RETSTD(n, v) do { g_eax = (uint32_t)(v); g_esp += 4 + 4 * (n); } while (0)
