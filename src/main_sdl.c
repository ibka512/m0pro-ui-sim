#include "m0_gbk_table.h"
#include "m0_lyrics_tag.h"
#include "m0_platform.h"
#include "m0_spring.h"
#include "m0_theme.h"
#include "m0_ui.h"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <SDL.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

extern m0_font_provider m0_platform_mac_font_init(void);
extern void m0_platform_mac_font_shutdown(void);

#define WIN_SCALE 2
#define WIN_W (M0_W * WIN_SCALE)
#define WIN_H (M0_H * WIN_SCALE)

static m0_ui g_ui;

/* ---- Optional --music-dir real library & ImageIO cover loader (lives outside m0_ui!) ---- */
#define SIM_PATH_MAX        512
#define SIM_GROUP_HT_SIZE   8192u
#define SIM_COVER_MAX_BYTES (16u * 1024u * 1024u)

typedef struct {
    int count;
    char paths[M0_REAL_MAX_TRACKS][SIM_PATH_MAX];
    const char *ptrs[M0_REAL_MAX_TRACKS];
    char titles[M0_REAL_MAX_TRACKS][96];
    char artist_names[M0_REAL_MAX_GROUPS][64];
    char album_names[M0_REAL_MAX_GROUPS][64];
    m0_real_catalog cat;
} sim_real_lib;

typedef struct {
    int16_t slots[SIM_GROUP_HT_SIZE];
} sim_group_ht;

static sim_real_lib *g_sim_lib = NULL;

static size_t sim_encode_utf8(uint16_t cp, char *out) {
    if (cp == 0) cp = '?';
    if (cp < 0x80u) {
        out[0] = (char)cp;
        return 1;
    } else if (cp < 0x800u) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    }
    out[0] = (char)(0xE0u | (cp >> 12));
    out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
    out[2] = (char)(0x80u | (cp & 0x3Fu));
    return 3;
}

static bool sim_gbk_decode_hook(const uint8_t *src, size_t src_len, char *dst, size_t dst_cap) {
    if (!src || !dst || dst_cap == 0) return false;
    size_t j = 0;
    for (size_t i = 0; i < src_len && src[i] != 0 && j + 4 < dst_cap; ) {
        uint8_t b1 = src[i];
        if (b1 < 0x80u) {
            dst[j++] = (char)b1;
            i++;
        } else if (b1 >= 0x81u && b1 <= 0xFEu && i + 1 < src_len) {
            uint8_t b2 = src[i + 1];
            if (b2 >= 0x40u && b2 <= 0xFEu && b2 != 0x7Fu) {
                size_t idx = (size_t)(b1 - 0x81u) * 190u + (size_t)(b2 - 0x40u - (b2 > 0x7Fu ? 1u : 0u));
                j += sim_encode_utf8(g_m0_gbk_to_u16[idx], dst + j);
                i += 2;
            } else {
                dst[j++] = '?';
                i++;
            }
        } else {
            dst[j++] = '?';
            i++;
        }
    }
    dst[j] = '\0';
    return j > 0;
}

static uint32_t sim_fnv1a(uint32_t h, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        h ^= (uint8_t)s[i];
        h *= 16777619u;
    }
    return h;
}

static uint16_t sim_intern_group(char names[M0_REAL_MAX_GROUPS][64], int *count,
                                 sim_group_ht *ht, const char *val) {
    if (!val || !val[0] || !ht) return 0xFFFFu;
    uint32_t h = sim_fnv1a(2166136261u, val, strlen(val));
    uint32_t mask = SIM_GROUP_HT_SIZE - 1u;
    uint32_t pos = h & mask;
    for (uint32_t probe = 0; probe < SIM_GROUP_HT_SIZE; probe++) {
        int16_t idx = ht->slots[pos];
        if (idx < 0) break;
        if (strcmp(names[idx], val) == 0) return (uint16_t)idx;
        pos = (pos + 1u) & mask;
    }
    if (*count >= M0_REAL_MAX_GROUPS) return 0xFFFFu;
    int new_idx = (*count)++;
    snprintf(names[new_idx], 64, "%s", val);
    ht->slots[pos] = (int16_t)new_idx;
    return (uint16_t)new_idx;
}

static bool sim_is_audio_ext(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot || dot == name) return false;
    static const char *const k_exts[] = {
        ".mp3", ".mp2", ".flac", ".wav", ".m4a", ".m4b", ".aac", ".alac",
        ".ogg", ".opus", ".ape", ".dsf", ".dff", ".aiff", ".aif", ".wma",
        ".wv", ".tta", ".tak", ".mpc", ".dts",
        ".mp4", ".mkv", ".webm"
    };
    for (size_t i = 0; i < sizeof(k_exts) / sizeof(k_exts[0]); i++) {
        if (strcasecmp(dot, k_exts[i]) == 0) return true;
    }
    return false;
}

