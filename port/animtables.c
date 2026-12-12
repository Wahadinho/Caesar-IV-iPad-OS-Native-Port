// Granny's animation detail tables. The first time an animation plays on a model, Granny works out how far each
// of the animation's bones may be simplified at a distance (CalculateAnimationLODAddMeshBinding). That is about
// 40% of loading a city, and a stutter of about 3 frames when it happens during play. Its answer depends only on
// the animation, the model, its mesh and the table as it stood before. Those are known by the Granny file each
// came from (its checksum and size) and their place in its lists, so every answer is kept in
// work/port/cache/animation-tables.bin and given back the next time. ANIMTABLES=0 turns this off;
// ANIMTABLES=check works every table out anyway and compares it with the kept one.
// TRACE=counts counts that work and, every 60 frames, the draws and skeletons per frame.
#include <CommonCrypto/CommonDigest.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "port.h"
extern uint32_t port_frames, port_draws; extern char port_root[];

enum {                                         // granny2.dll's own, and where the game's imports of them are
    ADD_BINDING = 0x50057020, END = 0x50057040, SAMPLE = 0x50056650,    // CalculateAnimationLODAddMeshBinding, ...LODEnd, SampleModelAnimationsAcceleratedLOD
    FILE_INFO = 0x50058FD0, FREE_FILE = 0x50058AD0,                     // GetFileInfo, FreeFile
    IMPORT_ADD = 0xF3C264, IMPORT_END = 0xF3C270, IMPORT_SAMPLE = 0xF3C304, IMPORT_FILE_INFO = 0xF3C2C8, IMPORT_FREE = 0xF3C29C,
    // Granny's structures, as its code reads them. A loaded file, its header, and what it holds: each a count, then the list
    FILE_HEADER = 4, HEADER_SIZE = 4, HEADER_CHECKSUM = 8,
    INFO_SKELETONS = 0x1C, INFO_MESHES = 0x34, INFO_MODELS = 0x3C, INFO_ANIMATIONS = 0x4C,
    BUILDER_ANIMATION = 0, BUILDER_FIRST = 5,                                           // the builder: the animation, two flags, a scale
    ANIMATION_GROUPS = 0x10, ANIMATION_GROUP_LIST = 0x14,                               // track groups
    GROUP_ERRORS = 0x14, GROUP_ERROR_LIST = 0x18,                                       // one error for each transform track
    BINDING_MESH = 0, BINDING_BONES = 4, BINDING_FROM = 8, BINDING_FROM_LIST = 0xC, BINDING_TO = 0x10, BINDING_TO_LIST = 0x14 };
static const char VERSION[] = "Caesar IV animation tables 3";

static int mode = -1;                          // 0 off, 1 on, 2 check
uint32_t port_granny_changes;                  // counts what can change a sample without touching its model (skeletons.c keeps samples)
static uint64_t add_ns, end_ns; static uint32_t adds, ends, samples, kept, given, differed;
static uint64_t now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }

// ---- the objects of the Granny files the game has loaded. These files are older than granny2.dll, so their contents
// are converted into new memory when the game asks for them (GetFileInfo): we note there what each object is
typedef struct { uint32_t at, file, checksum, size, kind, index; } known;
static known *objects; static uint32_t nobjects, objects_room, unknown;
static void file_info(void) {
    uint32_t file = A32(0); recomp_lookup(FILE_INFO)(); uint32_t info = g_eax, header = file ? MEM32(file + FILE_HEADER) : 0; if (!info || !header) return;
    for (uint32_t i = nobjects; i-- > 0;) if (objects[i].file == file) return;   // noted already
    static const uint32_t lists[4] = { INFO_SKELETONS, INFO_MESHES, INFO_MODELS, INFO_ANIMATIONS };
    for (uint32_t kind = 0; kind < 4; kind++) for (uint32_t i = 0; i < MEM32(info + lists[kind]); i++) {
        if (nobjects == objects_room) objects_room = objects_room ? objects_room * 2 : 1024, objects = realloc(objects, objects_room * sizeof *objects);
        objects[nobjects++] = (known){ MEM32(MEM32(info + lists[kind] + 4) + 4 * i), file, MEM32(header + HEADER_CHECKSUM), MEM32(header + HEADER_SIZE), kind, i };
    }
}
static void free_file(void) {
    uint32_t file = A32(0), j = 0; port_granny_changes++; for (uint32_t i = 0; i < nobjects; i++) if (objects[i].file != file) objects[j++] = objects[i]; nobjects = j;
    recomp_lookup(FREE_FILE)();
}

