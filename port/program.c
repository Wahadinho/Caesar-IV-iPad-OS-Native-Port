// Caesar IV.app only: mtld3d keeps its compiled shaders beside the program it runs in, which here is inside the app, where nothing may be written.
// The app's copy of mtld3d gets its system functions through this library, which passes them all on and answers this one itself: the path in
// PORT_PROGRAM (find_folders in main.m). build.sh links it with -reexport-lSystem.
#include <dlfcn.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
int _NSGetExecutablePath(char *buf, uint32_t *size) {
    const char *p = getenv("PORT_PROGRAM"); uint32_t need = p ? (uint32_t)strlen(p) + 1 : 0;
    if (!p) return ((int (*)(char *, uint32_t *))dlsym(RTLD_NEXT, "_NSGetExecutablePath"))(buf, size);
    if (*size < need) { *size = need; return -1; }
    memcpy(buf, p, need); return 0;
}