static void sim_scan_dir(sim_real_lib *lib, const char *dir) {
    if (!lib || !dir || lib->count >= M0_REAL_MAX_TRACKS) return;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && lib->count < M0_REAL_MAX_TRACKS) {
        if (de->d_name[0] == '.') continue;
        char full[SIM_PATH_MAX];
        int n = snprintf(full, sizeof(full), "%s/%s", dir, de->d_name);
        if (n <= 0 || n >= (int)sizeof(full)) continue;
        struct stat st;
        if (stat(full, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            sim_scan_dir(lib, full);
        } else if (S_ISREG(st.st_mode) && sim_is_audio_ext(de->d_name)) {
            snprintf(lib->paths[lib->count], SIM_PATH_MAX, "%s", full);
            lib->count++;
        }
    }
    closedir(d);
}

static int sim_cmp_path(const void *a, const void *b) {
    return strcmp((const char *)a, (const char *)b);
}

static void sim_fallback_from_path(const char *path, char *artist, size_t acap,
                                   char *title, size_t tcap) {
    if (artist && acap) artist[0] = '\0';
    if (title && tcap) title[0] = '\0';
    if (!path || !path[0]) return;
    const char *slash = strrchr(path, '/');
    const char *base = slash ? (slash + 1) : path;
    char stem[160];
    snprintf(stem, sizeof(stem), "%s", base);
    char *dot = strrchr(stem, '.');
    if (dot && dot != stem) *dot = '\0';
    const char *sep = strstr(stem, " - ");
    size_t skip = 3;
    if (!sep || sep == stem) {
        sep = strchr(stem, '_');
        skip = 1;
    }
    if (sep && sep != stem && sep[skip] != '\0') {
        size_t alen = (size_t)(sep - stem);
        if (artist && acap > 0) {
            if (alen >= acap) alen = acap - 1;
            memcpy(artist, stem, alen);
            artist[alen] = '\0';
        }
        if (title && tcap > 0) snprintf(title, tcap, "%s", sep + skip);
    } else {
        if (artist && acap > 0) snprintf(artist, acap, "未知音乐人");
        if (title && tcap > 0) snprintf(title, tcap, "%s", stem);
    }
}

static sim_real_lib *g_sort_sim_ctx = NULL;
static char (*g_sort_sim_grp_ctx)[64] = NULL;

static int sim_cmp_group_idx(const void *a, const void *b) {
    uint16_t ia = *(const uint16_t *)a;
    uint16_t ib = *(const uint16_t *)b;
    return m0_sort_alpha_cmp(g_sort_sim_grp_ctx[ia], g_sort_sim_grp_ctx[ib]);
}

static int sim_cmp_track_idx(const void *a, const void *b) {
    uint16_t ia = *(const uint16_t *)a;
    uint16_t ib = *(const uint16_t *)b;
    int c = m0_sort_alpha_cmp(g_sort_sim_ctx->titles[ia], g_sort_sim_ctx->titles[ib]);
    if (c != 0) return c;
    uint16_t aa = g_sort_sim_ctx->cat.track_artist[ia];
    uint16_t ab = g_sort_sim_ctx->cat.track_artist[ib];
    const char *na = (aa < (uint16_t)g_sort_sim_ctx->cat.artist_count) ? g_sort_sim_ctx->artist_names[aa] : "";
    const char *nb = (ab < (uint16_t)g_sort_sim_ctx->cat.artist_count) ? g_sort_sim_ctx->artist_names[ab] : "";
    c = m0_sort_alpha_cmp(na, nb);
    if (c != 0) return c;
    return strcmp(g_sort_sim_ctx->paths[ia], g_sort_sim_ctx->paths[ib]);
}

static void sim_sort_groups_alpha(char names[M0_REAL_MAX_GROUPS][64], int gcount,
                                  uint16_t *track_ids, int tcount) {
    if (gcount <= 1) return;
    uint16_t *order = (uint16_t *)malloc(sizeof(uint16_t) * (size_t)gcount);
    uint16_t *remap = (uint16_t *)malloc(sizeof(uint16_t) * (size_t)gcount);
    char (*tmp)[64] = (char (*)[64])malloc(sizeof(*tmp) * (size_t)gcount);
    if (!order || !remap || !tmp) {
        free(order); free(remap); free(tmp);
        return;
    }
    for (int i = 0; i < gcount; i++) order[i] = (uint16_t)i;
    g_sort_sim_grp_ctx = names;
    qsort(order, (size_t)gcount, sizeof(uint16_t), sim_cmp_group_idx);
    for (int ni = 0; ni < gcount; ni++) {
        uint16_t oi = order[ni];
        memcpy(tmp[ni], names[oi], 64);
        remap[oi] = (uint16_t)ni;
    }
    memcpy(names, tmp, sizeof(*tmp) * (size_t)gcount);
    for (int i = 0; i < tcount; i++) {
        if (track_ids[i] < (uint16_t)gcount) track_ids[i] = remap[track_ids[i]];
    }
    free(order); free(remap); free(tmp);
}

