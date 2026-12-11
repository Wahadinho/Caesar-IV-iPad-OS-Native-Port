// Microsoft's XML document objects (MSXML's IXMLDOM*), which the game reads its text, layouts and scenarios through,
// on the Mac's libxml2. Interfaces are the original vtables; a wrapper keeps its document alive.
#include <libxml/parser.h>
#include <libxml/xpath.h>
#include <libxml/xmlsave.h>
#include <sys/stat.h>
#include <unistd.h>
#include "port.h"
enum { X_doc, X_elem, X_attr, X_node, X_list, X_map, X_err, X_count };
typedef struct { xmlDocPtr doc; int refs; } docref;
typedef struct { int kind, refs; xmlNodePtr n; docref *d; xmlNodePtr *v; int nv, at; int err, line; char why[200]; } xobj;   // host side; the guest has {vtable, -, xobj*}
static uint32_t vt[X_count]; static const win32hle_shim *T[X_count];
static xobj *X(uint32_t g) { return *(xobj **)hle_ptr(g + 8); }
#define ME X(A32(0))
static uint32_t obj(int kind, docref *d) {
    xobj *o = calloc(1, sizeof *o); o->kind = kind; o->refs = 1; o->d = d; if (d) d->refs++;
    if (!vt[kind]) vt[kind] = hle_com_vtable(T[kind]);
    uint32_t g = hle_va(hle_alloc(16)); MEM32(g) = vt[kind]; *(xobj **)hle_ptr(g + 8) = o; return g;
}
static uint32_t node(xmlNodePtr n, docref *d) {          // a new wrapper each time; IUnknown identity is not relied on
    if (!n) return 0;
    uint32_t g = obj(n->type == XML_DOCUMENT_NODE ? X_doc : n->type == XML_ELEMENT_NODE ? X_elem : n->type == XML_ATTRIBUTE_NODE ? X_attr : X_node, d); X(g)->n = n; return g;
}
static void x_AddRef(void) { RET(++ME->refs, 1); }
static void x_Release(void) {
    uint32_t g = A32(0); xobj *o = X(g); int r = --o->refs;
    if (!r) { if (o->d && --o->d->refs == 0) { xmlFreeDoc(o->d->doc); free(o->d); } free(o->v); free(o); hle_free(hle_ptr(g)); }
    RET(r, 1);
}
static void x_QueryInterface(void) {                     // node interfaces by their first word; anything else that fits is refused
    uint32_t d = MEM32(A32(1)), out = A32(2); xobj *o = ME; int k = o->kind, ok = d == 0 || d == 0x00020400;   // IUnknown, IDispatch
    int isnode = k <= X_node; if (d == 0x2933BF80) ok = isnode; if (d == 0x2933BF81) ok = k == X_doc; if (d == 0x2933BF86) ok = k == X_elem; if (d == 0x2933BF85) ok = k == X_attr;
    if (d == 0x2933BF87 || d == 0x2933BF84) ok = k == X_node && (o->n->type == XML_TEXT_NODE || o->n->type == XML_CDATA_SECTION_NODE); if (d == 0x2933BF88) ok = k == X_node && o->n->type == XML_COMMENT_NODE;
    if (d == 0x2933BF82) ok = k == X_list; if (d == 0x2933BF83) ok = k == X_map;
    if (ok) o->refs++, MEM32(out) = A32(0); else { MEM32(out) = 0; if (port_trace("xml")) port_log("xml: no interface %08X on kind %d", d, k); }
    RET(ok ? 0 : 0x80004002u, 3);
}
static void x_todo(void) { port_unimplemented(g_cur_import); hle_fatal("xml method %s is not written yet", g_cur_import); }

