// Script state as .NET's BinaryFormatter writes it ([MS-NRBF]): the game keeps it inside its saved games.
#pragma once
#include "csharp.h"
cs_heap *nrbf_read(cs_program *p, const uint8_t *data, size_t n, char *assembly, size_t acap, char *err, size_t cap);      // the root object, or NULL and err; assembly: the name of the scripts' assembly in the file
uint8_t *nrbf_write(cs_program *p, cs_heap *root, const char *assembly, size_t *n);                                          // malloc'ed
int nrbf_root_class(const uint8_t *data, size_t n, char *out, size_t cap);                                                  // only the name of the root's class: 1 if there is one