static void sim_sort_tracks_alpha(sim_real_lib *lib) {
    int n = lib->count;
    if (n <= 1) return;
    uint16_t *order = (uint16_t *)malloc(sizeof(uint16_t) * (size_t)n);
    char (*tmp_p)[SIM_PATH_MAX] = (char (*)[SIM_PATH_MAX])malloc(sizeof(*tmp_p) * (size_t)n);
    char (*tmp_t)[96] = (char (*)[96])malloc(sizeof(*tmp_t) * (size_t)n);
    uint16_t *tmp_a = (uint16_t *)malloc(sizeof(uint16_t) * (size_t)n);
    uint16_t *tmp_al = (uint16_t *)malloc(sizeof(uint16_t) * (size_t)n);
    if (!order || !tmp_p || !tmp_t || !tmp_a || !tmp_al) {
        free(order); free(tmp_p); free(tmp_t); free(tmp_a); free(tmp_al);
        return;
    }
    for (int i = 0; i < n; i++) order[i] = (uint16_t)i;
    g_sort_sim_ctx = lib;
    qsort(order, (size_t)n, sizeof(uint16_t), sim_cmp_track_idx);
    for (int ni = 0; ni < n; ni++) {
        uint16_t oi = order[ni];
        memcpy(tmp_p[ni], lib->paths[oi], SIM_PATH_MAX);
        memcpy(tmp_t[ni], lib->titles[oi], 96);
        tmp_a[ni] = lib->cat.track_artist[oi];
        tmp_al[ni] = lib->cat.track_album[oi];
    }
    memcpy(lib->paths, tmp_p, sizeof(*tmp_p) * (size_t)n);
    memcpy(lib->titles, tmp_t, sizeof(*tmp_t) * (size_t)n);
    memcpy(lib->cat.track_artist, tmp_a, sizeof(uint16_t) * (size_t)n);
    memcpy(lib->cat.track_album, tmp_al, sizeof(uint16_t) * (size_t)n);
    for (int i = 0; i < n; i++) lib->ptrs[i] = lib->paths[i];
    free(order); free(tmp_p); free(tmp_t); free(tmp_a); free(tmp_al);
}

static bool sim_load_music_dir(const char *dir, int *out_tagged_titles) {
    sim_real_lib *lib = (sim_real_lib *)calloc(1, sizeof(sim_real_lib));
    if (!lib) return false;
    sim_scan_dir(lib, dir);
    if (lib->count <= 0) {
        free(lib);
        fprintf(stderr, "[SimMusic] No audio files found in %s\n", dir);
        return false;
    }
    qsort(lib->paths, (size_t)lib->count, SIM_PATH_MAX, sim_cmp_path);

    sim_group_ht *artist_ht = (sim_group_ht *)malloc(sizeof(sim_group_ht));
    sim_group_ht *album_ht = (sim_group_ht *)malloc(sizeof(sim_group_ht));
    if (artist_ht) memset(artist_ht->slots, 0xFF, sizeof(artist_ht->slots));
    if (album_ht) memset(album_ht->slots, 0xFF, sizeof(album_ht->slots));

    int tagged = 0;
    lib->cat.track_count = lib->count;
    char tbuf[96], abuf[64], albuf[64], fb_a[64], fb_t[96];
    for (int i = 0; i < lib->count; i++) {
        lib->ptrs[i] = lib->paths[i];
        tbuf[0] = abuf[0] = albuf[0] = '\0';
        (void)m0_tag_read_meta(lib->paths[i], tbuf, sizeof(tbuf), abuf, sizeof(abuf), albuf, sizeof(albuf));
        if (tbuf[0]) tagged++;
        if (!tbuf[0] || !abuf[0]) {
            sim_fallback_from_path(lib->paths[i], fb_a, sizeof(fb_a), fb_t, sizeof(fb_t));
            if (!tbuf[0]) snprintf(tbuf, sizeof(tbuf), "%s", fb_t);
            if (!abuf[0]) snprintf(abuf, sizeof(abuf), "%s", fb_a);
        }
        snprintf(lib->titles[i], sizeof(lib->titles[i]), "%s", tbuf);
        lib->cat.track_artist[i] = sim_intern_group(lib->artist_names, &lib->cat.artist_count, artist_ht, abuf);
        lib->cat.track_album[i] = albuf[0]
                                      ? sim_intern_group(lib->album_names, &lib->cat.album_count, album_ht, albuf)
                                      : 0xFFFFu;
    }
    free(artist_ht);
    free(album_ht);

    sim_sort_groups_alpha(lib->artist_names, lib->cat.artist_count, lib->cat.track_artist, lib->cat.track_count);
    sim_sort_groups_alpha(lib->album_names, lib->cat.album_count, lib->cat.track_album, lib->cat.track_count);
    sim_sort_tracks_alpha(lib);

    m0_real_catalog *c = &lib->cat;
    for (int i = 0; i < c->artist_count; i++) {
        c->artist_names[i] = lib->artist_names[i];
        c->artist_rep_track[i] = 0xFFFFu;
    }
    for (int i = 0; i < c->album_count; i++) {
        c->album_names[i] = lib->album_names[i];
        c->album_artist[i] = 0xFFFFu;
        c->album_rep_track[i] = 0xFFFFu;
    }
    for (int i = 0; i < c->track_count; i++) {
        c->track_titles[i] = lib->titles[i];
        uint16_t ai = c->track_artist[i];
        uint16_t ali = c->track_album[i];
        if (ai < (uint16_t)c->artist_count) {
            c->artist_track_cnt[ai]++;
            if (c->artist_rep_track[ai] == 0xFFFFu) c->artist_rep_track[ai] = (uint16_t)i;
        }
        if (ali < (uint16_t)c->album_count) {
            c->album_track_cnt[ali]++;
            if (c->album_rep_track[ali] == 0xFFFFu) c->album_rep_track[ali] = (uint16_t)i;
            if (c->album_artist[ali] == 0xFFFFu && ai < (uint16_t)c->artist_count) {
                c->album_artist[ali] = ai;
            }
        }
    }
    for (int i = 0; i < c->album_count; i++) {
        uint16_t ai = c->album_artist[i];
        if (ai < (uint16_t)c->artist_count) c->artist_album_cnt[ai]++;
    }

    g_sim_lib = lib;
    if (out_tagged_titles) *out_tagged_titles = tagged;
    return true;
}