// ---- strings
static uint32_t bstr8(const char *s) { uint32_t n = 0, cap = (uint32_t)strlen(s) + 1, b = hle_va(hle_alloc(2 * cap + 24)) + 16; n = port_put_wide(b, cap, s); MEM32(b - 4) = 2 * n; return b; }
static char *str8(uint32_t w) { uint32_t n = port_wcslen(w); char *s = malloc(3 * n + 1); port_utf8(w, s, 3 * n + 1); if (!w) *s = 0; return s; }
static char *trimmed(xmlNodePtr n) {                     // the text of a node, without the white space around it, as MSXML gives it
    xmlChar *c = xmlNodeGetContent(n); char *s = strdup(c ? (char *)c : ""); if (c) xmlFree(c); if (n->type == XML_ATTRIBUTE_NODE) return s;
    size_t a = strspn(s, " \t\r\n"), z = strlen(s); while (z > a && strchr(" \t\r\n", s[z - 1])) z--; memmove(s, s + a, z - a); s[z - a] = 0; return s;
}
static void put_variant_str(uint32_t v, const char *s) { memset(hle_ptr(v), 0, 16); if (s) MEM16(v) = 8, MEM32(v + 8) = bstr8(s); else MEM16(v) = 1; }   // VT_BSTR, VT_NULL
static char *variant_str(int arg) {                      // a VARIANT passed by value at argument `arg`, as text
    uint32_t t = MEM16(g_esp + 4 + 4 * arg), v = A32(arg + 2); char b[64];
    if (t == 0x4008) return str8(MEM32(v)); if (t == 8) return str8(v);
    if (t == 3 || t == 22) snprintf(b, sizeof b, "%d", (int)v); else if (t == 19 || t == 23) snprintf(b, sizeof b, "%u", v); else if (t == 2) snprintf(b, sizeof b, "%d", (int16_t)v); else if (t == 11) snprintf(b, sizeof b, "%d", (int16_t)v ? -1 : 0);
    else if (t == 4) { float f; memcpy(&f, &v, 4); snprintf(b, sizeof b, "%g", f); } else if (t == 5) { double d; memcpy(&d, hle_ptr(g_esp + 4 + 4 * (arg + 2)), 8); snprintf(b, sizeof b, "%.15g", d); }
    else { port_log("xml: variant type %u as text", t); *b = 0; }
    return strdup(b);
}