// ---- what Granny's answer depends on, as one key
typedef struct { uint8_t *b; size_t n, cap; } bytes;
static void put(bytes *k, const void *p, size_t n) { if (k->n + n > k->cap) k->cap = (k->n + n) * 2, k->b = realloc(k->b, k->cap); memcpy(k->b + k->n, p, n); k->n += n; }
static void put32(bytes *k, uint32_t v) { put(k, &v, 4); }
static void put_name(bytes *k, uint32_t va) { const char *s = va ? hle_ptr(va) : ""; size_t n = strnlen(s, 256); put32(k, (uint32_t)n); put(k, s, n); }
static uint32_t errors(uint32_t animation) {   // how many numbers the animation's table has
    uint32_t n = 0; for (uint32_t g = 0; g < MEM32(animation + ANIMATION_GROUPS); g++) n += MEM32(MEM32(MEM32(animation + ANIMATION_GROUP_LIST) + 4 * g) + GROUP_ERRORS); return n;
}
static void table(uint32_t animation, uint32_t *to, int out) {     // the animation's table, read out or written back
    for (uint32_t g = 0, i = 0; g < MEM32(animation + ANIMATION_GROUPS); g++) {
        uint32_t group = MEM32(MEM32(animation + ANIMATION_GROUP_LIST) + 4 * g), list = MEM32(group + GROUP_ERROR_LIST);
        for (uint32_t e = 0; e < MEM32(group + GROUP_ERRORS); e++, i++) if (out) to[i] = MEM32(list + 4 * e); else MEM32(list + 4 * e) = to[i];
    }
}
static int put_object(bytes *k, uint32_t at, uint32_t kind) {   // which file, and which of its skeletons, meshes, models or animations
    for (uint32_t i = nobjects; i-- > 0;) if (objects[i].at == at && objects[i].kind == kind) { put(k, &objects[i].checksum, 16); return 1; }
    return 0;
}
static int key_of(uint8_t key[16], uint32_t builder, uint32_t model, uint32_t binding, uint32_t scale, uint32_t *before, uint32_t n) {
    static bytes k; k.n = 0; uint32_t bones = MEM32(binding + BINDING_BONES), animation = MEM32(builder + BUILDER_ANIMATION);
    put(&k, VERSION, sizeof VERSION); put_name(&k, MEM32(animation));
    uint32_t object[5] = { animation, model, MEM32(binding + BINDING_MESH), MEM32(binding + BINDING_FROM), MEM32(binding + BINDING_TO) }, kind[5] = { 3, 2, 1, 0, 0 };
    for (int i = 0; i < 5; i++) if (!put_object(&k, object[i], kind[i])) {      // not from a file: Granny works it out
        if (port_trace("animtables")) port_log("animation tables: the %s at %08x is not from a file", (const char *[]){ "animation", "model", "mesh", "from skeleton", "to skeleton" }[i], object[i]);
        return 0;
    }
    if (bones > 4096 || (bones && (!MEM32(binding + BINDING_FROM_LIST) || !MEM32(binding + BINDING_TO_LIST)))) return 0;
    put32(&k, bones); put(&k, hle_ptr(MEM32(binding + BINDING_FROM_LIST)), 4 * bones); put(&k, hle_ptr(MEM32(binding + BINDING_TO_LIST)), 4 * bones);
    put32(&k, MEM8(builder + BUILDER_FIRST)); put32(&k, scale); put32(&k, n); put(&k, before, 4 * n);       // and the table as it stands
    uint8_t d[CC_SHA256_DIGEST_LENGTH]; CC_SHA256(k.b, (CC_LONG)k.n, d); memcpy(key, d, 16); return 1;
}

