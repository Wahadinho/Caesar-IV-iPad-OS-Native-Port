/* GOG offline installer unpacker (Inno Setup 5.5.0 (u) LZMA2/stored & 5.6.2 (u)). */
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "sdl_shim.h"

#include "../lzma/LzmaDec.h"
#include "../tinf/tinf.h"
#include "inno.h"
#include <stdio.h>
#include <strings.h>
#include "../mspack/mspack.h"

#define SETUP_DATA_VER_550 "Inno Setup Setup Data (5.5.0) (u)"
#define SETUP_DATA_VER_562 "Inno Setup Setup Data (5.6.2) (u)"
#define SETUP_HDR_STRINGS_550 31
#define SETUP_HDR_FIXED_550 96
#define DATA_ENTRY_SIZE 74
#define CHUNK_ENCRYPTED 0x40
#define CHUNK_COMPRESSED 0x80
#define CHUNK_CALL_OPT 0x10

typedef struct {
    SDL_IOStream *f;
    char *err;
    size_t errlen;
} Setup;

static bool fail(Setup *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s->err, s->errlen, fmt, ap);
    va_end(ap);
    return false;
}

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t le64(const uint8_t *p)
{
    return le32(p) | (uint64_t)le32(p + 4) << 32;
}

static bool read_at(Setup *s, uint64_t off, void *buf, size_t n)
{
    if (SDL_SeekIO(s->f, (Sint64)off, SDL_IO_SEEK_SET) < 0 || SDL_ReadIO(s->f, buf, n) != n)
        return fail(s, "installer ends early (%zu bytes at %llu)", n, (unsigned long long)off);
    return true;
}

static bool rva_offset(const uint8_t *sec, unsigned nsec, uint32_t rva, uint32_t *off)
{
    for (unsigned i = 0; i < nsec; i++, sec += 40) {
        uint32_t va = le32(sec + 12), vs = le32(sec + 8), rs = le32(sec + 16), rp = le32(sec + 20);
        uint32_t sz = vs > rs ? vs : rs;
        if (rva >= va && rva - va < sz) {
            *off = rp + (rva - va);
            return true;
        }
    }
    return false;
}

static bool resource_entry(Setup *s, uint32_t base, uint32_t dir, int id, uint32_t *to)
{
    uint8_t d[16], e[8];
    if (!read_at(s, base + dir, d, sizeof d))
        return false;
    unsigned n = (unsigned)le16(d + 12) + le16(d + 14);
    for (unsigned i = 0; i < n; i++) {
        if (!read_at(s, base + dir + 16 + 8 * i, e, sizeof e))
            return false;
        uint32_t name = le32(e);
        if (id < 0 || (!(name & 0x80000000u) && name == (uint32_t)id)) {
            *to = le32(e + 4);
            return true;
        }
    }
    return false;
}

static bool find_offsets(Setup *s, uint32_t *headers, uint32_t *data)
{
    uint8_t h[4096];
    if (!read_at(s, 0, h, sizeof h))
        return false;
    uint32_t pe = le32(h + 0x3c);
    if (h[0] != 'M' || h[1] != 'Z' || pe > sizeof h - 24 || memcmp(h + pe, "PE\0\0", 4))
        return fail(s, "file is not a Windows installer (.exe)");
    unsigned nsec = le16(h + pe + 6), optsz = le16(h + pe + 20);
    const uint8_t *opt = h + pe + 24, *sec = opt + optsz;
    if (optsz < 96 + 3 * 8 || le16(opt) != 0x10b || sec + 40 * nsec > h + sizeof h)
        return fail(s, "file is not a 32-bit Windows installer");
    uint32_t base, at, off;
    uint8_t e[16], t[44];
    if (!rva_offset(sec, nsec, le32(opt + 96 + 2 * 8), &base) || !resource_entry(s, base, 0, 10, &at) ||
        !(at >> 31) || !resource_entry(s, base, at & 0x7fffffff, 11111, &at) || !(at >> 31) ||
        !resource_entry(s, base, at & 0x7fffffff, -1, &at) || at >> 31 || !read_at(s, base + at, e, sizeof e) ||
        !rva_offset(sec, nsec, le32(e), &off) || le32(e + 4) < sizeof t || !read_at(s, off, t, sizeof t))
        return fail(s, "not a valid Inno Setup installer (missing resource 11111)");
    static const uint8_t magic[12] = {'r', 'D', 'l', 'P', 't', 'S', 0xcd, 0xe6, 0xd7, 0x7b, 0x0b, 0x2a};
    if (memcmp(t, magic, sizeof magic) || tinf_crc32(t, 40) != le32(t + 40))
        return fail(s, "installer offset table checksum failed");
    *headers = le32(t + 32);
    *data = le32(t + 36);
    return true;
}