// ---- nodes
#define OUTN(slot, e) static void n_##slot(void) { xobj *o = ME; xmlNodePtr n = o->n; uint32_t r = node(e, o->d); if (A32(1)) MEM32(A32(1)) = r; RET(r ? 0 : 1, 2); }
static xmlNodePtr kids(xmlNodePtr n) { return n->type == XML_ATTRIBUTE_NODE || n->type == XML_ELEMENT_NODE || n->type == XML_DOCUMENT_NODE ? n->children : NULL; }
static xmlNodePtr last(xmlNodePtr n) { return kids(n) ? n->last : NULL; }
OUTN(parentNode, n->type == XML_ATTRIBUTE_NODE ? NULL : n->parent) OUTN(firstChild, kids(n)) OUTN(lastChild, last(n)) OUTN(previousSibling, n->type == XML_ATTRIBUTE_NODE ? NULL : n->prev) OUTN(nextSibling, n->type == XML_ATTRIBUTE_NODE ? NULL : n->next)
OUTN(ownerDocument, (xmlNodePtr)o->d->doc) OUTN(documentElement, xmlDocGetRootElement(o->d->doc))
static const char *name_of(xmlNodePtr n, char *b, size_t z) {
    switch (n->type) { case XML_TEXT_NODE: return "#text"; case XML_COMMENT_NODE: return "#comment"; case XML_CDATA_SECTION_NODE: return "#cdata-section"; case XML_DOCUMENT_NODE: return "#document"; default: break; }
    if ((n->type == XML_ELEMENT_NODE || n->type == XML_ATTRIBUTE_NODE) && n->ns && n->ns->prefix) { snprintf(b, z, "%s:%s", n->ns->prefix, n->name); return b; } return (const char *)n->name;
}
static void n_nodeName(void) { char b[300]; MEM32(A32(1)) = bstr8(name_of(ME->n, b, sizeof b)); RET(0, 2); }
static void n_baseName(void) { MEM32(A32(1)) = bstr8(ME->n->name ? (char *)ME->n->name : ""); RET(0, 2); }
static void n_nodeValue(void) { xmlNodePtr n = ME->n; if (n->type == XML_ELEMENT_NODE || n->type == XML_DOCUMENT_NODE) { put_variant_str(A32(1), NULL); RET(1, 2); } xmlChar *c = xmlNodeGetContent(n); put_variant_str(A32(1), c ? (char *)c : ""); xmlFree(c); RET(0, 2); }
static void set_text(xmlNodePtr n, const char *s) { xmlChar *e = xmlEncodeSpecialChars(n->doc, (const xmlChar *)s); xmlNodeSetContent(n, n->type == XML_TEXT_NODE || n->type == XML_CDATA_SECTION_NODE || n->type == XML_COMMENT_NODE ? (const xmlChar *)s : e); xmlFree(e); }
static void n_put_nodeValue(void) { char *s = variant_str(1); set_text(ME->n, s); free(s); RET(0, 5); }
static void n_nodeType(void) { MEM32(A32(1)) = ME->n->type; RET(0, 2); }                    // libxml2 numbers the types as MSXML does
static void n_nodeTypeString(void) { static const char *N[] = { "", "element", "attribute", "text", "cdatasection", "entityreference", "entity", "processinginstruction", "comment", "document" }; int t = ME->n->type; MEM32(A32(1)) = bstr8(t < 10 ? N[t] : ""); RET(0, 2); }
static void n_text(void) { char *s = trimmed(ME->n); MEM32(A32(1)) = bstr8(s); free(s); RET(0, 2); }
static void n_put_text(void) { char *s = str8(A32(1)); set_text(ME->n, s); free(s); RET(0, 2); }
static void n_typedValue(void) { char *s = trimmed(ME->n); put_variant_str(A32(1), s); free(s); RET(0, 2); }
static void n_dataType(void) { put_variant_str(A32(1), NULL); RET(1, 2); }
static void n_put_dataType(void) { RET(0, 2); }
static void n_hasChildNodes(void) { int r = kids(ME->n) != NULL; MEM16(A32(1)) = r ? 0xFFFF : 0; RET(r ? 0 : 1, 2); }
static void n_true(void) { MEM16(A32(1)) = 0xFFFF; RET(0, 2); }
static void n_empty(void) { MEM32(A32(1)) = 0; RET(1, 2); }
static void n_xml(void) { xmlBufferPtr b = xmlBufferCreate(); if (ME->n->type == XML_DOCUMENT_NODE) { for (xmlNodePtr k = kids(ME->n); k; k = k->next) xmlNodeDump(b, ME->n->doc, k, 0, 0), xmlBufferCat(b, (xmlChar *)"\r\n"); } else xmlNodeDump(b, ME->n->doc, ME->n, 0, 0); MEM32(A32(1)) = bstr8((char *)xmlBufferContent(b)); xmlBufferFree(b); RET(0, 2); }
static uint32_t list(int kind, docref *d) { return obj(kind, d); }
static void add(xobj *l, xmlNodePtr n) { if (!(l->nv & 15)) l->v = realloc(l->v, (size_t)(l->nv + 16) * sizeof *l->v); l->v[l->nv++] = n; }
static void n_childNodes(void) { xobj *o = ME; uint32_t g = list(X_list, o->d); for (xmlNodePtr k = kids(o->n); k; k = k->next) add(X(g), k); MEM32(A32(1)) = g; RET(0, 2); }
static void n_attributes(void) { xobj *o = ME; if (o->n->type != XML_ELEMENT_NODE) { MEM32(A32(1)) = 0; RET(1, 2); } uint32_t g = list(X_map, o->d); X(g)->n = o->n; for (xmlAttrPtr a = o->n->properties; a; a = a->next) add(X(g), (xmlNodePtr)a); MEM32(A32(1)) = g; RET(0, 2); }
static xmlNodePtr attach(xmlNodePtr parent, xmlNodePtr n) { xmlUnlinkNode(n); if (n->type == XML_ATTRIBUTE_NODE) return xmlAddChild(parent, n); n->parent = parent; n->prev = parent->last; n->next = NULL; if (parent->last) parent->last->next = n; else parent->children = n; parent->last = n; return n; }   // no merging of texts: wrappers point at them
static void n_appendChild(void) { xobj *c = X(A32(1)); attach(ME->n, c->n); if (A32(2)) { c->refs++; MEM32(A32(2)) = A32(1); } RET(0, 3); }
static void n_insertBefore(void) {                       // (child, VARIANT reference, out)
    xobj *c = X(A32(1)); uint32_t t = A32(2) & 0xFFFF, r = A32(4); if ((t == 9 || t == 13) && r) { xmlNodePtr b = X(r)->n, n = c->n; xmlUnlinkNode(n); n->parent = b->parent; n->next = b; n->prev = b->prev; if (b->prev) b->prev->next = n; else b->parent->children = n; b->prev = n; } else attach(ME->n, c->n);
    if (A32(6)) { c->refs++; MEM32(A32(6)) = A32(1); } RET(0, 7);
}
static void n_replaceChild(void) { xobj *c = X(A32(1)), *o = X(A32(2)); xmlReplaceNode(o->n, c->n); if (A32(3)) { o->refs++; MEM32(A32(3)) = A32(2); } RET(0, 4); }
static void n_removeChild(void) { xobj *c = X(A32(1)); xmlUnlinkNode(c->n); if (A32(2)) { c->refs++; MEM32(A32(2)) = A32(1); } RET(0, 3); }
static void n_cloneNode(void) { xobj *o = ME; MEM32(A32(2)) = node(xmlDocCopyNode(o->n, o->d->doc, (A32(1) & 0xFFFF) ? 1 : 2), o->d); RET(0, 3); }
static xmlXPathObjectPtr query(xobj *o, uint32_t w) { char *s = str8(w); xmlXPathContextPtr c = xmlXPathNewContext(o->d->doc); c->node = o->n; xmlXPathObjectPtr r = xmlXPathEvalExpression((xmlChar *)s, c); if (!r) port_log("xml: query \"%s\" not understood", s); xmlXPathFreeContext(c); free(s); return r; }
static void n_selectNodes(void) { xobj *o = ME; xmlXPathObjectPtr r = query(o, A32(1)); if (!r) { MEM32(A32(2)) = 0; RET(0x80004005u, 3); } uint32_t g = list(X_list, o->d); for (int i = 0; r->nodesetval && i < r->nodesetval->nodeNr; i++) add(X(g), r->nodesetval->nodeTab[i]); xmlXPathFreeObject(r); MEM32(A32(2)) = g; RET(0, 3); }
static void n_selectSingleNode(void) { xobj *o = ME; xmlXPathObjectPtr r = query(o, A32(1)); uint32_t g = r && r->nodesetval && r->nodesetval->nodeNr ? node(r->nodesetval->nodeTab[0], o->d) : 0; if (r) xmlXPathFreeObject(r); MEM32(A32(2)) = g; RET(g ? 0 : 1, 3); }