// ---- the answers: in memory, and appended to a file as they come
typedef struct { uint8_t key[16]; uint32_t at, n; } answer;
static answer *answers; static uint32_t count, room, *numbers, used, space; static int store = -1;
static answer *find(const uint8_t key[16]) { for (uint32_t i = 0; i < count; i++) if (!memcmp(answers[i].key, key, 16)) return &answers[i]; return NULL; }
static void keep(const uint8_t key[16], const uint32_t *v, uint32_t n) {
    if (count == room) room = room ? room * 2 : 1024, answers = realloc(answers, room * sizeof *answers);
    if (used + n > space) space = (used + n) * 2, numbers = realloc(numbers, space * 4);
    memcpy(answers[count].key, key, 16); answers[count].at = used, answers[count].n = n; count++; memcpy(numbers + used, v, 4 * n); used += n;
}
static uint32_t check_of(const uint8_t *key, const uint32_t *v, uint32_t n) { uint32_t c = 2166136261u; for (int i = 0; i < 16; i++) c = (c ^ key[i]) * 16777619u; for (uint32_t i = 0; i < n; i++) c = (c ^ v[i]) * 16777619u; return c; }
static void open_file(void) {                  // a header, then records: key, count, numbers, check. A torn last record is left out.
                                               // Each record is appended in one write, so two games running at once don't mix them
    char path[1200]; snprintf(path, sizeof path, "%s/work/port/cache", port_root); mkdir(path, 0755); strlcat(path, "/animation-tables.bin", sizeof path);
    char head[32] = { 0 }; FILE *f = fopen(path, "rb"); long good = 0;
    if (f && fread(head, 1, 32, f) == 32 && !strcmp(head, VERSION)) {
        good = 32; uint8_t key[16]; uint32_t n, c, *v = NULL;
        while (fread(key, 1, 16, f) == 16 && fread(&n, 4, 1, f) == 1 && n < 1u << 20 && (v = realloc(v, 4 * n + 4)) && fread(v, 4, n, f) == n && fread(&c, 4, 1, f) == 1 && c == check_of(key, v, n))
            { if (!find(key)) keep(key, v, n); good = ftell(f); }
        free(v);
    }
    if (f) fclose(f);
    if (!good) { memset(head, 0, 32); strcpy(head, VERSION); int w = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (w >= 0) write(w, head, 32), close(w); }
    else { struct stat st; if (!stat(path, &st) && st.st_size > good) truncate(path, good); }
    store = open(path, O_WRONLY | O_APPEND);
    port_log("animation tables: %u kept from earlier runs", count);
}
static void write_answer(const uint8_t *key, const uint32_t *v, uint32_t n) {
    if (store < 0) return; uint8_t *r = malloc(24 + 4 * n); uint32_t c = check_of(key, v, n);
    memcpy(r, key, 16); memcpy(r + 16, &n, 4); memcpy(r + 20, v, 4 * n); memcpy(r + 20 + 4 * n, &c, 4); write(store, r, 24 + 4 * n); free(r);
}