static void *lzma_alloc(ISzAllocPtr p, size_t n) { (void)p; return malloc(n); }
static void lzma_free(ISzAllocPtr p, void *a) { (void)p; free(a); }
static const ISzAlloc lzma_allocator = {lzma_alloc, lzma_free};

static uint8_t *read_block(Setup *s, uint64_t *off, size_t *size)
{
    uint8_t h[9];
    if (!read_at(s, *off, h, sizeof h))
        return NULL;
    uint32_t stored = le32(h + 4);
    if (tinf_crc32(h + 4, 5) != le32(h) || stored > 64u << 20) {
        fail(s, "header block is damaged");
        return NULL;
    }
    uint8_t *raw = malloc(stored + 1u), *out = NULL;
    if (!raw) { fail(s, "out of memory"); goto bad; }
    if (!read_at(s, *off + sizeof h, raw, stored)) goto bad;
    *off += sizeof h + stored;
    size_t n = 0;
    for (size_t i = 0; i < stored;) {
        size_t piece = stored - i < 4 ? 0 : SDL_min((size_t)4096, stored - i - 4);
        if (!piece || tinf_crc32(raw + i + 4, (unsigned)piece) != le32(raw + i)) {
            fail(s, "header block checksum mismatch");
            goto bad;
        }
        memmove(raw + n, raw + i + 4, piece);
        n += piece, i += 4 + piece;
    }
    if (!h[8]) { *size = n; return raw; }
    CLzmaDec dec;
    LzmaDec_Construct(&dec);
    if (n < LZMA_PROPS_SIZE || LzmaDec_Allocate(&dec, raw, LZMA_PROPS_SIZE, &lzma_allocator) != SZ_OK) {
        fail(s, "invalid LZMA header properties");
        goto bad;
    }
    LzmaDec_Init(&dec);
    size_t cap = 1u << 20, len = 0, in = LZMA_PROPS_SIZE;
    for (;;) {
        if (len == cap || !out) {
            cap = out ? cap * 2 : cap;
            uint8_t *more = cap <= 256u << 20 ? realloc(out, cap) : NULL;
            if (!more) { LzmaDec_Free(&dec, &lzma_allocator); fail(s, "out of memory"); goto bad; }
            out = more;
        }
        SizeT dl = cap - len, sl = n - in;
        ELzmaStatus st;
        SRes r = LzmaDec_DecodeToBuf(&dec, out + len, &dl, raw + in, &sl, LZMA_FINISH_ANY, &st);
        bool full = dl == cap - len;
        len += dl, in += sl;
        if (r != SZ_OK) { LzmaDec_Free(&dec, &lzma_allocator); fail(s, "header LZMA error %d", (int)r); goto bad; }
        if (st == LZMA_STATUS_FINISHED_WITH_MARK || !full) break;
    }
    LzmaDec_Free(&dec, &lzma_allocator);
    free(raw);
    *size = len;
    return out;
bad:
    free(raw);
    free(out);
    return NULL;
}

typedef struct {
    const uint8_t *p, *end;
    bool bad;
} Reader;

static const uint8_t *take(Reader *r, size_t n)
{
    if ((size_t)(r->end - r->p) < n) { r->bad = true; r->p = r->end; return NULL; }
    const uint8_t *q = r->p;
    r->p += n;
    return q;
}

static uint32_t u32(Reader *r)
{
    const uint8_t *q = take(r, 4);
    return q ? le32(q) : 0;
}

static const uint8_t *string_raw(Reader *r, size_t *n)
{
    *n = u32(r);
    return take(r, *n);
}

static void skip_strings(Reader *r, int k)
{
    size_t n;
    while (k-- > 0) string_raw(r, &n);
}

static char *utf8_string(Reader *r)
{
    size_t n;
    const uint8_t *p = string_raw(r, &n);
    char *s = malloc(n / 2 * 3 + 1), *o = s;
    if (!s) return NULL;
    for (size_t i = 0; p && i + 1 < n; i += 2) {
        uint32_t c = le16(p + i);
        if (c >= 0xd800 && c < 0xdc00 && i + 3 < n && le16(p + i + 2) >= 0xdc00 && le16(p + i + 2) < 0xe000) {
            c = 0x10000 + ((c - 0xd800) << 10) + (le16(p + i + 2) - 0xdc00u);
            i += 2;
        }
        if (c < 0x80) *o++ = (char)c;
        else if (c < 0x800) { *o++ = (char)(0xc0 | c >> 6); *o++ = (char)(0x80 | (c & 0x3f)); }
        else if (c < 0x10000) { *o++ = (char)(0xe0 | c >> 12); *o++ = (char)(0x80 | (c >> 6 & 0x3f)); *o++ = (char)(0x80 | (c & 0x3f)); }
        else { *o++ = (char)(0xf0 | c >> 18); *o++ = (char)(0x80 | (c >> 12 & 0x3f)); *o++ = (char)(0x80 | (c >> 6 & 0x3f)); *o++ = (char)(0x80 | (c & 0x3f)); }
    }
    *o = 0;
    return s;
}