// ---- elements and attributes
static void e_getAttribute(void) { char *s = str8(A32(1)); xmlChar *v = xmlGetProp(ME->n, (xmlChar *)s); put_variant_str(A32(2), (char *)v); free(s); int r = v == NULL; if (v) xmlFree(v); RET(r, 3); }
static void e_setAttribute(void) { char *s = str8(A32(1)), *v = variant_str(2); xmlSetProp(ME->n, (xmlChar *)s, (xmlChar *)v); free(s); free(v); RET(0, 6); }
static void e_removeAttribute(void) { char *s = str8(A32(1)); xmlUnsetProp(ME->n, (xmlChar *)s); free(s); RET(0, 2); }
static void e_getAttributeNode(void) { xobj *o = ME; char *s = str8(A32(1)); uint32_t g = node((xmlNodePtr)xmlHasProp(o->n, (xmlChar *)s), o->d); free(s); MEM32(A32(2)) = g; RET(g ? 0 : 1, 3); }
static void e_setAttributeNode(void) { attach(ME->n, X(A32(1))->n); if (A32(2)) MEM32(A32(2)) = 0; RET(0, 3); }
static void walk(xobj *l, xmlNodePtr n, const char *name) { for (xmlNodePtr k = kids(n); k; k = k->next) if (k->type == XML_ELEMENT_NODE) { char b[300]; if (!strcmp(name, "*") || !strcmp(name, name_of(k, b, sizeof b))) add(l, k); walk(l, k, name); } }
static void n_getElementsByTagName(void) { xobj *o = ME; char *s = str8(A32(1)); uint32_t g = list(X_list, o->d); walk(X(g), o->n, s); free(s); MEM32(A32(2)) = g; RET(0, 3); }
static void e_normalize(void) { RET(0, 1); }