// ---- the hooks: the game's imports of Granny point here
static void add_binding(void) {                // builder, model, mesh binding, scale (stdcall)
    uint64_t t = now(); uint32_t builder = A32(0), model = A32(1), binding = A32(2), scale = A32(3), animation = MEM32(builder + BUILDER_ANIMATION);
    port_granny_changes++;                     // the animation's table may change, and with it how its other models sample
    if (!mode) { recomp_lookup(ADD_BINDING)(); add_ns += now() - t; adds++; return; }
    uint32_t n = errors(animation), *before = malloc(4 * n + 4), *after = malloc(4 * n + 4); uint8_t key[16];
    table(animation, before, 1); int known = key_of(key, builder, model, binding, scale, before, n);
    answer *a = known ? find(key) : NULL; if (!known) unknown++;
    if (port_trace("animtables")) port_log("animation tables: %s on %s, mesh %s, %u numbers, %s", (char *)hle_ptr(MEM32(animation)), (char *)hle_ptr(MEM32(model)), (char *)hle_ptr(MEM32(MEM32(binding))), n, a ? "kept" : "new");
    if (a && a->n == n && mode == 1) { table(animation, numbers + a->at, 0); given++; free(before), free(after); add_ns += now() - t; RETV(4); }
    recomp_lookup(ADD_BINDING)();               // Granny's own, on the same stack frame
    table(animation, after, 1);
    if (a && (a->n != n || memcmp(numbers + a->at, after, 4 * n))) { differed++; port_log("animation tables: the kept table of %s on %s differs from Granny's", (char *)hle_ptr(MEM32(animation)), (char *)hle_ptr(MEM32(model))); }
    if (!a && known) keep(key, after, n), write_answer(key, after, n), kept++;
    free(before), free(after); add_ns += now() - t; adds++;
}
static void end(void) { uint64_t t = now(); recomp_lookup(END)(); end_ns += now() - t; ends++; }
static void sample(void) {                     // (model, bones, offset, scratch, result, allowed error): kept, as Granny's ret takes them off the stack
    uint32_t a[6]; for (int i = 0; i < 6; i++) a[i] = A32(i);
    samples++;
    if (port_skeletons_sample(a)) RETV(6);     // made ahead, on another core (skeletons.c)
    recomp_lookup(SAMPLE)(); port_skeletons_sampled(a);
}

void port_animtables_report(const char *when) {
    if (port_trace("counts") || mode == 2) port_log("animation tables %s: %u worked out (%u new, %u not from a file), %u given back, %u differed; %.2f s", when, adds, kept, unknown, given, differed, add_ns / 1e9);
}
void port_count_frame(void) {                  // at every Present
    static uint32_t draws, skeletons, from; if (!port_trace("counts")) return;
    if (port_frames - from < 60) return;
    double n = port_frames - from; port_log("counts at frame %u: %.0f draws and %.0f skeletons a frame", port_frames, (port_draws - draws) / n, (samples - skeletons) / n);
    port_animtables_report("so far"); draws = port_draws, skeletons = samples, from = port_frames;
}
const win32hle_shim port_animtables[] = { { "Granny::AddMeshBinding", add_binding }, { "Granny::End", end }, { "Granny::Sample", sample },
    { "Granny::GetFileInfo", file_info }, { "Granny::FreeFile", free_file }, { 0, 0 } };
void port_animtables_init(void) {               // after the game is loaded
    const char *e = getenv("ANIMTABLES"); mode = !e ? 1 : !strcmp(e, "check") ? 2 : atoi(e) ? 1 : 0;
    if (MEM32(IMPORT_ADD) != ADD_BINDING || MEM32(IMPORT_END) != END || MEM32(IMPORT_SAMPLE) != SAMPLE || MEM32(IMPORT_FILE_INFO) != FILE_INFO || MEM32(IMPORT_FREE) != FREE_FILE) { port_log("animation tables: not the granny2.dll we know"); mode = 0; return; }
    int keeps = port_skeletons_mode() == 1 || port_skeletons_mode() == 2;   // skeletons.c keeps samples: it must know when tables or files change
    if (mode) open_file(), MEM32(IMPORT_FILE_INFO) = hle_resolve("Granny::GetFileInfo");
    if (mode || keeps) MEM32(IMPORT_FREE) = hle_resolve("Granny::FreeFile");
    if (mode || keeps || port_trace("counts")) MEM32(IMPORT_ADD) = hle_resolve("Granny::AddMeshBinding");
    if (port_trace("counts")) MEM32(IMPORT_END) = hle_resolve("Granny::End");
    if (port_trace("counts") || port_skeletons_mode()) MEM32(IMPORT_SAMPLE) = hle_resolve("Granny::Sample");    // skeletons.c looks at every sample
}