static bool sim_load_cover(void *ctx, const char *audio_path, uint32_t *out_argb, int dst_size) {
    (void)ctx;
    if (!audio_path || !audio_path[0] || !out_argb || dst_size <= 0) return false;
    m0_pic_span sp;
    if (!m0_tag_find_picture_in_file(audio_path, &sp)) return false;
    if (sp.data_len < 16 || sp.data_len > SIM_COVER_MAX_BYTES) return false;

    FILE *fp = fopen(audio_path, "rb");
    if (!fp) return false;
    if (fseeko(fp, (off_t)sp.file_offset, SEEK_SET) != 0) {
        fclose(fp);
        return false;
    }
    uint8_t *buf = (uint8_t *)malloc(sp.data_len);
    if (!buf) {
        fclose(fp);
        return false;
    }
    size_t got = fread(buf, 1, sp.data_len, fp);
    fclose(fp);
    if (got != sp.data_len) {
        free(buf);
        return false;
    }

    bool ok = false;
    CFDataRef cfdata = CFDataCreateWithBytesNoCopy(kCFAllocatorDefault, buf, (CFIndex)sp.data_len, kCFAllocatorNull);
    if (cfdata) {
        CGImageSourceRef src = CGImageSourceCreateWithData(cfdata, NULL);
        if (src) {
            CGImageRef img = CGImageSourceCreateImageAtIndex(src, 0, NULL);
            if (img) {
                size_t iw = CGImageGetWidth(img);
                size_t ih = CGImageGetHeight(img);
                if (iw > 0 && ih > 0) {
                    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
                    if (cs) {
                        CGBitmapInfo bi = (CGBitmapInfo)(kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Host);
                        CGContextRef cg = CGBitmapContextCreate(out_argb, (size_t)dst_size, (size_t)dst_size,
                                                                8, (size_t)dst_size * 4u, cs, bi);
                        if (cg) {
                            CGContextSetInterpolationQuality(cg, kCGInterpolationHigh);
                            /* Aspect-fill center square crop into dst_size x dst_size */
                            double scale_x = (double)dst_size / (double)iw;
                            double scale_y = (double)dst_size / (double)ih;
                            double sc = (scale_x > scale_y) ? scale_x : scale_y;
                            double dw = (double)iw * sc;
                            double dh = (double)ih * sc;
                            double dx = ((double)dst_size - dw) * 0.5;
                            double dy = ((double)dst_size - dh) * 0.5;
                            CGContextDrawImage(cg, CGRectMake(dx, dy, dw, dh), img);
                            CGContextRelease(cg);
                            int total_px = dst_size * dst_size;
                            for (int p = 0; p < total_px; p++) out_argb[p] |= 0xFF000000u;
                            ok = true;
                        }
                        CGColorSpaceRelease(cs);
                    }
                }
                CGImageRelease(img);
            }
            CFRelease(src);
        }
        CFRelease(cfdata);
    }
    free(buf);
    return ok;
}

static void ensure_dir_exists(const char *dir) {
    struct stat st;
    if (stat(dir, &st) != 0) {
        mkdir(dir, 0755);
    }
}