// ---- lists and attribute maps
static void l_item(void) { xobj *o = ME; uint32_t i = A32(1), g = i < (uint32_t)o->nv ? node(o->v[i], o->d) : 0; MEM32(A32(2)) = g; RET(g ? 0 : 1, 3); }
static void l_length(void) { MEM32(A32(1)) = (uint32_t)ME->nv; RET(0, 2); }
static void l_next(void) { xobj *o = ME; uint32_t g = o->at < o->nv ? node(o->v[o->at++], o->d) : 0; MEM32(A32(1)) = g; RET(g ? 0 : 1, 2); }
static void l_reset(void) { ME->at = 0; RET(0, 1); }
static void m_getNamedItem(void) { e_getAttributeNode(); }
static void m_setNamedItem(void) { e_setAttributeNode(); }
static void m_removeNamedItem(void) { xobj *o = ME; char *s = str8(A32(1)); xmlUnsetProp(o->n, (xmlChar *)s); free(s); if (A32(2)) MEM32(A32(2)) = 0; RET(0, 3); }

// ---- documents
static void blanks(xmlNodePtr n) { for (xmlNodePtr k = kids(n), nx; k; k = nx) { nx = k->next; if (k->type == XML_TEXT_NODE && xmlIsBlankNode(k)) { xmlUnlinkNode(k); xmlFreeNode(k); } else if (k->type == XML_ELEMENT_NODE) blanks(k); } }
static int parsed(xobj *o, xmlDocPtr d) {                // the document object starts over with what was read
    if (!d) { const xmlError *e = xmlGetLastError(); o->err = (int)0xC00CE558; o->line = e ? e->line : 0; snprintf(o->why, sizeof o->why, "%s", e && e->message ? e->message : "unreadable"); return 0; }
    blanks((xmlNodePtr)d); docref *r = calloc(1, sizeof *r); r->doc = d; r->refs = 1; if (--o->d->refs == 0) { xmlFreeDoc(o->d->doc); free(o->d); } o->d = r; o->n = (xmlNodePtr)d; o->err = 0; return 1;
}
enum { PARSE = XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING | XML_PARSE_NOENT | XML_PARSE_HUGE };
static void d_load(void) {                               // (VARIANT path, &ok)
    xobj *o = ME; char *p = variant_str(1), h[1024]; FILE *f = *p && hle_host_path(p, h, sizeof h) ? fopen(h, "rb") : NULL; int ok = 0;
    if (!*p) ok = parsed(o, xmlNewDoc((const xmlChar *)"1.0"));             // "" gives an empty document: the game makes its blank text page this way, once per run, and shows an error box if it fails
    else if (f) { struct stat st; fstat(fileno(f), &st); char *b = malloc((size_t)st.st_size + 1); size_t n = fread(b, 1, (size_t)st.st_size, f); fclose(f); ok = parsed(o, xmlReadMemory(b, (int)n, NULL, NULL, PARSE)); free(b); }
    else { o->err = (int)0x800C0006; snprintf(o->why, sizeof o->why, "The system cannot locate the object specified."); }
    if (!ok || port_trace("xml")) port_log("xml: load %s: %s%s", p, ok ? "ok" : "failed, ", ok ? "" : o->why);
    free(p); if (A32(5)) MEM16(A32(5)) = ok ? 0xFFFF : 0; RET(ok ? 0 : 1, 6);
}
static void d_loadXML(void) { xobj *o = ME; char *s = str8(A32(1)); char *e = strstr(s, "encoding="); if (e && e < s + 60) { char *q = strstr(s, "?>"); if (q) memset(s, ' ', (size_t)(q + 2 - s)); } size_t k = strspn(s, " \t\r\n"); int ok = parsed(o, xmlReadMemory(s + k, (int)strlen(s + k), NULL, "UTF-8", PARSE)); free(s); if (A32(2)) MEM16(A32(2)) = ok ? 0xFFFF : 0; RET(ok ? 0 : 1, 3); }
static void d_save(void) { xobj *o = ME; char *p = variant_str(1), h[1024]; hle_host_path_for_write(p, h, sizeof h, 0); int r = xmlSaveFormatFileEnc(h, o->d->doc, NULL, 0); hle_path_changed(); if (r < 0) port_log("xml: save %s failed", p); free(p); RET(r < 0 ? 0x80070005u : 0, 5); }
static void d_readyState(void) { MEM32(A32(1)) = 4; RET(0, 2); }
static void d_parseError(void) { xobj *o = ME; uint32_t g = obj(X_err, NULL); xobj *e = X(g); e->err = o->err, e->line = o->line; memcpy(e->why, o->why, sizeof e->why); MEM32(A32(1)) = g; RET(0, 2); }
static void d_put(void) { RET(0, 2); } static void d_false(void) { MEM16(A32(1)) = 0; RET(0, 2); }
static void d_abort(void) { RET(0, 1); }
#define MAKE(nm, e) static void d_##nm(void) { xobj *o = ME; xmlDocPtr D = o->d->doc; char *s = str8(A32(1)); xmlChar *S = (xmlChar *)s; MEM32(A32(2)) = node((xmlNodePtr)(e), o->d); free(s); RET(0, 3); }
MAKE(createElement, xmlNewDocNode(D, NULL, S, NULL)) MAKE(createTextNode, xmlNewDocText(D, S)) MAKE(createComment, xmlNewDocComment(D, S)) MAKE(createCDATASection, xmlNewCDataBlock(D, S, (int)strlen(s))) MAKE(createAttribute, xmlNewDocProp(D, S, (xmlChar *)""))
static void d_createPI(void) { xobj *o = ME; char *t = str8(A32(1)), *c = str8(A32(2)); MEM32(A32(3)) = node(xmlNewDocPI(o->d->doc, (xmlChar *)t, (xmlChar *)c), o->d); free(t); free(c); RET(0, 4); }
static void d_createNode(void) {                         // (VARIANT type, name, namespace, out)
    xobj *o = ME; char *t = variant_str(1), *n = str8(A32(5)); int k = atoi(t) ? atoi(t) : !strcmp(t, "element") ? 1 : !strcmp(t, "attribute") ? 2 : !strcmp(t, "text") ? 3 : 8; xmlDocPtr D = o->d->doc;
    xmlNodePtr r = k == 1 ? xmlNewDocNode(D, NULL, (xmlChar *)n, NULL) : k == 2 ? (xmlNodePtr)xmlNewDocProp(D, (xmlChar *)n, (xmlChar *)"") : k == 3 ? xmlNewDocText(D, (xmlChar *)"") : xmlNewDocComment(D, (xmlChar *)""); free(t); free(n); MEM32(A32(7)) = node(r, o->d); RET(0, 8);
}
static void r_code(void) { MEM32(A32(1)) = (uint32_t)ME->err; RET(ME->err ? 0 : 1, 2); }
static void r_reason(void) { MEM32(A32(1)) = ME->err ? bstr8(ME->why) : 0; RET(ME->err ? 0 : 1, 2); }
static void r_line(void) { MEM32(A32(1)) = (uint32_t)ME->line; RET(0, 2); }
static void r_zero(void) { MEM32(A32(1)) = 0; RET(0, 2); }

