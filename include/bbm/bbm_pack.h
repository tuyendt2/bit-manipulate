/* bbm_pack.h - bounds-checked byte cursors, TLV.
 *
 * Errors are sticky: after the first access outside the buffer, ok is false,
 * writes do nothing and reads return 0. Check ok once, at the end.
 */
#ifndef BBM_PACK_H
#define BBM_PACK_H

#include "bbm_endian.h"

typedef struct { uint8_t *buf;       size_t cap; size_t pos; bool ok; } bbm_wr_t;
typedef struct { const uint8_t *buf; size_t len; size_t pos; bool ok; } bbm_rd_t;

static inline bbm_wr_t bbm_wr_init(uint8_t *buf, size_t cap)
{
    bbm_wr_t w;
    w.buf = buf; w.cap = cap; w.pos = 0; w.ok = true;
    return w;
}

static inline bbm_rd_t bbm_rd_init(const uint8_t *buf, size_t len)
{
    bbm_rd_t r;
    r.buf = buf; r.len = len; r.pos = 0; r.ok = true;
    return r;
}

/* The only place that checks the write bound. Also used to leave room for a
 * length or CRC that is filled in later. */
static inline uint8_t *bbm_wr_reserve(bbm_wr_t *w, size_t n)
{
    if (!w->ok || n > w->cap - w->pos) { /* not pos + n > cap: that can wrap */
        w->ok = false;
        return NULL;
    }
    uint8_t *p = w->buf + w->pos;
    w->pos += n;
    return p;
}

/* The only place that checks the read bound. */
static inline const uint8_t *bbm_rd_take(bbm_rd_t *r, size_t n)
{
    if (!r->ok || n > r->len - r->pos) {
        r->ok = false;
        return NULL;
    }
    const uint8_t *p = r->buf + r->pos;
    r->pos += n;
    return p;
}

static inline size_t bbm_rd_left(const bbm_rd_t *r) { return r->ok ? r->len - r->pos : 0; }

static inline void bbm_wr_u8(bbm_wr_t *w, uint8_t v)     { uint8_t *p = bbm_wr_reserve(w, 1); if (p) p[0] = v; }
static inline void bbm_wr_be16(bbm_wr_t *w, uint16_t v)  { uint8_t *p = bbm_wr_reserve(w, 2); if (p) bbm_store_be16(p, v); }
static inline void bbm_wr_be24(bbm_wr_t *w, uint32_t v)  { uint8_t *p = bbm_wr_reserve(w, 3); if (p) bbm_store_be24(p, v); }
static inline void bbm_wr_be32(bbm_wr_t *w, uint32_t v)  { uint8_t *p = bbm_wr_reserve(w, 4); if (p) bbm_store_be32(p, v); }
static inline void bbm_wr_be64(bbm_wr_t *w, uint64_t v)  { uint8_t *p = bbm_wr_reserve(w, 8); if (p) bbm_store_be64(p, v); }
static inline void bbm_wr_le16(bbm_wr_t *w, uint16_t v)  { uint8_t *p = bbm_wr_reserve(w, 2); if (p) bbm_store_le16(p, v); }
static inline void bbm_wr_le24(bbm_wr_t *w, uint32_t v)  { uint8_t *p = bbm_wr_reserve(w, 3); if (p) bbm_store_le24(p, v); }
static inline void bbm_wr_le32(bbm_wr_t *w, uint32_t v)  { uint8_t *p = bbm_wr_reserve(w, 4); if (p) bbm_store_le32(p, v); }
static inline void bbm_wr_le64(bbm_wr_t *w, uint64_t v)  { uint8_t *p = bbm_wr_reserve(w, 8); if (p) bbm_store_le64(p, v); }

static inline void bbm_wr_bytes(bbm_wr_t *w, const void *src, size_t n)
{
    uint8_t *p = bbm_wr_reserve(w, n);
    if (p && n) memcpy(p, src, n);
}

static inline uint8_t  bbm_rd_u8(bbm_rd_t *r)   { const uint8_t *p = bbm_rd_take(r, 1); return p ? p[0] : 0; }
static inline uint16_t bbm_rd_be16(bbm_rd_t *r) { const uint8_t *p = bbm_rd_take(r, 2); return p ? bbm_load_be16(p) : 0; }
static inline uint32_t bbm_rd_be24(bbm_rd_t *r) { const uint8_t *p = bbm_rd_take(r, 3); return p ? bbm_load_be24(p) : 0; }
static inline uint32_t bbm_rd_be32(bbm_rd_t *r) { const uint8_t *p = bbm_rd_take(r, 4); return p ? bbm_load_be32(p) : 0; }
static inline uint64_t bbm_rd_be64(bbm_rd_t *r) { const uint8_t *p = bbm_rd_take(r, 8); return p ? bbm_load_be64(p) : 0; }
static inline uint16_t bbm_rd_le16(bbm_rd_t *r) { const uint8_t *p = bbm_rd_take(r, 2); return p ? bbm_load_le16(p) : 0; }
static inline uint32_t bbm_rd_le24(bbm_rd_t *r) { const uint8_t *p = bbm_rd_take(r, 3); return p ? bbm_load_le24(p) : 0; }
static inline uint32_t bbm_rd_le32(bbm_rd_t *r) { const uint8_t *p = bbm_rd_take(r, 4); return p ? bbm_load_le32(p) : 0; }
static inline uint64_t bbm_rd_le64(bbm_rd_t *r) { const uint8_t *p = bbm_rd_take(r, 8); return p ? bbm_load_le64(p) : 0; }

static inline void bbm_rd_bytes(bbm_rd_t *r, void *dst, size_t n)
{
    const uint8_t *p = bbm_rd_take(r, n);
    if (p && n) memcpy(dst, p, n);
}

/* ---- TLV: 1-byte type, 1-byte length, value ----------------------------- */

static inline void bbm_wr_tlv(bbm_wr_t *w, uint8_t type, const void *val, uint8_t len)
{
    bbm_wr_u8(w, type);
    bbm_wr_u8(w, len);
    bbm_wr_bytes(w, val, len);
}

/* Next element as a reader limited to its value. Returns false at the end of
 * the data or on a truncated element; r->ok tells the two apart. */
static inline bool bbm_rd_tlv(bbm_rd_t *r, uint8_t *type, bbm_rd_t *val)
{
    if (bbm_rd_left(r) == 0) return false;
    *type = bbm_rd_u8(r);
    size_t         n = bbm_rd_u8(r);
    const uint8_t *p = bbm_rd_take(r, n);
    if (!p) return false;
    *val = bbm_rd_init(p, n);
    return true;
}

#endif /* BBM_PACK_H */