static void unescape_inno_rel(const char *src, char *dst, size_t cap)
{
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 1 < cap; i++) {
        if (src[i] == '{' && src[i + 1] == '{') {
            dst[j++] = '{';
            i++;
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = 0;
}

static bool safe_path(char *p)
{
    for (char *c = p; *c; c++) if (*c == '\\') *c = '/';
    if (!*p || *p == '/' || strchr(p, ':')) return false;
    for (const char *c = p; *c;) {
        size_t n = strcspn(c, "/");
        if (n == 0 || (n == 1 && c[0] == '.') || (n == 2 && c[0] == '.' && c[1] == '.')) return false;
        c += n + (c[n] == '/');
    }
    return true;
}

static bool ensure_parent_dirs(const char *fullpath)
{
    char tmp[1280];
    size_t len = strlen(fullpath);
    if (len >= sizeof tmp) return false;
    memcpy(tmp, fullpath, len + 1);
    for (char *c = tmp + 1; *c; c++) {
        if (*c == '/') {
            *c = 0;
            mkdir(tmp, 0755);
            *c = '/';
        }
    }
    return true;
}

static bool ends_with_ci(const char *s, const char *suf)
{
    size_t ls = strlen(s), lf = strlen(suf);
    if (ls < lf) return false;
    const char *p = s + ls - lf;
    for (size_t i = 0; i < lf; i++)
        if (tolower((unsigned char)p[i]) != tolower((unsigned char)suf[i]))
            return false;
    return true;
}

static bool starts_with_ci(const char *s, const char *pre)
{
    while (*pre) {
        if (tolower((unsigned char)*s++) != tolower((unsigned char)*pre++))
            return false;
    }
    return true;
}

typedef struct {
    char *dest;
    uint32_t location;
} FileEntry;

typedef struct {
    uint32_t slice0, slice1, flags;
    uint64_t chunk, offset, size, chunk_size;
} DataEntry;

typedef struct {
    char relpath[1024];
    uint64_t chunk;
    uint64_t offset;
    uint64_t size;
    uint32_t flags;
} ExtractItem;

static int cmp_extract_item(const void *a, const void *b)
{
    const ExtractItem *x = (const ExtractItem *)a;
    const ExtractItem *y = (const ExtractItem *)b;
    if (x->chunk != y->chunk) return x->chunk < y->chunk ? -1 : 1;
    if (x->offset != y->offset) return x->offset < y->offset ? -1 : 1;
    return 0;
}

typedef struct {
    Setup *s;
    const char *dest_root;
    ExtractItem *items;
    size_t count;
    size_t idx;
    uint64_t stream_pos;
    SDL_IOStream *cur_out;
    uint64_t cur_rem;
    uint64_t *done_bytes;
    uint64_t total_bytes;
    InnoProgress progress;
    uint64_t last_cb;
    bool ok;
} ChunkSink;

static bool sink_open_next(ChunkSink *k)
{
    while (k->idx < k->count && k->items[k->idx].offset == k->stream_pos && k->items[k->idx].size == 0) {
        char full[1280];
        snprintf(full, sizeof full, "%s/%s", k->dest_root, k->items[k->idx].relpath);
        ensure_parent_dirs(full);
        SDL_IOStream *o = SDL_IOFromFile(full, "wb");
        if (o) SDL_CloseIO(o);
        k->idx++;
    }
    if (k->idx < k->count && k->items[k->idx].offset == k->stream_pos) {
        char full[1280];
        snprintf(full, sizeof full, "%s/%s", k->dest_root, k->items[k->idx].relpath);
        ensure_parent_dirs(full);
        k->cur_out = SDL_IOFromFile(full, "wb");
        if (!k->cur_out) {
            k->ok = fail(k->s, "cannot create %s", k->items[k->idx].relpath);
            return false;
        }
        k->cur_rem = k->items[k->idx].size;
    }
    return true;
}


static void untransform_call_block(uint8_t *buf, size_t len, uint32_t addr_offset)
{
    size_t i = 0;
    while (i + 5 <= len) {
        if (buf[i] == 0xE8 || buf[i] == 0xE9) {
            uint8_t *p = buf + i + 1;
            if (p[3] == 0x00 || p[3] == 0xFF) {
                uint32_t addr = addr_offset + (uint32_t)i + 5u;
                uint32_t v = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                             ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
                if (v & 0x00800000u) v ^= 0xFF000000u;
                uint32_t rel = v - addr;
                p[0] = (uint8_t)(rel & 0xFFu);
                p[1] = (uint8_t)((rel >> 8) & 0xFFu);
                p[2] = (uint8_t)((rel >> 16) & 0xFFu);
                p[3] = (uint8_t)((rel >> 24) & 0xFFu);
            }
            i += 5;
        } else {
            i++;
        }
    }
}

static bool untransform_call_file(const char *path)
{
    FILE *f = fopen(path, "r+b");
    if (!f) return false;
    uint8_t *buf = (uint8_t *)malloc(65536);
    if (!buf) { fclose(f); return false; }
    uint64_t pos = 0;
    bool ok = true;
    for (;;) {
        size_t n = fread(buf, 1, 65536, f);
        if (n == 0) break;
        untransform_call_block(buf, n, (uint32_t)pos);
        if (fseeko(f, (off_t)pos, SEEK_SET) != 0 || fwrite(buf, 1, n, f) != n) {
            ok = false;
            break;
        }
        pos += n;
        if (fseeko(f, (off_t)pos, SEEK_SET) != 0) {
            ok = false;
            break;
        }
        if (n < 65536) break;
    }
    free(buf);
    fclose(f);
    return ok;
}

static bool sink_feed(ChunkSink *k, const uint8_t *buf, size_t len)
{
    size_t pos = 0;
    while (pos < len && k->idx < k->count) {
        if (!k->cur_out) {
            if (k->stream_pos > k->items[k->idx].offset) {
                k->ok = fail(k->s, "stream out of sync at %s", k->items[k->idx].relpath);
                return false;
            }
            if (k->stream_pos < k->items[k->idx].offset) {
                uint64_t skip = k->items[k->idx].offset - k->stream_pos;
                size_t step = skip < (uint64_t)(len - pos) ? (size_t)skip : (len - pos);
                pos += step;
                k->stream_pos += step;
                if (pos == len) break;
            }
            if (!sink_open_next(k)) return false;
            if (!k->cur_out) continue;
        }
        size_t avail = len - pos;
        size_t step = k->cur_rem < (uint64_t)avail ? (size_t)k->cur_rem : avail;
        if (SDL_WriteIO(k->cur_out, buf + pos, step) != step) {
            SDL_CloseIO(k->cur_out);
            k->cur_out = NULL;
            k->ok = fail(k->s, "write failed for %s", k->items[k->idx].relpath);
            return false;
        }
        pos += step;
        k->stream_pos += step;
        k->cur_rem -= step;
        *k->done_bytes += step;
        if (k->progress && (*k->done_bytes - k->last_cb >= (256u << 10) || *k->done_bytes == k->total_bytes)) {
            k->last_cb = *k->done_bytes;
            k->progress(*k->done_bytes, k->total_bytes);
        }
        if (k->cur_rem == 0) {
            SDL_CloseIO(k->cur_out);
            k->cur_out = NULL;
            if (k->items[k->idx].flags & CHUNK_CALL_OPT) {
                char full[1280];
                snprintf(full, sizeof full, "%s/%s", k->dest_root, k->items[k->idx].relpath);
                if (!untransform_call_file(full)) {
                    k->ok = fail(k->s, "call-opt decode failed for %s", k->items[k->idx].relpath);
                    return false;
                }
            }
            k->idx++;
            if (!sink_open_next(k)) return false;
        }
    }
    return true;
}

static bool read_stream_bytes(Setup *s, uint64_t *off, void *buf, size_t n)
{
    if (!read_at(s, *off, buf, n)) return false;
    *off += n;
    return true;
}

static void ez_lzma2_reset(CLzmaDec *p, bool init_dic, bool init_state)
{
    p->remainLen = 275;
    p->tempBufSize = 0;
    if (init_dic) {
        p->dicPos = 0;
        p->processedPos = 0;
        p->checkDicSize = 0;
        p->remainLen = 276;
    }
    if (init_state) {
        p->remainLen = 276;
    }
}

static bool decode_lzma2_chunk(Setup *s, uint64_t chunk_off, ChunkSink *sink)
{
    uint8_t sig[5];
    uint64_t pos = chunk_off;
    if (!read_stream_bytes(s, &pos, sig, 5)) return false;
    if (memcmp(sig, "zlb\x1a", 4) != 0)
        return fail(s, "unexpected chunk magic at %llu", (unsigned long long)chunk_off);
    uint8_t dprop = sig[4];
    if (dprop > 40) return fail(s, "invalid LZMA2 dictionary property %u", dprop);
    uint32_t dict_size = (dprop == 40) ? 0xFFFFFFFFu : ((2u | (dprop & 1u)) << (dprop / 2u + 11u));
    if (dict_size > (64u << 20)) return fail(s, "LZMA2 dictionary too large (%u)", dict_size);

    CLzmaDec dec;
    LzmaDec_Construct(&dec);
    dec.dic = (Byte *)malloc(dict_size);
    if (!dec.dic) return fail(s, "out of memory for %uB LZMA2 dictionary", dict_size);
    dec.dicBufSize = dict_size;
    dec.dicPos = 0;

    uint8_t *in_buf = (uint8_t *)malloc(65536);
    if (!in_buf) { free(dec.dic); return fail(s, "out of memory"); }

    bool probs_ready = false;
    uint8_t last_lprop = 0xFF;
    bool ok = true;

    while (ok && sink->idx < sink->count) {
        uint8_t ctrl = 0;
        if (!read_stream_bytes(s, &pos, &ctrl, 1)) { ok = false; break; }
        if (ctrl == 0x00) break;

        if (ctrl == 0x01 || ctrl == 0x02) {
            uint8_t szb[2];
            if (!read_stream_bytes(s, &pos, szb, 2)) { ok = false; break; }
            uint32_t rem = ((uint32_t)szb[0] << 8 | szb[1]) + 1u;
            if (ctrl == 0x01) {
                dec.dicPos = 0;
                dec.processedPos = 0;
                dec.checkDicSize = 0;
            }
            while (rem > 0 && ok) {
                SizeT space = dec.dicBufSize - dec.dicPos;
                SizeT step = rem < space ? rem : space;
                if (!read_stream_bytes(s, &pos, dec.dic + dec.dicPos, step)) { ok = false; break; }
                if (!sink_feed(sink, dec.dic + dec.dicPos, step)) { ok = false; break; }
                dec.dicPos += step;
                dec.processedPos += (UInt32)step;
                if (dec.checkDicSize == 0 && dec.processedPos >= dict_size)
                    dec.checkDicSize = dict_size;
                if (dec.dicPos == dec.dicBufSize) dec.dicPos = 0;
                rem -= (uint32_t)step;
            }
        } else if (ctrl >= 0x80) {
            uint8_t hdr[4];
            if (!read_stream_bytes(s, &pos, hdr, 4)) { ok = false; break; }
            uint32_t unpack_rem = (((uint32_t)(ctrl & 0x1Fu) << 16) | ((uint32_t)hdr[0] << 8) | hdr[1]) + 1u;
            uint32_t pack_size = (((uint32_t)hdr[2] << 8) | hdr[3]) + 1u;
            unsigned mode = (ctrl >> 5) & 3u;
            if (mode >= 2) {
                uint8_t lprop = 0;
                if (!read_stream_bytes(s, &pos, &lprop, 1)) { ok = false; break; }
                if (!probs_ready || lprop != last_lprop) {
                    if (probs_ready) LzmaDec_FreeProbs(&dec, &lzma_allocator);
                    uint8_t p5[5];
                    p5[0] = lprop;
                    p5[1] = (uint8_t)(dict_size & 0xFF);
                    p5[2] = (uint8_t)((dict_size >> 8) & 0xFF);
                    p5[3] = (uint8_t)((dict_size >> 16) & 0xFF);
                    p5[4] = (uint8_t)((dict_size >> 24) & 0xFF);
                    if (LzmaDec_AllocateProbs(&dec, p5, 5, &lzma_allocator) != SZ_OK) {
                        ok = fail(s, "LZMA2 probs allocation failed");
                        break;
                    }
                    probs_ready = true;
                    last_lprop = lprop;
                }
            }
            if (!probs_ready) { ok = fail(s, "LZMA2 stream missing properties"); break; }
            ez_lzma2_reset(&dec, mode == 3, mode >= 1);

            if (!read_stream_bytes(s, &pos, in_buf, pack_size)) { ok = false; break; }
            const Byte *in_ptr = in_buf;
            SizeT in_rem = pack_size;

            while (unpack_rem > 0 && ok) {
                SizeT old_pos = dec.dicPos;
                SizeT space = dec.dicBufSize - old_pos;
                SizeT step = unpack_rem < space ? unpack_rem : space;
                SizeT src_len = in_rem;
                ELzmaFinishMode fmode = (step == unpack_rem) ? LZMA_FINISH_END : LZMA_FINISH_ANY;
                ELzmaStatus st;
                SRes res = LzmaDec_DecodeToDic(&dec, old_pos + step, in_ptr, &src_len, fmode, &st);
                SizeT produced = dec.dicPos - old_pos;
                if (res != SZ_OK || (produced == 0 && src_len == 0)) {
                    ok = fail(s, "LZMA2 decode error %d", (int)res);
                    break;
                }
                if (produced > 0 && !sink_feed(sink, dec.dic + old_pos, produced)) {
                    ok = false;
                    break;
                }
                in_ptr += src_len;
                in_rem -= src_len;
                unpack_rem -= (uint32_t)produced;
                if (dec.dicPos == dec.dicBufSize) dec.dicPos = 0;
            }
        } else {
            ok = fail(s, "invalid LZMA2 control byte 0x%02x", ctrl);
            break;
        }
    }

    if (sink->cur_out) { SDL_CloseIO(sink->cur_out); sink->cur_out = NULL; }
    if (probs_ready) LzmaDec_FreeProbs(&dec, &lzma_allocator);
    free(dec.dic);
    free(in_buf);
    return ok && sink->ok;
}

static bool decode_stored_chunk(Setup *s, uint64_t chunk_off, ChunkSink *sink)
{
    uint8_t *buf = (uint8_t *)malloc(65536);
    if (!buf) return fail(s, "out of memory");
    bool ok = true;
    for (size_t i = 0; i < sink->count && ok; i++) {
        ExtractItem *it = &sink->items[i];
        char full[1280];
        snprintf(full, sizeof full, "%s/%s", sink->dest_root, it->relpath);
        ensure_parent_dirs(full);
        SDL_IOStream *o = SDL_IOFromFile(full, "wb");
        if (!o) { ok = fail(s, "cannot create %s", it->relpath); break; }
        uint64_t rem = it->size, off = chunk_off + it->offset;
        while (rem > 0) {
            size_t step = rem < 65536 ? (size_t)rem : 65536;
            if (!read_at(s, off, buf, step) || SDL_WriteIO(o, buf, step) != step) {
                ok = fail(s, "failed copying %s", it->relpath);
                break;
            }
            off += step; rem -= step;
            *sink->done_bytes += step;
        }
        SDL_CloseIO(o);
        if (ok && (it->flags & CHUNK_CALL_OPT)) {
            if (!untransform_call_file(full)) {
                ok = fail(s, "call-opt decode failed for %s", it->relpath);
                break;
            }
        }
        if (sink->progress) sink->progress(*sink->done_bytes, sink->total_bytes);
    }
    free(buf);
    return ok;
}


static void extract_d3dx9_29_from_redist(const char *dest)
{
    char redist_path[1280], cab_path[1280], dll_path[1280];
    snprintf(redist_path, sizeof redist_path, "%s/_dx_redist.exe", dest);
    snprintf(cab_path, sizeof cab_path, "%s/_dx_29.cab", dest);
    snprintf(dll_path, sizeof dll_path, "%s/d3dx9_29.dll", dest);

    FILE *check = fopen(redist_path, "rb");
    if (!check) return;
    fclose(check);

    struct mscab_decompressor *cabd = mspack_create_cab_decompressor(NULL);
    if (cabd) {
        struct mscabd_cabinet *cab = cabd->search(cabd, redist_path);
        if (cab) {
            bool got_cab = false;
            for (struct mscabd_cabinet *c = cab; c && !got_cab; c = c->next) {
                for (struct mscabd_file *f = c->files; f; f = f->next) {
                    if (f->filename &&
                        strcasestr(f->filename, "d3dx9_29") &&
                        strcasestr(f->filename, "x86") &&
                        ends_with_ci(f->filename, ".cab")) {
                        if (cabd->extract(cabd, f, cab_path) == MSPACK_ERR_OK) {
                            got_cab = true;
                        }
                        break;
                    }
                }
            }
            cabd->close(cabd, cab);

            if (got_cab) {
                struct mscabd_cabinet *inner = cabd->open(cabd, cab_path);
                if (inner) {
                    for (struct mscabd_file *f = inner->files; f; f = f->next) {
                        if (f->filename && strcasecmp(f->filename, "d3dx9_29.dll") == 0) {
                            cabd->extract(cabd, f, dll_path);
                            break;
                        }
                    }
                    cabd->close(cabd, inner);
                }
                remove(cab_path);
            }
        }
        mspack_destroy_cab_decompressor(cabd);
    }
    remove(redist_path);
}

bool inno_unpack(const char *setup, const char *dest, InnoProgress progress, char *err, size_t errlen)
{
    Setup s = {SDL_IOFromFile(setup, "rb"), err, errlen};
    if (!s.f) return fail(&s, "cannot open %s", setup);

    uint8_t *b1 = NULL, *b2 = NULL;
    FileEntry *files = NULL;
    DataEntry *data = NULL;
    ExtractItem *items = NULL;
    uint32_t nfiles = 0, ndata = 0;
    size_t nitems = 0;
    bool ok = false;

    uint32_t headers = 0, data_start = 0;
    char version[65] = {0};
    if (!find_offsets(&s, &headers, &data_start) || !read_at(&s, headers, version, 64))
        goto cleanup;

    bool is550 = (strcmp(version, SETUP_DATA_VER_550) == 0);
    bool is562 = (strcmp(version, SETUP_DATA_VER_562) == 0);
    if (!is550 && !is562) {
        fail(&s, "unsupported Inno Setup version: %s", version);
        goto cleanup;
    }

    uint64_t off = headers + 64u;
    size_t n1 = 0, n2 = 0;
    if (!(b1 = read_block(&s, &off, &n1)) || !(b2 = read_block(&s, &off, &n2)))
        goto cleanup;

    Reader r = {b1, b1 + n1, false};
    skip_strings(&r, is550 ? SETUP_HDR_STRINGS_550 : 34);
    uint32_t count[16];
    for (int i = 0; i < 16; i++) count[i] = u32(&r);
    take(&r, is550 ? SETUP_HDR_FIXED_550 : (87 + 6));
    if (r.bad || count[7] > 1000000 || count[8] > 1000000) {
        fail(&s, "failed parsing Inno Setup header");
        goto cleanup;
    }

    for (uint32_t i = 0; i < count[0] && !r.bad; i++) skip_strings(&r, 10), take(&r, 21);
    for (uint32_t i = 0; i < count[1] && !r.bad; i++) skip_strings(&r, 2), take(&r, 4);
    for (uint32_t i = 0; i < count[2] && !r.bad; i++) skip_strings(&r, 1);
    for (uint32_t i = 0; i < count[3] && !r.bad; i++) skip_strings(&r, 4), take(&r, 30);
    for (uint32_t i = 0; i < count[4] && !r.bad; i++) skip_strings(&r, 5), take(&r, 42);
    for (uint32_t i = 0; i < count[5] && !r.bad; i++) skip_strings(&r, 6), take(&r, 26);
    for (uint32_t i = 0; i < count[6] && !r.bad; i++) skip_strings(&r, 7), take(&r, 27);

    nfiles = count[7];
    files = (FileEntry *)calloc(nfiles + 1u, sizeof *files);
    if (!files) { fail(&s, "out of memory"); goto cleanup; }
    for (uint32_t i = 0; i < nfiles && !r.bad; i++) {
        skip_strings(&r, 1);
        files[i].dest = utf8_string(&r);
        skip_strings(&r, 8);
        take(&r, 20);
        files[i].location = u32(&r);
        take(&r, 4 + 8 + 2 + 4 + 1);
    }
    if (r.bad) { fail(&s, "failed parsing Inno Setup file list"); goto cleanup; }

    ndata = count[8];
    if (n2 != (size_t)ndata * DATA_ENTRY_SIZE) {
        fail(&s, "unexpected data entry size (%zu for %u entries)", n2, ndata);
        goto cleanup;
    }
    data = (DataEntry *)calloc(ndata + 1u, sizeof *data);
    if (!data) { fail(&s, "out of memory"); goto cleanup; }
    for (uint32_t i = 0; i < ndata; i++) {
        const uint8_t *p = b2 + (size_t)i * DATA_ENTRY_SIZE;
        data[i].slice0 = le32(p);
        data[i].slice1 = le32(p + 4);
        data[i].chunk = (uint64_t)data_start + le32(p + 8);
        data[i].offset = le64(p + 12);
        data[i].size = le64(p + 20);
        data[i].chunk_size = le64(p + 28);
        data[i].flags = le16(p + 72);
    }

    items = (ExtractItem *)calloc(nfiles + 1u, sizeof *items);
    if (!items) { fail(&s, "out of memory"); goto cleanup; }
    uint64_t total_bytes = 0;
    for (uint32_t i = 0; i < nfiles; i++) {
        if (!files[i].dest || files[i].location >= ndata) continue;
        bool is_dx_redist = false;
        const char *rel = NULL;
        if (starts_with_ci(files[i].dest, "{app}\\")) {
            rel = files[i].dest + 6;
        } else if (starts_with_ci(files[i].dest, "{tmp}\\") &&
                   strcasestr(files[i].dest, "directx") &&
                   ends_with_ci(files[i].dest, ".exe")) {
            is_dx_redist = true;
            rel = "_dx_redist.exe";
        } else {
            continue;
        }
        if (ends_with_ci(rel, ".pdf") || ends_with_ci(rel, ".ico") ||
            ends_with_ci(rel, ".hashdb") || ends_with_ci(rel, ".info") ||
            ends_with_ci(rel, "webcache.zip"))
            continue;
        DataEntry *de = &data[files[i].location];
        if (de->flags & CHUNK_ENCRYPTED) {
            fail(&s, "encrypted GOG installers are not supported");
            goto cleanup;
        }
        ExtractItem *it = &items[nitems];
        if (is_dx_redist) {
            snprintf(it->relpath, sizeof it->relpath, "_dx_redist.exe");
        } else {
            unescape_inno_rel(rel, it->relpath, sizeof it->relpath);
        }
        if (!safe_path(it->relpath)) continue;
        it->chunk = de->chunk;
        it->offset = de->offset;
        it->size = de->size;
        it->flags = de->flags;
        total_bytes += it->size;
        nitems++;
    }

    if (nitems == 0) {
        fail(&s, "no Caesar IV game files found inside this installer");
        goto cleanup;
    }

    qsort(items, nitems, sizeof *items, cmp_extract_item);

    typedef struct { char src[1024]; char dst[1024]; } DupCopy;
    DupCopy *dups = (DupCopy *)calloc(nitems + 1u, sizeof *dups);
    size_t ndups = 0;
    if (!dups) { fail(&s, "out of memory"); goto cleanup; }
    size_t uniq = 0;
    for (size_t k = 0; k < nitems; k++) {
        if (uniq > 0 &&
            items[k].chunk == items[uniq - 1].chunk &&
            items[k].offset == items[uniq - 1].offset &&
            items[k].size == items[uniq - 1].size) {
            if (strcmp(items[k].relpath, items[uniq - 1].relpath) != 0) {
                snprintf(dups[ndups].src, sizeof dups[ndups].src, "%s", items[uniq - 1].relpath);
                snprintf(dups[ndups].dst, sizeof dups[ndups].dst, "%s", items[k].relpath);
                ndups++;
            }
            total_bytes -= items[k].size;
        } else {
            if (uniq != k) items[uniq] = items[k];
            uniq++;
        }
    }
    nitems = uniq;

    uint64_t done_bytes = 0;
    size_t i = 0;
    ok = true;
    while (i < nitems && ok) {
        size_t j = i + 1;
        while (j < nitems && items[j].chunk == items[i].chunk) j++;
        ChunkSink sink = {0};
        sink.s = &s;
        sink.dest_root = dest;
        sink.items = &items[i];
        sink.count = j - i;
        sink.done_bytes = &done_bytes;
        sink.total_bytes = total_bytes;
        sink.progress = progress;
        sink.ok = true;

        if (items[i].flags & CHUNK_COMPRESSED) {
            ok = decode_lzma2_chunk(&s, items[i].chunk, &sink);
        } else {
            ok = decode_stored_chunk(&s, items[i].chunk, &sink);
        }
        i = j;
    }
    if (ok && ndups > 0) {
        uint8_t *cbuf = (uint8_t *)malloc(65536);
        if (!cbuf) { ok = fail(&s, "out of memory"); }
        for (size_t k = 0; k < ndups && ok; k++) {
            char spath[1280], dpath[1280];
            snprintf(spath, sizeof spath, "%s/%s", dest, dups[k].src);
            snprintf(dpath, sizeof dpath, "%s/%s", dest, dups[k].dst);
            ensure_parent_dirs(dpath);
            SDL_IOStream *in_f = SDL_IOFromFile(spath, "rb");
            SDL_IOStream *out_f = in_f ? SDL_IOFromFile(dpath, "wb") : NULL;
            if (!in_f || !out_f) {
                if (in_f) SDL_CloseIO(in_f);
                if (out_f) SDL_CloseIO(out_f);
                ok = fail(&s, "failed copying duplicate %s", dups[k].dst);
                break;
            }
            size_t nread;
            while ((nread = SDL_ReadIO(in_f, cbuf, 65536)) > 0) {
                if (SDL_WriteIO(out_f, cbuf, nread) != nread) {
                    ok = fail(&s, "failed writing duplicate %s", dups[k].dst);
                    break;
                }
            }
            SDL_CloseIO(in_f);
            SDL_CloseIO(out_f);
        }
        free(cbuf);
    }
    free(dups);
    if (ok) extract_d3dx9_29_from_redist(dest);
    if (ok && progress) progress(total_bytes, total_bytes);

cleanup:
    SDL_CloseIO(s.f);
    if (files) {
        for (uint32_t k = 0; k < nfiles; k++) free(files[k].dest);
        free(files);
    }
    free(data);
    free(items);
    free(b1);
    free(b2);
    return ok;
}