#define BASE(k) { k ".QueryInterface", x_QueryInterface }, { k ".AddRef", x_AddRef }, { k ".Release", x_Release }, { k ".GetTypeInfoCount", x_todo }, { k ".GetTypeInfo", x_todo }, { k ".GetIDsOfNames", x_todo }, { k ".Invoke", x_todo }
#define NODE(k) BASE(k), { k ".nodeName", n_nodeName }, { k ".nodeValue", n_nodeValue }, { k ".put_nodeValue", n_put_nodeValue }, { k ".nodeType", n_nodeType }, { k ".parentNode", n_parentNode }, { k ".childNodes", n_childNodes }, { k ".firstChild", n_firstChild }, { k ".lastChild", n_lastChild }, \
    { k ".previousSibling", n_previousSibling }, { k ".nextSibling", n_nextSibling }, { k ".attributes", n_attributes }, { k ".insertBefore", n_insertBefore }, { k ".replaceChild", n_replaceChild }, { k ".removeChild", n_removeChild }, { k ".appendChild", n_appendChild }, { k ".hasChildNodes", n_hasChildNodes }, \
    { k ".ownerDocument", n_ownerDocument }, { k ".cloneNode", n_cloneNode }, { k ".nodeTypeString", n_nodeTypeString }, { k ".text", n_text }, { k ".put_text", n_put_text }, { k ".specified", n_true }, { k ".definition", n_empty }, { k ".nodeTypedValue", n_typedValue }, { k ".put_nodeTypedValue", n_put_nodeValue }, \
    { k ".dataType", n_dataType }, { k ".put_dataType", n_put_dataType }, { k ".xml", n_xml }, { k ".transformNode", x_todo }, { k ".selectNodes", n_selectNodes }, { k ".selectSingleNode", n_selectSingleNode }, { k ".parsed", n_true }, { k ".namespaceURI", n_empty }, { k ".prefix", n_empty }, { k ".baseName", n_baseName }, { k ".transformNodeToObject", x_todo }