static void state_file_path(char *out, size_t cap) {
    const char *home = getenv("HOME");
    if (!home || !home[0]) {
        snprintf(out, cap, "m0pro-sim-state.bin");
        return;
    }
    char cfg_dir[512];
    snprintf(cfg_dir, sizeof(cfg_dir), "%s/.config", home);
    ensure_dir_exists(cfg_dir);
    snprintf(out, cap, "%s/m0pro-sim-state.bin", cfg_dir);
}

static m0_key map_sdl_key(SDL_Keycode sym) {
    switch (sym) {
        case SDLK_UP:     return M0_KEY_UP;
        case SDLK_DOWN:   return M0_KEY_DOWN;
        case SDLK_LEFT:   return M0_KEY_LEFT;
        case SDLK_RIGHT:  return M0_KEY_RIGHT;
        case SDLK_SPACE:  return M0_KEY_SPACE;
        case SDLK_ESCAPE: return M0_KEY_ESC;
        case SDLK_TAB:
        case SDLK_s:      return M0_KEY_TAB;
        case SDLK_RETURN: return M0_KEY_ENTER;
        case SDLK_r:      return M0_KEY_REDUCED_MOTION;
        case SDLK_p:      return M0_KEY_POWER;
        case SDLK_l:      return M0_KEY_LYRICS;
        case SDLK_m:      return M0_KEY_PLAY_MODE;
        case SDLK_f:      return M0_KEY_FAVORITE;
        case SDLK_c:      return M0_KEY_CHARGING;
        case SDLK_u:      return M0_KEY_QUEUE;
        case SDLK_g:      return M0_KEY_SETTINGS;
        case SDLK_v:      return M0_KEY_CLOCK_FACE;
        case SDLK_o:      return M0_KEY_ONTHEGO;
        case SDLK_d:      return M0_KEY_WHEEL_DBL;
        case SDLK_t:      return M0_KEY_WHEEL_TPL;
        case SDLK_b:      return M0_KEY_READER;
        default:          return M0_KEY_NONE;
    }
}

static uint64_t web_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static bool web_write_all(int fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    while (len > 0) {
        ssize_t w = write(fd, p, len);
        if (w <= 0) return false;
        p += (size_t)w;
        len -= (size_t)w;
    }
    return true;
}

static uint32_t web_fb_hash(const uint32_t *fb) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < M0_W * M0_H; i += 7) {
        h ^= fb[i];
        h *= 16777619u;
    }
    return h;
}

static bool web_send_frame(int frame_fd, const uint32_t *fb, uint8_t *rgb_buf) {
    const int n = M0_W * M0_H;
    for (int i = 0; i < n; i++) {
        uint32_t px = fb[i];
        rgb_buf[i * 3 + 0] = (uint8_t)((px >> 16) & 0xFFu);
        rgb_buf[i * 3 + 1] = (uint8_t)((px >> 8) & 0xFFu);
        rgb_buf[i * 3 + 2] = (uint8_t)(px & 0xFFu);
    }
    uint32_t len = (uint32_t)(n * 3);
    uint8_t hdr[8] = {
        'M', '0', 'F', 0,
        (uint8_t)(len & 0xFFu),
        (uint8_t)((len >> 8) & 0xFFu),
        (uint8_t)((len >> 16) & 0xFFu),
        (uint8_t)((len >> 24) & 0xFFu)
    };
    return web_write_all(frame_fd, hdr, 8) && web_write_all(frame_fd, rgb_buf, (size_t)len);
}

static m0_key web_key_by_name(const char *s) {
    if (strcmp(s, "UP") == 0) return M0_KEY_UP;
    if (strcmp(s, "DOWN") == 0) return M0_KEY_DOWN;
    if (strcmp(s, "LEFT") == 0) return M0_KEY_LEFT;
    if (strcmp(s, "RIGHT") == 0) return M0_KEY_RIGHT;
    if (strcmp(s, "SPACE") == 0) return M0_KEY_SPACE;
    if (strcmp(s, "ESC") == 0) return M0_KEY_ESC;
    if (strcmp(s, "TAB") == 0) return M0_KEY_TAB;
    if (strcmp(s, "ENTER") == 0) return M0_KEY_ENTER;
    if (strcmp(s, "REDUCED_MOTION") == 0) return M0_KEY_REDUCED_MOTION;
    if (strcmp(s, "POWER") == 0) return M0_KEY_POWER;
    if (strcmp(s, "LYRICS") == 0) return M0_KEY_LYRICS;
    if (strcmp(s, "PLAY_MODE") == 0) return M0_KEY_PLAY_MODE;
    if (strcmp(s, "FAVORITE") == 0) return M0_KEY_FAVORITE;
    if (strcmp(s, "CHARGING") == 0) return M0_KEY_CHARGING;
    if (strcmp(s, "QUEUE") == 0) return M0_KEY_QUEUE;
    if (strcmp(s, "SETTINGS") == 0) return M0_KEY_SETTINGS;
    if (strcmp(s, "CLOCK_FACE") == 0) return M0_KEY_CLOCK_FACE;
    if (strcmp(s, "ONTHEGO") == 0) return M0_KEY_ONTHEGO;
    if (strcmp(s, "WHEEL_DBL") == 0) return M0_KEY_WHEEL_DBL;
    if (strcmp(s, "WHEEL_TPL") == 0) return M0_KEY_WHEEL_TPL;
    if (strcmp(s, "READER") == 0) return M0_KEY_READER;
    return M0_KEY_NONE;
}

