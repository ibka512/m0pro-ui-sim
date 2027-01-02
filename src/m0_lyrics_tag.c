#include "m0_lyrics_tag.h"
#include "m0_pinyin_table.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Encoding Helpers (UTF-8 / UTF-16 / Latin-1 -> UTF-8, zero heap) ---- */

static size_t append_utf8_cp(char *dst, size_t cap, size_t pos, uint32_t cp) {
    if (pos + 1 >= cap) return pos;
    if (cp < 0x80u) {
        dst[pos++] = (char)cp;
    } else if (cp < 0x800u) {
        if (pos + 2 >= cap) return pos;
        dst[pos++] = (char)(0xC0u | (cp >> 6));
        dst[pos++] = (char)(0x80u | (cp & 0x3Fu));
    } else if (cp < 0x10000u) {
        if (pos + 3 >= cap) return pos;
        dst[pos++] = (char)(0xE0u | (cp >> 12));
        dst[pos++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        dst[pos++] = (char)(0x80u | (cp & 0x3Fu));
    } else if (cp <= 0x10FFFFu) {
        if (pos + 4 >= cap) return pos;
        dst[pos++] = (char)(0xF0u | (cp >> 18));
        dst[pos++] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
        dst[pos++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        dst[pos++] = (char)(0x80u | (cp & 0x3Fu));
    }
    dst[pos] = '\0';
    return pos;
}

static m0_gbk_decode_fn g_gbk_decoder = NULL;

void m0_lyrics_set_gbk_decoder(m0_gbk_decode_fn fn) {
    g_gbk_decoder = fn;
}

static bool is_valid_utf8(const uint8_t *s, size_t len) {
    size_t i = 0;
    while (i < len && s[i] != 0) {
        unsigned char c = s[i];
        if (c < 0x80u) { i++; }
        else if ((c & 0xE0u) == 0xC0u) {
            if (i + 1 >= len || (s[i + 1] & 0xC0u) != 0x80u) return false;
            i += 2;
        } else if ((c & 0xF0u) == 0xE0u) {
            if (i + 2 >= len || (s[i + 1] & 0xC0u) != 0x80u || (s[i + 2] & 0xC0u) != 0x80u) return false;
            i += 3;
        } else if ((c & 0xF8u) == 0xF0u) {
            if (i + 3 >= len || (s[i + 1] & 0xC0u) != 0x80u || (s[i + 2] & 0xC0u) != 0x80u ||
                (s[i + 3] & 0xC0u) != 0x80u) return false;
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

static void decode_latin1_to_utf8(const uint8_t *src, size_t len, char *dst, size_t cap) {
    size_t pos = 0;
    if (cap == 0) return;
    dst[0] = '\0';
    /* Many Chinese MP3 tags store UTF-8 or GBK bytes under enc=0 (Latin-1). */
    bool has_high = false;
    for (size_t i = 0; i < len && src[i] != 0; i++) {
        if (src[i] >= 0x80u) { has_high = true; break; }
    }
    if (has_high) {
        if (is_valid_utf8(src, len)) {
            size_t n = (len < cap - 1) ? len : (cap - 1);
            size_t i = 0;
            for (; i < n && src[i] != 0; i++) dst[i] = (char)src[i];
            dst[i] = '\0';
            return;
        }
        if (g_gbk_decoder && g_gbk_decoder(src, len, dst, cap)) {
            return;
        }
    }
    for (size_t i = 0; i < len && src[i] != 0; i++) {
        pos = append_utf8_cp(dst, cap, pos, (uint32_t)src[i]);
    }
}

static void decode_utf16_to_utf8(const uint8_t *src, size_t len, bool little_endian,
                                 char *dst, size_t cap) {
    size_t pos = 0;
    if (cap == 0) return;
    dst[0] = '\0';
    for (size_t i = 0; i + 1 < len; i += 2) {
        uint16_t u = little_endian
                         ? (uint16_t)((uint16_t)src[i] | ((uint16_t)src[i + 1] << 8))
                         : (uint16_t)(((uint16_t)src[i] << 8) | (uint16_t)src[i + 1]);
        if (u == 0) break;
        uint32_t cp = u;
        if (u >= 0xD800u && u <= 0xDBFFu && i + 3 < len) {
            uint16_t lo = little_endian
                              ? (uint16_t)((uint16_t)src[i + 2] | ((uint16_t)src[i + 3] << 8))
                              : (uint16_t)(((uint16_t)src[i + 2] << 8) | (uint16_t)src[i + 3]);
            if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                cp = 0x10000u + (((uint32_t)(u - 0xD800u) << 10) | (uint32_t)(lo - 0xDC00u));
                i += 2;
            }
        }
        pos = append_utf8_cp(dst, cap, pos, cp);
    }
}

static void copy_utf8_bounded(const uint8_t *src, size_t len, char *dst, size_t cap) {
    if (cap == 0) return;
    size_t n = (len < cap - 1) ? len : (cap - 1);
    /* Avoid splitting trailing UTF-8 multibyte sequence */
    while (n > 0 && n < len && (src[n] & 0xC0u) == 0x80u) n--;
    size_t i = 0;
    for (; i < n && src[i] != 0; i++) {
        dst[i] = (char)src[i];
    }
    dst[i] = '\0';
}

/* ---- ID3v2 (MP3) USLT Extractor ---- */

static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t read_synchsafe32(const uint8_t *p) {
    return ((uint32_t)(p[0] & 0x7Fu) << 21) |
           ((uint32_t)(p[1] & 0x7Fu) << 14) |
           ((uint32_t)(p[2] & 0x7Fu) << 7)  |
           (uint32_t)(p[3] & 0x7Fu);
}

static bool extract_id3v2_uslt(const uint8_t *buf, size_t len, char *out, size_t cap) {
    if (len < 10 || buf[0] != 'I' || buf[1] != 'D' || buf[2] != '3') return false;
    uint8_t ver_major = buf[3];
    if (ver_major != 3 && ver_major != 4) return false;
    uint32_t tag_sz = read_synchsafe32(buf + 6);
    size_t tag_end = (10u + (size_t)tag_sz <= len) ? (10u + (size_t)tag_sz) : len;

    size_t pos = 10;
    while (pos + 10 <= tag_end) {
        if (buf[pos] == 0) break; /* padding */
        uint32_t fsz = (ver_major == 4) ? read_synchsafe32(buf + pos + 4) : read_be32(buf + pos + 4);
        if (fsz == 0 || pos + 10 + (size_t)fsz > tag_end) break;

        if (memcmp(buf + pos, "USLT", 4) == 0 && fsz > 4) {
            const uint8_t *p = buf + pos + 10;
            size_t flen = fsz;
            uint8_t enc = p[0];
            /* Skip encoding (1B) + language (3B) */
            size_t off = 4;
            if (enc == 1 || enc == 2) {
                /* Skip UTF-16 null-terminated content descriptor */
                while (off + 1 < flen) {
                    uint8_t b0 = p[off], b1 = p[off + 1];
                    off += 2;
                    if (b0 == 0 && b1 == 0) break;
                }
                if (off >= flen) return false;
                bool le = true;
                if (enc == 2) {
                    le = false;
                } else if (off + 1 < flen) {
                    if (p[off] == 0xFFu && p[off + 1] == 0xFEu) { le = true; off += 2; }
                    else if (p[off] == 0xFEu && p[off + 1] == 0xFFu) { le = false; off += 2; }
                }
                decode_utf16_to_utf8(p + off, flen - off, le, out, cap);
                return out[0] != '\0';
            } else {
                /* Skip 1-byte null-terminated descriptor */
                while (off < flen && p[off] != 0) off++;
                if (off < flen) off++;
                if (off >= flen) return false;
                if (enc == 3) {
                    copy_utf8_bounded(p + off, flen - off, out, cap);
                } else {
                    decode_latin1_to_utf8(p + off, flen - off, out, cap);
                }
                return out[0] != '\0';
            }
        }
        pos += 10 + (size_t)fsz;
    }
    return false;
}

/* ---- FLAC Vorbis Comment LYRICS Extractor ---- */

static bool ci_prefix_eq(const char *s, size_t slen, const char *prefix) {
    size_t plen = strlen(prefix);
    if (slen < plen) return false;
    for (size_t i = 0; i < plen; i++) {
        if (tolower((unsigned char)s[i]) != tolower((unsigned char)prefix[i])) return false;
    }
    return true;
}

static bool extract_flac_lyrics(const uint8_t *buf, size_t len, char *out, size_t cap) {
    if (len < 8 || memcmp(buf, "fLaC", 4) != 0) return false;
    size_t pos = 4;
    while (pos + 4 <= len) {
        uint8_t hdr = buf[pos];
        bool is_last = (hdr & 0x80u) != 0;
        uint8_t btype = hdr & 0x7Fu;
        uint32_t blen = ((uint32_t)buf[pos + 1] << 16) |
                        ((uint32_t)buf[pos + 2] << 8)  |
                        (uint32_t)buf[pos + 3];
        pos += 4;
        if (pos + (size_t)blen > len) break;

        if (btype == 4) { /* VORBIS_COMMENT */
            const uint8_t *p = buf + pos;
            size_t off = 0;
            if (off + 4 > blen) return false;
            uint32_t vlen = read_le32(p + off);
            off += 4;
            if (off + vlen + 4 > blen) return false;
            off += vlen;
            uint32_t cnt = read_le32(p + off);
            off += 4;
            for (uint32_t i = 0; i < cnt && off + 4 <= blen; i++) {
                uint32_t clen = read_le32(p + off);
                off += 4;
                if (off + clen > blen) break;
                const char *kv = (const char *)(p + off);
                if (ci_prefix_eq(kv, clen, "LYRICS=")) {
                    copy_utf8_bounded((const uint8_t *)(kv + 7), clen - 7, out, cap);
                    return out[0] != '\0';
                }
                if (ci_prefix_eq(kv, clen, "UNSYNCEDLYRICS=")) {
                    copy_utf8_bounded((const uint8_t *)(kv + 15), clen - 15, out, cap);
                    return out[0] != '\0';
                }
                off += clen;
            }
            return false;
        }
        pos += blen;
        if (is_last) break;
    }
    return false;
}

bool m0_lyrics_extract_from_audio_buf(const uint8_t *buf,
                                      size_t len,
                                      char *out_utf8,
                                      size_t out_cap,
                                      m0_lyrics_source *out_src) {
    if (out_src) *out_src = M0_LYR_SRC_NONE;
    if (!buf || len < 4 || !out_utf8 || out_cap == 0) return false;
    out_utf8[0] = '\0';

    if (extract_id3v2_uslt(buf, len, out_utf8, out_cap)) {
        if (out_src) *out_src = M0_LYR_SRC_ID3;
        return true;
    }
    if (extract_flac_lyrics(buf, len, out_utf8, out_cap)) {
        if (out_src) *out_src = M0_LYR_SRC_FLAC;
        return true;
    }
    return false;
}

/* ---- LRC Time-Tag & Plain-Text Parser ---- */

static bool parse_lrc_timestamp(const char *s, size_t len, float *out_sec) {
    /* Expects mm:ss or mm:ss.xx or mm:ss.xxx */
    if (len < 4 || !isdigit((unsigned char)s[0])) return false;
    size_t i = 0;
    int min = 0;
    while (i < len && isdigit((unsigned char)s[i])) {
        min = min * 10 + (s[i] - '0');
        i++;
    }
    if (i >= len || s[i] != ':') return false;
    i++;
    if (i >= len || !isdigit((unsigned char)s[i])) return false;
    int sec = 0;
    while (i < len && isdigit((unsigned char)s[i])) {
        sec = sec * 10 + (s[i] - '0');
        i++;
    }
    float frac = 0.0f;
    if (i < len && (s[i] == '.' || s[i] == ':')) {
        i++;
        float scale = 0.1f;
        while (i < len && isdigit((unsigned char)s[i])) {
            frac += (float)(s[i] - '0') * scale;
            scale *= 0.1f;
            i++;
        }
    }
    if (i != len) return false;
    *out_sec = (float)(min * 60 + sec) + frac;
    return true;
}

static void insert_line_sorted(m0_lyrics_doc *doc, float t_sec, const char *txt, size_t tlen) {
    if (doc->count >= M0_LYR_DOC_MAX_LINES) return;
    while (tlen > 0 && (txt[tlen - 1] == '\r' || txt[tlen - 1] == ' ' || txt[tlen - 1] == '\t')) tlen--;
    if (tlen == 0) return;

    int ins = doc->count;
    while (ins > 0 && doc->lines[ins - 1].time_sec > t_sec) {
        doc->lines[ins] = doc->lines[ins - 1];
        ins--;
    }
    doc->lines[ins].time_sec = t_sec;
    copy_utf8_bounded((const uint8_t *)txt, tlen, doc->lines[ins].text, M0_LYR_LINE_TEXT_MAX);
    doc->count++;
}

void m0_lyrics_parse_text(const char *utf8_text, m0_lyrics_source source, m0_lyrics_doc *out) {
    memset(out, 0, sizeof(*out));
    out->source = source;
    if (!utf8_text || !utf8_text[0]) return;

    /* Pass 1: check for LRC timestamps and optional [offset:ms] */
    float offset_sec = 0.0f;
    bool has_ts = false;
    size_t len = strlen(utf8_text);
    size_t pos = 0;

    while (pos < len) {
        size_t eol = pos;
        while (eol < len && utf8_text[eol] != '\n') eol++;
        const char *line = utf8_text + pos;
        size_t lsz = eol - pos;
        if (lsz > 0 && line[lsz - 1] == '\r') lsz--;

        float ts_list[8];
        int ts_n = 0;
        size_t cur = 0;
        while (cur < lsz && line[cur] == '[') {
            size_t rb = cur + 1;
            while (rb < lsz && line[rb] != ']') rb++;
            if (rb >= lsz) break;
            float tval = 0.0f;
            if (parse_lrc_timestamp(line + cur + 1, rb - (cur + 1), &tval)) {
                if (ts_n < 8) ts_list[ts_n++] = tval;
                has_ts = true;
                cur = rb + 1;
            } else if (ci_prefix_eq(line + cur + 1, rb - (cur + 1), "offset:")) {
                offset_sec = (float)atoi(line + cur + 8) / 1000.0f;
                cur = lsz; /* skip metadata line */
                break;
            } else {
                /* Skip [ti:...], [ar:...], [al:...], etc. */
                cur = lsz;
                break;
            }
        }
        if (ts_n > 0 && cur < lsz) {
            while (cur < lsz && line[cur] == ' ') cur++;
            for (int k = 0; k < ts_n; k++) {
                float adj = ts_list[k] + offset_sec;
                if (adj < 0.0f) adj = 0.0f;
                insert_line_sorted(out, adj, line + cur, lsz - cur);
            }
        }
        pos = (eol < len) ? (eol + 1) : len;
    }

    if (has_ts && out->count > 0) {
        out->synced = true;
        return;
    }

    /* Fallback: plain unsynced lyrics -> free-scroll mode */
    out->synced = false;
    out->count = 0;
    pos = 0;
    while (pos < len && out->count < M0_LYR_DOC_MAX_LINES) {
        size_t eol = pos;
        while (eol < len && utf8_text[eol] != '\n') eol++;
        const char *line = utf8_text + pos;
        size_t lsz = eol - pos;
        while (lsz > 0 && (line[lsz - 1] == '\r' || line[lsz - 1] == ' ')) lsz--;
        if (lsz > 0) {
            out->lines[out->count].time_sec = -1.0f;
            copy_utf8_bounded((const uint8_t *)line, lsz,
                              out->lines[out->count].text, M0_LYR_LINE_TEXT_MAX);
            out->count++;
        }
        pos = (eol < len) ? (eol + 1) : len;
    }
}

void m0_lyrics_resolve_priority(const char *external_lrc,
                                const uint8_t *audio_buf,
                                size_t audio_len,
                                m0_lyrics_doc *out) {
    if (external_lrc && external_lrc[0]) {
        m0_lyrics_parse_text(external_lrc, M0_LYR_SRC_LRC, out);
        if (out->count > 0) return;
    }
    static char raw[4096];
    m0_lyrics_source src = M0_LYR_SRC_NONE;
    if (m0_lyrics_extract_from_audio_buf(audio_buf, audio_len, raw, sizeof(raw), &src)) {
        m0_lyrics_parse_text(raw, src, out);
        if (out->count > 0) return;
    }
    memset(out, 0, sizeof(*out));
    out->source = M0_LYR_SRC_NONE;
}

/* ---- Embedded Cover Art Span Locator (FLAC PICTURE + MP3 APIC, zero heap) ---- */

static m0_pic_format detect_pic_format(const char *mime, size_t mime_len,
                                       const uint8_t *magic, size_t magic_len) {
    if (magic && magic_len >= 4) {
        if (magic[0] == 0x89u && magic[1] == 0x50u && magic[2] == 0x4Eu && magic[3] == 0x47u) {
            return M0_PIC_PNG;
        }
        if (magic[0] == 0xFFu && magic[1] == 0xD8u && magic[2] == 0xFFu) {
            return M0_PIC_JPEG;
        }
    }
    if (mime && mime_len > 0) {
        if (ci_prefix_eq(mime, mime_len, "image/jpeg") ||
            ci_prefix_eq(mime, mime_len, "image/jpg") ||
            ci_prefix_eq(mime, mime_len, "jpeg") ||
            ci_prefix_eq(mime, mime_len, "jpg")) {
            return M0_PIC_JPEG;
        }
        if (ci_prefix_eq(mime, mime_len, "image/png") ||
            ci_prefix_eq(mime, mime_len, "png")) {
            return M0_PIC_PNG;
        }
    }
    return M0_PIC_NONE;
}

static bool find_flac_picture_in_buf(const uint8_t *buf, size_t len, m0_pic_span *out) {
    if (len < 8 || memcmp(buf, "fLaC", 4) != 0) return false;
    bool found_any = false;
    m0_pic_span best;
    memset(&best, 0, sizeof(best));

    size_t pos = 4;
    while (pos + 4 <= len) {
        uint8_t hdr = buf[pos];
        bool is_last = (hdr & 0x80u) != 0;
        uint8_t btype = hdr & 0x7Fu;
        uint32_t blen = ((uint32_t)buf[pos + 1] << 16) |
                        ((uint32_t)buf[pos + 2] << 8)  |
                        (uint32_t)buf[pos + 3];
        pos += 4;
        if (blen > len - pos) break;

        if (btype == 6 && blen >= 32) { /* METADATA_BLOCK_PICTURE */
            const uint8_t *p = buf + pos;
            size_t off = 0;
            uint32_t ptype = read_be32(p + off); off += 4;
            uint32_t mlen = read_be32(p + off); off += 4;
            if (mlen <= blen - off) {
                const char *mime = (const char *)(p + off);
                off += mlen;
                if (off + 4 <= blen) {
                    uint32_t dlen = read_be32(p + off); off += 4;
                    if (dlen <= blen - off && blen - off - dlen >= 20) {
                        off += dlen + 16; /* desc + w + h + depth + colors */
                        uint32_t datalen = read_be32(p + off); off += 4;
                        if (datalen >= 8 && datalen <= blen - off) {
                            m0_pic_format fmt = detect_pic_format(mime, mlen, p + off, datalen);
                            if (fmt != M0_PIC_NONE) {
                                if (!found_any || ptype == 3u) {
                                    best.format = fmt;
                                    best.picture_type = ptype;
                                    best.file_offset = (uint64_t)(pos + off);
                                    best.data_len = datalen;
                                    found_any = true;
                                    if (ptype == 3u) break; /* Front Cover wins immediately */
                                }
                            }
                        }
                    }
                }
            }
        }
        pos += blen;
        if (is_last) break;
    }
    if (found_any && out) *out = best;
    return found_any;
}

static bool find_id3_apic_in_buf(const uint8_t *buf, size_t len, m0_pic_span *out) {
    if (len < 10 || buf[0] != 'I' || buf[1] != 'D' || buf[2] != '3') return false;
    uint8_t ver_major = buf[3];
    if (ver_major != 3 && ver_major != 4) return false;
    uint32_t tag_sz = read_synchsafe32(buf + 6);
    size_t tag_end = (10u + (size_t)tag_sz <= len) ? (10u + (size_t)tag_sz) : len;

    bool found_any = false;
    m0_pic_span best;
    memset(&best, 0, sizeof(best));

    size_t pos = 10;
    while (pos + 10 <= tag_end) {
        if (buf[pos] == 0) break;
        uint32_t fsz = (ver_major == 4) ? read_synchsafe32(buf + pos + 4) : read_be32(buf + pos + 4);
        if (fsz == 0 || fsz > tag_end - (pos + 10)) break;

        if (memcmp(buf + pos, "APIC", 4) == 0 && fsz > 16) {
            const uint8_t *p = buf + pos + 10;
            size_t flen = fsz;
            uint8_t enc = p[0];
            size_t off = 1;
            size_t mstart = off;
            while (off < flen && p[off] != 0) off++;
            size_t mlen = off - mstart;
            if (off < flen) off++; /* skip NUL after mime */
            if (off < flen) {
                uint32_t ptype = p[off++];
                /* Skip description */
                if (enc == 1 || enc == 2) {
                    while (off + 1 < flen) {
                        uint8_t b0 = p[off], b1 = p[off + 1];
                        off += 2;
                        if (b0 == 0 && b1 == 0) break;
                    }
                } else {
                    while (off < flen && p[off] != 0) off++;
                    if (off < flen) off++;
                }
                if (off + 8 <= flen) {
                    uint32_t datalen = (uint32_t)(flen - off);
                    m0_pic_format fmt = detect_pic_format((const char *)(p + mstart), mlen,
                                                          p + off, datalen);
                    if (fmt != M0_PIC_NONE) {
                        if (!found_any || ptype == 3u) {
                            best.format = fmt;
                            best.picture_type = ptype;
                            best.file_offset = (uint64_t)(pos + 10 + off);
                            best.data_len = datalen;
                            found_any = true;
                            if (ptype == 3u) break;
                        }
                    }
                }
            }
        }
        pos += 10 + (size_t)fsz;
    }
    if (found_any && out) *out = best;
    return found_any;
}

bool m0_tag_find_picture_in_buf(const uint8_t *buf, size_t len, m0_pic_span *out) {
    if (out) memset(out, 0, sizeof(*out));
    if (!buf || len < 10) return false;
    if (find_flac_picture_in_buf(buf, len, out)) return true;
    if (find_id3_apic_in_buf(buf, len, out)) return true;
    return false;
}

bool m0_tag_find_picture_in_file(const char *path, m0_pic_span *out) {
    if (out) memset(out, 0, sizeof(*out));
    if (!path || !path[0]) return false;
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;

    uint8_t magic[10];
    if (fread(magic, 1, 10, fp) < 10) {
        fclose(fp);
        return false;
    }

    bool found_any = false;
    m0_pic_span best;
    memset(&best, 0, sizeof(best));

    if (memcmp(magic, "fLaC", 4) == 0) {
        if (fseek(fp, 4L, SEEK_SET) != 0) { fclose(fp); return false; }
        for (int blocks = 0; blocks < 64; blocks++) {
            uint8_t bhdr[4];
            if (fread(bhdr, 1, 4, fp) != 4) break;
            bool is_last = (bhdr[0] & 0x80u) != 0;
            uint8_t btype = bhdr[0] & 0x7Fu;
            uint32_t blen = ((uint32_t)bhdr[1] << 16) | ((uint32_t)bhdr[2] << 8) | (uint32_t)bhdr[3];
            long block_start = ftell(fp);
            if (block_start < 0) break;

            if (btype == 6 && blen >= 32 && blen <= 16u * 1024u * 1024u) {
                uint8_t phdr[8];
                if (fread(phdr, 1, 8, fp) == 8) {
                    uint32_t ptype = read_be32(phdr);
                    uint32_t mlen = read_be32(phdr + 4);
                    char mime[64];
                    memset(mime, 0, sizeof(mime));
                    if (mlen <= blen - 8) {
                        uint32_t rlen = mlen < (sizeof(mime) - 1) ? mlen : (uint32_t)(sizeof(mime) - 1);
                        if (rlen > 0) (void)fread(mime, 1, rlen, fp);
                        if (mlen > rlen && fseek(fp, (long)(mlen - rlen), SEEK_CUR) != 0) break;
                        uint8_t dlen_b[4];
                        if (fread(dlen_b, 1, 4, fp) == 4) {
                            uint32_t dlen = read_be32(dlen_b);
                            uint64_t consumed = 8ull + (uint64_t)mlen + 4ull + (uint64_t)dlen + 20ull;
                            if (consumed <= (uint64_t)blen &&
                                fseek(fp, (long)dlen + 16L, SEEK_CUR) == 0) {
                                uint8_t ilen_b[4];
                                if (fread(ilen_b, 1, 4, fp) == 4) {
                                    uint32_t datalen = read_be32(ilen_b);
                                    long data_off = ftell(fp);
                                    if (data_off >= 0 && datalen >= 8 &&
                                        consumed + (uint64_t)datalen <= (uint64_t)blen) {
                                        uint8_t img_magic[4] = {0, 0, 0, 0};
                                        (void)fread(img_magic, 1, 4, fp);
                                        m0_pic_format fmt = detect_pic_format(mime, mlen, img_magic, 4);
                                        if (fmt != M0_PIC_NONE) {
                                            if (!found_any || ptype == 3u) {
                                                best.format = fmt;
                                                best.picture_type = ptype;
                                                best.file_offset = (uint64_t)data_off;
                                                best.data_len = datalen;
                                                found_any = true;
                                                if (ptype == 3u) break;
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            if (is_last) break;
            if (fseek(fp, block_start + (long)blen, SEEK_SET) != 0) break;
        }
    } else if (magic[0] == 'I' && magic[1] == 'D' && magic[2] == '3' &&
               (magic[3] == 3 || magic[3] == 4)) {
        uint8_t ver_major = magic[3];
        uint32_t tag_sz = read_synchsafe32(magic + 6);
        uint64_t tag_end = 10ull + (uint64_t)tag_sz;
        uint64_t pos = 10ull;
        for (int frames = 0; frames < 128 && pos + 10ull <= tag_end; frames++) {
            if (fseek(fp, (long)pos, SEEK_SET) != 0) break;
            uint8_t fhdr[10];
            if (fread(fhdr, 1, 10, fp) != 10 || fhdr[0] == 0) break;
            uint32_t fsz = (ver_major == 4) ? read_synchsafe32(fhdr + 4) : read_be32(fhdr + 4);
            if (fsz == 0 || pos + 10ull + (uint64_t)fsz > tag_end) break;

            if (memcmp(fhdr, "APIC", 4) == 0 && fsz > 16 && fsz <= 16u * 1024u * 1024u) {
                uint8_t head[256];
                size_t hlen = fsz < sizeof(head) ? fsz : sizeof(head);
                if (fread(head, 1, hlen, fp) == hlen) {
                    uint8_t enc = head[0];
                    size_t off = 1;
                    size_t mstart = off;
                    while (off < hlen && head[off] != 0) off++;
                    size_t mlen = off - mstart;
                    if (off < hlen) off++;
                    if (off < hlen) {
                        uint32_t ptype = head[off++];
                        if (enc == 1 || enc == 2) {
                            while (off + 1 < hlen) {
                                uint8_t b0 = head[off], b1 = head[off + 1];
                                off += 2;
                                if (b0 == 0 && b1 == 0) break;
                            }
                        } else {
                            while (off < hlen && head[off] != 0) off++;
                            if (off < hlen) off++;
                        }
                        if (off + 4 <= hlen && off + 8 <= fsz) {
                            uint32_t datalen = fsz - (uint32_t)off;
                            m0_pic_format fmt = detect_pic_format((const char *)(head + mstart), mlen,
                                                                  head + off, hlen - off);
                            if (fmt != M0_PIC_NONE) {
                                if (!found_any || ptype == 3u) {
                                    best.format = fmt;
                                    best.picture_type = ptype;
                                    best.file_offset = pos + 10ull + (uint64_t)off;
                                    best.data_len = datalen;
                                    found_any = true;
                                    if (ptype == 3u) break;
                                }
                            }
                        }
                    }
                }
            }
            pos += 10ull + (uint64_t)fsz;
        }
    }

    fclose(fp);
    if (found_any && out) *out = best;
    return found_any;
}

bool m0_lyrics_load_from_file(const char *audio_path, m0_lyrics_doc *out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    out->source = M0_LYR_SRC_NONE;
    if (!audio_path || !audio_path[0]) return false;

    /* 1. Sidecar <stem>.lrc */
    char lrc_path[320];
    snprintf(lrc_path, sizeof(lrc_path), "%s", audio_path);
    char *dot = strrchr(lrc_path, '.');
    if (dot && dot + 4 < lrc_path + sizeof(lrc_path)) {
        memcpy(dot, ".lrc", 5);
        FILE *lfp = fopen(lrc_path, "rb");
        if (lfp) {
            static uint8_t raw_lrc[8192];
            static char utf8_lrc[8192];
            size_t n = fread(raw_lrc, 1, sizeof(raw_lrc) - 1, lfp);
            fclose(lfp);
            if (n > 0) {
                raw_lrc[n] = 0;
                const uint8_t *p = raw_lrc;
                if (n >= 3 && p[0] == 0xEFu && p[1] == 0xBBu && p[2] == 0xBFu) { p += 3; n -= 3; }
                if (is_valid_utf8(p, n)) {
                    m0_lyrics_parse_text((const char *)p, M0_LYR_SRC_LRC, out);
                } else if (g_gbk_decoder && g_gbk_decoder(p, n, utf8_lrc, sizeof(utf8_lrc))) {
                    m0_lyrics_parse_text(utf8_lrc, M0_LYR_SRC_LRC, out);
                }
                if (out->count > 0) return true;
            }
        }
    }

    /* 2. Embedded FLAC VORBIS_COMMENT or MP3 ID3v2 USLT (stream past huge PICTURE blocks) */
    FILE *fp = fopen(audio_path, "rb");
    if (!fp) return false;
    uint8_t magic[10];
    if (fread(magic, 1, 10, fp) < 10) { fclose(fp); return false; }

    static uint8_t meta_buf[16384];
    static char raw_txt[4096];
    if (memcmp(magic, "fLaC", 4) == 0) {
        if (fseek(fp, 4L, SEEK_SET) == 0) {
            for (int blocks = 0; blocks < 64; blocks++) {
                uint8_t bhdr[4];
                if (fread(bhdr, 1, 4, fp) != 4) break;
                bool is_last = (bhdr[0] & 0x80u) != 0;
                uint8_t btype = bhdr[0] & 0x7Fu;
                uint32_t blen = ((uint32_t)bhdr[1] << 16) | ((uint32_t)bhdr[2] << 8) | (uint32_t)bhdr[3];
                if (btype == 4 && blen > 0 && blen + 8 <= sizeof(meta_buf)) {
                    memcpy(meta_buf, "fLaC", 4);
                    meta_buf[4] = 0x84u;
                    meta_buf[5] = bhdr[1]; meta_buf[6] = bhdr[2]; meta_buf[7] = bhdr[3];
                    if (fread(meta_buf + 8, 1, blen, fp) == blen) {
                        m0_lyrics_source src = M0_LYR_SRC_NONE;
                        if (m0_lyrics_extract_from_audio_buf(meta_buf, 8u + blen, raw_txt, sizeof(raw_txt), &src)) {
                            m0_lyrics_parse_text(raw_txt, src, out);
                            if (out->count > 0) { fclose(fp); return true; }
                        }
                    }
                    break;
                }
                if (is_last) break;
                if (fseek(fp, (long)blen, SEEK_CUR) != 0) break;
            }
        }
    } else if (magic[0] == 'I' && magic[1] == 'D' && magic[2] == '3' &&
               (magic[3] == 3 || magic[3] == 4)) {
        uint8_t ver_major = magic[3];
        uint32_t tag_sz = read_synchsafe32(magic + 6);
        uint64_t tag_end = 10ull + (uint64_t)tag_sz;
        uint64_t pos = 10ull;
        for (int frames = 0; frames < 128 && pos + 10ull <= tag_end; frames++) {
            if (fseek(fp, (long)pos, SEEK_SET) != 0) break;
            uint8_t fhdr[10];
            if (fread(fhdr, 1, 10, fp) != 10 || fhdr[0] == 0) break;
            uint32_t fsz = (ver_major == 4) ? read_synchsafe32(fhdr + 4) : read_be32(fhdr + 4);
            if (fsz == 0 || pos + 10ull + (uint64_t)fsz > tag_end) break;
            if (memcmp(fhdr, "USLT", 4) == 0 && fsz + 20 <= sizeof(meta_buf)) {
                memcpy(meta_buf, "ID3", 3);
                meta_buf[3] = ver_major; meta_buf[4] = 0; meta_buf[5] = 0;
                uint32_t syn = 10u + fsz;
                meta_buf[6] = (uint8_t)((syn >> 21) & 0x7Fu);
                meta_buf[7] = (uint8_t)((syn >> 14) & 0x7Fu);
                meta_buf[8] = (uint8_t)((syn >> 7) & 0x7Fu);
                meta_buf[9] = (uint8_t)(syn & 0x7Fu);
                memcpy(meta_buf + 10, fhdr, 10);
                if (fread(meta_buf + 20, 1, fsz, fp) == fsz) {
                    m0_lyrics_source src = M0_LYR_SRC_NONE;
                    if (m0_lyrics_extract_from_audio_buf(meta_buf, 20u + fsz, raw_txt, sizeof(raw_txt), &src)) {
                        m0_lyrics_parse_text(raw_txt, src, out);
                        if (out->count > 0) { fclose(fp); return true; }
                    }
                }
                break;
            }
            pos += 10ull + (uint64_t)fsz;
        }
    }
    fclose(fp);
    return false;
}

static void trim_tag_field(char *s) {
    if (!s) return;
    size_t l = strlen(s);
    while (l > 0 && (s[l - 1] == ' ' || s[l - 1] == '\t' || s[l - 1] == '\r' || s[l - 1] == '\n')) {
        s[--l] = '\0';
    }
}

static void decode_id3_text_frame(const uint8_t *p, uint32_t fsz, char *out, size_t cap) {
    if (!p || fsz <= 1 || !out || cap == 0) return;
    out[0] = '\0';
    uint8_t enc = p[0];
    const uint8_t *body = p + 1;
    size_t blen = (size_t)(fsz - 1);
    if (enc == 1 || enc == 2) {
        bool le = (enc == 1);
        if (blen >= 2) {
            if (body[0] == 0xFFu && body[1] == 0xFEu) { le = true; body += 2; blen -= 2; }
            else if (body[0] == 0xFEu && body[1] == 0xFFu) { le = false; body += 2; blen -= 2; }
        }
        decode_utf16_to_utf8(body, blen, le, out, cap);
    } else if (enc == 3) {
        copy_utf8_bounded(body, blen, out, cap);
    } else {
        /* enc == 0 (ISO-8859-1): try GBK decoder if high bytes present (common in Chinese MP3s). */
        bool has_high = false;
        for (size_t i = 0; i < blen && body[i] != 0; i++) {
            if (body[i] >= 0x80u) { has_high = true; break; }
        }
        if (has_high && g_gbk_decoder && g_gbk_decoder(body, blen, out, cap) && out[0] != '\0') {
            /* decoded as GBK */
        } else {
            decode_latin1_to_utf8(body, blen, out, cap);
        }
    }
    trim_tag_field(out);
}

bool m0_tag_read_meta(const char *audio_path,
                      char *title, size_t tcap,
                      char *artist, size_t acap,
                      char *album, size_t alcap) {
    if (title && tcap > 0) title[0] = '\0';
    if (artist && acap > 0) artist[0] = '\0';
    if (album && alcap > 0) album[0] = '\0';
    if (!audio_path || !audio_path[0]) return false;

    FILE *fp = fopen(audio_path, "rb");
    if (!fp) return false;
    uint8_t magic[10];
    if (fread(magic, 1, 10, fp) < 10) { fclose(fp); return false; }

    bool got_any = false;
    if (memcmp(magic, "fLaC", 4) == 0) {
        if (fseek(fp, 4L, SEEK_SET) == 0) {
            for (int blocks = 0; blocks < 64; blocks++) {
                uint8_t bhdr[4];
                if (fread(bhdr, 1, 4, fp) != 4) break;
                bool is_last = (bhdr[0] & 0x80u) != 0;
                uint8_t btype = bhdr[0] & 0x7Fu;
                uint32_t blen = ((uint32_t)bhdr[1] << 16) | ((uint32_t)bhdr[2] << 8) | (uint32_t)bhdr[3];
                if (btype == 4 && blen >= 8 && blen <= 65536u) {
                    static uint8_t vc_buf[16384];
                    size_t read_len = (blen <= sizeof(vc_buf)) ? blen : sizeof(vc_buf);
                    if (fread(vc_buf, 1, read_len, fp) == read_len) {
                        size_t off = 0;
                        if (off + 4 <= read_len) {
                            uint32_t vlen = read_le32(vc_buf + off);
                            off += 4 + (size_t)vlen;
                            if (off + 4 <= read_len) {
                                uint32_t cnt = read_le32(vc_buf + off);
                                off += 4;
                                for (uint32_t i = 0; i < cnt && off + 4 <= read_len; i++) {
                                    uint32_t clen = read_le32(vc_buf + off);
                                    off += 4;
                                    if (off + (size_t)clen > read_len) break;
                                    const char *kv = (const char *)(vc_buf + off);
                                    if (title && tcap > 0 && !title[0] && ci_prefix_eq(kv, clen, "TITLE=")) {
                                        copy_utf8_bounded((const uint8_t *)(kv + 6), clen - 6, title, tcap);
                                        trim_tag_field(title);
                                        if (title[0]) got_any = true;
                                    } else if (artist && acap > 0 && !artist[0] && ci_prefix_eq(kv, clen, "ARTIST=")) {
                                        copy_utf8_bounded((const uint8_t *)(kv + 7), clen - 7, artist, acap);
                                        trim_tag_field(artist);
                                        if (artist[0]) got_any = true;
                                    } else if (album && alcap > 0 && !album[0] && ci_prefix_eq(kv, clen, "ALBUM=")) {
                                        copy_utf8_bounded((const uint8_t *)(kv + 6), clen - 6, album, alcap);
                                        trim_tag_field(album);
                                        if (album[0]) got_any = true;
                                    }
                                    off += clen;
                                    if ((!title || title[0]) && (!artist || artist[0]) && (!album || album[0])) break;
                                }
                            }
                        }
                    }
                    break;
                }
                if (is_last) break;
                if (fseek(fp, (long)blen, SEEK_CUR) != 0) break;
            }
        }
    } else if (magic[0] == 'I' && magic[1] == 'D' && magic[2] == '3' &&
               (magic[3] == 3 || magic[3] == 4)) {
        uint8_t ver_major = magic[3];
        uint32_t tag_sz = read_synchsafe32(magic + 6);
        uint64_t tag_end = 10ull + (uint64_t)tag_sz;
        uint64_t pos = 10ull;
        uint8_t fbuf[512];
        for (int frames = 0; frames < 128 && pos + 10ull <= tag_end; frames++) {
            if (fseek(fp, (long)pos, SEEK_SET) != 0) break;
            uint8_t fhdr[10];
            if (fread(fhdr, 1, 10, fp) != 10 || fhdr[0] == 0) break;
            uint32_t fsz = (ver_major == 4) ? read_synchsafe32(fhdr + 4) : read_be32(fhdr + 4);
            if (fsz == 0 || pos + 10ull + (uint64_t)fsz > tag_end) break;
            bool is_t = (title && tcap > 0 && !title[0] && memcmp(fhdr, "TIT2", 4) == 0);
            bool is_a = (artist && acap > 0 && !artist[0] && memcmp(fhdr, "TPE1", 4) == 0);
            bool is_al = (album && alcap > 0 && !album[0] && memcmp(fhdr, "TALB", 4) == 0);
            if ((is_t || is_a || is_al) && fsz > 1 && fsz <= sizeof(fbuf)) {
                if (fread(fbuf, 1, fsz, fp) == fsz) {
                    if (is_t) { decode_id3_text_frame(fbuf, fsz, title, tcap); if (title[0]) got_any = true; }
                    else if (is_a) { decode_id3_text_frame(fbuf, fsz, artist, acap); if (artist[0]) got_any = true; }
                    else if (is_al) { decode_id3_text_frame(fbuf, fsz, album, alcap); if (album[0]) got_any = true; }
                }
            }
            if ((!title || title[0]) && (!artist || artist[0]) && (!album || album[0])) break;
            pos += 10ull + (uint64_t)fsz;
        }
    }
    fclose(fp);
    return got_any;
}

/* ---- Built-in Self-Check with Real Synthetic MP3 ID3v2 & FLAC Buffers ---- */

static void write_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFu);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static void write_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void write_synchsafe32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 21) & 0x7Fu);
    p[1] = (uint8_t)((v >> 14) & 0x7Fu);
    p[2] = (uint8_t)((v >> 7) & 0x7Fu);
    p[3] = (uint8_t)(v & 0x7Fu);
}

static size_t encode_utf8_to_utf16le(const char *s, uint8_t *out, size_t max_bytes) {
    size_t i = 0, w = 0;
    while (s[i] && w + 2 <= max_bytes) {
        unsigned char c = (unsigned char)s[i];
        uint32_t cp = c;
        size_t adv = 1;
        if ((c & 0xE0u) == 0xC0u) { cp = ((c & 0x1Fu) << 6) | (s[i + 1] & 0x3Fu); adv = 2; }
        else if ((c & 0xF0u) == 0xE0u) {
            cp = ((c & 0x0Fu) << 12) | ((s[i + 1] & 0x3Fu) << 6) | (s[i + 2] & 0x3Fu);
            adv = 3;
        }
        out[w++] = (uint8_t)(cp & 0xFFu);
        out[w++] = (uint8_t)((cp >> 8) & 0xFFu);
        i += adv;
    }
    return w;
}

bool m0_lyrics_tag_self_check(void) {
    m0_lyrics_doc doc;

    /* 1. Synthetic MP3 ID3v2.3 with UTF-16LE BOM USLT (synced LRC) */
    {
        uint8_t mp3[512];
        memset(mp3, 0, sizeof(mp3));
        const char *lrc = "[00:12.50]海风吹过旧灯塔\n[00:25.00]夜色落满窗台";
        uint8_t u16[256];
        size_t ulen = encode_utf8_to_utf16le(lrc, u16, sizeof(u16));
        /* USLT payload: enc(1)=1 + lang(3)="chi" + desc_null(2)=0,0 + BOM(2)=FF,FE + text */
        uint32_t fsz = (uint32_t)(1 + 3 + 2 + 2 + ulen);
        memcpy(mp3, "ID3\x03\x00\x00", 6);
        write_synchsafe32(mp3 + 6, 10 + fsz);
        memcpy(mp3 + 10, "USLT", 4);
        write_be32(mp3 + 14, fsz);
        mp3[20] = 1; /* UTF-16 with BOM */
        memcpy(mp3 + 21, "chi", 3);
        mp3[24] = 0; mp3[25] = 0;
        mp3[26] = 0xFFu; mp3[27] = 0xFEu;
        memcpy(mp3 + 28, u16, ulen);

        m0_lyrics_resolve_priority(NULL, mp3, 28 + ulen, &doc);
        if (doc.source != M0_LYR_SRC_ID3 || !doc.synced || doc.count != 2) return false;
        if (doc.lines[0].time_sec < 12.4f || doc.lines[0].time_sec > 12.6f) return false;
        if (strcmp(doc.lines[0].text, "海风吹过旧灯塔") != 0) return false;
        if (strcmp(doc.lines[1].text, "夜色落满窗台") != 0) return false;
    }

    /* 2. Synthetic MP3 ID3v2.4 with UTF-8 USLT (plain unsynced text) */
    {
        uint8_t mp3[512];
        memset(mp3, 0, sizeof(mp3));
        const char *plain = "山谷只剩风和松涛\n远方灯火安静守夜";
        size_t plen = strlen(plain);
        uint32_t fsz = (uint32_t)(1 + 3 + 1 + plen);
        memcpy(mp3, "ID3\x04\x00\x00", 6);
        write_synchsafe32(mp3 + 6, 10 + fsz);
        memcpy(mp3 + 10, "USLT", 4);
        write_synchsafe32(mp3 + 14, fsz);
        mp3[20] = 3; /* UTF-8 */
        memcpy(mp3 + 21, "chi", 3);
        mp3[24] = 0;
        memcpy(mp3 + 25, plain, plen);

        m0_lyrics_resolve_priority(NULL, mp3, 25 + plen, &doc);
        if (doc.source != M0_LYR_SRC_ID3 || doc.synced || doc.count != 2) return false;
        if (strcmp(doc.lines[0].text, "山谷只剩风和松涛") != 0) return false;

        /* Priority check: external .lrc overrides embedded MP3 tag */
        m0_lyrics_resolve_priority("[00:05.00]外挂优先覆盖", mp3, 25 + plen, &doc);
        if (doc.source != M0_LYR_SRC_LRC || !doc.synced || doc.count != 1) return false;
        if (strcmp(doc.lines[0].text, "外挂优先覆盖") != 0) return false;
    }

    /* 3. Synthetic FLAC with Vorbis Comment LYRICS= */
    {
        uint8_t flac[512];
        memset(flac, 0, sizeof(flac));
        const char *kv = "LYRICS=[01:05.20]雨滴敲打青瓦屋檐";
        uint32_t kvlen = (uint32_t)strlen(kv);
        uint32_t vlen = 4; /* "test" */
        uint32_t blen = 4 + vlen + 4 + 4 + kvlen;
        memcpy(flac, "fLaC", 4);
        flac[4] = 0x80u | 4u; /* last block, type 4 = VORBIS_COMMENT */
        flac[5] = (uint8_t)((blen >> 16) & 0xFFu);
        flac[6] = (uint8_t)((blen >> 8) & 0xFFu);
        flac[7] = (uint8_t)(blen & 0xFFu);
        write_le32(flac + 8, vlen);
        memcpy(flac + 12, "test", 4);
        write_le32(flac + 16, 1); /* 1 comment */
        write_le32(flac + 20, kvlen);
        memcpy(flac + 24, kv, kvlen);

        m0_lyrics_resolve_priority(NULL, flac, 24 + kvlen, &doc);
        if (doc.source != M0_LYR_SRC_FLAC || !doc.synced || doc.count != 1) return false;
        if (doc.lines[0].time_sec < 65.1f || doc.lines[0].time_sec > 65.3f) return false;
        if (strcmp(doc.lines[0].text, "雨滴敲打青瓦屋檐") != 0) return false;
    }

    /* 4. Synthetic FLAC METADATA_BLOCK_PICTURE: prefers type=3 Front Cover (PNG) over type=4 (JPEG) */
    {
        uint8_t flac[512];
        memset(flac, 0, sizeof(flac));
        memcpy(flac, "fLaC", 4);
        size_t p = 4;

        /* Block 1: type=6 PICTURE, picture_type=4 (Back Cover), JPEG */
        const char *m1 = "image/jpeg";
        const uint8_t j1[12] = {0xFF, 0xD8, 0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0xFF, 0xD9};
        uint32_t bl1 = 4 + 4 + (uint32_t)strlen(m1) + 4 + 16 + 4 + sizeof(j1);
        flac[p++] = 6u; /* not last */
        flac[p++] = (uint8_t)((bl1 >> 16) & 0xFFu);
        flac[p++] = (uint8_t)((bl1 >> 8) & 0xFFu);
        flac[p++] = (uint8_t)(bl1 & 0xFFu);
        write_be32(flac + p, 4u); p += 4;
        write_be32(flac + p, (uint32_t)strlen(m1)); p += 4;
        memcpy(flac + p, m1, strlen(m1)); p += strlen(m1);
        write_be32(flac + p, 0u); p += 4; /* desc */
        p += 16; /* w,h,d,c */
        write_be32(flac + p, sizeof(j1)); p += 4;
        memcpy(flac + p, j1, sizeof(j1)); p += sizeof(j1);

        /* Block 2: type=6 PICTURE, picture_type=3 (Front Cover), PNG */
        const char *m2 = "image/png";
        const uint8_t p2[16] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 0, 'I', 'E', 'N', 'D'};
        uint32_t bl2 = 4 + 4 + (uint32_t)strlen(m2) + 4 + 16 + 4 + sizeof(p2);
        flac[p++] = 0x80u | 6u; /* last */
        flac[p++] = (uint8_t)((bl2 >> 16) & 0xFFu);
        flac[p++] = (uint8_t)((bl2 >> 8) & 0xFFu);
        flac[p++] = (uint8_t)(bl2 & 0xFFu);
        write_be32(flac + p, 3u); p += 4;
        write_be32(flac + p, (uint32_t)strlen(m2)); p += 4;
        memcpy(flac + p, m2, strlen(m2)); p += strlen(m2);
        write_be32(flac + p, 0u); p += 4;
        p += 16;
        write_be32(flac + p, sizeof(p2)); p += 4;
        size_t expect_off = p;
        memcpy(flac + p, p2, sizeof(p2)); p += sizeof(p2);

        m0_pic_span sp;
        if (!m0_tag_find_picture_in_buf(flac, p, &sp)) return false;
        if (sp.format != M0_PIC_PNG || sp.picture_type != 3u ||
            sp.file_offset != (uint64_t)expect_off || sp.data_len != sizeof(p2)) return false;

        /* Truncated buffer must return false cleanly (no OOB) */
        if (m0_tag_find_picture_in_buf(flac, 16, &sp)) return false;
    }

    /* 5. Synthetic MP3 ID3v2.3 APIC JPEG */
    {
        uint8_t mp3[256];
        memset(mp3, 0, sizeof(mp3));
        const char *mime = "image/jpeg";
        const uint8_t jdat[10] = {0xFF, 0xD8, 0xFF, 0xE0, 0, 1, 2, 3, 0xFF, 0xD9};
        uint32_t fsz = 1u + (uint32_t)strlen(mime) + 1u + 1u + 1u + sizeof(jdat);
        memcpy(mp3, "ID3\x03\x00\x00", 6);
        write_synchsafe32(mp3 + 6, 10u + fsz);
        memcpy(mp3 + 10, "APIC", 4);
        write_be32(mp3 + 14, fsz);
        size_t p = 20;
        mp3[p++] = 0; /* Latin-1 */
        memcpy(mp3 + p, mime, strlen(mime) + 1); p += strlen(mime) + 1;
        mp3[p++] = 3; /* Front Cover */
        mp3[p++] = 0; /* empty desc */
        size_t expect_off = p;
        memcpy(mp3 + p, jdat, sizeof(jdat)); p += sizeof(jdat);

        m0_pic_span sp;
        if (!m0_tag_find_picture_in_buf(mp3, p, &sp)) return false;
        if (sp.format != M0_PIC_JPEG || sp.picture_type != 3u ||
            sp.file_offset != (uint64_t)expect_off || sp.data_len != sizeof(jdat)) return false;
    }

    return true;
}

static uint32_t alpha_decode_utf8(const char **pp) {
    const unsigned char *p = (const unsigned char *)(*pp);
    unsigned char b0 = p[0];
    if (b0 == 0) return 0;
    if (b0 < 0x80u) { (*pp) += 1; return b0; }
    if ((b0 & 0xE0u) == 0xC0u && (p[1] & 0xC0u) == 0x80u) {
        (*pp) += 2;
        return ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(p[1] & 0x3Fu);
    }
    if ((b0 & 0xF0u) == 0xE0u && (p[1] & 0xC0u) == 0x80u && (p[2] & 0xC0u) == 0x80u) {
        (*pp) += 3;
        return ((uint32_t)(b0 & 0x0Fu) << 12) | ((uint32_t)(p[1] & 0x3Fu) << 6) | (uint32_t)(p[2] & 0x3Fu);
    }
    if ((b0 & 0xF8u) == 0xF0u && (p[1] & 0xC0u) == 0x80u &&
        (p[2] & 0xC0u) == 0x80u && (p[3] & 0xC0u) == 0x80u) {
        (*pp) += 4;
        return ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)(p[1] & 0x3Fu) << 12) |
               ((uint32_t)(p[2] & 0x3Fu) << 6) | (uint32_t)(p[3] & 0x3Fu);
    }
    (*pp) += 1;
    return b0;
}

static uint32_t alpha_norm_hiragana(uint32_t cp) {
    if (cp >= 0x30A1u && cp <= 0x30F6u) return cp - 0x60u;
    if (cp >= 0x3041u && cp <= 0x3096u) return cp;
    return 0;
}

static const char *alpha_kana_row_label(uint32_t h) {
    if (h <= 0x304Au) return "\xE3\x81\x82"; /* あ */
    if (h <= 0x3054u) return "\xE3\x81\x8B"; /* か */
    if (h <= 0x305Eu) return "\xE3\x81\x95"; /* さ */
    if (h <= 0x3069u) return "\xE3\x81\x9F"; /* た */
    if (h <= 0x306Eu) return "\xE3\x81\xAA"; /* な */
    if (h <= 0x307Du) return "\xE3\x81\xAF"; /* は */
    if (h <= 0x3082u) return "\xE3\x81\xBE"; /* ま */
    if (h <= 0x3088u) return "\xE3\x82\x84"; /* や */
    if (h <= 0x308Du) return "\xE3\x82\x89"; /* ら */
    return "\xE3\x82\x8F";                   /* わ */
}

static void alpha_cp_key(uint32_t cp, int *grp, uint32_t *pri, int *sub) {
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z')) {
        *grp = 0;
        *pri = (cp <= 'Z') ? (cp - 'A' + 'a') : cp;
        *sub = 0;
        return;
    }
    if (cp >= 0x4E00u && cp <= 0x9FFFu) {
        uint8_t py = g_m0_pinyin_init[cp - 0x4E00u];
        if (py >= 'A' && py <= 'Z') {
            *grp = 0;
            *pri = (uint32_t)(py - 'A' + 'a');
            *sub = 1;
            return;
        }
    }
    uint32_t h = alpha_norm_hiragana(cp);
    if (h != 0) {
        *grp = 1;
        *pri = h;
        *sub = 0;
        return;
    }
    if (cp >= '0' && cp <= '9') {
        *grp = 2;
        *pri = cp;
        *sub = 0;
        return;
    }
    *grp = 3;
    *pri = cp;
    *sub = 0;
}

const char *m0_alpha_index_label(const char *s) {
    static char buf[8];
    if (!s) return "#";
    while (*s == ' ' || *s == '\t') s++;
    if (!s[0]) return "#";
    const char *orig = s;
    uint32_t cp = alpha_decode_utf8(&s);
    if ((cp >= 'a' && cp <= 'z')) {
        buf[0] = (char)(cp - 'a' + 'A');
        buf[1] = '\0';
        return buf;
    }
    if ((cp >= 'A' && cp <= 'Z') || (cp >= '0' && cp <= '9')) {
        buf[0] = (char)cp;
        buf[1] = '\0';
        return buf;
    }
    if (cp >= 0x4E00u && cp <= 0x9FFFu) {
        uint8_t py = g_m0_pinyin_init[cp - 0x4E00u];
        if (py >= 'A' && py <= 'Z') {
            buf[0] = (char)py;
            buf[1] = '\0';
            return buf;
        }
    }
    uint32_t h = alpha_norm_hiragana(cp);
    if (h != 0) return alpha_kana_row_label(h);
    if (cp < 0x80u) return "#";
    size_t len = (size_t)(s - orig);
    if (len == 0 || len > 4) len = 1;
    memcpy(buf, orig, len);
    buf[len] = '\0';
    return buf;
}

int m0_sort_alpha_cmp(const char *a, const char *b) {
    if (!a) a = "";
    if (!b) b = "";
    const char *pa = a;
    const char *pb = b;
    while (*pa == ' ' || *pa == '\t') pa++;
    while (*pb == ' ' || *pb == '\t') pb++;
    if (!pa[0] && !pb[0]) return strcmp(a, b);
    if (!pa[0]) return 1;
    if (!pb[0]) return -1;
    while (*pa && *pb) {
        uint32_t ca = alpha_decode_utf8(&pa);
        uint32_t cb = alpha_decode_utf8(&pb);
        int ga, gb, sa, sb;
        uint32_t ka, kb;
        alpha_cp_key(ca, &ga, &ka, &sa);
        alpha_cp_key(cb, &gb, &kb, &sb);
        if (ga != gb) return (ga < gb) ? -1 : 1;
        if (ka != kb) return (ka < kb) ? -1 : 1;
        if (sa != sb) return (sa < sb) ? -1 : 1;
    }
    if (*pa != *pb) return (*pa == '\0') ? -1 : 1;
    return strcmp(a, b);
}

static uint32_t dur_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint32_t dur_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int m0_tag_read_duration_sec(const char *audio_path) {
    if (!audio_path || !audio_path[0]) return 0;
    FILE *fp = fopen(audio_path, "rb");
    if (!fp) return 0;

    uint8_t hdr[42];
    size_t got = fread(hdr, 1, sizeof(hdr), fp);
    if (got >= 42 && memcmp(hdr, "fLaC", 4) == 0 && (hdr[4] & 0x7Fu) == 0) {
        /* FLAC STREAMINFO: si[0..33] @ hdr+8:
         * sample_rate (20b): si[10..12]>>4
         * channels-1 (3b): (si[12]>>1)&7, bps-1 (5b): ((si[12]&1)<<4)|(si[13]>>4)
         * total_samples (36b): (si[13]&0xF)<<32 | si[14..17] */
        const uint8_t *si = hdr + 8;
        uint32_t sr = ((uint32_t)si[10] << 12) | ((uint32_t)si[11] << 4) | ((uint32_t)si[12] >> 4);
        uint64_t ts = ((uint64_t)(si[13] & 0x0Fu) << 32) | ((uint64_t)si[14] << 24) |
                      ((uint64_t)si[15] << 16) | ((uint64_t)si[16] << 8) | (uint64_t)si[17];
        fclose(fp);
        if (sr > 0 && ts > 0) return (int)((ts + (sr / 2u)) / sr);
        return 0;
    }

    if (got >= 12 && memcmp(hdr, "RIFF", 4) == 0 && memcmp(hdr + 8, "WAVE", 4) == 0) {
        if (fseeko(fp, 12, SEEK_SET) != 0) { fclose(fp); return 0; }
        uint32_t byte_rate = 0, data_size = 0;
        for (int guard = 0; guard < 16; guard++) {
            uint8_t ch[8];
            if (fread(ch, 1, 8, fp) != 8) break;
            uint32_t csz = dur_le32(ch + 4);
            if (memcmp(ch, "fmt ", 4) == 0 && csz >= 12) {
                uint8_t fb[12];
                if (fread(fb, 1, 12, fp) == 12) byte_rate = dur_le32(fb + 8);
                if (csz > 12) fseeko(fp, (off_t)(csz - 12 + (csz & 1u)), SEEK_CUR);
            } else if (memcmp(ch, "data", 4) == 0) {
                data_size = csz;
                break;
            } else {
                if (fseeko(fp, (off_t)(csz + (csz & 1u)), SEEK_CUR) != 0) break;
            }
        }
        fclose(fp);
        if (byte_rate > 0 && data_size > 0) return (int)((data_size + byte_rate / 2u) / byte_rate);
        return 0;
    }

    /* MP3/MP2 only: avoid misinterpreting stray 0xFF 0xFB bytes in mp4/mkv/webm/opus/etc. as MPEG audio */
    {
        const char *dot = strrchr(audio_path, '.');
        bool is_mp = false;
        if (dot && dot[1] && dot[2] && dot[3] && !dot[4]) {
            char c1 = (char)tolower((unsigned char)dot[1]);
            char c2 = (char)tolower((unsigned char)dot[2]);
            char c3 = (char)tolower((unsigned char)dot[3]);
            is_mp = (c1 == 'm' && c2 == 'p' && (c3 == '3' || c3 == '2'));
        }
        if (!is_mp) { fclose(fp); return 0; }
    }
    /* MP3: skip optional ID3v2 header, locate first MPEG Layer III frame sync + Xing/Info/VBRI or CBR fallback */
    if (fseeko(fp, 0, SEEK_END) != 0) { fclose(fp); return 0; }
    off_t fsize = ftello(fp);
    if (fsize <= 128) { fclose(fp); return 0; }
    off_t audio_off = 0;
    if (got >= 10 && memcmp(hdr, "ID3", 3) == 0) {
        uint32_t id3_sz = ((uint32_t)(hdr[6] & 0x7Fu) << 21) | ((uint32_t)(hdr[7] & 0x7Fu) << 14) |
                          ((uint32_t)(hdr[8] & 0x7Fu) << 7) | (uint32_t)(hdr[9] & 0x7Fu);
        audio_off = 10 + (off_t)id3_sz;
    }
    if (audio_off >= fsize || fseeko(fp, audio_off, SEEK_SET) != 0) { fclose(fp); return 0; }

    uint8_t buf[4096];
    size_t nread = fread(buf, 1, sizeof(buf), fp);
    fclose(fp);
    if (nread < 64) return 0;

    static const uint16_t br_v1l3[16] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0};
    static const uint16_t br_v2l3[16] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0};
    static const uint32_t sr_v1[4] = {44100, 48000, 32000, 0};
    static const uint32_t sr_v2[4] = {22050, 24000, 16000, 0};
    static const uint32_t sr_v25[4] = {11025, 12000, 8000, 0};

    for (size_t i = 0; i + 40 < nread; i++) {
        if (buf[i] != 0xFFu || (buf[i + 1] & 0xE0u) != 0xE0u) continue;
        uint32_t ver_id = (buf[i + 1] >> 3) & 0x03u;
        uint32_t layer  = (buf[i + 1] >> 1) & 0x03u;
        uint32_t br_idx = (buf[i + 2] >> 4) & 0x0Fu;
        uint32_t sr_idx = (buf[i + 2] >> 2) & 0x03u;
        uint32_t chmode = (buf[i + 3] >> 6) & 0x03u;
        if (ver_id == 1 || layer != 1 || br_idx == 0 || br_idx == 15 || sr_idx == 3) continue;

        uint32_t sr = (ver_id == 3) ? sr_v1[sr_idx] : ((ver_id == 2) ? sr_v2[sr_idx] : sr_v25[sr_idx]);
        uint32_t br = (ver_id == 3) ? br_v1l3[br_idx] : br_v2l3[br_idx];
        uint32_t spf = (ver_id == 3) ? 1152u : 576u;
        if (sr == 0 || br == 0) continue;

        /* Check Xing / Info VBR header */
        size_t side = (ver_id == 3) ? ((chmode == 3) ? 21u : 36u) : ((chmode == 3) ? 13u : 21u);
        if (i + side + 12 <= nread &&
            (memcmp(buf + i + side, "Xing", 4) == 0 || memcmp(buf + i + side, "Info", 4) == 0)) {
            uint32_t flags = dur_be32(buf + i + side + 4);
            if ((flags & 0x01u) && i + side + 12 <= nread) {
                uint32_t frames = dur_be32(buf + i + side + 8);
                if (frames > 0) return (int)(((uint64_t)frames * spf + sr / 2u) / sr);
            }
        }
        /* Check VBRI VBR header */
        if (i + 36 + 18 <= nread && memcmp(buf + i + 36, "VBRI", 4) == 0) {
            uint32_t frames = dur_be32(buf + i + 36 + 14);
            if (frames > 0) return (int)(((uint64_t)frames * spf + sr / 2u) / sr);
        }
        /* CBR fallback from exact audio payload size */
        uint64_t abytes = (uint64_t)(fsize - (audio_off + (off_t)i));
        uint64_t bps = (uint64_t)br * 1000ULL;
        return (int)((abytes * 8ULL + bps / 2ULL) / bps);
    }
    return 0;
}

static void cue_copy_quoted_or_rest(const char *s, char *dst, size_t cap) {
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '"') {
        s++;
        size_t i = 0;
        while (*s && *s != '"' && i + 1 < cap) dst[i++] = *s++;
        dst[i] = '\0';
    } else {
        size_t n = strlen(s);
        while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r')) n--;
        if (n >= cap) n = cap - 1;
        memcpy(dst, s, n);
        dst[n] = '\0';
    }
}

int m0_cue_parse_text(const char *utf8_cue, m0_cue_sheet *out) {
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!utf8_cue || !utf8_cue[0]) return 0;

    int cur_idx = -1;
    const char *p = utf8_cue;
    while (*p) {
        const char *eol = p;
        while (*eol && *eol != '\n' && *eol != '\r') eol++;
        char line[256];
        size_t len = (size_t)(eol - p);
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = '\0';
        const char *s = line;
        while (*s == ' ' || *s == '\t') s++;

        if (strncmp(s, "FILE ", 5) == 0) {
            cue_copy_quoted_or_rest(s + 5, out->file, sizeof(out->file));
        } else if (strncmp(s, "TRACK ", 6) == 0) {
            if (out->count < M0_CUE_MAX_TRACKS) {
                cur_idx = out->count++;
                out->tracks[cur_idx].track_num = atoi(s + 6);
                out->tracks[cur_idx].start_sec = 0.0f;
                out->tracks[cur_idx].end_sec = 0.0f;
            } else {
                cur_idx = -1;
            }
        } else if (strncmp(s, "TITLE ", 6) == 0) {
            if (cur_idx >= 0) cue_copy_quoted_or_rest(s + 6, out->tracks[cur_idx].title, sizeof(out->tracks[cur_idx].title));
            else cue_copy_quoted_or_rest(s + 6, out->album, sizeof(out->album));
        } else if (strncmp(s, "PERFORMER ", 10) == 0) {
            if (cur_idx >= 0) cue_copy_quoted_or_rest(s + 10, out->tracks[cur_idx].performer, sizeof(out->tracks[cur_idx].performer));
            else cue_copy_quoted_or_rest(s + 10, out->performer, sizeof(out->performer));
        } else if (strncmp(s, "INDEX 01 ", 9) == 0 && cur_idx >= 0) {
            int mm = 0, ss = 0, ff = 0;
            if (sscanf(s + 9, "%d:%d:%d", &mm, &ss, &ff) >= 2) {
                float sec = (float)mm * 60.0f + (float)ss + (float)ff / 75.0f;
                out->tracks[cur_idx].start_sec = sec;
                if (cur_idx > 0 && out->tracks[cur_idx - 1].end_sec <= 0.0f) {
                    out->tracks[cur_idx - 1].end_sec = sec;
                }
            }
        }
        p = (*eol == '\0') ? eol : (eol + 1);
        while (*p == '\r' || *p == '\n') p++;
    }
    return out->count;
}