static const win32hle_shim T_doc[] = { NODE("XMLDocument"), { "XMLDocument.doctype", n_empty }, { "XMLDocument.implementation", x_todo }, { "XMLDocument.documentElement", n_documentElement }, { "XMLDocument.putref_documentElement", x_todo }, { "XMLDocument.createElement", d_createElement }, { "XMLDocument.createDocumentFragment", x_todo },
    { "XMLDocument.createTextNode", d_createTextNode }, { "XMLDocument.createComment", d_createComment }, { "XMLDocument.createCDATASection", d_createCDATASection }, { "XMLDocument.createProcessingInstruction", d_createPI }, { "XMLDocument.createAttribute", d_createAttribute }, { "XMLDocument.createEntityReference", x_todo },
    { "XMLDocument.getElementsByTagName", n_getElementsByTagName }, { "XMLDocument.createNode", d_createNode }, { "XMLDocument.nodeFromID", x_todo }, { "XMLDocument.load", d_load }, { "XMLDocument.readyState", d_readyState }, { "XMLDocument.parseError", d_parseError }, { "XMLDocument.url", n_empty }, { "XMLDocument.async", d_false }, { "XMLDocument.put_async", d_put },
    { "XMLDocument.abort", d_abort }, { "XMLDocument.loadXML", d_loadXML }, { "XMLDocument.save", d_save }, { "XMLDocument.validateOnParse", d_false }, { "XMLDocument.put_validateOnParse", d_put }, { "XMLDocument.resolveExternals", d_false }, { "XMLDocument.put_resolveExternals", d_put }, { "XMLDocument.preserveWhiteSpace", d_false }, { "XMLDocument.put_preserveWhiteSpace", d_put }, { "XMLDocument.put_on1", x_todo }, { "XMLDocument.put_on2", x_todo }, { "XMLDocument.put_on3", x_todo }, { 0, 0 } };