static int run_web_bridge(int frame_fd) {
    static uint8_t rgb_buf[M0_W * M0_H * 3];
    char in_buf[4096];
    size_t in_len = 0;
    bool running = true;
    bool force_send = true;
    uint32_t last_hash = 0;
    uint64_t last_tick_ms = web_now_ms();
    uint64_t last_send_ms = 0;

    while (running) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);
        struct timeval tv = {0, 16000}; /* ~60Hz tick */
        int sr = select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv);
        uint64_t now_ms = web_now_ms();
        float dt = (float)(now_ms - last_tick_ms) / 1000.0f;
        last_tick_ms = now_ms;
        if (dt <= 0.0f) dt = 1.0f / 60.0f;
        if (dt > 0.05f) dt = 0.05f;

        if (sr > 0 && FD_ISSET(STDIN_FILENO, &rfds)) {
            ssize_t r = read(STDIN_FILENO, in_buf + in_len, sizeof(in_buf) - 1 - in_len);
            if (r <= 0) break;
            in_len += (size_t)r;
            in_buf[in_len] = '\0';
            char *line = in_buf;
            char *nl;
            while ((nl = strchr(line, '\n')) != NULL) {
                *nl = '\0';
                float x = 0.0f, y = 0.0f;
                int d = 0;
                char kname[32];
                if (sscanf(line, "D %f %f", &x, &y) == 2) {
                    m0_input_event ev = {M0_IN_POINTER_DOWN, x, y, 0, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &ev, dt);
                    force_send = true;
                } else if (sscanf(line, "M %f %f", &x, &y) == 2) {
                    m0_input_event ev = {M0_IN_POINTER_MOVE, x, y, 0, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &ev, dt);
                    force_send = true;
                } else if (sscanf(line, "U %f %f", &x, &y) == 2) {
                    m0_input_event ev = {M0_IN_POINTER_UP, x, y, 0, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &ev, dt);
                    force_send = true;
                } else if (sscanf(line, "W %d", &d) == 1 && d != 0) {
                    m0_input_event ev = {M0_IN_WHEEL, 0, 0, d, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &ev, dt);
                    force_send = true;
                } else if (sscanf(line, "K %31s", kname) == 1) {
                    m0_key k = web_key_by_name(kname);
                    if (k != M0_KEY_NONE) {
                        m0_input_event ev = {M0_IN_KEY, 0, 0, 0, k};
                        m0_ui_handle_input(&g_ui, &ev, dt);
                        force_send = true;
                    }
                } else if (strcmp(line, "R") == 0) {
                    force_send = true;
                } else if (strcmp(line, "Q") == 0) {
                    running = false;
                }
                line = nl + 1;
            }
            size_t rem = strlen(line);
            memmove(in_buf, line, rem);
            in_len = rem;
        }

        m0_ui_update(&g_ui, dt);
        m0_ui_render(&g_ui);
        uint32_t h = web_fb_hash(g_ui.gfx.fb);
        if ((force_send || h != last_hash) && (last_send_ms == 0 || now_ms - last_send_ms >= 30ULL)) {
            if (!web_send_frame(frame_fd, g_ui.gfx.fb, rgb_buf)) break;
            last_hash = h;
            last_send_ms = now_ms;
            force_send = false;
        }
    }
    return 0;
}