static const win32hle_shim T_elem[] = { NODE("XMLElement"), { "XMLElement.tagName", n_nodeName }, { "XMLElement.getAttribute", e_getAttribute }, { "XMLElement.setAttribute", e_setAttribute }, { "XMLElement.removeAttribute", e_removeAttribute }, { "XMLElement.getAttributeNode", e_getAttributeNode }, { "XMLElement.setAttributeNode", e_setAttributeNode }, { "XMLElement.removeAttributeNode", x_todo }, { "XMLElement.getElementsByTagName", n_getElementsByTagName }, { "XMLElement.normalize", e_normalize }, { 0, 0 } };
static const win32hle_shim T_attr[] = { NODE("XMLAttribute"), { "XMLAttribute.name", n_nodeName }, { "XMLAttribute.value", n_nodeValue }, { "XMLAttribute.put_value", n_put_nodeValue }, { 0, 0 } };
static const win32hle_shim T_node[] = { NODE("XMLNode"), { "XMLNode.data", n_text }, { "XMLNode.put_data", n_put_text }, { "XMLNode.length", x_todo }, { "XMLNode.substringData", x_todo }, { "XMLNode.appendData", x_todo }, { "XMLNode.insertData", x_todo }, { "XMLNode.deleteData", x_todo }, { "XMLNode.replaceData", x_todo }, { "XMLNode.splitText", x_todo }, { 0, 0 } };
static const win32hle_shim T_list[] = { BASE("XMLList"), { "XMLList.item", l_item }, { "XMLList.length", l_length }, { "XMLList.nextNode", l_next }, { "XMLList.reset", l_reset }, { "XMLList._newEnum", x_todo }, { 0, 0 } };
static const win32hle_shim T_map[] = { BASE("XMLMap"), { "XMLMap.getNamedItem", m_getNamedItem }, { "XMLMap.setNamedItem", m_setNamedItem }, { "XMLMap.removeNamedItem", m_removeNamedItem }, { "XMLMap.item", l_item }, { "XMLMap.length", l_length }, { "XMLMap.getQualifiedItem", x_todo }, { "XMLMap.removeQualifiedItem", x_todo }, { "XMLMap.nextNode", l_next }, { "XMLMap.reset", l_reset }, { "XMLMap._newEnum", x_todo }, { 0, 0 } };
static const win32hle_shim T_err[] = { BASE("XMLError"), { "XMLError.errorCode", r_code }, { "XMLError.url", n_empty }, { "XMLError.reason", r_reason }, { "XMLError.srcText", n_empty }, { "XMLError.line", r_line }, { "XMLError.linepos", r_zero }, { "XMLError.filepos", r_zero }, { 0, 0 } };
static const win32hle_shim *T[X_count] = { T_doc, T_elem, T_attr, T_node, T_list, T_map, T_err };

static uint32_t create(const uint8_t *iid, uint32_t *out) {
    docref *d = calloc(1, sizeof *d); d->doc = xmlNewDoc((xmlChar *)"1.0"); d->refs = 0; *out = obj(X_doc, d); X(*out)->n = (xmlNodePtr)d->doc; (void)iid; return 0;
}
void port_xml_init(void) {
    static const uint8_t C[3][16] = { { 0x90, 0xBF, 0x33, 0x29, 0x36, 0x7B, 0xD2, 0x11, 0xB2, 0x0E, 0x00, 0xC0, 0x4F, 0x98, 0x3E, 0x60 }, { 0x91, 0xBF, 0x33, 0x29, 0x36, 0x7B, 0xD2, 0x11, 0xB2, 0x0E, 0x00, 0xC0, 0x4F, 0x98, 0x3E, 0x60 },
        { 0x32, 0x8F, 0x07, 0xF5, 0x51, 0xC5, 0xD3, 0x11, 0x89, 0xB9, 0x00, 0x00, 0xF8, 0x1F, 0xE2, 0x21 } };
    for (int i = 0; i < 3; i++) hle_com_register_class(C[i], create); xmlInitParser();
}