int main(int argc, char **argv) {
    if (!m0_spring_self_check()) {
        fprintf(stderr, "ERROR: spring physics self-check failed\n");
        return 1;
    }
    if (!m0_theme_self_check()) {
        fprintf(stderr, "ERROR: MD3E dynamic theme WCAG contrast self-check failed\n");
        return 1;
    }
    if (!m0_lyrics_tag_self_check()) {
        fprintf(stderr, "ERROR: embedded lyrics tag parser self-check failed\n");
        return 1;
    }

    const char *dump_dir = NULL;
    const char *music_dir = NULL;
    bool music_probe = false;
    bool web_bridge = false;
    int web_frame_fd = -1;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--dump-frames") == 0 && i + 1 < argc) {
            dump_dir = argv[++i];
        } else if (strcmp(argv[i], "--music-dir") == 0 && i + 1 < argc) {
            music_dir = argv[++i];
        } else if (strcmp(argv[i], "--music-probe") == 0) {
            music_probe = true;
        } else if (strcmp(argv[i], "--web-bridge") == 0) {
            web_bridge = true;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("Shanling M0 Pro 240x240 UI Simulator (MD3E Round 16)\n");
            printf("Usage:\n");
            printf("  %s                       Launch 480x480 (2x) interactive SDL2 window\n", argv[0]);
            printf("  %s --music-dir <dir>     Load real FLAC/MP3 tags & embedded covers from <dir>\n", argv[0]);
            printf("  %s --dump-frames <dir>   Headless render 32 stills (240x240) + 8x4 00-montage.png\n", argv[0]);
            printf("Controls:\n");
            printf("  Mouse Drag/Click : Scroll perspective list, switch 4 tabs (Tracks/Artists/Albums/Folders),\n");
            printf("                     swipe prev/next, tap mode/heart pills, tap cover for lyrics, seek\n");
            printf("  Wheel / Up Down  : Auto-routed by page (List/Filter: scroll; Player/Lyrics/QS: Volume +/-2;\n");
            printf("                     strictly ignored when screen is locked)\n");
            printf("  Enter            : Wheel press (1x open/pause; 2x/3x within 0.35s trigger wheel shortcuts even locked)\n");
            printf("  D / T            : Instant test keys for wheel double-click / triple-click shortcut\n");
            printf("  B                : Toggle Pocket TXT Reader (Shelf / Reading / Chapters Wheel / Menu)\n");
            printf("  P                : Wheel long-press (screen sleep/lock <-> wake; only P or screen tap wakes)\n");
            printf("  M                : Cycle playback mode (Repeat All / Repeat One / Shuffle)\n");
            printf("  F                : Toggle favorite heart on active track\n");
            printf("  C                : Toggle charging state on 5-segment ring battery\n");
            printf("  U                : Toggle Up Next playback queue drawer\n");
            printf("  G                : Toggle System Settings hub (EQ/DAC/BT/USB/Library/Time)\n");
            printf("  O                : On-The-Go quick sheet for highlighted list track\n");
            printf("  V                : Cycle lock-screen clock face (Digital / Analog / Ambient)\n");
            printf("  L                : Toggle synced lyrics view\n");
            printf("  Space            : Play / Pause\n");
            printf("  Left / Right     : Previous / Next track\n");
            printf("  Tab / S          : Quick Settings sheet\n");
            printf("  Esc              : Back\n");
            printf("  R                : Toggle Reduced Motion\n");
            printf("  Q                : Quit\n");
            return 0;
        }
    }

    if (web_bridge) {
        web_frame_fd = dup(STDOUT_FILENO);
        if (web_frame_fd < 0) return 1;
        dup2(STDERR_FILENO, STDOUT_FILENO);
        setvbuf(stderr, NULL, _IONBF, 0);
    }

    m0_font_provider font = m0_platform_mac_font_init();
    m0_ui_init(&g_ui, font);
    m0_ui_print_memory_budget(&g_ui);

    if (music_dir) {
        m0_lyrics_set_gbk_decoder(sim_gbk_decode_hook);
        int tagged_cnt = 0;
        if (sim_load_music_dir(music_dir, &tagged_cnt)) {
            int loaded = m0_ui_load_real_tracks(&g_ui, g_sim_lib->ptrs, g_sim_lib->count);
            m0_ui_set_real_catalog(&g_ui, &g_sim_lib->cat);
            m0_ui_set_cover_loader(&g_ui, sim_load_cover, NULL);
            printf("[SimMusic] dir=%s tracks=%d tagged_titles=%d artists=%d albums=%d\n",
                   music_dir, loaded, tagged_cnt,
                   g_sim_lib->cat.artist_count, g_sim_lib->cat.album_count);
            if (music_probe) {
                uint32_t tmp_cov[M0_COVER_SIZE * M0_COVER_SIZE];
                int cov_ok = 0;
                for (int i = 0; i < g_sim_lib->count; i++) {
                    if (sim_load_cover(NULL, g_sim_lib->paths[i], tmp_cov, M0_COVER_SIZE)) cov_ok++;
                }
                printf("[SimMusic] probe covers_decoded=%d/%d first_title=\"%s\" first_artist=\"%s\"\n",
                       cov_ok, g_sim_lib->count,
                       m0_ui_track_title(&g_ui, 0), m0_ui_track_artist(&g_ui, 0));
                printf("[SimMusic] first 12 sorted titles:\n");
                for (int i = 0; i < 12 && i < g_sim_lib->count; i++) {
                    printf("  %2d. %s  —  %s\n", i + 1, m0_ui_track_title(&g_ui, i), m0_ui_track_artist(&g_ui, i));
                }
                printf("[SimMusic] first 10 sorted artists:\n");
                for (int i = 0; i < 10 && i < g_sim_lib->cat.artist_count; i++) {
                    printf("  %2d. %s\n", i + 1, g_sim_lib->cat.artist_names[i]);
                }
                free(g_sim_lib);
                g_sim_lib = NULL;
                m0_platform_mac_font_shutdown();
                return 0;
            }
        } else if (music_probe) {
            m0_platform_mac_font_shutdown();
            return 1;
        }
    }

    /* Headless web-bridge mode for remote tablet touch control */
    if (web_bridge) {
        int rc = run_web_bridge(web_frame_fd);
        close(web_frame_fd);
        free(g_sim_lib);
        g_sim_lib = NULL;
        m0_platform_mac_font_shutdown();
        return rc;
    }

    /* Headless PNG export path (zero SDL window, zero display server needed) */
    if (dump_dir) {
        ensure_dir_exists(dump_dir);
        bool ok = m0_ui_dump_all_stills(&g_ui, dump_dir);
        free(g_sim_lib);
        g_sim_lib = NULL;
        m0_platform_mac_font_shutdown();
        if (!ok) {
            fprintf(stderr, "ERROR: failed to export stills to %s\n", dump_dir);
            return 1;
        }
        return 0;
    }

    /* Interactive 480x480 (2x scaled 240x240) SDL2 simulator */
    char state_path[560];
    state_file_path(state_path, sizeof(state_path));
    if (!music_dir && m0_ui_load_state(&g_ui, state_path)) {
        printf("[State] Loaded persisted state from %s\n", state_path);
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        fprintf(stderr, "SDL_Init error: %s\n", SDL_GetError());
        m0_platform_mac_font_shutdown();
        return 1;
    }

    SDL_Window *win = SDL_CreateWindow("Shanling M0 Pro — 240x240 UI 模拟器 (2x)",
                                       SDL_WINDOWPOS_CENTERED,
                                       SDL_WINDOWPOS_CENTERED,
                                       WIN_W, WIN_H,
                                       SDL_WINDOW_SHOWN);
    if (!win) {
        fprintf(stderr, "SDL_CreateWindow error: %s\n", SDL_GetError());
        SDL_Quit();
        m0_platform_mac_font_shutdown();
        return 1;
    }

    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) {
        ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_STREAMING, M0_W, M0_H);

    bool running = true;
    uint64_t freq = SDL_GetPerformanceFrequency();
    uint64_t last_ticks = SDL_GetPerformanceCounter();

    while (running) {
        uint64_t now = SDL_GetPerformanceCounter();
        float dt = (float)(now - last_ticks) / (float)freq;
        last_ticks = now;
        if (dt <= 0.0f) dt = 1.0f / 60.0f;
        if (dt > 0.05f) dt = 0.05f;

        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) {
                running = false;
            } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                m0_input_event in = {M0_IN_POINTER_DOWN,
                                     (float)e.button.x / (float)WIN_SCALE,
                                     (float)e.button.y / (float)WIN_SCALE, 0, M0_KEY_NONE};
                m0_ui_handle_input(&g_ui, &in, dt);
            } else if (e.type == SDL_MOUSEMOTION && (e.motion.state & SDL_BUTTON_LMASK)) {
                m0_input_event in = {M0_IN_POINTER_MOVE,
                                     (float)e.motion.x / (float)WIN_SCALE,
                                     (float)e.motion.y / (float)WIN_SCALE, 0, M0_KEY_NONE};
                m0_ui_handle_input(&g_ui, &in, dt);
            } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
                m0_input_event in = {M0_IN_POINTER_UP,
                                     (float)e.button.x / (float)WIN_SCALE,
                                     (float)e.button.y / (float)WIN_SCALE, 0, M0_KEY_NONE};
                m0_ui_handle_input(&g_ui, &in, dt);
            } else if (e.type == SDL_MOUSEWHEEL) {
                int delta = (e.wheel.y > 0) ? 1 : (e.wheel.y < 0 ? -1 : 0);
                if (delta != 0) {
                    m0_input_event in = {M0_IN_WHEEL, 0, 0, delta, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &in, dt);
                }
            } else if (e.type == SDL_KEYDOWN) {
                if (e.key.keysym.sym == SDLK_q) {
                    running = false;
                } else {
                    m0_key k = map_sdl_key(e.key.keysym.sym);
                    if (k != M0_KEY_NONE) {
                        m0_input_event in = {M0_IN_KEY, 0, 0, 0, k};
                        m0_ui_handle_input(&g_ui, &in, dt);
                    }
                }
            }
        }

        m0_ui_update(&g_ui, dt);
        m0_ui_render(&g_ui);

        SDL_UpdateTexture(tex, NULL, g_ui.gfx.fb, M0_W * (int)sizeof(uint32_t));
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);
    }

    if (!music_dir && m0_ui_save_state(&g_ui, state_path)) {
        printf("[State] Saved persisted state atomically to %s\n", state_path);
    }
    free(g_sim_lib);
    g_sim_lib = NULL;
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    m0_platform_mac_font_shutdown();
    return 0;
}
