/*
 * Shanling M0 Pro Linux platform backend (Route A — stock Buildroot 2014.05).
 *
 * All device paths below were verified read-only from stock system.ubi
 * (see FIRMWARE_NOTES.md):
 *   - Display   : /dev/fb0 (240x240 RGB565, FBIOGET_VSCREENINFO)
 *   - Backlight : /sys/class/backlight/pwm-backlight.0/brightness
 *   - LCD state : /sys/devices/platform/jz-fb/debug/get_lcd_state
 *   - Touch     : /dev/input/event0 (TSLIB_TSDEVICE)
 *   - Wheel/Key : /dev/input/event1..4 (exact node confirmed on real device via EVIOCGNAME)
 *   - Battery   : /sys/class/power_supply/battery/{capacity,status,voltage_now}
 *                 fallback: cw2015_battery & bq25890_charge_status
 *   - Audio IPC : Unix domain socket /tmp/sock_play -> stock hciplayer
 *   - Storage   : /mnt/data (persistent config), /mnt/mmc (TF card)
 *   - Font      : /usr/resource/font/msyh.ttf via platform_ft_font.c
 *
 * Build modes:
 *   - On MIPS Linux target : real /dev/fb0, /dev/input/event*, sysfs, /tmp/sock_play
 *   - With -DM0_PLATFORM_DRYRUN (macOS host verification): compiles full UI core +
 *     FreeType2 font backend and runs headless self-test with zero hardware access.
 */

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "m0_gbk_table.h"
#include "m0_lyrics_tag.h"
#include "m0_platform.h"
#include "m0_spring.h"
#include "m0_theme.h"
#include "m0_ui.h"

#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <pthread.h>
#include <poll.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <sched.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#if defined(__linux__) && !defined(M0_PLATFORM_DRYRUN)
#include <linux/fb.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#endif

extern m0_font_provider m0_platform_ft_font_init(const char *font_path);
extern void m0_platform_ft_font_shutdown(void);

/* Verified stock hardware paths */
#define M0_DEV_FB0             "/dev/fb0"
#define M0_DEV_SHANLING_DAC    "/dev/shanling_dac"
#define M0_DEV_ES9118          "/dev/es9118"
#define M0_DEV_DP7406          "/dev/dp7406_dev"
#define M0_SYS_BACKLIGHT       "/sys/class/backlight/pwm-backlight.0/brightness"
#define M0_SYS_BAT_CAP         "/sys/class/power_supply/battery/capacity"
#define M0_SYS_BAT_STATUS      "/sys/class/power_supply/battery/status"
#define M0_SYS_CW2015_CAP      "/sys/devices/platform/jz-i2c.2/i2c-2/2-0062/cw2015_battery"
#define M0_SYS_BQ25890_CHG     "/sys/devices/platform/jz-i2c.2/i2c-2/2-006a/bq25890_charge_status"
#define M0_HCIPLAYER_SOCK      "/tmp/sock_play"
#define M0_STATE_PATH_DATA     "/mnt/data/m0pro-ui-state.bin"
#define M0_STATE_PATH_FALLBACK "/mnt/mmc/m0pro-ui-state.bin"
#define M0_LIB_CACHE_DATA      "/mnt/data/m0pro-lib.idx"
#define M0_LIB_CACHE_FALLBACK  "/mnt/mmc/m0pro-lib.idx"
#define M0_META_CACHE_DATA     "/mnt/data/m0pro-lib-meta.idx"
#define M0_META_CACHE_FALLBACK "/mnt/mmc/m0pro-lib-meta.idx"
#define M0_TF_MUSIC_ROOT       "/mnt/mmc"
#define M0_TF_MAX_TRACKS       4096
#define M0_TF_PATH_CAP         256
#define M0_MAX_EVENT_FDS       5
#define M0_COVER_MAX_BYTES     (2u * 1024u * 1024u)

/* Verified from stock kernel vmlinux (mtd3.bin):
 *   - rotary-keys/input1 emits EV_KEY codes 2 (KEY_1, PD3) & 3 (KEY_2, PD2),
 *     NOT REL_WHEEL or KEY_VOLUMEUP/KEY_VOLUMEDOWN.
 *   - gpio-keys emits EV_KEY code 116 (KEY_POWER, PB31), active low.
 * Flip M0_ROTARY_INVERT to 1 if real-device turn direction is reversed. */
#define M0_ROTARY_KEY1         2
#define M0_ROTARY_KEY2         3
#define M0_ROTARY_INVERT       0

/* Verified directly from stock M0 Pro Linux kernel (mtd3.bin -> vmlinux 0x80388e38):
 *   - 0xc0044d1c: sets output_mode (1=SE 3.5mm, 2=BAL) AND calls ES9219_dac_pwr(1)
 *                 to toggle amp GPIOs 0x21/22/24/5a/5b/2a/2b/2d & write 59 ES9219C I2C regs!
 *                 NOTE: ES9219_dac_pwr(1) is a COMPLETE NO-OP while output_mode == 0!
 *   - 0xc0044d00: ES9219_set_volume(left, right, 1) -> val=(L<<8)|R, each 0..100
 *                 (table @ 0x805e6830: 0->0xFF silent, 50->0x32 -25dB, 100->0x00 0dB)
 *   - 0xc0044d0d: sets global gain (0=Low, 1=High) -> writes 0x805e6ad0, cycles
 *                 ES9219_dac_pwr(0)->1ms->(1) calling ES9219_set_gain() if powered on
 *   - 0xc0044d19: ES9219_set_filter(val) -> strictly accepts val < 2:
 *                 0 = reg7[7:5]=000 (0x00 Fast Linear), 1 = reg7[7:5]=101 (0xa0 Hybrid Fast)
 *   - 0xc0044d1a: ES9219_dac_pwr(val) -> 1 = power ON
 *   - 0xc0044d1f: ES9219_set_mute(val) -> 0 = UNMUTE, 1 = MUTE */
#define M0_DAC_IOCTL_SET_VOL     0xc0044d00u
#define M0_DAC_IOCTL_SET_GAIN    0xc0044d0du
#define M0_DAC_IOCTL_REG_PWR     0xc0044d0eu  /* shanling-play 0x5592b4: 0/1=axp2101_aldo1(BT), 10/11=aldo4 */
#define M0_DAC_IOCTL_SET_FILTER  0xc0044d19u
#define M0_DAC_IOCTL_DAC_PWR     0xc0044d1au
#define M0_DAC_IOCTL_OUTPUT_MODE 0xc0044d1cu
#define M0_DAC_IOCTL_SET_MUTE    0xc0044d1fu

typedef struct {
    uint8_t bits;          /* bit1 = signal1 (KEY_1), bit0 = signal2 (KEY_2) */
    uint8_t state;         /* 4-bit previous+current Gray state */
    int8_t  accum;         /* edge accumulator; 4 edges = 1 detent */
    uint8_t pulse_key;     /* 1 or 2 while a lone key is held (single-key pulse mode) */
    uint8_t pulse_overlap; /* set if the other key pressed before release (true quadrature) */
} m0_rotary_key_state;

static int m0_rotary_key_step(m0_rotary_key_state *st, int code, int value) {
    static const int8_t delta[16] = {
         0, -1,  1,  0,
         1,  0,  0, -1,
        -1,  0,  0,  1,
         0,  1, -1,  0
    };
    if (value != 0 && value != 1) return 0; /* ignore autorepeat (2) */
    int which = (code == M0_ROTARY_KEY1) ? 1 : ((code == M0_ROTARY_KEY2) ? 2 : 0);
    if (which == 0) return 0;

    uint8_t prev_bits = st->bits;
    if (which == 1) {
        st->bits = (uint8_t)((st->bits & 0x01u) | (value ? 0x02u : 0x00u));
    } else {
        st->bits = (uint8_t)((st->bits & 0x02u) | (value ? 0x01u : 0x00u));
    }

    /* Detect isolated single-key pulse (KEY_1: 1->0 with KEY_2==0 continuously, or vice versa).
     * True Gray quadrature always overlaps both keys before releasing the first key. */
    if (value == 1) {
        if (prev_bits == 0) {
            st->pulse_key = (uint8_t)which;
            st->pulse_overlap = 0;
        } else if (st->pulse_key != 0 && st->pulse_key != (uint8_t)which) {
            st->pulse_overlap = 1;
        }
    } else if (st->bits == 0 && st->pulse_key == (uint8_t)which && !st->pulse_overlap) {
        st->pulse_key = 0;
        st->accum = 0;
        st->state = 0;
        int dir = (which == 1) ? 1 : -1;
        return M0_ROTARY_INVERT ? -dir : dir;
    } else if (st->bits == 0) {
        st->pulse_key = 0;
        st->pulse_overlap = 0;
    }

    st->state = (uint8_t)(((st->state << 2) | (st->bits & 0x03u)) & 0x0fu);
    st->accum = (int8_t)(st->accum + delta[st->state]);
    if (st->accum >= 4) {
        st->accum = 0;
        return M0_ROTARY_INVERT ? -1 : 1;
    }
    if (st->accum <= -4) {
        st->accum = 0;
        return M0_ROTARY_INVERT ? 1 : -1;
    }
    return 0;
}

static volatile sig_atomic_t g_running = 1;
static volatile sig_atomic_t g_fatal_sig = 0;
static m0_ui g_ui;

static void on_signal(int sig) {
    g_running = 0;
    if (sig == SIGSEGV || sig == SIGABRT || sig == SIGBUS) {
        g_fatal_sig = sig;
        /* Restore visible backlight immediately on crash before exiting to stock UI watchdog */
        int fd = open(M0_SYS_BACKLIGHT, O_WRONLY);
        if (fd >= 0) {
            static const char bl_safe[] = "128\n";
            ssize_t r = write(fd, bl_safe, sizeof(bl_safe) - 1);
            (void)r;
            close(fd);
        }
        unlink(M0_HCIPLAYER_SOCK);
        _exit(128 + sig);
    }
}

/* ---- TF card recursive audio scanner (1 MB pool in main, compact on-disk cache) ---- */
typedef struct {
    int count;
    char paths[M0_TF_MAX_TRACKS][M0_TF_PATH_CAP];
} m0_tf_library;

static uint32_t tf_fnv1a_update(uint32_t h, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint32_t)p[i];
        h *= 16777619u;
    }
    return h;
}

static uint64_t tf_dir_mtime_sig(const char *root) {
    uint64_t sig = 0;
    struct stat st;
    if (root && stat(root, &st) == 0) {
        sig = (uint64_t)st.st_mtime * 1315423911ULL;
    }
    char sub[M0_TF_PATH_CAP];
    if (root) {
        static const char *common_dirs[2] = {"\xE9\x9F\xB3\xE4\xB9\x90", "Music"}; /* 音乐, Music */
        for (int i = 0; i < 2; i++) {
            int n = snprintf(sub, sizeof(sub), "%s/%s", root, common_dirs[i]);
            if (n > 0 && n < (int)sizeof(sub) && stat(sub, &st) == 0) {
                sig ^= ((uint64_t)st.st_mtime + (uint64_t)(i + 1) * 2654435761ULL);
            }
        }
    }
    return sig;
}

typedef struct {
    char magic[4];
    uint32_t version;
    uint32_t count;
    uint32_t payload_bytes;
    uint32_t checksum;
    uint64_t dir_sig;
} m0_lib_cache_hdr;

static bool m0_tf_save_cache(const char *cache_path, const char *root, const m0_tf_library *lib) {
    if (!cache_path || !cache_path[0] || !lib) return false;
    uint32_t payload_bytes = 0;
    uint32_t hash = 2166136261u;
    for (int i = 0; i < lib->count; i++) {
        size_t l = strlen(lib->paths[i]);
        if (l == 0 || l >= M0_TF_PATH_CAP) continue;
        uint16_t len16 = (uint16_t)l;
        payload_bytes += 2u + (uint32_t)len16;
        hash = tf_fnv1a_update(hash, &len16, 2u);
        hash = tf_fnv1a_update(hash, lib->paths[i], l);
    }

    m0_lib_cache_hdr hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic[0] = 'M'; hdr.magic[1] = '0'; hdr.magic[2] = 'L'; hdr.magic[3] = 'B';
    hdr.version = 1u;
    hdr.count = (uint32_t)lib->count;
    hdr.payload_bytes = payload_bytes;
    hdr.checksum = hash;
    hdr.dir_sig = tf_dir_mtime_sig(root);

    char tmp_path[320];
    int tn = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", cache_path);
    if (tn <= 0 || tn >= (int)sizeof(tmp_path)) return false;
    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) return false;

    bool ok = (fwrite(&hdr, 1, sizeof(hdr), fp) == sizeof(hdr));
    for (int i = 0; ok && i < lib->count; i++) {
        size_t l = strlen(lib->paths[i]);
        if (l == 0 || l >= M0_TF_PATH_CAP) continue;
        uint16_t len16 = (uint16_t)l;
        if (fwrite(&len16, 1, 2u, fp) != 2u || fwrite(lib->paths[i], 1, l, fp) != l) {
            ok = false;
        }
    }
    if (ok && fflush(fp) == 0) {
        int fd = fileno(fp);
        if (fd >= 0) (void)fsync(fd);
    } else {
        ok = false;
    }
    if (fclose(fp) != 0) ok = false;
    if (!ok) {
        remove(tmp_path);
        return false;
    }
    return (rename(tmp_path, cache_path) == 0);
}

static bool m0_tf_load_cache(const char *cache_path, const char *root, m0_tf_library *lib) {
    if (!cache_path || !cache_path[0] || !lib) return false;
    FILE *fp = fopen(cache_path, "rb");
    if (!fp) return false;
    m0_lib_cache_hdr hdr;
    if (fread(&hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) {
        fclose(fp);
        return false;
    }
    if (memcmp(hdr.magic, "M0LB", 4) != 0 || hdr.version != 1u ||
        hdr.count > M0_TF_MAX_TRACKS || hdr.dir_sig != tf_dir_mtime_sig(root)) {
        fclose(fp);
        return false;
    }
    uint32_t read_bytes = 0;
    uint32_t hash = 2166136261u;
    int loaded = 0;
    for (uint32_t i = 0; i < hdr.count; i++) {
        uint16_t len16 = 0;
        if (fread(&len16, 1, 2u, fp) != 2u || len16 == 0 || len16 >= M0_TF_PATH_CAP) {
            fclose(fp);
            return false;
        }
        if (fread(lib->paths[loaded], 1, len16, fp) != len16) {
            fclose(fp);
            return false;
        }
        lib->paths[loaded][len16] = '\0';
        read_bytes += 2u + (uint32_t)len16;
        hash = tf_fnv1a_update(hash, &len16, 2u);
        hash = tf_fnv1a_update(hash, lib->paths[loaded], len16);
        loaded++;
    }
    fclose(fp);
    if (read_bytes != hdr.payload_bytes || hash != hdr.checksum) {
        return false;
    }
    if (loaded > 0 && access(lib->paths[0], F_OK) != 0) {
        return false; /* TF card swapped or deleted */
    }
    lib->count = loaded;
    return true;
}

static bool is_audio_ext(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot || dot == name) return false;
    char ext[12];
    size_t i = 0;
    for (const char *p = dot + 1; *p && i < sizeof(ext) - 1; p++, i++) {
        ext[i] = (char)tolower((unsigned char)*p);
    }
    ext[i] = '\0';
    static const char *const k_exts[] = {
        "mp3", "mp2", "flac", "wav", "m4a", "m4b", "aac", "alac",
        "ogg", "opus", "ape", "dsf", "dff", "aiff", "aif", "wma",
        "wv", "tta", "tak", "mpc", "dts",
        "mp4", "mkv", "webm"
    };
    for (size_t k = 0; k < sizeof(k_exts) / sizeof(k_exts[0]); k++) {
        if (strcmp(ext, k_exts[k]) == 0) return true;
    }
    return false;
}

static void scan_dir_rec(const char *dir_path, int depth, m0_tf_library *lib) {
    if (depth > 6 || lib->count >= M0_TF_MAX_TRACKS) return;
    DIR *dp = opendir(dir_path);
    if (!dp) return;
    struct dirent *de;
    while ((de = readdir(dp)) != NULL && lib->count < M0_TF_MAX_TRACKS) {
        if (de->d_name[0] == '.') continue; /* skip ., .., .rockbox, ._junk */
        char full[M0_TF_PATH_CAP];
        int n = snprintf(full, sizeof(full), "%s/%s", dir_path, de->d_name);
        if (n <= 0 || n >= (int)sizeof(full)) continue;
        bool is_dir = false;
        bool is_reg = false;
#if defined(DT_DIR) && defined(DT_REG)
        if (de->d_type == DT_DIR) {
            is_dir = true;
        } else if (de->d_type == DT_REG) {
            is_reg = true;
        } else
#endif
        {
            struct stat st;
            if (stat(full, &st) != 0) continue;
            is_dir = S_ISDIR(st.st_mode);
            is_reg = S_ISREG(st.st_mode);
        }
        if (is_dir) {
            scan_dir_rec(full, depth + 1, lib);
        } else if (is_reg && is_audio_ext(de->d_name)) {
            snprintf(lib->paths[lib->count], M0_TF_PATH_CAP, "%s", full);
            lib->count++;
        }
    }
    closedir(dp);
}

static const char *tf_basename(const char *p) {
    const char *s = strrchr(p, '/');
    return s ? (s + 1) : p;
}

static int cmp_tf_path(const void *a, const void *b) {
    const char *pa = (const char *)a;
    const char *pb = (const char *)b;
    const char *ba = tf_basename(pa);
    const char *bb = tf_basename(pb);
    while (*ba && *bb) {
        unsigned char ca = (unsigned char)tolower((unsigned char)*ba);
        unsigned char cb = (unsigned char)tolower((unsigned char)*bb);
        if (ca != cb) return (int)ca - (int)cb;
        ba++;
        bb++;
    }
    if (*ba != *bb) return (int)(unsigned char)*ba - (int)(unsigned char)*bb;
    return strcmp(pa, pb);
}

static int m0_tf_scan_music(const char *root, m0_tf_library *lib) {
    lib->count = 0;
    if (!root || !root[0]) return 0;
    scan_dir_rec(root, 0, lib);
    if (lib->count > 1) {
        qsort(lib->paths, (size_t)lib->count, sizeof(lib->paths[0]), cmp_tf_path);
    }
    return lib->count;
}

/* ---- Exact hciplayer IPC command formatters (see HCIPLAYER_IPC.md) ---- */
static bool hci_fmt_set_songurl(char *out, size_t cap, const char *path) {
    if (!out || cap < 32 || !path || !path[0]) return false;
    int n = snprintf(out, cap, "{set-songurl\\%s|ss=0|0|0|0|0|90}", path);
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_set_gapless(char *out, size_t cap, const char *path) {
    if (!out || cap < 32 || !path || !path[0]) return false;
    int n = snprintf(out, cap, "{set-gapless\\%s|ss=0|0|0|0|90}", path);
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_close_gapless(char *out, size_t cap) {
    int n = snprintf(out, cap, "{mcl-closegapless\\null}");
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_play(char *out, size_t cap) {
    int n = snprintf(out, cap, "{mcl-play\\null}");
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_pause(char *out, size_t cap) {
    int n = snprintf(out, cap, "{mcl-pause\\null}");
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_stop(char *out, size_t cap) {
    int n = snprintf(out, cap, "{mcl-stop\\null}");
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_seek(char *out, size_t cap, int sec) {
    if (sec < 0) sec = 0;
    int n = snprintf(out, cap, "{mcl-seek\\%d}", sec);
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_vol(char *out, size_t cap, int vol_0_100) {
    if (vol_0_100 < 0) vol_0_100 = 0;
    if (vol_0_100 > 100) vol_0_100 = 100;
    /* Verified from shanling-play (0x559110..0x55912c) & hciplayer (0x42e71c..0x42e72c):
     * payload packs (right << 8) | left. Sending bare vol leaves right channel = 0! */
    int packed = ((vol_0_100 & 0xff) << 8) | (vol_0_100 & 0xff);
    int n = snprintf(out, cap, "{mcl-setvol\\%d}", packed);
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_softvolflag(char *out, size_t cap, bool enable_softvol) {
    int n = snprintf(out, cap, "{mcl-softvolflag\\%d}", enable_softvol ? 1 : 0);
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_outputway(char *out, size_t cap, bool bt_bluealsa) {
    /* Verified from shanling-play & hciplayer: 0 = wired ALSA, 1 = Bluetooth plug:bluealsa. */
    int n = snprintf(out, cap, "{mcl-setoutputway\\%d}", bt_bluealsa ? 1 : 0);
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_replaygain(char *out, size_t cap, int mode_0_2) {
    if (mode_0_2 < 0) mode_0_2 = 0;
    if (mode_0_2 > 2) mode_0_2 = 2;
    int n = snprintf(out, cap, "{mcl-replaygain\\%d}", mode_0_2);
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_dsdmode(char *out, size_t cap, int mode_0_2) {
    if (mode_0_2 < 0) mode_0_2 = 0;
    if (mode_0_2 > 2) mode_0_2 = 2;
    int n = snprintf(out, cap, "{mcl-dsdmode\\%d}", mode_0_2);
    return n > 0 && (size_t)n < cap;
}
static bool rtc_format_set_cmd(char *out, size_t cap, int year, int mon, int day, int hour, int min) {
    if (!out || cap < 32 || year < 2000 || year > 2099 || mon < 1 || mon > 12 ||
        day < 1 || day > 31 || hour < 0 || hour > 23 || min < 0 || min > 59) {
        return false;
    }
    int n = snprintf(out, cap, "date -s \"%04d-%02d-%02d %02d:%02d:00\" && hwclock -w",
                     year, mon, day, hour, min);
    return n > 0 && (size_t)n < cap;
}
static bool usb_format_switch_cmd(m0_usb_mode mode, const char *blkdev, char *out, size_t cap) {
    if (!out || cap < 64) return false;
    const char *dev = (blkdev && blkdev[0]) ? blkdev : "/dev/mmcblk0p1";
    int n = 0;
    if (mode == M0_USB_STORAGE) {
        n = snprintf(out, cap,
                     "killall -9 usbdacbtplay >/dev/null 2>&1; "
                     "rmmod g_audio.ko usbdwc2.ko >/dev/null 2>&1; "
                     "insmod /usr/data/modules/dwc2.ko >/dev/null 2>&1; "
                     "insmod /usr/data/modules/g_mass_storage.ko file=%s removable=1",
                     dev);
    } else if (mode == M0_USB_DAC) {
        n = snprintf(out, cap,
                     "rmmod g_mass_storage.ko usbdwc2.ko >/dev/null 2>&1; "
                     "insmod /usr/data/modules/dwc2.ko >/dev/null 2>&1; "
                     "insmod /usr/data/modules/g_audio.ko >/dev/null 2>&1; "
                     "usbdacbtplay /proc/usbdac-fifo 44100 >/dev/null 2>&1 &");
    } else {
        n = snprintf(out, cap,
                     "killall -9 usbdacbtplay >/dev/null 2>&1; "
                     "rmmod g_mass_storage.ko g_audio.ko dwc2.ko >/dev/null 2>&1; "
                     "insmod /usr/data/modules/usbdwc2.ko >/dev/null 2>&1");
    }
    return n > 0 && (size_t)n < cap;
}
static int m0_tf_scan_music_multi(const char *const *roots, int nroots, m0_tf_library *lib) {
    lib->count = 0;
    for (int i = 0; i < nroots; i++) {
        if (roots[i] && roots[i][0]) scan_dir_rec(roots[i], 0, lib);
    }
    if (lib->count > 1) {
        qsort(lib->paths, (size_t)lib->count, sizeof(lib->paths[0]), cmp_tf_path);
    }
    return lib->count;
}
/* Map UI 5-band EQ (60/230/910/3.6k/14k Hz, -6..+6 dB) to stock hciplayer 10 octave bands
 * (31.25/62.5/125/250/500/1k/2k/4k/8k/16k Hz, verified @ 0x36a450).
 * Mode: 0 = bypass/close eq (bit-perfect), 1 = <=48kHz only, 2 = force on all sample rates. */
static bool hci_fmt_seteq_5band(char *out, size_t cap, int preset, const int bands5[5]) {
    if (!out || cap == 0) return false;
    bool all_zero = true;
    int b[5] = {0, 0, 0, 0, 0};
    if (bands5) {
        for (int i = 0; i < 5; i++) {
            int v = bands5[i];
            if (v < -6) v = -6;
            if (v > 6) v = 6;
            b[i] = v;
            if (v != 0) all_zero = false;
        }
    }
    if (preset == 0 || all_zero) {
        int n = snprintf(out, cap, "{mcl-seteq\\0|0|0|0|0|0|0|0|0|0|0}");
        return n > 0 && (size_t)n < cap;
    }
    float g10[10];
    g10[0] = (float)b[0];
    g10[1] = (float)b[0];
    g10[2] = 0.5f * (float)(b[0] + b[1]);
    g10[3] = (float)b[1];
    g10[4] = 0.5f * (float)(b[1] + b[2]);
    g10[5] = (float)b[2];
    g10[6] = 0.5f * (float)(b[2] + b[3]);
    g10[7] = (float)b[3];
    g10[8] = 0.5f * (float)(b[3] + b[4]);
    g10[9] = (float)b[4];
    int n = snprintf(out, cap,
                     "{mcl-seteq\\%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|%.1f|2}",
                     (double)g10[0], (double)g10[1], (double)g10[2], (double)g10[3], (double)g10[4],
                     (double)g10[5], (double)g10[6], (double)g10[7], (double)g10[8], (double)g10[9]);
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_spectrum(char *out, size_t cap) {
    int n = snprintf(out, cap, "{mcl-getspectrum\\null}");
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_uvmeter(char *out, size_t cap) {
    int n = snprintf(out, cap, "{mcl-getuvmeter\\null}");
    return n > 0 && (size_t)n < cap;
}
static bool hci_fmt_status(char *out, size_t cap) {
    int n = snprintf(out, cap, "{player-status\\request}");
    return n > 0 && (size_t)n < cap;
}

static uint64_t monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
}

static bool read_sysfs_line(const char *path, char *buf, size_t cap) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return false;
    ssize_t n = read(fd, buf, cap - 1);
    close(fd);
    if (n <= 0) return false;
    buf[n] = '\0';
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == ' ')) {
        buf[--n] = '\0';
    }
    return true;
}

static bool write_sysfs_int(const char *path, int val) {
    int fd = open(path, O_WRONLY);
    if (fd < 0) return false;
    char buf[32];
    int len = snprintf(buf, sizeof(buf), "%d\n", val);
    ssize_t n = write(fd, buf, (size_t)len);
    close(fd);
    return n == len;
}

static inline uint16_t argb32_to_rgb565(uint32_t c) {
    uint16_t r = (uint16_t)((c >> 16) & 0xFF);
    uint16_t g = (uint16_t)((c >> 8) & 0xFF);
    uint16_t b = (uint16_t)(c & 0xFF);
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

/* ---- Stock hciplayer IPC SERVER (/tmp/sock_play) ----
 * Verified read-only via MIPS32r2 disassembly of shanling-play & hciplayer:
 *   - UI process (this app) is the SERVER: unlink -> socket(AF_UNIX, SOCK_STREAM, 0)
 *     -> bind("/tmp/sock_play") -> listen(fd, 1) -> accept()
 *   - hciplayer is the CLIENT: connect("/tmp/sock_play")
 *   - Framing: raw ASCII "{cmd\\payload}" with NO newline, NO length prefix, NO NUL.
 *   See HCIPLAYER_IPC.md
 */
typedef struct {
    int listen_fd;
    int client_fd;
    uint32_t stop_ack_seq;
    char rx_buf[1024];
    size_t rx_len;
} hci_ipc_server;

static bool hci_ipc_start_server(hci_ipc_server *srv) {
    srv->listen_fd = -1;
    srv->client_fd = -1;
    srv->rx_len = 0;
#if defined(M0_PLATFORM_DRYRUN)
    return false;
#else
    unlink(M0_HCIPLAYER_SOCK);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return false;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", M0_HCIPLAYER_SOCK);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        listen(fd, 1) != 0) {
        close(fd);
        return false;
    }
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) (void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    srv->listen_fd = fd;
    return true;
#endif
}

static void hci_ipc_poll(hci_ipc_server *srv) {
#if defined(M0_PLATFORM_DRYRUN)
    (void)srv;
#else
    if (srv->listen_fd >= 0 && srv->client_fd < 0) {
        int cfd = accept(srv->listen_fd, NULL, NULL);
        if (cfd >= 0) {
            int fl = fcntl(cfd, F_GETFL, 0);
            if (fl >= 0) (void)fcntl(cfd, F_SETFL, fl | O_NONBLOCK);
            srv->client_fd = cfd;
            srv->rx_len = 0;
            fprintf(stdout, "[IPC] hciplayer connected fd=%d\n", cfd);
        }
    }
    if (srv->client_fd < 0) return;

    for (;;) {
        if (srv->rx_len >= sizeof(srv->rx_buf) - 1) srv->rx_len = 0;
        ssize_t n = recv(srv->client_fd, srv->rx_buf + srv->rx_len,
                         sizeof(srv->rx_buf) - 1 - srv->rx_len, 0);
        if (n > 0) {
            srv->rx_len += (size_t)n;
            srv->rx_buf[srv->rx_len] = '\0';
        } else if (n == 0) {
            close(srv->client_fd);
            srv->client_fd = -1;
            srv->rx_len = 0;
            break;
        } else {
            break; /* EAGAIN / EWOULDBLOCK */
        }
    }

    /* Extract complete "{...}" frames (stream may coalesce multiple replies). */
    char *start = NULL;
    while ((start = strchr(srv->rx_buf, '{')) != NULL) {
        char *end = strchr(start + 1, '}');
        if (!end) break;
        *end = '\0';
        const char *frame = start + 1;
        if (strcmp(frame, "player-stopstatus\\exit") == 0) {
            srv->stop_ack_seq++;
            fprintf(stdout, "[IPC RX] %s (seq=%u)\n", frame, srv->stop_ack_seq);
        } else if (strncmp(frame, "player-status\\error", 19) == 0 ||
                   strncmp(frame, "player-nextstatus\\", 18) == 0) {
            fprintf(stdout, "[IPC RX] %s\n", frame);
        } else if (strncmp(frame, "media-info\\", 11) == 0) {
            static char last_mi[256] = {0};
            if (strcmp(frame, last_mi) != 0) {
                snprintf(last_mi, sizeof(last_mi), "%s", frame);
                fprintf(stdout, "[IPC RX] %s\n", frame);
            }
        }
        (void)m0_ui_apply_ipc_reply(&g_ui, frame);
        size_t consumed = (size_t)((end + 1) - srv->rx_buf);
        memmove(srv->rx_buf, end + 1, srv->rx_len - consumed);
        srv->rx_len -= consumed;
        srv->rx_buf[srv->rx_len] = '\0';
    }
#endif
}

static bool hci_ipc_send_cmd(hci_ipc_server *srv, const char *cmd, bool verbose) {
    if (!srv || srv->client_fd < 0 || !cmd || !cmd[0]) return false;
#if defined(M0_PLATFORM_DRYRUN)
    (void)verbose;
    return false;
#else
    size_t len = strlen(cmd);
    ssize_t sent = send(srv->client_fd, cmd, len, 0);
    if (verbose || sent != (ssize_t)len) {
        fprintf(stdout, "[IPC TX] fd=%d rc=%zd/%zu cmd=%s%s%s\n",
                srv->client_fd, sent, len, cmd,
                sent < 0 ? " err=" : "", sent < 0 ? strerror(errno) : "");
    }
    return sent == (ssize_t)len;
#endif
}

static void hci_ipc_close(hci_ipc_server *srv) {
    if (srv->client_fd >= 0) {
        close(srv->client_fd);
        srv->client_fd = -1;
    }
    if (srv->listen_fd >= 0) {
        close(srv->listen_fd);
        srv->listen_fd = -1;
        unlink(M0_HCIPLAYER_SOCK);
    }
}

static void hciplayer_sync_volume(hci_ipc_server *srv, int vol_0_100) {
    char cmd[64];
    if (hci_fmt_vol(cmd, sizeof(cmd), vol_0_100)) {
        (void)hci_ipc_send_cmd(srv, cmd, true);
    }
}

/* ---- Runtime ALSA mixer probe/init (dlopen libasound.so.2, zero compile-time dep) ---- */
typedef struct {
    void *handle;
    char card[32];
    unsigned int numid;
    long min_val;
    long max_val;
    unsigned int count;
    bool has_playback_vol;
    int (*ctl_open)(void **ctlp, const char *name, int mode);
    int (*ctl_close)(void *ctl);
    size_t (*elem_id_sizeof)(void);
    size_t (*elem_info_sizeof)(void);
    size_t (*elem_value_sizeof)(void);
    void (*elem_id_set_interface)(void *obj, int val);
    void (*elem_id_set_numid)(void *obj, unsigned int val);
    void (*elem_info_set_id)(void *obj, const void *id);
    int (*elem_info)(void *ctl, void *info);
    long (*elem_info_get_min)(const void *info);
    long (*elem_info_get_max)(const void *info);
    unsigned int (*elem_info_get_count)(const void *info);
    void (*elem_value_set_id)(void *obj, const void *id);
    void (*elem_value_set_integer)(void *obj, unsigned int idx, long val);
    int (*elem_write)(void *ctl, void *val);
} m0_alsa_mixer;

static void alsa_mixer_write_pct(m0_alsa_mixer *mx, int pct_0_100) {
#if defined(M0_PLATFORM_DRYRUN)
    (void)mx; (void)pct_0_100;
#else
    if (!mx || !mx->has_playback_vol || !mx->handle || !mx->ctl_open) return;
    if (pct_0_100 < 0) pct_0_100 = 0;
    if (pct_0_100 > 100) pct_0_100 = 100;
    void *ctl = NULL;
    if (mx->ctl_open(&ctl, mx->card, 0) < 0 || !ctl) return;
    size_t id_sz = mx->elem_id_sizeof();
    size_t val_sz = mx->elem_value_sizeof();
    uint8_t *id = (uint8_t *)calloc(1, id_sz);
    uint8_t *val = (uint8_t *)calloc(1, val_sz);
    if (id && val) {
        mx->elem_id_set_interface(id, 2); /* SND_CTL_ELEM_IFACE_MIXER */
        mx->elem_id_set_numid(id, mx->numid);
        mx->elem_value_set_id(val, id);
        long hw_v = mx->min_val + (long)(((double)(mx->max_val - mx->min_val) * pct_0_100) / 100.0 + 0.5);
        for (unsigned int ch = 0; ch < mx->count && ch < 8; ch++) {
            mx->elem_value_set_integer(val, ch, hw_v);
        }
        int rc = mx->elem_write(ctl, val);
        fprintf(stdout, "[ALSA] set \"%s\" numid=%u pct=%d%% raw=%ld (range %ld..%ld) rc=%d\n",
                mx->card, mx->numid, pct_0_100, hw_v, mx->min_val, mx->max_val, rc);
    }
    free(id);
    free(val);
    mx->ctl_close(ctl);
#endif
}

static bool alsa_mixer_init(m0_alsa_mixer *mx, int init_pct) {
    memset(mx, 0, sizeof(*mx));
#if defined(M0_PLATFORM_DRYRUN)
    (void)init_pct;
    return false;
#else
    mx->handle = dlopen("libasound.so.2", RTLD_LAZY);
    if (!mx->handle) {
        fprintf(stdout, "[ALSA] dlopen libasound.so.2 unavailable: %s (wired ES9219C uses HW DAC vol)\n", dlerror());
        return false;
    }
    int (*elem_list)(void *, void *) = dlsym(mx->handle, "snd_ctl_elem_list");
    int (*elem_list_alloc)(void *, unsigned int) = dlsym(mx->handle, "snd_ctl_elem_list_alloc_space");
    void (*elem_list_free)(void *) = dlsym(mx->handle, "snd_ctl_elem_list_free_space");
    size_t (*elem_list_sz)(void) = dlsym(mx->handle, "snd_ctl_elem_list_sizeof");
    unsigned int (*elem_list_cnt)(const void *) = dlsym(mx->handle, "snd_ctl_elem_list_get_count");
    unsigned int (*elem_list_used)(const void *) = dlsym(mx->handle, "snd_ctl_elem_list_get_used");
    void (*elem_list_get_id)(const void *, unsigned int, void *) = dlsym(mx->handle, "snd_ctl_elem_list_get_id");
    const char *(*elem_id_name)(const void *) = dlsym(mx->handle, "snd_ctl_elem_id_get_name");
    unsigned int (*elem_id_numid)(const void *) = dlsym(mx->handle, "snd_ctl_elem_id_get_numid");
    int (*elem_info_type)(const void *) = dlsym(mx->handle, "snd_ctl_elem_info_get_type");

    mx->ctl_open = dlsym(mx->handle, "snd_ctl_open");
    mx->ctl_close = dlsym(mx->handle, "snd_ctl_close");
    mx->elem_id_sizeof = dlsym(mx->handle, "snd_ctl_elem_id_sizeof");
    mx->elem_info_sizeof = dlsym(mx->handle, "snd_ctl_elem_info_sizeof");
    mx->elem_value_sizeof = dlsym(mx->handle, "snd_ctl_elem_value_sizeof");
    mx->elem_id_set_interface = dlsym(mx->handle, "snd_ctl_elem_id_set_interface");
    mx->elem_id_set_numid = dlsym(mx->handle, "snd_ctl_elem_id_set_numid");
    mx->elem_info_set_id = dlsym(mx->handle, "snd_ctl_elem_info_set_id");
    mx->elem_info = dlsym(mx->handle, "snd_ctl_elem_info");
    mx->elem_info_get_min = dlsym(mx->handle, "snd_ctl_elem_info_get_min");
    mx->elem_info_get_max = dlsym(mx->handle, "snd_ctl_elem_info_get_max");
    mx->elem_info_get_count = dlsym(mx->handle, "snd_ctl_elem_info_get_count");
    mx->elem_value_set_id = dlsym(mx->handle, "snd_ctl_elem_value_set_id");
    mx->elem_value_set_integer = dlsym(mx->handle, "snd_ctl_elem_value_set_integer");
    mx->elem_write = dlsym(mx->handle, "snd_ctl_elem_write");

    if (!mx->ctl_open || !mx->ctl_close || !elem_list || !elem_list_alloc ||
        !elem_list_free || !elem_list_sz || !elem_list_cnt || !elem_list_used ||
        !elem_list_get_id || !elem_id_name || !elem_id_numid || !mx->elem_id_sizeof ||
        !mx->elem_info_sizeof || !mx->elem_value_sizeof || !mx->elem_info_set_id ||
        !mx->elem_info || !mx->elem_info_get_min || !mx->elem_info_get_max ||
        !mx->elem_info_get_count || !mx->elem_value_set_id || !mx->elem_value_set_integer ||
        !mx->elem_write || !mx->elem_id_set_interface || !mx->elem_id_set_numid) {
        fprintf(stdout, "[ALSA] missing snd_ctl symbols in libasound.so.2 (wired ES9219C uses HW DAC vol)\n");
        return false;
    }

    static const char *cards[3] = {"default", "hw:0", "hw:1"};
    for (int ci = 0; ci < 3; ci++) {
        void *ctl = NULL;
        int orc = mx->ctl_open(&ctl, cards[ci], 0);
        if (orc < 0 || !ctl) {
            fprintf(stdout, "[ALSA] snd_ctl_open(\"%s\") rc=%d\n", cards[ci], orc);
            continue;
        }
        uint8_t *list = (uint8_t *)calloc(1, elem_list_sz());
        uint8_t *id = (uint8_t *)calloc(1, mx->elem_id_sizeof());
        uint8_t *info = (uint8_t *)calloc(1, mx->elem_info_sizeof());
        if (list && id && info && elem_list(ctl, list) == 0) {
            unsigned int total = elem_list_cnt(list);
            fprintf(stdout, "[ALSA] card \"%s\" elems=%u\n", cards[ci], total);
            if (total > 0 && elem_list_alloc(list, total) == 0 && elem_list(ctl, list) == 0) {
                unsigned int used = elem_list_used(list);
                for (unsigned int i = 0; i < used; i++) {
                    elem_list_get_id(list, i, id);
                    const char *ename = elem_id_name(id);
                    unsigned int numid = elem_id_numid(id);
                    mx->elem_info_set_id(info, id);
                    if (mx->elem_info(ctl, info) == 0) {
                        int etype = elem_info_type ? elem_info_type(info) : -1;
                        long emin = mx->elem_info_get_min(info);
                        long emax = mx->elem_info_get_max(info);
                        unsigned int ecnt = mx->elem_info_get_count(info);
                        fprintf(stdout, "[ALSA]   numid=%u \"%s\" type=%d range=%ld..%ld count=%u\n",
                                numid, ename ? ename : "", etype, emin, emax, ecnt);
                        if (ename && strcmp(ename, "Playback Volume") == 0 && !mx->has_playback_vol) {
                            snprintf(mx->card, sizeof(mx->card), "%s", cards[ci]);
                            mx->numid = numid;
                            mx->min_val = emin;
                            mx->max_val = emax;
                            mx->count = ecnt > 0 ? ecnt : 1;
                            mx->has_playback_vol = true;
                        }
                    }
                }
                elem_list_free(list);
            }
        }
        free(list);
        free(id);
        free(info);
        mx->ctl_close(ctl);
        if (mx->has_playback_vol) break;
    }
    if (mx->has_playback_vol) {
        alsa_mixer_write_pct(mx, init_pct);
        return true;
    }
    fprintf(stdout, "[ALSA] \"Playback Volume\" not found (wired ES9219C uses HW DAC vol; softvolflag only affects USB)\n");
    return false;
#endif
}

typedef struct {
    int last_client_fd;
    int last_track;
    bool last_playing;
    int last_vol;
    int last_balance;
    int last_dac_filter;
    int last_high_gain;
    bool eq_sent;
    int last_eq_preset;
    int last_eq_bands[5];
    bool last_gapless;
    int last_play_mode;
    bool gapless_sent;
    bool has_hw_mixer;
    bool softvol_sent;
    bool outputway_sent;
    bool waiting_stop_ack;
    bool needs_load; /* true when track changed while paused — defer set-songurl until Play (hciplayer auto-plays on set-songurl!) */
    int pending_track;
    uint32_t stop_ack_seen;
    uint64_t stop_wait_start_ms;
    float last_pos;
    uint64_t last_meter_ms;
    uint64_t last_status_ms;
} hci_sync_state;

/* Boot volume policy (0=remember last, 1=fixed 30%, 2=fixed 50%), always clamped to vol_limit. */
static int m0_apply_boot_vol_policy(bool loaded_state, int saved_vol, int vol_limit, int boot_vol_mode) {
    int cap = (vol_limit >= 10 && vol_limit <= 100) ? vol_limit : 100;
    int v = 50;
    if (boot_vol_mode == 1) {
        v = 30;
    } else if (boot_vol_mode == 2) {
        v = 50;
    } else if (loaded_state && saved_vol > 0 && saved_vol <= 100) {
        v = saved_vol;
    }
    if (v < 1) v = 1;
    if (v > cap) v = cap;
    return v;
}

static void m0_apply_boot_resume_policy(m0_ui *ui, int tf_cnt, bool loaded_state) {
    if (!ui) return;
    if (tf_cnt <= 0) {
        ui->playing = false;
        return;
    }
    if (loaded_state && !ui->resume_playback) {
        ui->playing = false;
        ui->track_pos_sec = 0.0f;
    } else {
        ui->playing = true;
    }
}

/* ---- TF card .m3u / .m3u8 playlist import & export (UTF-8, atomic tmp+rename) ---- */
static void m3u_sanitize_name(const char *name, char *out, size_t cap) {
    size_t j = 0;
    for (size_t i = 0; name && name[i] && j + 1 < cap; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|') {
            out[j++] = '_';
        } else {
            out[j++] = (char)c;
        }
    }
    if (j == 0 && cap >= 9) {
        memcpy(out, "playlist", 8);
        j = 8;
    }
    out[j] = '\0';
}

static bool m0_m3u_export_playlist(const char *dir, const char *name,
                                   const bool *tracks, const char *const *paths,
                                   int track_count) {
    if (!dir || !dir[0] || !name || !name[0] || !tracks || !paths || track_count <= 0) return false;
    (void)mkdir(dir, 0755);
    char safe[96];
    m3u_sanitize_name(name, safe, sizeof(safe));
    char dst[384], tmp[392];
    int dn = snprintf(dst, sizeof(dst), "%s/%s.m3u", dir, safe);
    int tn = snprintf(tmp, sizeof(tmp), "%s.tmp", dst);
    if (dn <= 0 || dn >= (int)sizeof(dst) || tn <= 0 || tn >= (int)sizeof(tmp)) return false;
    FILE *fp = fopen(tmp, "wb");
    if (!fp) return false;
    bool ok = (fprintf(fp, "#EXTM3U\n") > 0);
    for (int i = 0; i < track_count && ok; i++) {
        if (tracks[i] && paths[i] && paths[i][0]) {
            if (fprintf(fp, "%s\n", paths[i]) < 0) ok = false;
        }
    }
    if (fflush(fp) != 0) ok = false;
    if (fclose(fp) != 0) ok = false;
    if (!ok) {
        remove(tmp);
        return false;
    }
    return rename(tmp, dst) == 0;
}

static int m3u_find_track(const char *line, const char *tf_root,
                          const char *const *lib_paths, int lib_count) {
    if (!line || !line[0] || !lib_paths || lib_count <= 0) return -1;
    char full[M0_TF_PATH_CAP];
    const char *rel = line;
    if (rel[0] == '.' && rel[1] == '/') rel += 2;
    for (int i = 0; i < lib_count; i++) {
        if (lib_paths[i] && strcmp(lib_paths[i], line) == 0) return i;
    }
    if (tf_root && tf_root[0] && line[0] != '/') {
        int n = snprintf(full, sizeof(full), "%s/%s", tf_root, rel);
        if (n > 0 && n < (int)sizeof(full)) {
            for (int i = 0; i < lib_count; i++) {
                if (lib_paths[i] && strcmp(lib_paths[i], full) == 0) return i;
            }
        }
    }
    size_t rlen = strlen(rel);
    if (rlen > 0) {
        for (int i = 0; i < lib_count; i++) {
            if (!lib_paths[i]) continue;
            size_t plen = strlen(lib_paths[i]);
            if (plen > rlen && lib_paths[i][plen - rlen - 1] == '/' &&
                strcmp(lib_paths[i] + (plen - rlen), rel) == 0) {
                return i;
            }
        }
    }
    return -1;
}

static int m0_m3u_import_dir(const char *dir, const char *tf_root,
                             const char *const *lib_paths, int lib_count,
                             m0_playlist *playlists, int max_playlists) {
    if (!dir || !dir[0] || !playlists || max_playlists <= 0) return 0;
    DIR *dp = opendir(dir);
    if (!dp) return 0;
    int imported = 0;
    struct dirent *de;
    while ((de = readdir(dp)) != NULL) {
        const char *nm = de->d_name;
        if (!nm || nm[0] == '.') continue;
        size_t nlen = strlen(nm);
        bool is_m3u = (nlen > 4 && strcasecmp(nm + nlen - 4, ".m3u") == 0);
        bool is_m3u8 = (nlen > 5 && strcasecmp(nm + nlen - 5, ".m3u8") == 0);
        if (!is_m3u && !is_m3u8) continue;

        char stem[32];
        size_t slen = is_m3u8 ? (nlen - 5) : (nlen - 4);
        if (slen >= sizeof(stem)) slen = sizeof(stem) - 1;
        while (slen > 0 && ((unsigned char)nm[slen] & 0xC0u) == 0x80u) slen--;
        memcpy(stem, nm, slen);
        stem[slen] = '\0';

        int slot = -1;
        bool exists = false;
        for (int i = 0; i < max_playlists; i++) {
            if (playlists[i].active && strcmp(playlists[i].name, stem) == 0) {
                exists = true;
                break;
            }
            if (!playlists[i].active && slot < 0) slot = i;
        }
        if (exists || slot < 0) continue;

        char fpath[384];
        int fn = snprintf(fpath, sizeof(fpath), "%s/%s", dir, nm);
        if (fn <= 0 || fn >= (int)sizeof(fpath)) continue;
        FILE *fp = fopen(fpath, "rb");
        if (!fp) continue;
        m0_playlist tmp_pl;
        memset(&tmp_pl, 0, sizeof(tmp_pl));
        int matched = 0;
        char line[512];
        while (fgets(line, sizeof(line), fp) != NULL) {
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r' || line[l - 1] == ' ')) {
                line[--l] = '\0';
            }
            char *p = line;
            if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) {
                p += 3;
            }
            if (!p[0] || p[0] == '#') continue;
            int tid = m3u_find_track(p, tf_root, lib_paths, lib_count);
            if (tid >= 0 && tid < M0_REAL_MAX_TRACKS) {
                tmp_pl.tracks[tid] = true;
                matched++;
            }
        }
        fclose(fp);
        if (matched > 0) {
            tmp_pl.active = true;
            snprintf(tmp_pl.name, sizeof(tmp_pl.name), "%s", stem);
            playlists[slot] = tmp_pl;
            imported++;
        }
    }
    closedir(dp);
    return imported;
}

static void m0_m3u_export_all(const char *dir, const m0_ui *ui,
                              const char *const *paths, int track_count) {
    if (!dir || !ui || !paths || track_count <= 0) return;
    bool any_active = false;
    for (int i = 0; i < M0_MAX_PLAYLISTS; i++) {
        if (ui->playlists[i].active) { any_active = true; break; }
    }
    if (!any_active) return;
    for (int i = 0; i < M0_MAX_PLAYLISTS; i++) {
        if (ui->playlists[i].active) {
            (void)m0_m3u_export_playlist(dir, ui->playlists[i].name,
                                         ui->playlists[i].tracks, paths, track_count);
        }
    }
}

/* ---- Pure C UTF-8 validator + offline GBK -> UTF-8 converter (zero iconv/gconv dep) ---- */
#define M0_READER_MAX_FILE_BYTES (512u * 1024u)

static bool m0_is_valid_utf8(const uint8_t *buf, size_t len) {
    size_t i = 0;
    while (i < len) {
        uint8_t c = buf[i];
        if (c < 0x80u) {
            i++;
        } else if ((c & 0xE0u) == 0xC0u) {
            if (i + 1 >= len || (buf[i + 1] & 0xC0u) != 0x80u || c < 0xC2u) return false;
            i += 2;
        } else if ((c & 0xF0u) == 0xE0u) {
            if (i + 2 >= len || (buf[i + 1] & 0xC0u) != 0x80u || (buf[i + 2] & 0xC0u) != 0x80u) return false;
            i += 3;
        } else if ((c & 0xF8u) == 0xF0u) {
            if (i + 3 >= len || c > 0xF4u || (buf[i + 1] & 0xC0u) != 0x80u ||
                (buf[i + 2] & 0xC0u) != 0x80u || (buf[i + 3] & 0xC0u) != 0x80u) return false;
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

static size_t m0_encode_utf8(uint32_t cp, char *dst) {
    if (cp < 0x80u) {
        dst[0] = (char)cp;
        return 1;
    } else if (cp < 0x800u) {
        dst[0] = (char)(0xC0u | (cp >> 6));
        dst[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    } else if (cp <= 0xFFFFu) {
        dst[0] = (char)(0xE0u | (cp >> 12));
        dst[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        dst[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3;
    }
    dst[0] = '?';
    return 1;
}

static char *m0_decode_txt_to_utf8(const uint8_t *raw, size_t len, bool *was_gbk) {
    if (was_gbk) *was_gbk = false;
    if (!raw) return NULL;
    if (len >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF) {
        raw += 3;
        len -= 3;
    }
    if (m0_is_valid_utf8(raw, len)) {
        char *out = (char *)malloc(len + 1);
        if (!out) return NULL;
        size_t j = 0;
        for (size_t i = 0; i < len; i++) {
            if (raw[i] == '\r') continue;
            out[j++] = (char)(raw[i] == '\0' ? ' ' : raw[i]);
        }
        out[j] = '\0';
        return out;
    }
    if (was_gbk) *was_gbk = true;
    char *out = (char *)malloc(len * 2 + 4);
    if (!out) return NULL;
    size_t j = 0;
    for (size_t i = 0; i < len; ) {
        uint8_t b1 = raw[i];
        if (b1 == '\r') { i++; continue; }
        if (b1 < 0x80u) {
            out[j++] = (char)(b1 == '\0' ? ' ' : b1);
            i++;
        } else if (b1 >= 0x81u && b1 <= 0xFEu && i + 1 < len) {
            uint8_t b2 = raw[i + 1];
            if (b2 >= 0x40u && b2 <= 0xFEu && b2 != 0x7Fu) {
                size_t idx = (size_t)(b1 - 0x81u) * 190u + (size_t)(b2 - 0x40u - (b2 > 0x7Fu ? 1u : 0u));
                uint32_t cp = g_m0_gbk_to_u16[idx];
                j += m0_encode_utf8(cp, out + j);
                i += 2;
            } else {
                out[j++] = '?';
                i++;
            }
        } else {
            out[j++] = '?';
            i++;
        }
    }
    out[j] = '\0';
    return out;
}

typedef struct {
    int count;
    char paths[M0_READER_MAX_BOOKS][M0_TF_PATH_CAP];
    char titles[M0_READER_MAX_BOOKS][64];
    char tags[M0_READER_MAX_BOOKS][24];
    m0_reader_book_meta metas[M0_READER_MAX_BOOKS];
    int loaded_idx;
    char *loaded_utf8;
} m0_tf_books;

static void m0_books_free(m0_tf_books *bk) {
    if (!bk) return;
    free(bk->loaded_utf8);
    bk->loaded_utf8 = NULL;
    bk->loaded_idx = -1;
}

static bool m0_books_load_cb(void *ctx, int book_idx, const char **out_utf8_text) {
    m0_tf_books *bk = (m0_tf_books *)ctx;
    if (!bk || book_idx < 0 || book_idx >= bk->count || !out_utf8_text) return false;
    if (bk->loaded_idx == book_idx && bk->loaded_utf8) {
        *out_utf8_text = bk->loaded_utf8;
        return true;
    }
    FILE *fp = fopen(bk->paths[book_idx], "rb");
    if (!fp) return false;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 0) { fclose(fp); return false; }
    size_t read_sz = (size_t)sz;
    if (read_sz > M0_READER_MAX_FILE_BYTES) read_sz = M0_READER_MAX_FILE_BYTES;
    uint8_t *raw = (uint8_t *)malloc(read_sz);
    if (!raw) { fclose(fp); return false; }
    size_t got = fread(raw, 1, read_sz, fp);
    fclose(fp);
    bool was_gbk = false;
    char *utf8 = m0_decode_txt_to_utf8(raw, got, &was_gbk);
    free(raw);
    if (!utf8) return false;
    free(bk->loaded_utf8);
    bk->loaded_utf8 = utf8;
    bk->loaded_idx = book_idx;
    snprintf(bk->tags[book_idx], sizeof(bk->tags[book_idx]), "%s·%luK",
             was_gbk ? "GBK" : "UTF8", (unsigned long)((got + 512u) / 1024u > 0 ? (got + 512u) / 1024u : 1u));
    *out_utf8_text = bk->loaded_utf8;
    return true;
}

static void m0_books_scan_one_dir(const char *dir, m0_tf_books *bk) {
    DIR *dp = opendir(dir);
    if (!dp) return;
    struct dirent *de;
    while ((de = readdir(dp)) != NULL && bk->count < M0_READER_MAX_BOOKS) {
        const char *nm = de->d_name;
        if (!nm || nm[0] == '.') continue;
        size_t nlen = strlen(nm);
        if (nlen <= 4 || strcasecmp(nm + nlen - 4, ".txt") != 0) continue;
        char full[M0_TF_PATH_CAP];
        int n = snprintf(full, sizeof(full), "%s/%s", dir, nm);
        if (n <= 0 || n >= (int)sizeof(full)) continue;
        struct stat st;
        if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        bool dup = false;
        for (int i = 0; i < bk->count; i++) {
            if (strcmp(bk->paths[i], full) == 0) { dup = true; break; }
        }
        if (dup) continue;
        int idx = bk->count++;
        snprintf(bk->paths[idx], sizeof(bk->paths[idx]), "%s", full);
        size_t slen = nlen - 4;
        if (slen >= sizeof(bk->titles[idx])) slen = sizeof(bk->titles[idx]) - 1;
        while (slen > 0 && ((unsigned char)nm[slen] & 0xC0u) == 0x80u) slen--;
        memcpy(bk->titles[idx], nm, slen);
        bk->titles[idx][slen] = '\0';
        snprintf(bk->tags[idx], sizeof(bk->tags[idx]), "TXT·%luK",
                 (unsigned long)((st.st_size + 512) / 1024 > 0 ? (st.st_size + 512) / 1024 : 1));
        bk->metas[idx].title = bk->titles[idx];
        bk->metas[idx].tag = bk->tags[idx];
    }
    closedir(dp);
}

static int m0_books_scan(const char *tf_root, m0_tf_books *bk) {
    memset(bk, 0, sizeof(*bk));
    bk->loaded_idx = -1;
    if (!tf_root || !tf_root[0]) return 0;
    char sub[M0_TF_PATH_CAP];
    snprintf(sub, sizeof(sub), "%s/Books", tf_root);
    m0_books_scan_one_dir(sub, bk);
    snprintf(sub, sizeof(sub), "%s/TXT", tf_root);
    m0_books_scan_one_dir(sub, bk);
    m0_books_scan_one_dir(tf_root, bk);
    return bk->count;
}

/* Compute ES9219C packed (left << 8) | right hardware attenuation without ever boosting above vol.
 * Each balance step (-6..+6) attenuates the opposite channel by 2 steps (~1 dB on 0.5 dB table). */
static unsigned int m0_dac_pack_lr_vol(int vol_0_100, int balance_m6_p6) {
    if (vol_0_100 < 0) vol_0_100 = 0;
    if (vol_0_100 > 100) vol_0_100 = 100;
    if (balance_m6_p6 < -6) balance_m6_p6 = -6;
    if (balance_m6_p6 > 6) balance_m6_p6 = 6;
    int left = vol_0_100;
    int right = vol_0_100;
    if (balance_m6_p6 < 0) {
        right = vol_0_100 + balance_m6_p6 * 2;
        if (right < 0) right = 0;
    } else if (balance_m6_p6 > 0) {
        left = vol_0_100 - balance_m6_p6 * 2;
        if (left < 0) left = 0;
    }
    return ((unsigned int)left << 8) | (unsigned int)right;
}

/* Deduplicate KEY_POWER(116) across axp2101-pek (event1) and gpio-keys (event2) using
 * kernel event timestamps (ev.time) so a stalled frame NEVER causes one press to
 * unlock on dev=1 and immediately re-lock on dev=2. */
typedef struct {
    bool held[M0_MAX_EVENT_FDS];
    uint64_t last_fire_ms;
} m0_pwr_dedupe_state;

static bool m0_pwr_dedupe_step(m0_pwr_dedupe_state *st, int dev_num, int value, uint64_t ev_ms) {
    if (!st || dev_num < 0 || dev_num >= M0_MAX_EVENT_FDS) return false;
    if (value == 2) return false; /* ignore autorepeat */
    if (value == 0) {
        st->held[dev_num] = false;
        return false;
    }
    if (value == 1) {
        bool any_held = false;
        for (int i = 0; i < M0_MAX_EVENT_FDS; i++) {
            if (st->held[i]) { any_held = true; break; }
        }
        st->held[dev_num] = true;
        if (!any_held && (st->last_fire_ms == 0 || ev_ms >= st->last_fire_ms + 100ULL || ev_ms < st->last_fire_ms)) {
            st->last_fire_ms = ev_ms;
            return true;
        }
    }
    return false;
}

static bool m0_gbk_decode_hook(const uint8_t *src, size_t src_len, char *dst, size_t dst_cap) {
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
                j += m0_encode_utf8(g_m0_gbk_to_u16[idx], dst + j);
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

/* ---- Real Track Tag Metadata Store + Artist/Album Catalog (lives outside m0_ui!) ---- */
typedef struct {
    char magic[4]; /* "M0MT" */
    uint32_t version;
    uint32_t track_count;
    uint32_t paths_hash;
    uint32_t artist_count;
    uint32_t album_count;
} m0_meta_cache_hdr;

typedef struct {
    char titles[M0_TF_MAX_TRACKS][96];
    uint16_t path_index[M0_TF_MAX_TRACKS]; /* sorted track i -> lib->paths[path_index[i]] */
    char artist_names[M0_REAL_MAX_GROUPS][64];
    char album_names[M0_REAL_MAX_GROUPS][64];
    m0_real_catalog cat;
} m0_tf_meta_store;

static void meta_fallback_from_path(const char *path, char *artist, size_t acap, char *title, size_t tcap) {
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

static uint32_t meta_paths_hash(const m0_tf_library *lib) {
    uint32_t h = 2166136261u;
    if (!lib) return h;
    for (int i = 0; i < lib->count; i++) {
        h = tf_fnv1a_update(h, lib->paths[i], strlen(lib->paths[i]));
        h = tf_fnv1a_update(h, "\n", 1);
    }
    return h;
}

#define M0_GROUP_HT_SIZE 8192u /* power-of-2 >= 2 * M0_REAL_MAX_GROUPS */

typedef struct {
    int16_t slots[M0_GROUP_HT_SIZE]; /* -1 = empty, else index into names[] */
} m0_group_ht;

static uint16_t meta_intern_group_ht(char names[M0_REAL_MAX_GROUPS][64], int *count,
                                     m0_group_ht *ht, const char *val) {
    if (!val || !val[0]) return 0xFFFFu;
    uint32_t h = tf_fnv1a_update(2166136261u, val, strlen(val));
    uint32_t mask = M0_GROUP_HT_SIZE - 1u;
    uint32_t pos = h & mask;
    for (uint32_t probe = 0; probe < M0_GROUP_HT_SIZE; probe++) {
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

static void meta_finalize_catalog(m0_tf_meta_store *st) {
    m0_real_catalog *c = &st->cat;
    for (int i = 0; i < c->artist_count; i++) {
        c->artist_names[i] = st->artist_names[i];
        c->artist_track_cnt[i] = 0;
        c->artist_album_cnt[i] = 0;
        c->artist_rep_track[i] = 0xFFFFu;
    }
    for (int i = 0; i < c->album_count; i++) {
        c->album_names[i] = st->album_names[i];
        c->album_track_cnt[i] = 0;
        c->album_artist[i] = 0xFFFFu;
        c->album_rep_track[i] = 0xFFFFu;
    }
    for (int i = 0; i < c->track_count; i++) {
        c->track_titles[i] = st->titles[i];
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
}

static bool m0_meta_save_cache(const char *path, const m0_tf_library *lib, const m0_tf_meta_store *st) {
    if (!path || !lib || !st) return false;
    m0_meta_cache_hdr hdr;
    memset(&hdr, 0, sizeof(hdr));
    memcpy(hdr.magic, "M0MT", 4);
    hdr.version = 4u;
    hdr.track_count = (uint32_t)lib->count;
    hdr.paths_hash = meta_paths_hash(lib);
    hdr.artist_count = (uint32_t)st->cat.artist_count;
    hdr.album_count = (uint32_t)st->cat.album_count;
    char tmp[320];
    int tn = snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (tn <= 0 || tn >= (int)sizeof(tmp)) return false;
    FILE *fp = fopen(tmp, "wb");
    if (!fp) return false;
    bool ok = (fwrite(&hdr, 1, sizeof(hdr), fp) == sizeof(hdr)) &&
              (fwrite(st->titles, sizeof(st->titles[0]), hdr.track_count, fp) == hdr.track_count) &&
              (fwrite(st->path_index, sizeof(uint16_t), hdr.track_count, fp) == hdr.track_count) &&
              (fwrite(st->cat.track_artist, sizeof(uint16_t), hdr.track_count, fp) == hdr.track_count) &&
              (fwrite(st->cat.track_album, sizeof(uint16_t), hdr.track_count, fp) == hdr.track_count) &&
              (fwrite(st->artist_names, sizeof(st->artist_names[0]), hdr.artist_count, fp) == hdr.artist_count) &&
              (fwrite(st->album_names, sizeof(st->album_names[0]), hdr.album_count, fp) == hdr.album_count) &&
              (fflush(fp) == 0);
    if (fclose(fp) != 0) ok = false;
    if (!ok) { remove(tmp); return false; }
    return rename(tmp, path) == 0;
}

static bool m0_meta_load_cache(const char *path, const m0_tf_library *lib, m0_tf_meta_store *st) {
    if (!path || !lib || !st || lib->count <= 0) return false;
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    m0_meta_cache_hdr hdr;
    if (fread(&hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) { fclose(fp); return false; }
    if (memcmp(hdr.magic, "M0MT", 4) != 0 || hdr.version != 4u ||
        hdr.track_count != (uint32_t)lib->count ||
        hdr.paths_hash != meta_paths_hash(lib) ||
        hdr.artist_count > M0_REAL_MAX_GROUPS || hdr.album_count > M0_REAL_MAX_GROUPS) {
        fclose(fp);
        return false;
    }
    memset(st, 0, sizeof(*st));
    st->cat.track_count = (int)hdr.track_count;
    st->cat.artist_count = (int)hdr.artist_count;
    st->cat.album_count = (int)hdr.album_count;
    bool ok = (fread(st->titles, sizeof(st->titles[0]), hdr.track_count, fp) == hdr.track_count) &&
              (fread(st->path_index, sizeof(uint16_t), hdr.track_count, fp) == hdr.track_count) &&
              (fread(st->cat.track_artist, sizeof(uint16_t), hdr.track_count, fp) == hdr.track_count) &&
              (fread(st->cat.track_album, sizeof(uint16_t), hdr.track_count, fp) == hdr.track_count) &&
              (fread(st->artist_names, sizeof(st->artist_names[0]), hdr.artist_count, fp) == hdr.artist_count) &&
              (fread(st->album_names, sizeof(st->album_names[0]), hdr.album_count, fp) == hdr.album_count);
    fclose(fp);
    if (!ok) return false;
    for (int i = 0; i < st->cat.track_count; i++) {
        st->titles[i][95] = '\0';
        if (st->path_index[i] >= (uint16_t)lib->count) return false;
    }
    for (int i = 0; i < st->cat.artist_count; i++) st->artist_names[i][63] = '\0';
    for (int i = 0; i < st->cat.album_count; i++) st->album_names[i][63] = '\0';
    meta_finalize_catalog(st);
    return true;
}

typedef void (*m0_meta_progress_fn)(void *ctx, int done, int total);

static const m0_tf_library *g_sort_lib_ctx = NULL;
static const m0_tf_meta_store *g_sort_meta_ctx = NULL;
static char (*g_sort_grp_names_ctx)[64] = NULL;

static int meta_cmp_group_idx(const void *a, const void *b) {
    uint16_t ia = *(const uint16_t *)a;
    uint16_t ib = *(const uint16_t *)b;
    return m0_sort_alpha_cmp(g_sort_grp_names_ctx[ia], g_sort_grp_names_ctx[ib]);
}

static int meta_cmp_track_idx(const void *a, const void *b) {
    uint16_t ia = *(const uint16_t *)a;
    uint16_t ib = *(const uint16_t *)b;
    int c = m0_sort_alpha_cmp(g_sort_meta_ctx->titles[ia], g_sort_meta_ctx->titles[ib]);
    if (c != 0) return c;
    uint16_t aa = g_sort_meta_ctx->cat.track_artist[ia];
    uint16_t ab = g_sort_meta_ctx->cat.track_artist[ib];
    const char *na = (aa < (uint16_t)g_sort_meta_ctx->cat.artist_count) ? g_sort_meta_ctx->artist_names[aa] : "";
    const char *nb = (ab < (uint16_t)g_sort_meta_ctx->cat.artist_count) ? g_sort_meta_ctx->artist_names[ab] : "";
    c = m0_sort_alpha_cmp(na, nb);
    if (c != 0) return c;
    return strcmp(g_sort_lib_ctx->paths[ia], g_sort_lib_ctx->paths[ib]);
}

static void meta_sort_groups_alpha(char names[M0_REAL_MAX_GROUPS][64], int gcount,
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
    g_sort_grp_names_ctx = names;
    qsort(order, (size_t)gcount, sizeof(uint16_t), meta_cmp_group_idx);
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

static void meta_sort_tracks_alpha(const m0_tf_library *lib, m0_tf_meta_store *st) {
    int n = st->cat.track_count;
    for (int i = 0; i < n; i++) st->path_index[i] = (uint16_t)i;
    if (n <= 1) return;
    uint16_t *order = (uint16_t *)malloc(sizeof(uint16_t) * (size_t)n);
    char (*tmp_t)[96] = (char (*)[96])malloc(sizeof(*tmp_t) * (size_t)n);
    uint16_t *tmp_a = (uint16_t *)malloc(sizeof(uint16_t) * (size_t)n);
    uint16_t *tmp_al = (uint16_t *)malloc(sizeof(uint16_t) * (size_t)n);
    if (!order || !tmp_t || !tmp_a || !tmp_al) {
        free(order); free(tmp_t); free(tmp_a); free(tmp_al);
        return;
    }
    for (int i = 0; i < n; i++) order[i] = (uint16_t)i;
    g_sort_lib_ctx = lib;
    g_sort_meta_ctx = st;
    qsort(order, (size_t)n, sizeof(uint16_t), meta_cmp_track_idx);
    for (int ni = 0; ni < n; ni++) {
        uint16_t oi = order[ni];
        memcpy(tmp_t[ni], st->titles[oi], 96);
        tmp_a[ni] = st->cat.track_artist[oi];
        tmp_al[ni] = st->cat.track_album[oi];
        st->path_index[ni] = oi;
    }
    memcpy(st->titles, tmp_t, sizeof(*tmp_t) * (size_t)n);
    memcpy(st->cat.track_artist, tmp_a, sizeof(uint16_t) * (size_t)n);
    memcpy(st->cat.track_album, tmp_al, sizeof(uint16_t) * (size_t)n);
    free(order); free(tmp_t); free(tmp_a); free(tmp_al);
}

static void m0_meta_scan_library(const m0_tf_library *lib, m0_tf_meta_store *st,
                                 m0_meta_progress_fn prog_cb, void *prog_ctx) {
    memset(st, 0, sizeof(*st));
    if (!lib || lib->count <= 0) return;
    m0_group_ht *artist_ht = (m0_group_ht *)malloc(sizeof(m0_group_ht));
    m0_group_ht *album_ht = (m0_group_ht *)malloc(sizeof(m0_group_ht));
    if (artist_ht) memset(artist_ht->slots, 0xFF, sizeof(artist_ht->slots));
    if (album_ht) memset(album_ht->slots, 0xFF, sizeof(album_ht->slots));
    st->cat.track_count = lib->count;
    char tbuf[96], abuf[64], albuf[64];
    char fb_a[64], fb_t[96];
    for (int i = 0; i < lib->count; i++) {
        (void)m0_tag_read_meta(lib->paths[i], tbuf, sizeof(tbuf), abuf, sizeof(abuf), albuf, sizeof(albuf));
        if (!tbuf[0] || !abuf[0]) {
            meta_fallback_from_path(lib->paths[i], fb_a, sizeof(fb_a), fb_t, sizeof(fb_t));
            if (!tbuf[0]) snprintf(tbuf, sizeof(tbuf), "%s", fb_t);
            if (!abuf[0]) snprintf(abuf, sizeof(abuf), "%s", fb_a);
        }
        snprintf(st->titles[i], sizeof(st->titles[i]), "%s", tbuf);
        st->cat.track_artist[i] = artist_ht
                                      ? meta_intern_group_ht(st->artist_names, &st->cat.artist_count, artist_ht, abuf)
                                      : 0xFFFFu;
        st->cat.track_album[i] = (albuf[0] && album_ht)
                                     ? meta_intern_group_ht(st->album_names, &st->cat.album_count, album_ht, albuf)
                                     : 0xFFFFu;
        if (prog_cb && ((i % 250) == 0 || i + 1 == lib->count)) {
            prog_cb(prog_ctx, i + 1, lib->count);
        }
    }
    free(artist_ht);
    free(album_ht);
    meta_sort_groups_alpha(st->artist_names, st->cat.artist_count, st->cat.track_artist, st->cat.track_count);
    meta_sort_groups_alpha(st->album_names, st->cat.album_count, st->cat.track_album, st->cat.track_count);
    meta_sort_tracks_alpha(lib, st);
    meta_finalize_catalog(st);
}

static void hw_dac_set_volume_and_mute(int dac_fd, int vol_0_100, int balance_m6_p6) {
#if defined(__linux__) && !defined(M0_PLATFORM_DRYRUN)
    if (dac_fd < 0) return;
    static uint32_t dac_log_cnt = 0;
    unsigned int packed = m0_dac_pack_lr_vol(vol_0_100, balance_m6_p6);
    int vrc = ioctl(dac_fd, M0_DAC_IOCTL_SET_VOL, &packed);
    unsigned int mute = (vol_0_100 <= 0) ? 1u : 0u;
    int mrc = ioctl(dac_fd, M0_DAC_IOCTL_SET_MUTE, &mute);
    if (vrc != 0 || mrc != 0 || dac_log_cnt < 12u) {
        dac_log_cnt++;
        fprintf(stdout, "[DAC] set_vol=%d%% bal=%d (L=%u R=%u 0x%04x) rc=%d errno=%d | mute=%u rc=%d errno=%d\n",
                vol_0_100, balance_m6_p6, packed >> 8, packed & 0xffu, packed,
                vrc, vrc == 0 ? 0 : errno, mute, mrc, mrc == 0 ? 0 : errno);
    }
#else
    (void)dac_fd; (void)vol_0_100; (void)balance_m6_p6;
#endif
}

static void hw_dac_set_filter(int dac_fd, int filter_idx) {
#if defined(__linux__) && !defined(M0_PLATFORM_DRYRUN)
    if (dac_fd < 0) return;
    /* Kernel 0x80389094 strictly accepts 0 (Fast Linear, 0x00) or 1 (Hybrid Fast, 0xa0). */
    unsigned int f = (filter_idx != 0) ? 1u : 0u;
    int rc = ioctl(dac_fd, M0_DAC_IOCTL_SET_FILTER, &f);
    fprintf(stdout, "[DAC] set_filter=%u rc=%d errno=%d\n", f, rc, rc == 0 ? 0 : errno);
#else
    (void)dac_fd; (void)filter_idx;
#endif
}

static void hw_dac_set_gain(int dac_fd, bool high_gain, int vol_0_100, int balance_m6_p6) {
#if defined(__linux__) && !defined(M0_PLATFORM_DRYRUN)
    if (dac_fd < 0) return;
    /* Mute briefly around 0xc0044d0d because kernel cycles ES9219_dac_pwr(0)->1ms->(1). */
    unsigned int mute = 1u;
    (void)ioctl(dac_fd, M0_DAC_IOCTL_SET_MUTE, &mute);
    unsigned int g = high_gain ? 1u : 0u;
    int rc = ioctl(dac_fd, M0_DAC_IOCTL_SET_GAIN, &g);
    fprintf(stdout, "[DAC] set_gain=%u rc=%d errno=%d\n", g, rc, rc == 0 ? 0 : errno);
    hw_dac_set_volume_and_mute(dac_fd, vol_0_100, balance_m6_p6);
#else
    (void)dac_fd; (void)high_gain; (void)vol_0_100; (void)balance_m6_p6;
#endif
}

static void hw_dac_set_output_mode(int dac_fd, bool balanced, int vol_0_100,
                                   bool high_gain, int filter_idx, int balance_m6_p6) {
#if defined(__linux__) && !defined(M0_PLATFORM_DRYRUN)
    if (dac_fd < 0) return;
    /* Safety sequence from vmlinux disassembly: mute -> switch SE(1)/BAL(2) -> reapply -> unmute. */
    unsigned int mute = 1u;
    (void)ioctl(dac_fd, M0_DAC_IOCTL_SET_MUTE, &mute);
    unsigned int mode = balanced ? 2u : 1u;
    int rc = ioctl(dac_fd, M0_DAC_IOCTL_OUTPUT_MODE, &mode);
    fprintf(stdout, "[DAC] output_mode=%u (%s) rc=%d errno=%d\n",
            mode, balanced ? "BAL-4.4" : "SE-3.5", rc, rc == 0 ? 0 : errno);
    hw_dac_set_filter(dac_fd, filter_idx);
    hw_dac_set_gain(dac_fd, high_gain, vol_0_100, balance_m6_p6);
#else
    (void)dac_fd; (void)balanced; (void)vol_0_100;
    (void)high_gain; (void)filter_idx; (void)balance_m6_p6;
#endif
}

/* Fix 41: mute then power the ES9219C down for standby (wake uses hw_dac_set_output_mode). */
static void hw_dac_standby_sleep(int dac_fd) {
#if defined(__linux__) && !defined(M0_PLATFORM_DRYRUN)
    if (dac_fd < 0) return;
    unsigned int mute = 1u;
    (void)ioctl(dac_fd, M0_DAC_IOCTL_SET_MUTE, &mute);
    unsigned int off = 0u;
    int rc = ioctl(dac_fd, M0_DAC_IOCTL_DAC_PWR, &off);
    fprintf(stdout, "[DAC] standby power=0 rc=%d errno=%d\n", rc, rc == 0 ? 0 : errno);
#else
    (void)dac_fd;
#endif
}

/* ---- Virtual CUE Sub-Track Span Table (lives outside m0_ui -> +0 B core RAM!) ---- */
typedef struct {
    uint16_t start_sec;
    uint16_t end_sec;   /* 0 = through end of real file */
    uint8_t  is_cue;    /* 1 = expanded from a .cue sheet */
} m0_cue_span;

static m0_cue_span g_cue_spans[M0_TF_MAX_TRACKS];
static int g_cue_span_count = 0;

static uint16_t meta_intern_group_linear(char names[M0_REAL_MAX_GROUPS][64], int *count, const char *val) {
    if (!val || !val[0]) return 0xFFFFu;
    for (int i = 0; i < *count; i++) {
        if (strcmp(names[i], val) == 0) return (uint16_t)i;
    }
    if (*count >= M0_REAL_MAX_GROUPS) return 0xFFFFu;
    int idx = (*count)++;
    snprintf(names[idx], 64, "%s", val);
    return (uint16_t)idx;
}

static bool cue_find_sidecar(const char *audio_path, char *out_cue, size_t cap) {
    if (!audio_path || !out_cue || cap < 8) return false;
    const char *dot = strrchr(audio_path, '.');
    const char *slash = strrchr(audio_path, '/');
    size_t stem_len = (dot && (!slash || dot > slash)) ? (size_t)(dot - audio_path) : strlen(audio_path);
    if (stem_len + 5 >= cap) return false;
    static const char *const exts[2] = {".cue", ".CUE"};
    for (int e = 0; e < 2; e++) {
        memcpy(out_cue, audio_path, stem_len);
        memcpy(out_cue + stem_len, exts[e], 5);
        struct stat st;
        if (stat(out_cue, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= 65536) {
            return true;
        }
    }
    return false;
}

static bool cue_span_lookup(const m0_cue_span *spans, int count, int track_idx,
                            uint16_t *out_start, uint16_t *out_end) {
    if (!spans || track_idx < 0 || track_idx >= count || !spans[track_idx].is_cue) return false;
    if (out_start) *out_start = spans[track_idx].start_sec;
    if (out_end) *out_end = spans[track_idx].end_sec;
    return true;
}

static bool cue_is_same_file_switch(const m0_ui *ui, const m0_tf_library *lib,
                                    const m0_cue_span *spans, int span_cnt,
                                    int from_idx, int to_idx, uint16_t *out_seek_sec) {
    uint16_t fs = 0, fe = 0, ts = 0, te = 0;
    if (!cue_span_lookup(spans, span_cnt, from_idx, &fs, &fe)) return false;
    if (!cue_span_lookup(spans, span_cnt, to_idx, &ts, &te)) return false;
    const char *fp = m0_ui_track_path(ui, from_idx);
    const char *tp = m0_ui_track_path(ui, to_idx);
    if ((!fp || !tp) && lib && lib->count > 0) {
        if (!fp && from_idx >= 0 && from_idx < lib->count) fp = lib->paths[from_idx];
        if (!tp && to_idx >= 0 && to_idx < lib->count) tp = lib->paths[to_idx];
    }
    if (!fp || !tp || strcmp(fp, tp) != 0) return false;
    if (out_seek_sec) *out_seek_sec = ts;
    return true;
}

static int m0_cue_expand_sorted(m0_tf_library *lib, m0_tf_meta_store *st, m0_cue_span *spans) {
    if (!lib || !st || !spans) return 0;
    int orig_tc = st->cat.track_count;
    memset(spans, 0, sizeof(m0_cue_span) * M0_TF_MAX_TRACKS);
    char *cue_buf = (char *)malloc(16384);
    m0_cue_sheet *cs = (m0_cue_sheet *)malloc(sizeof(m0_cue_sheet));
    if (!cue_buf || !cs) {
        free(cue_buf);
        free(cs);
        return orig_tc;
    }

    int expanded_files = 0;
    for (int i = 0; i < orig_tc; i++) {
        uint16_t orig_lib_idx = st->path_index[i];
        if (orig_lib_idx >= (uint16_t)lib->count) continue;
        const char *apath = lib->paths[orig_lib_idx];
        char cue_path[M0_TF_PATH_CAP];
        if (!cue_find_sidecar(apath, cue_path, sizeof(cue_path))) continue;

        FILE *fp = fopen(cue_path, "rb");
        if (!fp) continue;
        size_t got = fread(cue_buf, 1, 16383, fp);
        fclose(fp);
        cue_buf[got] = '\0';
        int nsub = m0_cue_parse_text(cue_buf, cs);
        if (nsub <= 0) continue;

        expanded_files++;
        uint16_t alb_idx = cs->album[0]
                               ? meta_intern_group_linear(st->album_names, &st->cat.album_count, cs->album)
                               : st->cat.track_album[i];
        for (int t = 0; t < nsub; t++) {
            const m0_cue_track *ct = &cs->tracks[t];
            const char *perf = ct->performer[0] ? ct->performer : cs->performer;
            uint16_t art_idx = (perf && perf[0])
                                   ? meta_intern_group_linear(st->artist_names, &st->cat.artist_count, perf)
                                   : st->cat.track_artist[i];
            int dst_i = i;
            if (t > 0) {
                if (lib->count >= M0_TF_MAX_TRACKS || st->cat.track_count >= M0_REAL_MAX_TRACKS) break;
                int new_lib_idx = lib->count++;
                snprintf(lib->paths[new_lib_idx], M0_TF_PATH_CAP, "%s", apath);
                dst_i = st->cat.track_count++;
                st->path_index[dst_i] = (uint16_t)new_lib_idx;
            }
            if (ct->title[0]) snprintf(st->titles[dst_i], sizeof(st->titles[dst_i]), "%s", ct->title);
            st->cat.track_artist[dst_i] = art_idx;
            st->cat.track_album[dst_i] = alb_idx;
            spans[dst_i].is_cue = 1;
            spans[dst_i].start_sec = (ct->start_sec >= 0.0f && ct->start_sec < 65535.0f)
                                         ? (uint16_t)(ct->start_sec + 0.5f) : 0u;
            spans[dst_i].end_sec = (ct->end_sec > ct->start_sec && ct->end_sec < 65535.0f)
                                       ? (uint16_t)(ct->end_sec + 0.5f) : 0u;
        }
    }
    free(cue_buf);
    free(cs);
    if (expanded_files > 0) {
        meta_finalize_catalog(st);
        fprintf(stdout, "[CUE] Expanded %d .cue sheet(s): %d -> %d virtual tracks\n",
                expanded_files, orig_tc, st->cat.track_count);
    }
    return st->cat.track_count;
}

static void hci_sync_gapless(hci_ipc_server *srv, const m0_ui *ui, const m0_tf_library *lib,
                             hci_sync_state *st, char *cmd, size_t cmd_cap) {
    int cnt = m0_ui_track_count(ui);
    if (!ui->gapless || ui->play_mode == M0_PLAY_SHUFFLE || ui->play_mode == M0_PLAY_REPEAT_ONE || cnt <= 1) {
        if (hci_fmt_close_gapless(cmd, cmd_cap)) {
            (void)hci_ipc_send_cmd(srv, cmd, true);
        }
        return;
    }
    int next_idx = ui->active_track + 1;
    if (next_idx >= cnt) {
        if (ui->play_mode == M0_PLAY_REPEAT_ALL) next_idx = 0;
        else {
            if (hci_fmt_close_gapless(cmd, cmd_cap)) (void)hci_ipc_send_cmd(srv, cmd, true);
            return;
        }
    }
    uint16_t dummy_seek = 0;
    if (cue_is_same_file_switch(ui, lib, g_cue_spans, g_cue_span_count, ui->active_track, next_idx, &dummy_seek)) {
        /* Same backing FLAC/APE: skip gapless reload and seek directly on boundary! */
        if (hci_fmt_close_gapless(cmd, cmd_cap)) (void)hci_ipc_send_cmd(srv, cmd, true);
        return;
    }
    const char *npath = m0_ui_track_path(ui, next_idx);
    if (!npath && lib && lib->count > 0) npath = lib->paths[next_idx % lib->count];
    if (npath && npath[0] && hci_fmt_set_gapless(cmd, cmd_cap, npath)) {
        (void)hci_ipc_send_cmd(srv, cmd, true);
    }
    (void)st;
}

static void hci_sync_tick(hci_ipc_server *srv,
                          int dac_fd,
                          m0_ui *ui,
                          const m0_tf_library *lib,
                          m0_alsa_mixer *mx,
                          hci_sync_state *st,
                          uint64_t now_ms,
                          float dt) {
    int ui_gain = ui->high_gain ? 1 : 0;
    int ui_flt = (ui->dac_filter != 0) ? 1 : 0;
    bool hw_vol_dirty = (ui->volume != st->last_vol) || (ui->lr_balance != st->last_balance);

    /* Always keep hardware DAC volume, balance, filter, and gain synced even before hciplayer connects */
    if (ui_gain != st->last_high_gain) {
        st->last_high_gain = ui_gain;
        st->last_vol = ui->volume;
        st->last_balance = ui->lr_balance;
        hw_dac_set_gain(dac_fd, ui->high_gain, st->last_vol, st->last_balance);
        hw_vol_dirty = false;
    }
    if (ui_flt != st->last_dac_filter) {
        st->last_dac_filter = ui_flt;
        hw_dac_set_filter(dac_fd, ui_flt);
    }
    if (hw_vol_dirty && srv->client_fd < 0) {
        st->last_vol = ui->volume;
        st->last_balance = ui->lr_balance;
        hw_dac_set_volume_and_mute(dac_fd, st->last_vol, st->last_balance);
    }
    if (srv->client_fd < 0) {
        st->last_client_fd = -1;
        return;
    }
    char cmd[384];

    /* Force clean post-connect initialization order on first connect or reconnect */
    if (srv->client_fd != st->last_client_fd) {
        st->last_client_fd = srv->client_fd;
        st->softvol_sent = false;
        st->outputway_sent = false;
        st->eq_sent = false;
        st->gapless_sent = false;
        st->waiting_stop_ack = false;
        st->pending_track = -1;
        st->last_vol = -1;
        st->last_balance = ui->lr_balance;
        st->last_track = -1;
        st->last_playing = !ui->playing;
        fprintf(stdout, "[IPC] Init sequence triggered on connected fd=%d (hw_mixer=%d)\n",
                srv->client_fd, (int)st->has_hw_mixer);
    }
    if (!st->softvol_sent) {
        st->softvol_sent = true;
        if (hci_fmt_softvolflag(cmd, sizeof(cmd), !st->has_hw_mixer)) {
            (void)hci_ipc_send_cmd(srv, cmd, true);
        }
    }
    if (!st->outputway_sent) {
        st->outputway_sent = true;
        /* Keep wired ES9219C DAC output (outputway=0); outputway=1 routes to BlueALSA. */
        if (hci_fmt_outputway(cmd, sizeof(cmd), false)) {
            (void)hci_ipc_send_cmd(srv, cmd, true);
        }
    }
    if (ui->volume != st->last_vol || ui->lr_balance != st->last_balance) {
        st->last_vol = ui->volume;
        st->last_balance = ui->lr_balance;
        hw_dac_set_volume_and_mute(dac_fd, st->last_vol, st->last_balance);
        if (mx && mx->has_playback_vol) alsa_mixer_write_pct(mx, st->last_vol);
        hciplayer_sync_volume(srv, st->last_vol);
    }
    bool eq_dirty = !st->eq_sent || (ui->eq_preset != st->last_eq_preset) ||
                    (memcmp(ui->eq_bands, st->last_eq_bands, sizeof(st->last_eq_bands)) != 0);
    if (eq_dirty) {
        st->eq_sent = true;
        st->last_eq_preset = ui->eq_preset;
        memcpy(st->last_eq_bands, ui->eq_bands, sizeof(st->last_eq_bands));
        if (hci_fmt_seteq_5band(cmd, sizeof(cmd), ui->eq_preset, ui->eq_bands)) {
            (void)hci_ipc_send_cmd(srv, cmd, true);
        }
    }

    /* Track switching verified from hciplayer disassembly (0x424dc4 / 0x42f480 / 0x42f7e0):
     *   - set-songurl only sets new_url_flag (-0x3f4=1) and does NOT break out of playback!
     *   - mcl-stop sets stop_flag (-0x3c8=1), exiting the current loop AND clearing -0x3f4!
     *   - Therefore: first track sends set-songurl directly; every switch MUST send
     *     mcl-stop FIRST, wait for player-stopstatus\exit (or 350ms safety timeout),
     *     THEN send set-songurl + mcl-play. */
    /* Auto-advance virtual CUE sub-track when reaching its end_sec inside the backing file */
    {
        uint16_t cs0 = 0, ce0 = 0;
        if (cue_span_lookup(g_cue_spans, g_cue_span_count, ui->active_track, &cs0, &ce0) && ce0 > cs0) {
            int sub_dur = (int)(ce0 - cs0);
            if (ui->real_duration_sec != sub_dur) ui->real_duration_sec = sub_dur;
            if (ui->playing && ui->track_pos_sec >= (float)sub_dur - 0.1f) {
                int cnt = m0_ui_track_count(ui);
                if (cnt > 0) {
                    if (ui->play_mode == M0_PLAY_REPEAT_ONE) {
                        ui->track_pos_sec = 0.0f;
                        if (hci_fmt_seek(cmd, sizeof(cmd), (int)cs0)) (void)hci_ipc_send_cmd(srv, cmd, true);
                    } else if (ui->active_track + 1 < cnt) {
                        ui->active_track++;
                        ui->track_pos_sec = 0.0f;
                        ui->dirty = true;
                    } else if (ui->play_mode == M0_PLAY_REPEAT_ALL) {
                        ui->active_track = 0;
                        ui->track_pos_sec = 0.0f;
                        ui->dirty = true;
                    } else {
                        ui->playing = false;
                        ui->dirty = true;
                    }
                }
            }
        }
    }

    if (!st->waiting_stop_ack && ui->active_track != st->last_track) {
        uint16_t cue_seek = 0;
        if (st->last_track >= 0 &&
            cue_is_same_file_switch(ui, lib, g_cue_spans, g_cue_span_count,
                                    st->last_track, ui->active_track, &cue_seek)) {
            /* 0ms same-file CUE track switch: seek directly without stopping hciplayer! */
            st->last_track = ui->active_track;
            st->last_pos = 0.0f;
            ui->track_pos_sec = 0.0f;
            st->last_playing = ui->playing;
            if (hci_fmt_seek(cmd, sizeof(cmd), (int)cue_seek)) {
                (void)hci_ipc_send_cmd(srv, cmd, true);
            }
            if (ui->playing && hci_fmt_play(cmd, sizeof(cmd))) {
                (void)hci_ipc_send_cmd(srv, cmd, true);
            }
            fprintf(stdout, "[CUE] 0ms seek switch -> track=%d @ %us\n", ui->active_track, cue_seek);
        } else if (st->last_track < 0) {
            st->last_track = ui->active_track;
            st->last_pos = ui->track_pos_sec;
            st->last_playing = ui->playing;
            const char *tpath = m0_ui_track_path(ui, ui->active_track);
            if (!tpath && lib && lib->count > 0) {
                int idx = ui->active_track % lib->count;
                if (idx < 0) idx += lib->count;
                tpath = lib->paths[idx];
            }
            if (tpath && tpath[0] && ui->playing) {
                uint16_t s0 = 0, e0 = 0;
                int base_seek = cue_span_lookup(g_cue_spans, g_cue_span_count, ui->active_track, &s0, &e0) ? (int)s0 : 0;
                if (hci_fmt_set_songurl(cmd, sizeof(cmd), tpath)) {
                    (void)hci_ipc_send_cmd(srv, cmd, true);
                }
                int abs_seek = base_seek + (int)ui->track_pos_sec;
                if (abs_seek > 0 && hci_fmt_seek(cmd, sizeof(cmd), abs_seek)) {
                    (void)hci_ipc_send_cmd(srv, cmd, true);
                }
                if (hci_fmt_play(cmd, sizeof(cmd))) {
                    (void)hci_ipc_send_cmd(srv, cmd, true);
                }
                st->needs_load = false;
                st->gapless_sent = true;
                st->last_gapless = ui->gapless;
                st->last_play_mode = (int)ui->play_mode;
                hci_sync_gapless(srv, ui, lib, st, cmd, sizeof(cmd));
            } else {
                st->needs_load = true;
            }
        } else {
            st->waiting_stop_ack = true;
            st->pending_track = ui->active_track;
            st->stop_ack_seen = srv->stop_ack_seq;
            st->stop_wait_start_ms = now_ms;
            if (hci_fmt_stop(cmd, sizeof(cmd))) {
                (void)hci_ipc_send_cmd(srv, cmd, true);
            }
        }
    } else if (st->waiting_stop_ack) {
        st->pending_track = ui->active_track;
        bool got_ack = (srv->stop_ack_seq != st->stop_ack_seen);
        bool timed_out = (now_ms - st->stop_wait_start_ms >= 350ULL);
        if (got_ack || timed_out) {
            fprintf(stdout, "[IPC] Switch ready (%s after %llums) -> track=%d\n",
                    got_ack ? "stop-ack" : "timeout",
                    (unsigned long long)(now_ms - st->stop_wait_start_ms),
                    ui->active_track);
            st->waiting_stop_ack = false;
            st->last_track = ui->active_track;
            st->last_pos = ui->track_pos_sec;
            st->last_playing = ui->playing;
            const char *tpath = m0_ui_track_path(ui, ui->active_track);
            if (!tpath && lib && lib->count > 0) {
                int idx = ui->active_track % lib->count;
                if (idx < 0) idx += lib->count;
                tpath = lib->paths[idx];
            }
            if (tpath && tpath[0] && ui->playing) {
                if (hci_fmt_set_songurl(cmd, sizeof(cmd), tpath)) {
                    (void)hci_ipc_send_cmd(srv, cmd, true);
                }
                if (hci_fmt_play(cmd, sizeof(cmd))) {
                    (void)hci_ipc_send_cmd(srv, cmd, true);
                }
                st->needs_load = false;
                st->gapless_sent = true;
                st->last_gapless = ui->gapless;
                st->last_play_mode = (int)ui->play_mode;
                hci_sync_gapless(srv, ui, lib, st, cmd, sizeof(cmd));
            } else {
                /* Paused switch: keep hciplayer stopped so it does NOT auto-play while button shows paused! */
                st->needs_load = true;
            }
        }
    }
    if (!st->waiting_stop_ack && st->last_track >= 0 &&
        (!st->gapless_sent || st->last_gapless != ui->gapless || st->last_play_mode != (int)ui->play_mode)) {
        st->gapless_sent = true;
        st->last_gapless = ui->gapless;
        st->last_play_mode = (int)ui->play_mode;
        hci_sync_gapless(srv, ui, lib, st, cmd, sizeof(cmd));
    }
    if (!st->waiting_stop_ack && ui->playing != st->last_playing) {
        st->last_playing = ui->playing;
        if (ui->playing && st->needs_load) {
            const char *tpath = m0_ui_track_path(ui, ui->active_track);
            if (!tpath && lib && lib->count > 0) {
                int idx = ui->active_track % lib->count;
                if (idx < 0) idx += lib->count;
                tpath = lib->paths[idx];
            }
            if (tpath && tpath[0]) {
                if (hci_fmt_set_songurl(cmd, sizeof(cmd), tpath)) {
                    (void)hci_ipc_send_cmd(srv, cmd, true);
                }
                if (ui->track_pos_sec > 2.0f && hci_fmt_seek(cmd, sizeof(cmd), (int)ui->track_pos_sec)) {
                    (void)hci_ipc_send_cmd(srv, cmd, true);
                }
                if (hci_fmt_play(cmd, sizeof(cmd))) {
                    (void)hci_ipc_send_cmd(srv, cmd, true);
                }
                st->needs_load = false;
                st->gapless_sent = true;
                st->last_gapless = ui->gapless;
                st->last_play_mode = (int)ui->play_mode;
                hci_sync_gapless(srv, ui, lib, st, cmd, sizeof(cmd));
            }
        } else {
            bool ok = ui->playing ? hci_fmt_play(cmd, sizeof(cmd)) : hci_fmt_pause(cmd, sizeof(cmd));
            if (ok) (void)hci_ipc_send_cmd(srv, cmd, true);
        }
    }
    (void)ui->output_balanced;
    if (!st->waiting_stop_ack) {
        float expected_pos = st->last_pos + (ui->playing ? dt : 0.0f);
        if (fabsf(ui->track_pos_sec - expected_pos) > 2.0f) {
            uint16_t s0 = 0, e0 = 0;
            int base_seek = cue_span_lookup(g_cue_spans, g_cue_span_count, ui->active_track, &s0, &e0) ? (int)s0 : 0;
            if (hci_fmt_seek(cmd, sizeof(cmd), base_seek + (int)ui->track_pos_sec)) {
                (void)hci_ipc_send_cmd(srv, cmd, true);
            }
        }
    }
    st->last_pos = ui->track_pos_sec;

    if (ui->playing && !ui->screen_locked && now_ms - st->last_meter_ms >= 60ULL) {
        st->last_meter_ms = now_ms;
        if (hci_fmt_spectrum(cmd, sizeof(cmd))) (void)hci_ipc_send_cmd(srv, cmd, false);
        if (hci_fmt_uvmeter(cmd, sizeof(cmd))) (void)hci_ipc_send_cmd(srv, cmd, false);
    }
    if (now_ms - st->last_status_ms >= 1000ULL) {
        st->last_status_ms = now_ms;
        if (hci_fmt_status(cmd, sizeof(cmd))) (void)hci_ipc_send_cmd(srv, cmd, false);
    }
}

/* ---- Real M0 Pro Bluetooth Hardware Backend (Stock Bring-up + bluetoothctl + bluealsa) ----
 * Verified verbatim from /usr/bin/shanling-play & /usr/bin/usbdacbtplay inside system.ubi:
 *   Bring-up : axp2101_aldo1 -> rtk_hciattach -n -s 115200 ttyS0 rtk_h5 & -> bluetoothd -nd &
 *              -> hciconfig hci0 reset / sspmode 1 / noauth -> bluealsa &
 *   Tx route : write /mnt/data/asound.conf + bluetoothctl connect <MAC> + {mcl-setoutputway\1}
 *   Rx route : {mcl-setoutputway\0} + usbdacbtplay plug:bluealsa 44100 &
 *   Teardown : {mcl-setoutputway\0} + killall -9 usbdacbtplay bluealsa bluetoothd rtk_hciattach
 * Never invokes undocumented libbtctl.so structs to avoid MIPS32 segfaults. */
static bool bt_is_valid_mac(const char *mac) {
    if (!mac) return false;
    for (int i = 0; i < 17; i++) {
        unsigned char c = (unsigned char)mac[i];
        if (i % 3 == 2) {
            if (c != ':') return false;
        } else {
            bool hex = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
            if (!hex) return false;
        }
    }
    return mac[17] == '\0';
}

static bool bt_format_asound_conf(char *out, size_t cap, const char *mac) {
    if (!out || cap == 0 || !bt_is_valid_mac(mac)) return false;
    int n = snprintf(out, cap,
                     "defaults.bluealsa{\n"
                     "interface \"hci0\"\n"
                     "device \"%s\"\n"
                     "profile \"a2dp\"\n"
                     "}\n",
                     mac);
    return n > 0 && (size_t)n < cap;
}

static int bt_parse_bluetoothctl_devices(const char *text,
                                         char names[][28],
                                         char macs[][18],
                                         int max_devs) {
    if (!text || !names || !macs || max_devs <= 0) return 0;
    int found = 0;
    const char *p = text;
    while (*p && found < max_devs) {
        const char *eol = p;
        while (*eol && *eol != '\n' && *eol != '\r') eol++;
        /* Strip ANSI escape sequences into clean line buffer */
        char line[160];
        size_t li = 0;
        for (const char *s = p; s < eol && li + 1 < sizeof(line); s++) {
            if (*s == '\x1b' && s + 1 < eol && s[1] == '[') {
                s += 2;
                while (s < eol && !((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z'))) s++;
                continue;
            }
            if ((unsigned char)*s >= 0x20 || *s == '\t') line[li++] = *s;
        }
        line[li] = '\0';
        const char *tag = strstr(line, "Device ");
        if (tag) {
            const char *macp = tag + 7;
            if (strlen(macp) >= 17) {
                char mac[18];
                memcpy(mac, macp, 17);
                mac[17] = '\0';
                if (bt_is_valid_mac(mac)) {
                    bool dup = false;
                    for (int k = 0; k < found; k++) {
                        if (strcasecmp(macs[k], mac) == 0) { dup = true; break; }
                    }
                    if (!dup) {
                        const char *np = macp + 17;
                        while (*np == ' ' || *np == '\t') np++;
                        size_t nlen = strlen(np);
                        while (nlen > 0 && (np[nlen - 1] == ' ' || np[nlen - 1] == '\t')) nlen--;
                        memcpy(macs[found], mac, 18);
                        if (nlen == 0) {
                            snprintf(names[found], 28, "%s", mac);
                        } else {
                            if (nlen >= 28) nlen = 27;
                            memcpy(names[found], np, nlen);
                            names[found][nlen] = '\0';
                        }
                        found++;
                    }
                }
            }
        }
        p = (*eol == '\0') ? eol : (eol + 1);
    }
    return found;
}

static int bt_parse_connected_status(const char *text) {
    if (!text) return -1;
    if (strstr(text, "Connected: yes") != NULL) return 1;
    if (strstr(text, "Connected: no") != NULL) return 0;
    return -1;
}

/* Fix 44: parse AVRCP absolute volume (0..127) from a dbus-send reply. Handles both the typed
 * form ("variant uint16 87") and the literal form ("87"). Returns -1 when absent. */
static int bt_parse_avrcp_volume(const char *text) {
    if (!text) return -1;
    const char *u = strstr(text, "uint16");
    if (u) {
        const char *p = u + strlen("uint16");
        while (*p == ' ' || *p == '\t') p++;
        if (isdigit((unsigned char)*p)) return atoi(p);
        return -1;
    }
    const char *line = text;
    while (line && *line) {
        const char *eol = strchr(line, '\n');
        size_t len = eol ? (size_t)(eol - line) : strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ' || line[len - 1] == '\t')) len--;
        size_t off = 0;
        while (off < len && (line[off] == ' ' || line[off] == '\t')) off++;
        if (off < len) {
            size_t n = len - off;
            bool digits = n > 0 && n <= 3;
            for (size_t i = off; digits && i < off + n; i++) {
                if (!isdigit((unsigned char)line[i])) digits = false;
            }
            if (digits) {
                char tmp[8];
                memcpy(tmp, line + off, n);
                tmp[n] = '\0';
                return atoi(tmp);
            }
        }
        line = eol ? eol + 1 : NULL;
    }
    return -1;
}

/* Fix 44: find the BlueZ MediaTransport1 object path for our MAC from GetManagedObjects output
 * (works for both typed "object path \"...\"" and literal "/org/bluez/..." reply forms). */
static bool bt_parse_transport_path(const char *text, const char *mac, char *out, size_t cap) {
    if (!text || !mac || !out || cap < 16) return false;
    char frag[32];
    snprintf(frag, sizeof(frag), "dev_%s", mac);
    for (char *c = frag; *c; c++) {
        if (*c == ':') *c = '_';
    }
    char last_path[128] = "";
    const char *line = text;
    while (line && *line) {
        const char *eol = strchr(line, '\n');
        size_t len = eol ? (size_t)(eol - line) : strlen(line);
        char buf[256];
        if (len >= sizeof(buf)) len = sizeof(buf) - 1;
        memcpy(buf, line, len);
        buf[len] = '\0';
        const char *op = strstr(buf, "object path \"");
        if (op) {
            const char *start = op + strlen("object path \"");
            const char *q = strchr(start, '"');
            if (q && q > start && (size_t)(q - start) < sizeof(last_path)) {
                memcpy(last_path, start, (size_t)(q - start));
                last_path[q - start] = '\0';
            }
        } else {
            const char *s = buf;
            while (*s == ' ' || *s == '\t') s++;
            if (strncmp(s, "/org/bluez/", 11) == 0) {
                const char *endp = s;
                while (*endp && *endp != ' ' && *endp != '\t' && *endp != '"') endp++;
                if ((size_t)(endp - s) < sizeof(last_path)) {
                    memcpy(last_path, s, (size_t)(endp - s));
                    last_path[endp - s] = '\0';
                }
            }
        }
        if (strstr(buf, "MediaTransport1") && last_path[0] && strstr(last_path, frag)) {
            snprintf(out, cap, "%s", last_path);
            return true;
        }
        line = eol ? eol + 1 : NULL;
    }
    return false;
}

static bool bt_format_codec_dbus_cmd(char *out, size_t cap, int codec_idx) {
    if (!out || cap < 120) return false;
    /* Endpoints confirmed from stock /usr/lib/libbtctl.so:
     *   shanling.bluez /shanling/bluez shanling.bluez.SetCodecPriority int32:<prio>
     *   shanling.bluealsa /shanling/bluealsa shanling.bluealsa.SetLDACQuality int32:<q> */
    if (codec_idx < 0 || codec_idx > 3) return false;
    if (codec_idx == 0) {
        int n = snprintf(out, cap,
                         "dbus-send --system --dest=shanling.bluez /shanling/bluez shanling.bluez.SetCodecPriority int32:0 >/dev/null 2>&1; "
                         "dbus-send --system --dest=shanling.bluealsa /shanling/bluealsa shanling.bluealsa.SetLDACQuality int32:2 >/dev/null 2>&1 &");
        return n > 0 && (size_t)n < cap;
    }
    int n = snprintf(out, cap,
                     "dbus-send --system --dest=shanling.bluez /shanling/bluez shanling.bluez.SetCodecPriority int32:%d >/dev/null 2>&1 &",
                     codec_idx);
    return n > 0 && (size_t)n < cap;
}

static bool bt_format_synclink_dbus_cmd(char *out, size_t cap, bool on) {
    if (!out || cap < 110) return false;
    int n = snprintf(out, cap,
                     "dbus-send --system --dest=shanling.bluez /shanling/bluez shanling.bluez.SetSynclink int32:%d >/dev/null 2>&1 &",
                     on ? 1 : 0);
    return n > 0 && (size_t)n < cap;
}

/* Fix 41 event-driven standby: active UI keeps 60 fps; locked screen uses poll() on evdev + IPC
 * so there are zero timer wakeups while nobody touches the device (30 s safety tick), 10 Hz while
 * playing (track position stays accurate), 6 s if a BT link needs the auto-disconnect watcher. */
static uint64_t standby_wait_ms(bool screen_locked, bool playing, bool needs_redraw,
                                bool bt_link, bool sleep_timer) {
    if (!screen_locked || needs_redraw) return 16ULL;
    if (playing) return 100ULL;
    if (sleep_timer) return 200ULL;
    if (bt_link) return 6000ULL;
    return 30000ULL;
}

/* Fix 41/43: power the ES9219C down after 15 s of locked, non-playing standby (or when locked
 * and playing only over Bluetooth Tx, where the internal DAC is unused).
 * Fix 43: NEVER sleep while external audio is active — BT Rx (usbdacbtplay) or USB DAC mode
 * still decode through the ES9219C; sleeping there silenced phone audio after 15 s. */
static bool dac_standby_should_sleep(bool screen_locked, bool playing, bool bt_link,
                                     bool ext_audio, uint64_t idle_ms) {
    if (!screen_locked) return false;
    if (ext_audio) return false;
    if (playing && !bt_link) return false;
    return idle_ms >= 15000ULL;
}

/* Fix 41: power the Bluetooth rail off after 60 s of locked standby with no active link. */
static bool bt_should_auto_off(bool screen_locked, bool link, bool scanning, uint64_t idle_ms) {
    return screen_locked && !link && !scanning && idle_ms >= 60000ULL;
}

/* Fix 40 BT polling cadence: 1.2 s while confirming a tap-to-connect, slower on locked screen. */
static uint64_t bt_poll_interval_ms(bool connecting, bool screen_locked) {
    if (connecting) return 1200ULL;
    return screen_locked ? 6000ULL : 2500ULL;
}

typedef struct {
    bool stack_up;
    bool stack_attempted;
    bool rx_running;
    int last_mode;
    int last_codec;
    int last_paired_idx;
    char connected_mac[18];
    uint64_t connect_start_ms;
    uint64_t last_poll_ms;
    bool poll_inflight;
    int disc_strikes;
    bool scan_inflight;
    uint64_t scan_start_ms;
    uint64_t idle_since_ms;
    bool objs_inflight;
    uint64_t objs_start_ms;
    int objs_tries;
    char vol_path[128];
    bool vol_path_ok;
    int last_avrcp_vol;
    bool vol_inflight;
    uint64_t last_vol_ms;
} m0_bt_sync_state;

#if !defined(M0_PLATFORM_DRYRUN)
/* Fix 44: AVRCP (phone-side) volume tracking state resets per connection. */
static void bt_avrcp_reset(m0_bt_sync_state *bt) {
    bt->objs_inflight = false;
    bt->objs_start_ms = 0;
    bt->objs_tries = 0;
    bt->vol_path[0] = '\0';
    bt->vol_path_ok = false;
    bt->last_avrcp_vol = -1;
    bt->vol_inflight = false;
    bt->last_vol_ms = 0;
}
static void bt_hw_load_devices_from_tmp(m0_ui *ui) {
    FILE *fp = fopen("/tmp/m0_bt_devs.txt", "rb");
    if (!fp) return;
    char buf[8192];
    size_t got = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[got] = '\0';
    char sel_mac[18] = {0};
    if (ui->bt_paired_idx >= 0 && ui->bt_paired_idx < ui->bt_dev_count) {
        snprintf(sel_mac, sizeof(sel_mac), "%s", ui->bt_dev_macs[ui->bt_paired_idx]);
    }
    static char names[M0_BT_MAX_DEV][28];
    static char macs[M0_BT_MAX_DEV][18];
    int cnt = bt_parse_bluetoothctl_devices(buf, names, macs, M0_BT_MAX_DEV);
    fprintf(stdout, "[BT] bluetoothctl output (%zu B) -> parsed %d device(s)\n", got, cnt);
    if (cnt == 0 && got > 0) {
        size_t sn = got > 320 ? 320 : got;
        fprintf(stdout, "[BT] raw: %.*s\n", (int)sn, buf);
    }
    ui->bt_real_active = true;
    ui->bt_dev_count = cnt;
    for (int i = 0; i < M0_BT_MAX_DEV; i++) {
        if (i < cnt) {
            memcpy(ui->bt_dev_names[i], names[i], sizeof(ui->bt_dev_names[i]));
            memcpy(ui->bt_dev_macs[i], macs[i], sizeof(ui->bt_dev_macs[i]));
        } else {
            ui->bt_dev_names[i][0] = '\0';
            ui->bt_dev_macs[i][0] = '\0';
        }
    }
    /* Preserve the selected device across rescans (indices shift when scan results are added). */
    ui->bt_paired_idx = -1;
    if (sel_mac[0]) {
        for (int i = 0; i < cnt; i++) {
            if (strcasecmp(macs[i], sel_mac) == 0) {
                ui->bt_paired_idx = i;
                break;
            }
        }
    }
    ui->dirty = true;
}

static void bt_hw_set_aldo1_power(int dac_fd, bool on) {
    if (dac_fd < 0) {
        fprintf(stdout, "[BT] WARNING: dac_fd<0, cannot toggle axp2101_aldo1 via 0xc0044d0e\n");
        return;
    }
    int val = on ? 1 : 0; /* Stock shanling-play 0x5592b4: 0/1 = axp2101_aldo1, 10/11 = axp2101_aldo4 */
    int rc = ioctl(dac_fd, M0_DAC_IOCTL_REG_PWR, &val);
    fprintf(stdout, "[BT] ioctl(dac_fd=%d, 0xc0044d0e, val=%d) axp2101_aldo1 -> rc=%d errno=%d\n",
            dac_fd, val, rc, rc == 0 ? 0 : errno);
}

static void bt_hw_start_stack(int dac_fd, m0_bt_sync_state *bt) {
    if (bt->stack_up) return;
    bt->stack_attempted = true;
    fprintf(stdout, "[BT] bringing up stock Realtek + BlueZ + bluealsa stack\n");
    bt_hw_set_aldo1_power(dac_fd, true);
    /* Give RTL8761B 200ms after 3.3V rail comes up before H5 sync. */
    {
        struct timespec ts = {0, 200000000L};
        nanosleep(&ts, NULL);
    }
    (void)system("pidof rtk_hciattach >/dev/null 2>&1 || (rtk_hciattach -n -s 115200 ttyS0 rtk_h5 >/tmp/m0_rtk.log 2>&1 &)");
    /* Realtek RTL8761B uploads 42KB firmware over 115200 baud UART; poll up to 8s for hci0. */
    bool hci_ready = false;
    for (int i = 0; i < 40; i++) {
        struct stat st;
        if (stat("/sys/class/bluetooth/hci0", &st) == 0) {
            hci_ready = true;
            break;
        }
        struct timespec ts = {0, 200000000L};
        nanosleep(&ts, NULL);
    }
    fprintf(stdout, "[BT] hci0 ready=%d\n", (int)hci_ready);
    (void)system("pidof bluetoothd >/dev/null 2>&1 || (bluetoothd -nd >/tmp/m0_bluetoothd.log 2>&1 &)");
    if (hci_ready) {
        (void)system("hciconfig hci0 up >/dev/null 2>&1; hciconfig hci0 reset >/dev/null 2>&1; hciconfig -a hci0 sspmode 1 >/dev/null 2>&1; hciconfig -a hci0 noauth >/dev/null 2>&1; hciconfig hci0 piscan >/dev/null 2>&1 || true");
    } else {
        fprintf(stdout, "[BT] WARNING: /sys/class/bluetooth/hci0 not found after 8s\n");
        (void)system("cat /tmp/m0_rtk.log 2>/dev/null | head -n 10");
    }
    (void)system("pidof bluealsa >/dev/null 2>&1 || (bluealsa >/tmp/m0_bluealsa.log 2>&1 &)");
    {
        struct timespec ts = {0, 300000000L};
        nanosleep(&ts, NULL);
    }
    (void)system("echo '[BT] procs:' \"$(pidof rtk_hciattach bluetoothd bluealsa)\"; hciconfig -a 2>&1 | head -n 8");
    bt->stack_up = hci_ready;
}

static void bt_hw_stop_stack(hci_ipc_server *srv, int dac_fd, m0_ui *ui, const hci_sync_state *st, m0_bt_sync_state *bt) {
    char cmd[48];
    if (srv && srv->client_fd >= 0) {
        if (hci_fmt_outputway(cmd, sizeof(cmd), false)) (void)hci_ipc_send_cmd(srv, cmd, true);
        if (hci_fmt_softvolflag(cmd, sizeof(cmd), !st->has_hw_mixer)) (void)hci_ipc_send_cmd(srv, cmd, true);
    }
    if (bt->stack_up || bt->stack_attempted || bt->rx_running) {
        fprintf(stdout, "[BT] tearing down bluealsa/bluetoothd/rtk_hciattach -> wired 3.5mm\n");
        (void)system("killall -9 usbdacbtplay bluealsa bluetoothd rtk_hciattach >/dev/null 2>&1; rm -rf /var/run/bluealsa");
        bt_hw_set_aldo1_power(dac_fd, false);
    }
    bt->stack_up = false;
    bt->stack_attempted = false;
    bt->rx_running = false;
    bt->connected_mac[0] = '\0';
    bt->last_paired_idx = -1;
    bt->poll_inflight = false;
    bt->disc_strikes = 0;
    bt->scan_inflight = false;
    bt_avrcp_reset(bt);
    if (ui) {
        ui->bt_connecting = false;
        ui->bt_connected = false;
    }
}

static void bt_hw_apply_route(hci_ipc_server *srv, m0_ui *ui, const hci_sync_state *st, m0_bt_sync_state *bt, uint64_t now_ms) {
    char cmd[128];
    const char *mac = (ui->bt_paired_idx >= 0 && ui->bt_paired_idx < ui->bt_dev_count)
                          ? ui->bt_dev_macs[ui->bt_paired_idx]
                          : "";
    if (!bt_is_valid_mac(mac)) return;

    if (ui->bt_mode == M0_BT_TX) {
        if (bt->rx_running) {
            (void)system("killall -9 usbdacbtplay >/dev/null 2>&1");
            bt->rx_running = false;
        }
        char acfg[192];
        if (bt_format_asound_conf(acfg, sizeof(acfg), mac)) {
            FILE *fp = fopen("/mnt/data/asound.conf", "w");
            if (fp) {
                (void)fputs(acfg, fp);
                fclose(fp);
            }
        }
        snprintf(cmd, sizeof(cmd),
                 "printf 'pair %s\\ntrust %s\\nconnect %s\\nquit\\n' | bluetoothctl >/dev/null 2>&1 &",
                 mac, mac, mac);
        (void)system(cmd);
        if (srv && srv->client_fd >= 0) {
            if (hci_fmt_softvolflag(cmd, sizeof(cmd), true)) (void)hci_ipc_send_cmd(srv, cmd, true);
            if (hci_fmt_outputway(cmd, sizeof(cmd), true)) (void)hci_ipc_send_cmd(srv, cmd, true);
        }
        snprintf(bt->connected_mac, sizeof(bt->connected_mac), "%s", mac);
        bt->connect_start_ms = now_ms;
        bt->last_poll_ms = now_ms;
        bt->poll_inflight = false;
        bt->disc_strikes = 0;
        bt_avrcp_reset(bt);
        ui->bt_connecting = true;
        ui->bt_connected = false;
        fprintf(stdout, "[BT] Tx route -> %s (outputway=1 plug:bluealsa)\n", mac);
    } else {
        if (srv && srv->client_fd >= 0) {
            if (hci_fmt_stop(cmd, sizeof(cmd))) (void)hci_ipc_send_cmd(srv, cmd, true);
            if (hci_fmt_outputway(cmd, sizeof(cmd), false)) (void)hci_ipc_send_cmd(srv, cmd, true);
            if (hci_fmt_softvolflag(cmd, sizeof(cmd), !st->has_hw_mixer)) (void)hci_ipc_send_cmd(srv, cmd, true);
        }
        snprintf(cmd, sizeof(cmd),
                 "printf 'pair %s\\ntrust %s\\nconnect %s\\nquit\\n' | bluetoothctl >/dev/null 2>&1 &",
                 mac, mac, mac);
        (void)system(cmd);
        if (!bt->rx_running) {
            (void)system("usbdacbtplay plug:bluealsa 44100 >/dev/null 2>&1 &");
            bt->rx_running = true;
        }
        snprintf(bt->connected_mac, sizeof(bt->connected_mac), "%s", mac);
        bt->connect_start_ms = now_ms;
        bt->last_poll_ms = now_ms;
        bt->poll_inflight = false;
        bt->disc_strikes = 0;
        bt_avrcp_reset(bt);
        ui->bt_connecting = true;
        ui->bt_connected = false;
        fprintf(stdout, "[BT] Rx route <- %s (usbdacbtplay plug:bluealsa 44100)\n", mac);
    }
}

static void bt_sync_tick(hci_ipc_server *srv, int dac_fd, m0_ui *ui, const hci_sync_state *st, m0_bt_sync_state *bt, uint64_t now_ms) {
    /* Non-blocking scan completion: bluetoothctl runs in the background and touches the done file. */
    if (bt->scan_inflight) {
        struct stat sst;
        bool done = (stat("/tmp/m0_bt_scan.done", &sst) == 0) ||
                    (now_ms - bt->scan_start_ms) >= 15000ULL;
        if (done) {
            bt->scan_inflight = false;
            bt_hw_load_devices_from_tmp(ui);
            ui->bt_scanning = false;
            ui->bt_scan_timer = 0.0f;
            if (ui->bt_dev_count > 0) {
                snprintf(ui->toast_text, sizeof(ui->toast_text), "发现 %d 台蓝牙设备", ui->bt_dev_count);
            } else {
                snprintf(ui->toast_text, sizeof(ui->toast_text), "未发现蓝牙设备");
            }
            ui->toast_timer = 2.0f;
            ui->dirty = true;
        }
    }

    if (ui->bt_scan_requested) {
        ui->bt_scan_requested = false;
        if (!bt->stack_up) {
            bt->stack_attempted = false;
            bt_hw_start_stack(dac_fd, bt);
        }
        if (!bt->stack_up) {
            ui->bt_scanning = false;
            ui->bt_scan_timer = 0.0f;
            snprintf(ui->toast_text, sizeof(ui->toast_text), "蓝牙芯片未响应");
            ui->toast_timer = 2.0f;
            ui->dirty = true;
            return;
        }
        if (!bt->scan_inflight) {
            (void)system("rm -f /tmp/m0_bt_devs.txt /tmp/m0_bt_scan.done; "
                         "( { printf 'power on\\nagent NoInputNoOutput\\ndefault-agent\\nscan on\\n'; "
                         "sleep 6; "
                         "printf 'paired-devices\\ndevices\\nscan off\\nquit\\n'; } "
                         "| bluetoothctl > /tmp/m0_bt_devs.txt 2>&1; touch /tmp/m0_bt_scan.done ) &");
            bt->scan_inflight = true;
            bt->scan_start_ms = now_ms;
        }
    }

    if (!ui->bt_enabled && !bt->scan_inflight) {
        if (bt->stack_up || bt->stack_attempted || bt->rx_running) {
            bt_hw_stop_stack(srv, dac_fd, ui, st, bt);
        }
        return;
    }
    if (!ui->bt_enabled) return; /* scan in flight with the radio temporarily powered */

    if (!bt->stack_up && !bt->stack_attempted) {
        bt_hw_start_stack(dac_fd, bt);
        /* Only refresh the list from paired-devices when nothing is selected; a tapped
         * scan-only (not yet paired) device must stay selected so the connect can proceed. */
        if (bt->stack_up && ui->bt_paired_idx < 0) {
            (void)system("printf 'paired-devices\\nquit\\n' | bluetoothctl > /tmp/m0_bt_devs.txt 2>&1");
            bt_hw_load_devices_from_tmp(ui);
        }
    }

    /* Fix 41: locked standby with BT on but no active link -> power the BT rail off after 60 s. */
    {
        bool link = bt_is_valid_mac(bt->connected_mac);
        if (ui->bt_enabled && !link && !bt->scan_inflight && !ui->bt_scanning) {
            if (!ui->screen_locked) {
                bt->idle_since_ms = 0;
            } else if (bt->idle_since_ms == 0) {
                bt->idle_since_ms = now_ms;
            } else if (bt_should_auto_off(ui->screen_locked, link, bt->scan_inflight,
                                          now_ms - bt->idle_since_ms)) {
                fprintf(stdout, "[BT] locked idle 60s without link -> power off BT rail\n");
                ui->bt_enabled = false;
                ui->bt_connecting = false;
                ui->bt_connected = false;
                bt->idle_since_ms = 0;
                ui->dirty = true;
            }
        } else {
            bt->idle_since_ms = 0;
        }
    }

    if ((int)ui->bt_codec != bt->last_codec) {
        bt->last_codec = (int)ui->bt_codec;
        char dcmd[280];
        if (bt_format_codec_dbus_cmd(dcmd, sizeof(dcmd), bt->last_codec)) {
            (void)system(dcmd);
            fprintf(stdout, "[BT] codec=%d applied via D-Bus shanling.bluez SetCodecPriority\n", bt->last_codec);
        }
    }

    if ((int)ui->bt_mode != bt->last_mode || ui->bt_paired_idx != bt->last_paired_idx) {
        bt->last_mode = (int)ui->bt_mode;
        bt->last_paired_idx = ui->bt_paired_idx;
        if (ui->bt_paired_idx < 0) {
            bt->connected_mac[0] = '\0';
            bt->poll_inflight = false;
            bt->disc_strikes = 0;
            ui->bt_connecting = false;
            ui->bt_connected = false;
            if (bt->rx_running) {
                (void)system("killall -9 usbdacbtplay >/dev/null 2>&1");
                bt->rx_running = false;
            }
            if (srv && srv->client_fd >= 0) {
                char cmd[48];
                if (hci_fmt_outputway(cmd, sizeof(cmd), false)) (void)hci_ipc_send_cmd(srv, cmd, true);
                if (hci_fmt_softvolflag(cmd, sizeof(cmd), !st->has_hw_mixer)) (void)hci_ipc_send_cmd(srv, cmd, true);
            }
        } else {
            /* Switching devices: disconnect the previously linked one first. */
            if (bt_is_valid_mac(bt->connected_mac) && ui->bt_paired_idx < ui->bt_dev_count) {
                const char *newmac = ui->bt_dev_macs[ui->bt_paired_idx];
                if (strcasecmp(bt->connected_mac, newmac) != 0) {
                    char dcmd[96];
                    snprintf(dcmd, sizeof(dcmd),
                             "printf 'disconnect %s\\nquit\\n' | bluetoothctl >/dev/null 2>&1 &",
                             bt->connected_mac);
                    (void)system(dcmd);
                }
            }
            bt_hw_apply_route(srv, ui, st, bt, now_ms);
        }
    }

    /* Connection-state watcher (Fix 40): confirm real Connected: yes, time out failed connects,
     * and keep the verified Fix 38 auto-disconnect when headphones power off. */
    if (bt->stack_up && bt_is_valid_mac(bt->connected_mac)) {
        uint64_t elapsed = now_ms - bt->connect_start_ms;
        if (bt->poll_inflight && (now_ms - bt->last_poll_ms) >= 1000ULL) {
            bt->poll_inflight = false;
            FILE *fp = fopen("/tmp/m0_bt_conn.txt", "rb");
            if (fp) {
                char buf[1024];
                size_t got = fread(buf, 1, sizeof(buf) - 1, fp);
                fclose(fp);
                buf[got] = '\0';
                int cst = bt_parse_connected_status(buf);
                if (cst == 1) {
                    bt->disc_strikes = 0;
                    if (!ui->bt_connected) {
                        ui->bt_connected = true;
                        ui->bt_connecting = false;
                        ui->dirty = true;
                        snprintf(ui->toast_text, sizeof(ui->toast_text), "蓝牙已连接");
                        ui->toast_timer = 1.6f;
                        fprintf(stdout, "[BT] link confirmed -> %s Connected: yes\n", bt->connected_mac);
                    }
                    /* Fix 44: locate the BlueZ MediaTransport1 object once so phone-side
                     * (AVRCP absolute) volume can be polled and applied while connected. */
                    if (!bt->vol_path_ok && !bt->objs_inflight && bt->objs_tries < 3) {
                        (void)system("rm -f /tmp/m0_bt_objs.txt; (dbus-send --system --print-reply "
                                     "--dest=org.bluez / "
                                     "org.freedesktop.DBus.ObjectManager.GetManagedObjects 2>/dev/null "
                                     "| grep -E 'object path|MediaTransport1|/org/bluez/hci0' "
                                     "> /tmp/m0_bt_objs.txt 2>/dev/null) &");
                        bt->objs_inflight = true;
                        bt->objs_start_ms = now_ms;
                        bt->objs_tries++;
                    }
                } else if (cst == 0) {
                    if (ui->bt_connecting) {
                        if (elapsed >= 15000ULL) {
                            char cmd[48];
                            fprintf(stdout, "[BT] connect timeout after %llums -> %s\n",
                                    (unsigned long long)elapsed, bt->connected_mac);
                            if (bt->rx_running) {
                                (void)system("killall -9 usbdacbtplay >/dev/null 2>&1");
                                bt->rx_running = false;
                            }
                            if (srv && srv->client_fd >= 0) {
                                if (hci_fmt_outputway(cmd, sizeof(cmd), false)) (void)hci_ipc_send_cmd(srv, cmd, true);
                                if (hci_fmt_softvolflag(cmd, sizeof(cmd), !st->has_hw_mixer)) (void)hci_ipc_send_cmd(srv, cmd, true);
                            }
                            ui->bt_connecting = false;
                            ui->bt_connected = false;
                            ui->bt_paired_idx = -1;
                            bt->last_paired_idx = -1;
                            bt->connected_mac[0] = '\0';
                            bt->disc_strikes = 0;
                            snprintf(ui->toast_text, sizeof(ui->toast_text), "蓝牙连接失败");
                            ui->toast_timer = 2.0f;
                            ui->dirty = true;
                        }
                    } else if (ui->bt_connected) {
                        bt->disc_strikes++;
                        fprintf(stdout, "[BT] poll %s -> Connected: no (strike %d/2)\n", bt->connected_mac, bt->disc_strikes);
                        if (bt->disc_strikes >= 2) {
                            char cmd[48];
                            fprintf(stdout, "[BT] disconnect detected (%s) -> auto-pause, outputway=0 & BT off\n", bt->connected_mac);
                            if (bt->rx_running) {
                                (void)system("killall -9 usbdacbtplay >/dev/null 2>&1");
                                bt->rx_running = false;
                            }
                            if (srv && srv->client_fd >= 0) {
                                if (ui->playing && hci_fmt_pause(cmd, sizeof(cmd))) (void)hci_ipc_send_cmd(srv, cmd, true);
                                if (hci_fmt_outputway(cmd, sizeof(cmd), false)) (void)hci_ipc_send_cmd(srv, cmd, true);
                                if (hci_fmt_softvolflag(cmd, sizeof(cmd), !st->has_hw_mixer)) (void)hci_ipc_send_cmd(srv, cmd, true);
                            }
                            ui->playing = false;
                            ui->bt_paired_idx = -1;
                            ui->bt_connected = false;
                            ui->bt_connecting = false;
                            ui->bt_enabled = false; /* power down BT rail to save standby battery */
                            bt->last_paired_idx = -1;
                            bt->connected_mac[0] = '\0';
                            bt->disc_strikes = 0;
                            snprintf(ui->toast_text, sizeof(ui->toast_text), "蓝牙耳机已断开");
                            ui->toast_timer = 2.0f;
                            ui->dirty = true;
                        }
                    }
                }
            }
        } else if (!bt->poll_inflight) {
            uint64_t gap = bt_poll_interval_ms(ui->bt_connecting, ui->screen_locked);
            if (elapsed >= 1000ULL && (now_ms - bt->last_poll_ms) >= gap) {
                char qcmd[160];
                snprintf(qcmd, sizeof(qcmd),
                         "rm -f /tmp/m0_bt_conn.txt; (printf 'info %s\\nquit\\n' | bluetoothctl > /tmp/m0_bt_conn.txt 2>&1 &)",
                         bt->connected_mac);
                (void)system(qcmd);
                bt->poll_inflight = true;
                bt->last_poll_ms = now_ms;
            }
        }
    }

    /* Fix 44: phone-side (AVRCP absolute) volume support — resolve the transport object, then
     * poll MediaTransport1.Volume (1 s unlocked / 6 s locked) and apply it as our DAC volume. */
    if (bt->objs_inflight) {
        struct stat ost;
        bool done = (stat("/tmp/m0_bt_objs.txt", &ost) == 0) ||
                    (now_ms - bt->objs_start_ms) >= 5000ULL;
        if (done) {
            bt->objs_inflight = false;
            FILE *fp = fopen("/tmp/m0_bt_objs.txt", "rb");
            if (fp) {
                static char obuf[16384];
                size_t got = fread(obuf, 1, sizeof(obuf) - 1, fp);
                fclose(fp);
                obuf[got] = '\0';
                if (bt_parse_transport_path(obuf, bt->connected_mac, bt->vol_path, sizeof(bt->vol_path))) {
                    bt->vol_path_ok = true;
                    bt->last_avrcp_vol = -1;
                    fprintf(stdout, "[BT] AVRCP transport path=%s\n", bt->vol_path);
                }
            }
        }
    }
    if (bt->vol_path_ok && bt->stack_up && bt_is_valid_mac(bt->connected_mac)) {
        if (bt->vol_inflight) {
            if (now_ms - bt->last_vol_ms >= 300ULL) {
                bt->vol_inflight = false;
                FILE *fp = fopen("/tmp/m0_bt_vol.txt", "rb");
                if (fp) {
                    char vbuf[256];
                    size_t got = fread(vbuf, 1, sizeof(vbuf) - 1, fp);
                    fclose(fp);
                    vbuf[got] = '\0';
                    int av = bt_parse_avrcp_volume(vbuf);
                    if (av >= 0 && av <= 127 && av != bt->last_avrcp_vol) {
                        bt->last_avrcp_vol = av;
                        int vol = (av * 100 + 63) / 127;
                        if (vol > ui->vol_limit) vol = ui->vol_limit;
                        if (vol != ui->volume) {
                            ui->volume = vol;
                            ui->dirty = true;
                            fprintf(stdout, "[BT] AVRCP vol=%d -> %d%%\n", av, vol);
                        }
                    }
                }
            }
        } else if (now_ms - bt->last_vol_ms >= (ui->screen_locked ? 6000ULL : 1000ULL)) {
            char vcmd[320];
            snprintf(vcmd, sizeof(vcmd),
                     "rm -f /tmp/m0_bt_vol.txt; (dbus-send --system --print-reply "
                     "--dest=org.bluez %s org.freedesktop.DBus.Properties.Get "
                     "string:org.bluez.MediaTransport1 string:Volume > /tmp/m0_bt_vol.txt 2>/dev/null) &",
                     bt->vol_path);
            (void)system(vcmd);
            bt->vol_inflight = true;
            bt->last_vol_ms = now_ms;
        }
    }
}
#endif

/* ---- Power Off / Safe Reboot to Rockbox (never writes 0x1a1a recovery magic) ---- */
typedef struct {
    const char *state_path;
    hci_ipc_server *ipc;
    int dac_fd;
    int call_count;
    m0_power_action last_action;
} m0_power_ctx;

static void platform_power_action_cb(void *ctx, m0_power_action action) {
    m0_power_ctx *pc = (m0_power_ctx *)ctx;
    if (pc) {
        pc->call_count++;
        pc->last_action = action;
        if (pc->state_path && pc->state_path[0]) {
            (void)m0_ui_save_state(&g_ui, pc->state_path);
        }
    }
#if defined(M0_PLATFORM_DRYRUN)
    fprintf(stdout, "[POWER][DRYRUN] action=%s (stop ipc + mute + sync skipped in dryrun)\n",
            action == M0_POWER_POWEROFF ? "poweroff" : "reboot-rockbox");
#else
    if (pc && pc->ipc && pc->ipc->client_fd >= 0) {
        char stop_cmd[32];
        if (hci_fmt_stop(stop_cmd, sizeof(stop_cmd))) {
            (void)hci_ipc_send_cmd(pc->ipc, stop_cmd, true);
        }
        uint64_t t0 = monotonic_ms();
        while (monotonic_ms() - t0 < 150ULL) {
            hci_ipc_poll(pc->ipc);
            struct timespec nap = {0, 15000000L};
            (void)nanosleep(&nap, NULL);
        }
        hci_ipc_close(pc->ipc);
    }
    if (pc && pc->dac_fd >= 0) {
        unsigned int mute = 1u;
        (void)ioctl(pc->dac_fd, M0_DAC_IOCTL_SET_MUTE, &mute);
    }
    (void)system("sync");
    if (action == M0_POWER_POWEROFF) {
        fprintf(stdout, "[POWER] executing sync && poweroff\n");
        (void)system("poweroff");
    } else if (action == M0_POWER_REBOOT_ROCKBOX) {
        /* Normal reboot leaves CPM_SCRATCH != 0x1a1a -> dual-boot bootloader defaults to Rockbox. */
        fprintf(stdout, "[POWER] executing sync && reboot (return to Rockbox bootloader)\n");
        (void)system("reboot");
    }
    g_running = 0;
#endif
}

/* ---- Runtime Embedded Cover Art Decoder (libjpeg.so.7 + libpng12.so.0 via dlopen) ---- */
typedef struct {
    uint8_t mgr[136]; /* IJG jpeg-7 jpeg_error_mgr fits in 136 bytes (MIPS32 O32) */
    jmp_buf jmp;
} m0_jpeg_err_wrap;

static void m0_jpeg_error_exit(void *cinfo) {
    m0_jpeg_err_wrap *w = (m0_jpeg_err_wrap *)(*(void **)cinfo);
    longjmp(w->jmp, 1);
}

/* Streaming center-square-crop resampler:
 * - Downscale (crop >= dst_size): pure integer box/area accumulator (crisp anti-aliased text/lines!)
 * - Upscale   (crop <  dst_size): pure integer Q8 bilinear interpolation (smooth, no blockiness!)
 * Only uses a few KB of temporary row buffers — safe on 64 MB RAM X1000E. */
typedef struct {
    int src_w;
    int src_h;
    int comps;
    int dst_size;
    int crop;
    int x0;
    int y0;
    int upscale;
    int cur_dy;
    uint32_t *acc_rgb;   /* dst_size * 3 (downscale) */
    uint32_t *acc_cnt;   /* dst_size (downscale) */
    uint8_t *row_prev;   /* dst_size * 3 (upscale) */
    uint8_t *row_cur;    /* dst_size * 3 (upscale) */
    int prev_sy;
    int cur_sy;
    uint32_t *out_argb;
} m0_cover_resampler;

static void resampler_sample_pixel(const uint8_t *row, int sx, int comps,
                                   uint32_t *or_, uint32_t *og_, uint32_t *ob_) {
    const uint8_t *p = row + sx * comps;
    uint32_t r = p[0];
    uint32_t g = (comps >= 3) ? p[1] : p[0];
    uint32_t b = (comps >= 3) ? p[2] : p[0];
    if (comps == 4 && p[3] < 255u) {
        uint32_t a = p[3];
        r = (r * a + 127u) / 255u;
        g = (g * a + 127u) / 255u;
        b = (b * a + 127u) / 255u;
    }
    *or_ = r; *og_ = g; *ob_ = b;
}

static bool resampler_init(m0_cover_resampler *rs, int src_w, int src_h, int comps,
                           int dst_size, uint32_t *out_argb) {
    memset(rs, 0, sizeof(*rs));
    if (src_w <= 0 || src_h <= 0 || dst_size <= 0 || !out_argb) return false;
    rs->src_w = src_w;
    rs->src_h = src_h;
    rs->comps = comps;
    rs->dst_size = dst_size;
    rs->crop = (src_w < src_h) ? src_w : src_h;
    rs->x0 = (src_w - rs->crop) / 2;
    rs->y0 = (src_h - rs->crop) / 2;
    rs->upscale = (rs->crop < dst_size) ? 1 : 0;
    rs->cur_dy = 0;
    rs->prev_sy = -1;
    rs->cur_sy = -1;
    rs->out_argb = out_argb;
    if (rs->upscale) {
        rs->row_prev = (uint8_t *)calloc((size_t)dst_size * 3u, 1u);
        rs->row_cur = (uint8_t *)calloc((size_t)dst_size * 3u, 1u);
        if (!rs->row_prev || !rs->row_cur) {
            free(rs->row_prev); free(rs->row_cur);
            memset(rs, 0, sizeof(*rs));
            return false;
        }
    } else {
        rs->acc_rgb = (uint32_t *)calloc((size_t)dst_size * 3u, sizeof(uint32_t));
        rs->acc_cnt = (uint32_t *)calloc((size_t)dst_size, sizeof(uint32_t));
        if (!rs->acc_rgb || !rs->acc_cnt) {
            free(rs->acc_rgb); free(rs->acc_cnt);
            memset(rs, 0, sizeof(*rs));
            return false;
        }
    }
    return true;
}

static void resampler_free(m0_cover_resampler *rs) {
    free(rs->acc_rgb);
    free(rs->acc_cnt);
    free(rs->row_prev);
    free(rs->row_cur);
    memset(rs, 0, sizeof(*rs));
}

static void resampler_flush_downscale_row(m0_cover_resampler *rs, int dy) {
    uint32_t *drow = rs->out_argb + dy * rs->dst_size;
    for (int dx = 0; dx < rs->dst_size; dx++) {
        uint32_t cnt = rs->acc_cnt[dx];
        if (cnt == 0) cnt = 1;
        uint32_t r = (rs->acc_rgb[dx * 3 + 0] + cnt / 2u) / cnt;
        uint32_t g = (rs->acc_rgb[dx * 3 + 1] + cnt / 2u) / cnt;
        uint32_t b = (rs->acc_rgb[dx * 3 + 2] + cnt / 2u) / cnt;
        if (r > 255u) r = 255u;
        if (g > 255u) g = 255u;
        if (b > 255u) b = 255u;
        drow[dx] = 0xFF000000u | (r << 16) | (g << 8) | b;
        rs->acc_rgb[dx * 3 + 0] = 0;
        rs->acc_rgb[dx * 3 + 1] = 0;
        rs->acc_rgb[dx * 3 + 2] = 0;
        rs->acc_cnt[dx] = 0;
    }
}

static void resampler_horiz_bilinear(const m0_cover_resampler *rs, const uint8_t *row, uint8_t *dst_rgb) {
    int max_x = rs->crop - 1;
    for (int dx = 0; dx < rs->dst_size; dx++) {
        int q8 = (rs->dst_size > 1) ? ((dx * max_x * 256) / (rs->dst_size - 1)) : 0;
        int lx = q8 >> 8;
        int fx = q8 & 255;
        int lx1 = (lx < max_x) ? (lx + 1) : lx;
        uint32_t r0, g0, b0, r1, g1, b1;
        resampler_sample_pixel(row, rs->x0 + lx, rs->comps, &r0, &g0, &b0);
        resampler_sample_pixel(row, rs->x0 + lx1, rs->comps, &r1, &g1, &b1);
        int ifx = 256 - fx;
        dst_rgb[dx * 3 + 0] = (uint8_t)((r0 * (uint32_t)ifx + r1 * (uint32_t)fx + 128u) >> 8);
        dst_rgb[dx * 3 + 1] = (uint8_t)((g0 * (uint32_t)ifx + g1 * (uint32_t)fx + 128u) >> 8);
        dst_rgb[dx * 3 + 2] = (uint8_t)((b0 * (uint32_t)ifx + b1 * (uint32_t)fx + 128u) >> 8);
    }
}

static void resampler_push_row(m0_cover_resampler *rs, int sy, const uint8_t *row) {
    if (!rs->out_argb || rs->cur_dy >= rs->dst_size) return;
    if (sy < rs->y0 || sy >= rs->y0 + rs->crop) return;
    int cy = sy - rs->y0;
    if (!rs->upscale) {
        int target_dy = (cy * rs->dst_size) / rs->crop;
        if (target_dy >= rs->dst_size) target_dy = rs->dst_size - 1;
        if (target_dy > rs->cur_dy) {
            resampler_flush_downscale_row(rs, rs->cur_dy);
            rs->cur_dy++;
            while (rs->cur_dy < target_dy) {
                /* Guard for rounding gaps (never hits in downscale, keeps output gap-free) */
                memcpy(rs->out_argb + rs->cur_dy * rs->dst_size,
                       rs->out_argb + (rs->cur_dy - 1) * rs->dst_size,
                       (size_t)rs->dst_size * sizeof(uint32_t));
                rs->cur_dy++;
            }
        }
        /* Horizontal area/box average across [sx0, sx1) covering each dst column (32-bit fast on MIPS32r2) */
        for (int dx = 0; dx < rs->dst_size; dx++) {
            int sx0 = rs->x0 + (dx * rs->crop) / rs->dst_size;
            int sx1 = rs->x0 + ((dx + 1) * rs->crop) / rs->dst_size;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            if (sx1 > rs->x0 + rs->crop) sx1 = rs->x0 + rs->crop;
            for (int sx = sx0; sx < sx1; sx++) {
                uint32_t r, g, b;
                resampler_sample_pixel(row, sx, rs->comps, &r, &g, &b);
                rs->acc_rgb[dx * 3 + 0] += r;
                rs->acc_rgb[dx * 3 + 1] += g;
                rs->acc_rgb[dx * 3 + 2] += b;
                rs->acc_cnt[dx]++;
            }
        }
        if (cy == rs->crop - 1 && rs->cur_dy < rs->dst_size) {
            resampler_flush_downscale_row(rs, rs->cur_dy);
            rs->cur_dy++;
        }
    } else {
        /* Upscale streaming Q8 bilinear */
        if (rs->cur_sy < 0) {
            resampler_horiz_bilinear(rs, row, rs->row_cur);
            memcpy(rs->row_prev, rs->row_cur, (size_t)rs->dst_size * 3u);
            rs->prev_sy = cy;
            rs->cur_sy = cy;
        } else {
            memcpy(rs->row_prev, rs->row_cur, (size_t)rs->dst_size * 3u);
            rs->prev_sy = rs->cur_sy;
            resampler_horiz_bilinear(rs, row, rs->row_cur);
            rs->cur_sy = cy;
        }
        int max_y = rs->crop - 1;
        while (rs->cur_dy < rs->dst_size) {
            int q8 = (rs->dst_size > 1) ? ((rs->cur_dy * max_y * 256) / (rs->dst_size - 1)) : 0;
            int ly = q8 >> 8;
            int fy = q8 & 255;
            if (ly >= rs->cur_sy && cy < max_y) break;
            int ify = 256 - fy;
            const uint8_t *r0 = (ly < rs->prev_sy) ? rs->row_prev : ((ly == rs->prev_sy) ? rs->row_prev : rs->row_cur);
            const uint8_t *r1 = (ly + 1 <= rs->prev_sy) ? rs->row_prev : rs->row_cur;
            uint32_t *drow = rs->out_argb + rs->cur_dy * rs->dst_size;
            for (int dx = 0; dx < rs->dst_size; dx++) {
                uint32_t r = ((uint32_t)r0[dx * 3 + 0] * (uint32_t)ify + (uint32_t)r1[dx * 3 + 0] * (uint32_t)fy + 128u) >> 8;
                uint32_t g = ((uint32_t)r0[dx * 3 + 1] * (uint32_t)ify + (uint32_t)r1[dx * 3 + 1] * (uint32_t)fy + 128u) >> 8;
                uint32_t b = ((uint32_t)r0[dx * 3 + 2] * (uint32_t)ify + (uint32_t)r1[dx * 3 + 2] * (uint32_t)fy + 128u) >> 8;
                drow[dx] = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
            rs->cur_dy++;
        }
    }
}

static bool decode_jpeg_mem_dlopen(const uint8_t *data, size_t len, uint32_t *out_argb, int dst_size) {
    static void *lib = NULL;
    static bool tried = false;
    static void *(*fn_std_err)(void *);
    static void (*fn_create)(void *, int, size_t);
    static void (*fn_destroy)(void *);
    static void (*fn_stdio_src)(void *, FILE *);
    static int (*fn_read_hdr)(void *, int);
    static int (*fn_start)(void *);
    static unsigned int (*fn_read_scan)(void *, uint8_t **, unsigned int);
    static int (*fn_finish)(void *);

    if (!tried) {
        tried = true;
        lib = dlopen("libjpeg.so.7", RTLD_LAZY);
        if (lib) {
            fn_std_err = dlsym(lib, "jpeg_std_error");
            fn_create = dlsym(lib, "jpeg_CreateDecompress");
            fn_destroy = dlsym(lib, "jpeg_destroy_decompress");
            fn_stdio_src = dlsym(lib, "jpeg_stdio_src");
            fn_read_hdr = dlsym(lib, "jpeg_read_header");
            fn_start = dlsym(lib, "jpeg_start_decompress");
            fn_read_scan = dlsym(lib, "jpeg_read_scanlines");
            fn_finish = dlsym(lib, "jpeg_finish_decompress");
        }
    }
#if !defined(__mips__)
    /* Machine-verified struct offsets below are exact for M0 Pro MIPS32 O32 libjpeg.so.7.0.0. */
    (void)data; (void)len; (void)out_argb; (void)dst_size;
    (void)m0_jpeg_error_exit;
    (void)fn_std_err; (void)fn_create; (void)fn_destroy; (void)fn_stdio_src;
    (void)fn_read_hdr; (void)fn_start; (void)fn_read_scan; (void)fn_finish;
    return false;
#else
    if (!lib || !fn_std_err || !fn_create || !fn_destroy || !fn_stdio_src ||
        !fn_read_hdr || !fn_start || !fn_read_scan || !fn_finish) {
        return false;
    }
    FILE *fp = fmemopen((void *)data, len, "rb");
    if (!fp) return false;

    /* Verified directly from stock /usr/lib/libjpeg.so.7.0.0:
     * JPEG_LIB_VERSION=70 (0x46), sizeof(jpeg_decompress_struct)=472 (0x1d8),
     * err=0x00, image_width=0x1c, image_height=0x20, out_color_space=0x2c,
     * scale_num=0x30, scale_denom=0x34, output_width=0x70, output_height=0x74,
     * output_components=0x7c. */
    uint8_t cinfo[472];
    memset(cinfo, 0, sizeof(cinfo));
    m0_jpeg_err_wrap jerr;
    memset(&jerr, 0, sizeof(jerr));
    *(void **)(cinfo + 0x00) = fn_std_err(jerr.mgr);
    *(void (**)(void *))(jerr.mgr + 0x00) = m0_jpeg_error_exit;

    uint8_t *volatile scanline = NULL;
    if (setjmp(jerr.jmp)) {
        free((void *)scanline);
        fn_destroy(cinfo);
        fclose(fp);
        return false;
    }

    fn_create(cinfo, 70, 472);
    fn_stdio_src(cinfo, fp);
    if (fn_read_hdr(cinfo, 1) != 1) {
        fn_destroy(cinfo);
        fclose(fp);
        return false;
    }

    uint32_t iw = *(uint32_t *)(cinfo + 0x1c);
    uint32_t ih = *(uint32_t *)(cinfo + 0x20);
    uint32_t min_dim = iw < ih ? iw : ih;
    uint32_t denom = 1;
    if (min_dim >= (uint32_t)(dst_size * 8)) denom = 8;
    else if (min_dim >= (uint32_t)(dst_size * 4)) denom = 4;
    else if (min_dim >= (uint32_t)(dst_size * 2)) denom = 2;
    *(int *)(cinfo + 0x2c) = 2; /* JCS_RGB */
    *(uint32_t *)(cinfo + 0x30) = 1;
    *(uint32_t *)(cinfo + 0x34) = denom;

    if (!fn_start(cinfo)) {
        fn_destroy(cinfo);
        fclose(fp);
        return false;
    }
    uint32_t ow = *(uint32_t *)(cinfo + 0x70);
    uint32_t oh = *(uint32_t *)(cinfo + 0x74);
    int oc = *(int *)(cinfo + 0x7c);
    if (ow == 0 || oh == 0 || (oc != 1 && oc != 3) || ow > 4096 || oh > 4096) {
        fn_destroy(cinfo);
        fclose(fp);
        return false;
    }
    uint8_t *jbuf = (uint8_t *)malloc((size_t)ow * (size_t)oc);
    scanline = jbuf;
    if (!jbuf) {
        fn_destroy(cinfo);
        fclose(fp);
        return false;
    }

    m0_cover_resampler rs;
    if (!resampler_init(&rs, (int)ow, (int)oh, oc, dst_size, out_argb)) {
        free(jbuf);
        fn_destroy(cinfo);
        fclose(fp);
        return false;
    }
    for (uint32_t sy = 0; sy < oh; sy++) {
        uint8_t *rp = jbuf;
        if (fn_read_scan(cinfo, &rp, 1) != 1) break;
        resampler_push_row(&rs, (int)sy, jbuf);
    }
    bool ok_rows = (rs.cur_dy > 0);
    resampler_free(&rs);
    free(jbuf);
    (void)fn_finish(cinfo);
    fn_destroy(cinfo);
    fclose(fp);
    return ok_rows;
#endif
}

typedef struct {
    const uint8_t *data;
    size_t len;
    size_t pos;
} m0_png_mem;

static void (*g_png_error_fn)(void *, const char *) = NULL;
static void *(*g_png_get_io_ptr)(void *) = NULL;

static void m0_png_read_cb(void *png_ptr, uint8_t *out, size_t nbytes) {
    if (!g_png_get_io_ptr) return;
    m0_png_mem *m = (m0_png_mem *)g_png_get_io_ptr(png_ptr);
    if (!m || m->pos > m->len || nbytes > m->len - m->pos) {
        if (g_png_error_fn) g_png_error_fn(png_ptr, "EOF");
        return;
    }
    memcpy(out, m->data + m->pos, nbytes);
    m->pos += nbytes;
}

static bool decode_png_mem_dlopen(const uint8_t *data, size_t len, uint32_t *out_argb, int dst_size) {
    static void *lib = NULL;
    static bool tried = false;
    static void *(*fn_create_read)(const char *, void *, void *, void *);
    static void *(*fn_create_info)(void *);
    static void (*fn_destroy)(void **, void **, void **);
    static void (*fn_set_read)(void *, void *, void (*)(void *, uint8_t *, size_t));
    static void (*fn_read_info)(void *, void *);
    static uint32_t (*fn_get_ihdr)(void *, void *, uint32_t *, uint32_t *, int *, int *, int *, int *, int *);
    static void (*fn_strip16)(void *);
    static void (*fn_pal_rgb)(void *);
    static void (*fn_gray_rgb)(void *);
    static void (*fn_exp_gray)(void *);
    static void (*fn_trns)(void *);
    static void (*fn_filler)(void *, uint32_t, int);
    static int (*fn_interlace)(void *);
    static void (*fn_update_info)(void *, void *);
    static void (*fn_read_row)(void *, uint8_t *, uint8_t *);
    static jmp_buf *(*fn_jmpbuf)(void *);

    if (!tried) {
        tried = true;
        lib = dlopen("libpng12.so.0", RTLD_LAZY);
        if (lib) {
            fn_create_read = dlsym(lib, "png_create_read_struct");
            fn_create_info = dlsym(lib, "png_create_info_struct");
            fn_destroy = dlsym(lib, "png_destroy_read_struct");
            fn_set_read = dlsym(lib, "png_set_read_fn");
            fn_read_info = dlsym(lib, "png_read_info");
            fn_get_ihdr = dlsym(lib, "png_get_IHDR");
            fn_strip16 = dlsym(lib, "png_set_strip_16");
            fn_pal_rgb = dlsym(lib, "png_set_palette_to_rgb");
            fn_gray_rgb = dlsym(lib, "png_set_gray_to_rgb");
            fn_exp_gray = dlsym(lib, "png_set_expand_gray_1_2_4_to_8");
            fn_trns = dlsym(lib, "png_set_tRNS_to_alpha");
            fn_filler = dlsym(lib, "png_set_filler");
            fn_interlace = dlsym(lib, "png_set_interlace_handling");
            fn_update_info = dlsym(lib, "png_read_update_info");
            fn_read_row = dlsym(lib, "png_read_row");
            fn_jmpbuf = dlsym(lib, "png_set_longjmp_fn");
            g_png_get_io_ptr = dlsym(lib, "png_get_io_ptr");
            g_png_error_fn = dlsym(lib, "png_error");
        }
    }
    if (!lib || !fn_create_read || !fn_create_info || !fn_destroy || !fn_set_read ||
        !fn_read_info || !fn_get_ihdr || !fn_read_row || !g_png_get_io_ptr) {
        fprintf(stdout, "[Cover][PNG] dlopen/dlsym missing (lib=%p)\n", lib);
        return false;
    }

    void *png = fn_create_read("1.2.37", NULL, NULL, NULL);
    if (!png) {
        fprintf(stdout, "[Cover][PNG] png_create_read_struct failed\n");
        return false;
    }
    void *info = fn_create_info(png);
    if (!info) {
        fn_destroy(&png, NULL, NULL);
        return false;
    }
    uint8_t *volatile row_buf = NULL;
    /* Note: libpng12's png_jmpbuf macro is *(jmp_buf *)png; png_set_longjmp_fn is absent in 1.2. */
    jmp_buf *jb = fn_jmpbuf ? fn_jmpbuf(png) : (jmp_buf *)png;
    if (setjmp(*jb)) {
        fprintf(stdout, "[Cover][PNG] libpng longjmp error\n");
        free((void *)row_buf);
        fn_destroy(&png, &info, NULL);
        return false;
    }

    m0_png_mem mem = {data, len, 0};
    fn_set_read(png, &mem, m0_png_read_cb);
    fn_read_info(png, info);

    uint32_t w = 0, h = 0;
    int bit_depth = 0, color_type = 0, interlace = 0;
    if (!fn_get_ihdr(png, info, &w, &h, &bit_depth, &color_type, &interlace, NULL, NULL) ||
        w == 0 || h == 0 || w > 4096 || h > 4096) {
        fn_destroy(&png, &info, NULL);
        return false;
    }
    if (bit_depth == 16 && fn_strip16) fn_strip16(png);
    if (color_type == 3 && fn_pal_rgb) fn_pal_rgb(png); /* palette */
    if (color_type == 0 && bit_depth < 8 && fn_exp_gray) fn_exp_gray(png);
    if ((color_type == 0 || color_type == 4) && fn_gray_rgb) fn_gray_rgb(png);
    if (fn_trns) fn_trns(png);
    if (fn_filler) fn_filler(png, 0xFFu, 1); /* PNG_FILLER_AFTER -> RGBA */
    int passes = (interlace != 0 && fn_interlace) ? fn_interlace(png) : 1;
    if (passes > 1) {
        /* Skip interlaced PNG cleanly to avoid full-image temp buffer on 64MB device */
        fprintf(stdout, "[Cover][PNG] skip interlaced %ux%u (passes=%d)\n", w, h, passes);
        fn_destroy(&png, &info, NULL);
        return false;
    }
    if (fn_update_info) fn_update_info(png, info);

    uint8_t *pbuf = (uint8_t *)malloc((size_t)w * 4u);
    row_buf = pbuf;
    if (!pbuf) {
        fn_destroy(&png, &info, NULL);
        return false;
    }
    m0_cover_resampler rs;
    if (!resampler_init(&rs, (int)w, (int)h, 4, dst_size, out_argb)) {
        free(pbuf);
        fn_destroy(&png, &info, NULL);
        return false;
    }
    for (uint32_t sy = 0; sy < h; sy++) {
        fn_read_row(png, pbuf, NULL);
        resampler_push_row(&rs, (int)sy, pbuf);
    }
    bool ok_rows = (rs.cur_dy > 0);
    resampler_free(&rs);
    free(pbuf);
    fn_destroy(&png, &info, NULL);
    return ok_rows;
}

static bool dummy_queue_cover_loader(void *ctx, const char *path, uint32_t *out, int dst_size) {
    int *hits = (int *)ctx;
    if (!path || !out || dst_size <= 0) return false;
    uint32_t col = 0xFFFF0000u;
    if (strstr(path, "Aaa_")) { col = 0xFF00E000u; if (hits) hits[1]++; }
    else if (strstr(path, "Mmm_")) { col = 0xFF0060FFu; if (hits) hits[0]++; }
    else if (strstr(path, "Zzz_")) { col = 0xFFFF3030u; if (hits) hits[2]++; }
    else return false;
    int total = dst_size * dst_size;
    for (int i = 0; i < total; i++) out[i] = col;
    return true;
}

static bool platform_load_cover(void *ctx, const char *audio_path, uint32_t *out_argb, int dst_size) {
    (void)ctx;
    if (!audio_path || !audio_path[0] || !out_argb || dst_size <= 0) return false;
    m0_pic_span sp;
    if (!m0_tag_find_picture_in_file(audio_path, &sp)) {
        fprintf(stdout, "[Cover] %s -> none\n", audio_path);
        return false;
    }
    if (sp.data_len < 16 || sp.data_len > M0_COVER_MAX_BYTES) {
        fprintf(stdout, "[Cover] %s -> skip size=%u\n", audio_path, sp.data_len);
        return false;
    }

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
    if (sp.format == M0_PIC_JPEG) {
        ok = decode_jpeg_mem_dlopen(buf, sp.data_len, out_argb, dst_size);
    } else if (sp.format == M0_PIC_PNG) {
        ok = decode_png_mem_dlopen(buf, sp.data_len, out_argb, dst_size);
    }
    free(buf);
    fprintf(stdout, "[Cover] %s fmt=%s bytes=%u -> %s\n",
            audio_path,
            sp.format == M0_PIC_JPEG ? "JPEG" : (sp.format == M0_PIC_PNG ? "PNG" : "NONE"),
            sp.data_len, ok ? "OK" : "fallback");
    return ok;
}

static void poll_battery_status(m0_ui *ui) {
    char buf[64];
    if (read_sysfs_line(M0_SYS_BAT_CAP, buf, sizeof(buf)) ||
        read_sysfs_line(M0_SYS_CW2015_CAP, buf, sizeof(buf))) {
        int pct = atoi(buf);
        if (pct >= 0 && pct <= 100) ui->battery_pct = pct;
    }
    if (read_sysfs_line(M0_SYS_BAT_STATUS, buf, sizeof(buf))) {
        ui->charging = (strstr(buf, "Charging") != NULL);
    } else if (read_sysfs_line(M0_SYS_BQ25890_CHG, buf, sizeof(buf))) {
        ui->charging = (atoi(buf) != 0);
    }
}

static void apply_backlight(const m0_ui *ui, int *last_bl) {
    int target = ui->screen_locked ? 0 : (int)(ui->brightness * 255.0f + 0.5f);
    if (target < 0) target = 0;
    if (target > 255) target = 255;
    /* Fix 42: hard floor while awake so the panel can never be driven to a black level. */
    if (!ui->screen_locked && target < 48) target = 48;
    if (target == *last_bl) return;
    if (write_sysfs_int(M0_SYS_BACKLIGHT, target)) {
        *last_bl = target;
    }
}

static const char *pick_state_path(void) {
    if (access("/mnt/data", W_OK) == 0) return M0_STATE_PATH_DATA;
    if (access("/mnt/mmc", W_OK) == 0) return M0_STATE_PATH_FALLBACK;
    return "m0pro-ui-state.bin";
}

static const char *pick_lib_cache_path(void) {
    if (access("/mnt/data", W_OK) == 0) return M0_LIB_CACHE_DATA;
    if (access("/mnt/mmc", W_OK) == 0) return M0_LIB_CACHE_FALLBACK;
    return "m0pro-lib.idx";
}

static const char *pick_meta_cache_path(void) {
    if (access("/mnt/data", W_OK) == 0) return M0_META_CACHE_DATA;
    if (access("/mnt/mmc", W_OK) == 0) return M0_META_CACHE_FALLBACK;
    return "m0pro-lib-meta.idx";
}

#if defined(__linux__) && !defined(M0_PLATFORM_DRYRUN)
typedef struct {
    int fb_fd;
    int dac_fd;
    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;
    uint8_t *fb_map;
    size_t fb_size;
    int ev_fds[M0_MAX_EVENT_FDS];
    int ev_nums[M0_MAX_EVENT_FDS];
    int ev_count;
} linux_hw;

static void hw_open_dac(linux_hw *hw, int init_vol_0_100, bool init_high_gain,
                        int init_filter, int init_balance) {
    hw->dac_fd = open(M0_DEV_SHANLING_DAC, O_RDWR);
    fprintf(stdout, "[DAC] open %s (O_RDWR) -> fd=%d errno=%d (%s)\n",
            M0_DEV_SHANLING_DAC, hw->dac_fd,
            hw->dac_fd >= 0 ? 0 : errno,
            hw->dac_fd >= 0 ? "OK" : strerror(errno));
    if (hw->dac_fd >= 0) {
        /* Exact verified kernel init sequence (vmlinux 0x80389128 -> 0x80388a4c):
         * MUST call outputmode=1 (SE 3.5mm) FIRST because ES9219_dac_pwr(1) is a NO-OP at mode=0! */
        unsigned int out_mode = 1u;
        int om_rc = ioctl(hw->dac_fd, M0_DAC_IOCTL_OUTPUT_MODE, &out_mode);
        fprintf(stdout, "[DAC] outputmode(1=SE) rc=%d errno=%d\n", om_rc, om_rc == 0 ? 0 : errno);
        unsigned int pwr_on = 1u;
        int prc = ioctl(hw->dac_fd, M0_DAC_IOCTL_DAC_PWR, &pwr_on);
        fprintf(stdout, "[DAC] dacpwr(1) rc=%d errno=%d\n", prc, prc == 0 ? 0 : errno);
        if (init_high_gain) {
            unsigned int mute = 1u;
            (void)ioctl(hw->dac_fd, M0_DAC_IOCTL_SET_MUTE, &mute);
            unsigned int g = 1u;
            int grc = ioctl(hw->dac_fd, M0_DAC_IOCTL_SET_GAIN, &g);
            fprintf(stdout, "[DAC] init set_gain=1 rc=%d errno=%d\n", grc, grc == 0 ? 0 : errno);
        }
        hw_dac_set_filter(hw->dac_fd, init_filter);
        struct timespec wait_pwr = {0, 30000000L};
        (void)nanosleep(&wait_pwr, NULL);
        hw_dac_set_volume_and_mute(hw->dac_fd, init_vol_0_100, init_balance);
        (void)system("dmesg | grep -iE 'ES92|outputmode|dacpwr|mute|aldo|gain|filter' | tail -15 2>&1 || true");
    }
}

static bool hw_open_fb(linux_hw *hw) {
    hw->fb_fd = open(M0_DEV_FB0, O_RDWR);
    if (hw->fb_fd < 0) {
        fprintf(stderr, "[FB] open %s failed: %s\n", M0_DEV_FB0, strerror(errno));
        return false;
    }
    if (ioctl(hw->fb_fd, FBIOGET_VSCREENINFO, &hw->vinfo) != 0 ||
        ioctl(hw->fb_fd, FBIOGET_FSCREENINFO, &hw->finfo) != 0) {
        fprintf(stderr, "[FB] ioctl FBIOGET_*SCREENINFO failed: %s\n", strerror(errno));
        close(hw->fb_fd);
        hw->fb_fd = -1;
        return false;
    }
    hw->fb_size = hw->finfo.smem_len;
    hw->fb_map = (uint8_t *)mmap(NULL, hw->fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, hw->fb_fd, 0);
    if (hw->fb_map == MAP_FAILED) {
        fprintf(stderr, "[FB] mmap failed: %s\n", strerror(errno));
        hw->fb_map = NULL;
        close(hw->fb_fd);
        hw->fb_fd = -1;
        return false;
    }
    fprintf(stdout, "[FB] Ready %ux%u (virt %ux%u) %ubpp stride=%u smem=%u R=%u/%u G=%u/%u B=%u/%u\n",
            hw->vinfo.xres, hw->vinfo.yres,
            hw->vinfo.xres_virtual, hw->vinfo.yres_virtual,
            hw->vinfo.bits_per_pixel, hw->finfo.line_length, hw->finfo.smem_len,
            hw->vinfo.red.offset, hw->vinfo.red.length,
            hw->vinfo.green.offset, hw->vinfo.green.length,
            hw->vinfo.blue.offset, hw->vinfo.blue.length);
    (void)ioctl(hw->fb_fd, FBIOBLANK, FB_BLANK_UNBLANK);
    hw->vinfo.xoffset = 0;
    hw->vinfo.yoffset = 0;
    hw->vinfo.activate = FB_ACTIVATE_NOW;
    return true;
}

static void hw_open_inputs(linux_hw *hw) {
    hw->ev_count = 0;
    for (int i = 0; i < M0_MAX_EVENT_FDS; i++) {
        char path[32];
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        char name[128] = {0};
        (void)ioctl(fd, EVIOCGNAME(sizeof(name)), name);
        fprintf(stdout, "[Input] %s -> \"%s\"\n", path, name);
        hw->ev_nums[hw->ev_count] = i;
        hw->ev_fds[hw->ev_count++] = fd;
    }
}

static void apply_panel_blank(linux_hw *hw, bool blank, int *last_blank) {
    if (!hw || hw->fb_fd < 0 || !last_blank) return;
    if (*last_blank == 2) return; /* FBIOBLANK unsupported on this driver */
    int want = blank ? 1 : 0;
    if (*last_blank == want) return;
    int arg = blank ? FB_BLANK_POWERDOWN : FB_BLANK_UNBLANK;
    uint64_t t0 = monotonic_ms();
    int rc = ioctl(hw->fb_fd, FBIOBLANK, arg);
    uint64_t took_ms = monotonic_ms() - t0;
    if (rc == 0) {
        *last_blank = want;
        fprintf(stdout, "[FB] panel %s (FBIOBLANK=%d, %llums)\n",
                blank ? "POWERDOWN" : "UNBLANK", arg, (unsigned long long)took_ms);
    } else {
        *last_blank = 2;
        fprintf(stdout, "[FB] FBIOBLANK not supported rc=%d errno=%d -> backlight-only sleep\n",
                rc, errno);
    }
}

/* Fix 41 diagnostics: utime+stime ticks of a process found by /proc/<pid>/comm (hciplayer idle CPU). */
static long proc_pid_cpu_ticks(const char *comm_name) {
    DIR *d = opendir("/proc");
    if (!d) return -1;
    struct dirent *de;
    char path[64], buf[512], comm[32];
    while ((de = readdir(d)) != NULL) {
        if (!isdigit((unsigned char)de->d_name[0])) continue;
        snprintf(path, sizeof(path), "/proc/%s/stat", de->d_name);
        FILE *fp = fopen(path, "rb");
        if (!fp) continue;
        size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
        fclose(fp);
        buf[n] = '\0';
        char *lp = strchr(buf, '(');
        char *rp = strrchr(buf, ')');
        if (!lp || !rp || rp <= lp) continue;
        size_t cl = (size_t)(rp - lp - 1);
        if (cl >= sizeof(comm)) cl = sizeof(comm) - 1;
        memcpy(comm, lp + 1, cl);
        comm[cl] = '\0';
        if (strcmp(comm, comm_name) == 0) {
            /* After ") " come state(field 3), ppid(4) ... utime(14), stime(15). */
            char *p = rp + 2;
            long vals[16];
            int idx = 0;
            char *tok = strtok(p, " ");
            while (tok && idx < 16) { vals[idx++] = atol(tok); tok = strtok(NULL, " "); }
            long ticks = (idx > 12) ? (vals[11] + vals[12]) : -1;
            closedir(d);
            return ticks;
        }
    }
    closedir(d);
    return -1;
}

static uint32_t fb565_quick_hash_rows(const uint16_t *fb565, int y0, int y1) {
    /* Seed with dirty span so partial vs full hash never collide; sample every 3rd word. */
    uint32_t h = 2166136261u ^ ((uint32_t)y0 << 16) ^ (uint32_t)y1;
    int start = y0 * M0_W;
    int end = y1 * M0_W;
    for (int i = start; i < end; i += 3) {
        h ^= (uint32_t)fb565[i];
        h *= 16777619u;
    }
    return h;
}

static void hw_blit(linux_hw *hw, const m0_gfx *g, bool force_pan) {
    static bool pan_logged = false;
    static uint32_t last_hash = 0;
    static bool has_last = false;
    if (!hw->fb_map || !g) return;

    uint32_t w = hw->vinfo.xres < M0_W ? hw->vinfo.xres : M0_W;
    uint32_t h = hw->vinfo.yres < M0_H ? hw->vinfo.yres : M0_H;
    int y0 = 0;
    int y1 = (int)h;
    /* Safe single-page (yoffset=0) dirty-row blit: untouched rows remain intact on page 0. */
    if (!force_pan && has_last && g->dirty_y0 >= 0 && g->dirty_y1 <= (int)h && g->dirty_y0 < g->dirty_y1) {
        y0 = g->dirty_y0;
        y1 = g->dirty_y1;
    }

    uint32_t hval = fb565_quick_hash_rows(g->fb565, y0, y1);
    if (!force_pan && has_last && hval == last_hash) {
        return; /* Frame unchanged: skip memory copy & FBIOPAN_DISPLAY DMA kick */
    }
    has_last = true;
    last_hash = hval;

    if (hw->vinfo.bits_per_pixel == 16) {
        if (w == M0_W && hw->finfo.line_length == M0_W * sizeof(uint16_t)) {
            memcpy(hw->fb_map + (size_t)y0 * hw->finfo.line_length,
                   g->fb565 + y0 * M0_W,
                   (size_t)(y1 - y0) * (size_t)M0_W * sizeof(uint16_t));
        } else {
            for (int y = y0; y < y1; y++) {
                memcpy(hw->fb_map + (size_t)y * hw->finfo.line_length,
                       g->fb565 + y * M0_W, w * sizeof(uint16_t));
            }
        }
    } else if (hw->vinfo.bits_per_pixel == 32) {
        for (int y = y0; y < y1; y++) {
            memcpy(hw->fb_map + (size_t)y * hw->finfo.line_length, g->fb + y * M0_W, w * sizeof(uint32_t));
        }
    }
    /* Trigger Ingenic jz-fb SLCD DMA push to GC9A01 panel */
    hw->vinfo.xoffset = 0;
    hw->vinfo.yoffset = 0;
    hw->vinfo.activate = FB_ACTIVATE_NOW;
    int prc = ioctl(hw->fb_fd, FBIOPAN_DISPLAY, &hw->vinfo);
    if (!pan_logged) {
        pan_logged = true;
        fprintf(stdout, "[FB] first FBIOPAN_DISPLAY rc=%d errno=%d\n", prc, prc == 0 ? 0 : errno);
    }
}

static void hw_poll_inputs(linux_hw *hw, m0_ui *ui, float dt) {
    static int abs_x = 0, abs_y = 0;
    static bool touching = false;
    static m0_rotary_key_state rotary_st = {0, 0, 0, 0, 0};
    static m0_pwr_dedupe_state pwr_st;
    static uint32_t ev_log_cnt[M0_MAX_EVENT_FDS] = {0};
    struct input_event ev;
    for (int i = 0; i < hw->ev_count; i++) {
        int dev_num = hw->ev_nums[i];
        while (read(hw->ev_fds[i], &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {
            bool log_ev = (dev_num >= 1 && dev_num < M0_MAX_EVENT_FDS &&
                           ev.type != EV_SYN && ev_log_cnt[dev_num] < 24u);
            if (log_ev) ev_log_cnt[dev_num]++;
            if (ev.type == EV_ABS) {
                if (ev.code == ABS_X || ev.code == ABS_MT_POSITION_X) abs_x = ev.value;
                else if (ev.code == ABS_Y || ev.code == ABS_MT_POSITION_Y) abs_y = ev.value;
            } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
                touching = (ev.value != 0);
                m0_input_event in = {touching ? M0_IN_POINTER_DOWN : M0_IN_POINTER_UP,
                                     (float)abs_x, (float)abs_y, 0, M0_KEY_NONE};
                m0_ui_handle_input(ui, &in, dt);
            } else if (ev.type == EV_SYN && ev.code == SYN_REPORT && touching) {
                m0_input_event in = {M0_IN_POINTER_MOVE, (float)abs_x, (float)abs_y, 0, M0_KEY_NONE};
                m0_ui_handle_input(ui, &in, dt);
            } else if (ev.type == EV_REL && ev.code == REL_WHEEL && ev.value != 0) {
                if (log_ev) {
                    fprintf(stdout, "[EV] dev=%d type=%u code=%u val=%d\n",
                            dev_num, ev.type, ev.code, ev.value);
                }
                m0_input_event in = {M0_IN_WHEEL, 0, 0, ev.value > 0 ? 1 : -1, M0_KEY_NONE};
                m0_ui_handle_input(ui, &in, dt);
            } else if (ev.type == EV_KEY &&
                       (ev.code == M0_ROTARY_KEY1 || ev.code == M0_ROTARY_KEY2)) {
                int step = m0_rotary_key_step(&rotary_st, ev.code, ev.value);
                if (log_ev) {
                    fprintf(stdout, "[EV] dev=%d type=%u code=%u val=%d step=%d accum=%d\n",
                            dev_num, ev.type, ev.code, ev.value, step, (int)rotary_st.accum);
                }
                if (step != 0) {
                    m0_input_event in = {M0_IN_WHEEL, 0, 0, step, M0_KEY_NONE};
                    m0_ui_handle_input(ui, &in, dt);
                }
            } else if (ev.type == EV_SW && ev.code == SW_HEADPHONE_INSERT) {
                /* Headphone jack eject auto-pause (EV_SW SW_HEADPHONE_INSERT value==0 -> unplugged) */
                if (ev.value == 0 && ui->jack_auto_pause && ui->playing) {
                    fprintf(stdout, "[JACK] headphone ejected -> auto-pause\n");
                    m0_input_event in = {M0_IN_KEY, 0, 0, 0, M0_KEY_SPACE};
                    m0_ui_handle_input(ui, &in, dt);
                }
            } else if (ev.type == EV_KEY) {
                uint64_t ev_ms = (uint64_t)ev.time.tv_sec * 1000ULL + (uint64_t)(ev.time.tv_usec / 1000L);
                if (log_ev) {
                    fprintf(stdout, "[EV] dev=%d type=%u code=%u val=%d\n",
                            dev_num, ev.type, ev.code, ev.value);
                }
                if (ev.code == KEY_POWER) {
                    bool fire = m0_pwr_dedupe_step(&pwr_st, dev_num, ev.value, ev_ms);
                    if (fire) {
                        fprintf(stdout, "[PWR] single-press fire dev=%d locked_was=%d\n",
                                dev_num, (int)ui->screen_locked);
                        m0_input_event in = {M0_IN_KEY, 0, 0, 0, M0_KEY_POWER};
                        m0_ui_handle_input(ui, &in, dt);
                    }
                } else if (ev.value == 1) {
                    m0_key k = M0_KEY_NONE;
                    if (ev.code == KEY_VOLUMEUP) k = M0_KEY_UP;
                    else if (ev.code == KEY_VOLUMEDOWN) k = M0_KEY_DOWN;
                    else if (ev.code == KEY_ENTER || ev.code == KEY_PLAYPAUSE) k = M0_KEY_ENTER;
                    else if (ev.code == KEY_NEXTSONG) k = M0_KEY_RIGHT;
                    else if (ev.code == KEY_PREVIOUSSONG) k = M0_KEY_LEFT;
                    else if (ev.code == KEY_BACK || ev.code == KEY_ESC) k = M0_KEY_ESC;
                    if (k != M0_KEY_NONE) {
                        m0_input_event in = {M0_IN_KEY, 0, 0, 0, k};
                        m0_ui_handle_input(ui, &in, dt);
                    }
                }
            } else if (log_ev) {
                fprintf(stdout, "[EV] dev=%d type=%u code=%u val=%d\n",
                        dev_num, ev.type, ev.code, ev.value);
            }
        }
    }
}

static void draw_boot_splash(linux_hw *hw, m0_ui *ui, const char *title, const char *sub) {
    if (!hw || !ui) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    m0_gfx_reset_clip(g);
    m0_gfx_clear(g, th->surface);
    m0_gfx_draw_utf8(g, 120.0f, 96.0f, 216.0f, title, 20, M0_WEIGHT_SEMIBOLD,
                     th->on_surface, M0_ALIGN_CENTER);
    if (sub && sub[0]) {
        m0_gfx_draw_utf8(g, 120.0f, 128.0f, 216.0f, sub, 14, M0_WEIGHT_REGULAR,
                         th->on_surface_variant, M0_ALIGN_CENTER);
    }
    m0_gfx_convert_to_rgb565(g);
    hw_blit(hw, g, true);
}

typedef struct {
    linux_hw *hw;
    m0_ui *ui;
} meta_splash_ctx;

static void meta_splash_cb(void *ctx, int done, int total) {
    meta_splash_ctx *sc = (meta_splash_ctx *)ctx;
    char sub[48];
    snprintf(sub, sizeof(sub), "读取标签 %d / %d", done, total);
    draw_boot_splash(sc->hw, sc->ui, "首次建立曲库...", sub);
}

static void hw_close(linux_hw *hw) {
    if (hw->dac_fd >= 0) {
        unsigned int mute = 1u;
        (void)ioctl(hw->dac_fd, M0_DAC_IOCTL_SET_MUTE, &mute);
        close(hw->dac_fd);
        hw->dac_fd = -1;
    }
    if (hw->fb_map) munmap(hw->fb_map, hw->fb_size);
    if (hw->fb_fd >= 0) close(hw->fb_fd);
    for (int i = 0; i < hw->ev_count; i++) close(hw->ev_fds[i]);
}
#endif

static bool dummy_hd_stripe_cover_loader(void *ctx, const char *path, uint32_t *out, int dst_size) {
    int *last_sz = (int *)ctx;
    (void)path;
    if (!out || dst_size <= 0) return false;
    if (last_sz) *last_sz = dst_size;
    /* Crisp 1px vertical stripes at native resolution to prove 240x240 is NOT crushed to 112x112 */
    for (int y = 0; y < dst_size; y++) {
        for (int x = 0; x < dst_size; x++) {
            out[y * dst_size + x] = ((x & 1) == 0) ? 0xFFF0F0F0u : 0xFF101010u;
        }
    }
    return true;
}

static bool test_hd_cover_and_resampler(m0_font_provider font) {
    /* 1) Box downscale averages high-frequency black/white columns instead of nearest-neighbor aliasing */
    uint32_t *out240 = (uint32_t *)calloc((size_t)M0_W * (size_t)M0_H, sizeof(uint32_t));
    uint8_t *row480 = (uint8_t *)malloc(480u * 3u);
    if (!out240 || !row480) { free(out240); free(row480); return false; }
    for (int x = 0; x < 480; x++) {
        uint8_t v = ((x & 1) == 0) ? 240u : 20u;
        row480[x * 3 + 0] = v; row480[x * 3 + 1] = v; row480[x * 3 + 2] = v;
    }
    m0_cover_resampler rs;
    bool ok = resampler_init(&rs, 480, 480, 3, M0_W, out240);
    if (ok) {
        for (int sy = 0; sy < 480; sy++) resampler_push_row(&rs, sy, row480);
        uint32_t rmid = (out240[120 * M0_W + 120] >> 16) & 0xFFu;
        ok = (rs.cur_dy == M0_H) && (rmid >= 120u && rmid <= 140u); /* avg of 240 and 20 = 130 */
        resampler_free(&rs);
    }
    free(row480);

    /* 2) Center-square crop on non-square 320x160 image: left/right 80px red bars cropped away */
    if (ok) {
        uint8_t *row320 = (uint8_t *)malloc(320u * 3u);
        if (!row320) ok = false;
        else {
            for (int x = 0; x < 320; x++) {
                bool in_mid = (x >= 80 && x < 240);
                row320[x * 3 + 0] = in_mid ? 10u : 250u;
                row320[x * 3 + 1] = in_mid ? 200u : 10u;
                row320[x * 3 + 2] = in_mid ? 30u : 10u;
            }
            ok = resampler_init(&rs, 320, 160, 3, M0_W, out240);
            if (ok) {
                for (int sy = 0; sy < 160; sy++) resampler_push_row(&rs, sy, row320);
                uint32_t c0 = out240[120 * M0_W + 0];
                uint32_t g0 = (c0 >> 8) & 0xFFu;
                uint32_t r0 = (c0 >> 16) & 0xFFu;
                ok = (rs.cur_dy == M0_H) && (g0 > 180u && r0 < 30u);
                resampler_free(&rs);
            }
            free(row320);
        }
    }
    /* 3) Bilinear upscale 100x100 -> 240x240 smooth gradient without OOB */
    if (ok) {
        uint8_t *row100 = (uint8_t *)malloc(100u * 3u);
        if (!row100) ok = false;
        else {
            ok = resampler_init(&rs, 100, 100, 3, M0_W, out240);
            if (ok) {
                for (int sy = 0; sy < 100; sy++) {
                    for (int x = 0; x < 100; x++) {
                        uint8_t v = (uint8_t)((x * 255) / 99);
                        row100[x * 3 + 0] = v;
                        row100[x * 3 + 1] = (uint8_t)((sy * 255) / 99);
                        row100[x * 3 + 2] = 128u;
                    }
                    resampler_push_row(&rs, sy, row100);
                }
                uint32_t c_tl = out240[0];
                uint32_t c_br = out240[(M0_H - 1) * M0_W + (M0_W - 1)];
                ok = (rs.cur_dy == M0_H) &&
                     (((c_tl >> 16) & 0xFFu) < 5u) && (((c_tl >> 8) & 0xFFu) < 5u) &&
                     (((c_br >> 16) & 0xFFu) > 250u) && (((c_br >> 8) & 0xFFu) > 250u);
                resampler_free(&rs);
            }
            free(row100);
        }
    }
    free(out240);

    /* 4) UI loads native 240x240 directly into bg_scaled and preserves crisp 1px stripes */
    if (ok) {
        static const char *const paths[1] = {"/tmp/hd_dummy.flac"};
        int last_sz = 0;
        m0_ui_init(&g_ui, font);
        m0_ui_set_cover_loader(&g_ui, dummy_hd_stripe_cover_loader, &last_sz);
        m0_ui_load_real_tracks(&g_ui, paths, 1);
        int r_even = (int)((g_ui.bg_scaled[120 * M0_W + 100] >> 16) & 0xFFu);
        int r_odd  = (int)((g_ui.bg_scaled[120 * M0_W + 101] >> 16) & 0xFFu);
        ok = (last_sz == M0_W) && g_ui.bg_hd_valid && (g_ui.bg_hd_track == 0) &&
             (r_even > 220 && r_odd < 30);
        m0_ui_set_cover_loader(&g_ui, NULL, NULL);
    }
    return ok;
}

/* ---- Async Single-Worker Cover Decoder (zero UI frame stall, latest-request-wins, 6-slot LRU) ---- */
#define M0_ASYNC_CACHE_SLOTS 6

typedef struct {
    bool valid;
    bool ok;
    int size;
    uint32_t age;
    char path[512];
    uint32_t px[M0_W * M0_H];
} m0_async_cache_slot;

typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    pthread_t thread;
    bool started;
    bool quit;
    bool has_req;
    uint32_t req_gen;
    char req_path[512];
    int req_size;
    bool has_res;
    bool res_ok;
    uint32_t res_gen;
    char res_path[512];
    int res_size;
    uint32_t res_px[M0_W * M0_H];
    m0_async_cache_slot *cache; /* worker-private 6-slot 240x240 LRU (~1.35 MB heap, outside UI core) */
    bool (*decode_fn)(void *, const char *, uint32_t *, int);
    void *decode_ctx;
} m0_async_cover;

static void async_downsample_argb(const uint32_t *src, int src_sz, uint32_t *dst, int dst_sz) {
    if (src_sz == dst_sz) {
        memcpy(dst, src, (size_t)dst_sz * (size_t)dst_sz * sizeof(uint32_t));
        return;
    }
    for (int dy = 0; dy < dst_sz; dy++) {
        int sy0 = (dy * src_sz) / dst_sz;
        int sy1 = ((dy + 1) * src_sz) / dst_sz;
        if (sy1 <= sy0) sy1 = sy0 + 1;
        if (sy1 > src_sz) sy1 = src_sz;
        uint32_t *drow = dst + dy * dst_sz;
        for (int dx = 0; dx < dst_sz; dx++) {
            int sx0 = (dx * src_sz) / dst_sz;
            int sx1 = ((dx + 1) * src_sz) / dst_sz;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            if (sx1 > src_sz) sx1 = src_sz;
            uint32_t sr = 0, sg = 0, sb = 0, cnt = 0;
            for (int sy = sy0; sy < sy1; sy++) {
                const uint32_t *srow = src + sy * src_sz;
                for (int sx = sx0; sx < sx1; sx++) {
                    uint32_t c = srow[sx];
                    sr += (c >> 16) & 0xFFu;
                    sg += (c >> 8) & 0xFFu;
                    sb += c & 0xFFu;
                    cnt++;
                }
            }
            if (cnt == 0) cnt = 1;
            drow[dx] = 0xFF000000u | ((sr / cnt) << 16) | ((sg / cnt) << 8) | (sb / cnt);
        }
    }
}

static void *m0_async_cover_worker(void *arg) {
    m0_async_cover *ac = (m0_async_cover *)arg;
    static uint32_t scratch[M0_W * M0_H];
    uint32_t cache_clock = 0;
#if defined(__linux__) && !defined(M0_PLATFORM_DRYRUN)
    /* Keep worker slightly below UI (nice 0) but far from starving during active scrolling;
     * hciplayer runs at nice -10 so audio playback always preempts both. */
    (void)setpriority(PRIO_PROCESS, 0, 1);
#endif
    for (;;) {
        char path[512];
        int dst_size = 0;
        uint32_t gen = 0;
        pthread_mutex_lock(&ac->mu);
        while (!ac->quit && !ac->has_req) {
            pthread_cond_wait(&ac->cv, &ac->mu);
        }
        if (ac->quit) {
            pthread_mutex_unlock(&ac->mu);
            return NULL;
        }
        memcpy(path, ac->req_path, sizeof(path));
        dst_size = ac->req_size;
        gen = ac->req_gen;
        ac->has_req = false;
        pthread_mutex_unlock(&ac->mu);

        bool ok = false;
        if (dst_size > 0 && dst_size <= M0_W && ac->decode_fn) {
            bool hit = false;
            if (ac->cache) {
                for (int i = 0; i < M0_ASYNC_CACHE_SLOTS; i++) {
                    m0_async_cache_slot *cs = &ac->cache[i];
                    if (!cs->valid || strcmp(cs->path, path) != 0) continue;
                    if (!cs->ok) {
                        cs->age = ++cache_clock;
                        ok = false;
                        hit = true;
                        break;
                    }
                    if (cs->size >= dst_size) {
                        cs->age = ++cache_clock;
                        async_downsample_argb(cs->px, cs->size, scratch, dst_size);
                        ok = true;
                        hit = true;
                        break;
                    }
                }
            }
            if (!hit) {
                m0_async_cache_slot *slot = NULL;
                if (ac->cache) {
                    int victim = 0;
                    uint32_t best_age = UINT32_MAX;
                    for (int i = 0; i < M0_ASYNC_CACHE_SLOTS; i++) {
                        if (ac->cache[i].valid && strcmp(ac->cache[i].path, path) == 0) {
                            victim = i;
                            break;
                        }
                        if (!ac->cache[i].valid) {
                            victim = i;
                            break;
                        }
                        if (ac->cache[i].age < best_age) {
                            best_age = ac->cache[i].age;
                            victim = i;
                        }
                    }
                    slot = &ac->cache[victim];
                }
                /* Decode swipe/preview covers at native 240x240 so subsequent HD upgrade is a 0ms RAM hit! */
                int decode_sz = (slot && dst_size >= M0_COVER_SIZE) ? M0_W : dst_size;
                uint32_t *dec_dst = slot ? slot->px : scratch;
                ok = ac->decode_fn(ac->decode_ctx, path, dec_dst, decode_sz);
                if (slot) {
                    slot->valid = true;
                    slot->ok = ok;
                    slot->size = decode_sz;
                    slot->age = ++cache_clock;
                    memcpy(slot->path, path, sizeof(slot->path));
                    if (ok) {
                        async_downsample_argb(slot->px, decode_sz, scratch, dst_size);
                    }
                }
            }
        }

        pthread_mutex_lock(&ac->mu);
        if (gen == ac->req_gen) {
            size_t npx = (dst_size > 0 && dst_size <= M0_W) ? ((size_t)dst_size * (size_t)dst_size) : 0u;
            if (ok && npx > 0) memcpy(ac->res_px, scratch, npx * sizeof(uint32_t));
            memcpy(ac->res_path, path, sizeof(ac->res_path));
            ac->res_size = dst_size;
            ac->res_ok = ok;
            ac->res_gen = gen;
            ac->has_res = true;
        }
        pthread_mutex_unlock(&ac->mu);
    }
}

static bool m0_async_cover_start(m0_async_cover *ac,
                                 bool (*decode_fn)(void *, const char *, uint32_t *, int),
                                 void *decode_ctx) {
    memset(ac, 0, sizeof(*ac));
    ac->decode_fn = decode_fn;
    ac->decode_ctx = decode_ctx;
    ac->cache = (m0_async_cache_slot *)calloc(M0_ASYNC_CACHE_SLOTS, sizeof(m0_async_cache_slot));
    if (pthread_mutex_init(&ac->mu, NULL) != 0) {
        free(ac->cache);
        ac->cache = NULL;
        return false;
    }
    if (pthread_cond_init(&ac->cv, NULL) != 0) {
        pthread_mutex_destroy(&ac->mu);
        free(ac->cache);
        ac->cache = NULL;
        return false;
    }
    if (pthread_create(&ac->thread, NULL, m0_async_cover_worker, ac) != 0) {
        pthread_cond_destroy(&ac->cv);
        pthread_mutex_destroy(&ac->mu);
        free(ac->cache);
        ac->cache = NULL;
        return false;
    }
    ac->started = true;
    return true;
}

static void m0_async_cover_stop(m0_async_cover *ac) {
    if (!ac || !ac->started) return;
    pthread_mutex_lock(&ac->mu);
    ac->quit = true;
    pthread_cond_signal(&ac->cv);
    pthread_mutex_unlock(&ac->mu);
    pthread_join(ac->thread, NULL);
    pthread_cond_destroy(&ac->cv);
    pthread_mutex_destroy(&ac->mu);
    free(ac->cache);
    ac->cache = NULL;
    ac->started = false;
}

/* Returns 1=ready (copied into out_argb), 0=pending, -1=confirmed no art/error */
static int m0_async_cover_poll(void *ctx, const char *audio_path, uint32_t *out_argb, int dst_size) {
    m0_async_cover *ac = (m0_async_cover *)ctx;
    if (!ac || !ac->started || !audio_path || !audio_path[0] || !out_argb ||
        dst_size <= 0 || dst_size > M0_W) {
        return -1;
    }
    int rc = 0;
    pthread_mutex_lock(&ac->mu);
    if (ac->has_res && ac->res_gen == ac->req_gen && ac->res_size == dst_size &&
        strcmp(ac->res_path, audio_path) == 0) {
        if (ac->res_ok) {
            memcpy(out_argb, ac->res_px, (size_t)dst_size * (size_t)dst_size * sizeof(uint32_t));
            rc = 1;
        } else {
            rc = -1;
        }
        ac->has_res = false;
    } else if (ac->req_size != dst_size || strcmp(ac->req_path, audio_path) != 0) {
        ac->req_gen++;
        snprintf(ac->req_path, sizeof(ac->req_path), "%s", audio_path);
        ac->req_size = dst_size;
        ac->has_req = true;
        ac->has_res = false;
        pthread_cond_signal(&ac->cv);
        rc = 0;
    }
    pthread_mutex_unlock(&ac->mu);
    return rc;
}

static bool test_async_decode_cb(void *ctx, const char *path, uint32_t *out, int dst_size) {
    int *calls = (int *)ctx;
    if (calls) (*calls)++;
    if (!path || !out || dst_size <= 0) return false;
    if (strstr(path, "noart")) return false;
    uint32_t col = strstr(path, "track_B") ? 0xFF10E040u : 0xFFE02010u;
    int total = dst_size * dst_size;
    for (int i = 0; i < total; i++) out[i] = col;
    return true;
}

static bool test_cue_expand_library(m0_font_provider font) {
    char tdir[] = "/tmp/m0pro-cue-selftest";
    (void)mkdir(tdir, 0700);
    char fpath[256], cpath[256];
    snprintf(fpath, sizeof(fpath), "%s/album.flac", tdir);
    snprintf(cpath, sizeof(cpath), "%s/album.cue", tdir);
    FILE *fa = fopen(fpath, "wb");
    if (!fa) { rmdir(tdir); return false; }
    (void)fwrite("fLaC", 1, 4, fa);
    fclose(fa);
    FILE *fc = fopen(cpath, "wb");
    if (!fc) { remove(fpath); rmdir(tdir); return false; }
    const char *cue =
        "PERFORMER \"Cue Band\"\n"
        "TITLE \"Night Live\"\n"
        "FILE \"album.flac\" WAVE\n"
        "  TRACK 01 AUDIO\n"
        "    TITLE \"Track One\"\n"
        "    INDEX 01 00:00:00\n"
        "  TRACK 02 AUDIO\n"
        "    TITLE \"Track Two\"\n"
        "    INDEX 01 02:00:00\n"
        "  TRACK 03 AUDIO\n"
        "    TITLE \"Track Three\"\n"
        "    INDEX 01 04:15:00\n";
    (void)fwrite(cue, 1, strlen(cue), fc);
    fclose(fc);

    m0_tf_library *clib = (m0_tf_library *)calloc(1, sizeof(m0_tf_library));
    m0_tf_meta_store *cst = (m0_tf_meta_store *)calloc(1, sizeof(m0_tf_meta_store));
    bool ok = false;
    if (clib && cst) {
        int raw_n = m0_tf_scan_music(tdir, clib);
        m0_meta_scan_library(clib, cst, NULL, NULL);
        int exp_n = m0_cue_expand_sorted(clib, cst, g_cue_spans);
        g_cue_span_count = exp_n;
        const char *ptrs[3] = {
            clib->paths[cst->path_index[0]],
            clib->paths[cst->path_index[1]],
            clib->paths[cst->path_index[2]]
        };
        m0_ui_init(&g_ui, font);
        m0_ui_load_real_tracks(&g_ui, ptrs, exp_n);
        m0_ui_set_real_catalog(&g_ui, &cst->cat);
        uint16_t seek_sec = 0;
        bool same_seek = cue_is_same_file_switch(&g_ui, clib, g_cue_spans, g_cue_span_count, 0, 1, &seek_sec);
        uint16_t cue_ai = cst->cat.track_artist[0];
        uint16_t cue_ali = cst->cat.track_album[0];
        ok = (raw_n == 1) && (exp_n == 3) &&
             (strcmp(ptrs[0], fpath) == 0 && strcmp(ptrs[1], fpath) == 0 && strcmp(ptrs[2], fpath) == 0) &&
             (strcmp(cst->titles[0], "Track One") == 0 &&
              strcmp(cst->titles[1], "Track Two") == 0 &&
              strcmp(cst->titles[2], "Track Three") == 0) &&
             (g_cue_spans[0].start_sec == 0 && g_cue_spans[0].end_sec == 120 &&
              g_cue_spans[1].start_sec == 120 && g_cue_spans[1].end_sec == 255 &&
              g_cue_spans[2].start_sec == 255 && g_cue_spans[2].end_sec == 0) &&
             (cue_ai < (uint16_t)cst->cat.artist_count && cue_ali < (uint16_t)cst->cat.album_count &&
              strcmp(cst->artist_names[cue_ai], "Cue Band") == 0 &&
              strcmp(cst->album_names[cue_ali], "Night Live") == 0 &&
              cst->cat.artist_track_cnt[cue_ai] == 3 && cst->cat.album_track_cnt[cue_ali] == 3) &&
             same_seek && (seek_sec == 120);
        m0_ui_set_real_catalog(&g_ui, NULL);
        g_cue_span_count = 0;
    }
    free(clib);
    free(cst);
    remove(cpath);
    remove(fpath);
    rmdir(tdir);
    return ok;
}

static bool test_fix31_stock_features(m0_font_provider font) {
    char buf[384];
    bool ok =
        hci_fmt_replaygain(buf, sizeof(buf), 1) && strcmp(buf, "{mcl-replaygain\\1}") == 0 &&
        hci_fmt_dsdmode(buf, sizeof(buf), 2) && strcmp(buf, "{mcl-dsdmode\\2}") == 0 &&
        rtc_format_set_cmd(buf, sizeof(buf), 2026, 12, 30, 19, 55) &&
        strcmp(buf, "date -s \"2026-12-30 19:55:00\" && hwclock -w") == 0 &&
        !rtc_format_set_cmd(buf, sizeof(buf), 2026, 13, 1, 0, 0) &&
        usb_format_switch_cmd(M0_USB_STORAGE, "/dev/mmcblk0p1", buf, sizeof(buf)) &&
        strstr(buf, "g_mass_storage.ko") != NULL &&
        usb_format_switch_cmd(M0_USB_DAC, NULL, buf, sizeof(buf)) &&
        strstr(buf, "g_audio.ko") != NULL && strstr(buf, "usbdacbtplay /proc/usbdac-fifo 44100") != NULL &&
        usb_format_switch_cmd(M0_USB_OUT, NULL, buf, sizeof(buf)) &&
        strstr(buf, "usbdwc2.ko") != NULL;

    if (ok) {
        const char *cue =
            "PERFORMER \"Test Artist\"\n"
            "TITLE \"Live Album\"\n"
            "FILE \"concert.flac\" WAVE\n"
            "  TRACK 01 AUDIO\n"
            "    TITLE \"Intro\"\n"
            "    INDEX 01 00:00:00\n"
            "  TRACK 02 AUDIO\n"
            "    TITLE \"Main Song\"\n"
            "    INDEX 01 02:30:00\n";
        m0_cue_sheet cs;
        int n = m0_cue_parse_text(cue, &cs);
        ok = (n == 2) &&
             strcmp(cs.file, "concert.flac") == 0 &&
             strcmp(cs.tracks[0].title, "Intro") == 0 &&
             cs.tracks[0].end_sec > 149.0f && cs.tracks[0].end_sec < 151.0f &&
             cs.tracks[1].start_sec > 149.0f && cs.tracks[1].start_sec < 151.0f;
    }

    if (ok) {
        m0_ui_init(&g_ui, font);
        g_ui.sleep_poweroff = true;
        g_ui.sleep_timer_min = 15;
        g_ui.sleep_remain_sec = 0.05f;
        m0_ui_update(&g_ui, 0.1f);
        ok = g_ui.sleep_poweroff_req && g_ui.screen_locked && !g_ui.playing;
    }
    if (ok) {
        m0_tf_library *ml = (m0_tf_library *)calloc(1, sizeof(m0_tf_library));
        if (!ml) ok = false;
        else {
            const char *roots[2] = {"/nonexistent_mmc", "/nonexistent_usb"};
            ok = (m0_tf_scan_music_multi(roots, 2, ml) == 0);
            free(ml);
        }
    }
    return ok;
}

static bool test_async_cover_state_machine(m0_font_provider font) {
    static m0_async_cover ac;
    int calls = 0;
    if (!m0_async_cover_start(&ac, test_async_decode_cb, &calls)) return false;

    static uint32_t out[M0_W * M0_H];
    int r1 = m0_async_cover_poll(&ac, "/tmp/track_A.flac", out, M0_W);
    int r2 = m0_async_cover_poll(&ac, "/tmp/track_B.flac", out, M0_W);
    int r_b = 0;
    for (int i = 0; i < 200 && r_b == 0; i++) {
        struct timespec nap = {0, 2000000L};
        (void)nanosleep(&nap, NULL);
        r_b = m0_async_cover_poll(&ac, "/tmp/track_B.flac", out, M0_W);
    }
    bool ok = (r1 == 0) && (r2 == 0) && (r_b == 1) && (out[0] == 0xFF10E040u);

    if (ok) {
        int r_no = m0_async_cover_poll(&ac, "/tmp/noart.flac", out, M0_W);
        for (int i = 0; i < 200 && r_no == 0; i++) {
            struct timespec nap = {0, 2000000L};
            (void)nanosleep(&nap, NULL);
            r_no = m0_async_cover_poll(&ac, "/tmp/noart.flac", out, M0_W);
        }
        ok = (r_no == -1);
    }

    if (ok) {
        static const char *const paths[1] = {"/tmp/track_B.flac"};
        m0_ui_init(&g_ui, font);
        m0_ui_set_async_cover_loader(&g_ui, m0_async_cover_poll, &ac);
        m0_ui_load_real_tracks(&g_ui, paths, 1);
        bool saw_pending = g_ui.real_cover_pending && !g_ui.real_cover_valid;
        for (int i = 0; i < 200 && g_ui.real_cover_pending; i++) {
            struct timespec nap = {0, 2000000L};
            (void)nanosleep(&nap, NULL);
            m0_ui_update(&g_ui, 0.016f);
        }
        ok = saw_pending && !g_ui.real_cover_pending && g_ui.real_cover_valid &&
             g_ui.bg_hd_valid && (g_ui.bg_hd_track == 0) && (g_ui.bg_scaled[0] == 0xFF10E040u);
        m0_ui_set_async_cover_loader(&g_ui, NULL, NULL);
    }

    m0_async_cover_stop(&ac);
    return ok;
}

typedef struct {
    int total_calls;
    int per_track[4];
} fix33_cov_stats;

static bool fix33_dedup_decode_cb(void *ctx, const char *path, uint32_t *out, int dst_size) {
    fix33_cov_stats *st = (fix33_cov_stats *)ctx;
    if (st) st->total_calls++;
    if (!path || !out || dst_size <= 0) return false;
    int idx = -1;
    if (strstr(path, "t0")) idx = 0;
    else if (strstr(path, "t1")) idx = 1;
    else if (strstr(path, "t2")) idx = 2;
    else if (strstr(path, "noart3")) idx = 3;
    if (st && idx >= 0 && idx < 4) st->per_track[idx]++;
    if (idx == 3) return false;
    uint32_t cols[3] = {0xFFE04020u, 0xFF20C060u, 0xFF3060E0u};
    uint32_t col = (idx >= 0 && idx < 3) ? cols[idx] : 0xFF808080u;
    int total = dst_size * dst_size;
    for (int i = 0; i < total; i++) out[i] = col;
    return true;
}

static bool fix33_fail_rasterize(void *ctx, uint32_t cp, int px, m0_font_weight w, m0_glyph_bitmap *out) {
    (void)ctx; (void)cp; (void)px; (void)w;
    if (out) memset(out, 0xAA, sizeof(*out)); /* poison output before failing to prove victim stays intact */
    return false;
}

static bool test_fix33_perf(m0_font_provider font) {
    /* 1) Glyph O(1) hash table under LRU eviction (>256 distinct glyphs) + failed rasterize safety */
    static m0_gfx gtmp;
    m0_gfx_init(&gtmp, font);
    for (int i = 0; i < 270; i++) {
        uint32_t cp = (uint32_t)(0x4E00 + i);
        char utf8[4];
        utf8[0] = (char)(0xE0u | ((cp >> 12) & 0x0Fu));
        utf8[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        utf8[2] = (char)(0x80u | (cp & 0x3Fu));
        utf8[3] = '\0';
        (void)m0_gfx_measure_utf8(&gtmp, utf8, 14, M0_WEIGHT_REGULAR);
    }
    uint32_t misses_before = gtmp.glyph_misses;
    uint32_t hits_before = gtmp.glyph_hits;
    /* Re-measure last 100 glyphs -> must be 100% O(1) hits with 0 misses */
    for (int i = 170; i < 270; i++) {
        uint32_t cp = (uint32_t)(0x4E00 + i);
        char utf8[4];
        utf8[0] = (char)(0xE0u | ((cp >> 12) & 0x0Fu));
        utf8[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        utf8[2] = (char)(0x80u | (cp & 0x3Fu));
        utf8[3] = '\0';
        (void)m0_gfx_measure_utf8(&gtmp, utf8, 14, M0_WEIGHT_REGULAR);
    }
    bool glyph_ok = (gtmp.glyph_used == M0_GLYPH_CACHE_CAP) &&
                    (gtmp.glyph_misses == misses_before) &&
                    (gtmp.glyph_hits >= hits_before + 100u);
    /* Failed rasterize while full must NOT clobber LRU victim bitmap */
    if (glyph_ok) {
        int lru_idx = 0;
        uint32_t best_t = UINT32_MAX;
        for (int i = 0; i < M0_GLYPH_CACHE_CAP; i++) {
            if (gtmp.glyph_cache[i].last_used < best_t) {
                best_t = gtmp.glyph_cache[i].last_used;
                lru_idx = i;
            }
        }
        int orig_adv = gtmp.glyph_cache[lru_idx].bmp.advance_x;
        m0_font_provider saved_font = gtmp.font;
        gtmp.font.rasterize = fix33_fail_rasterize;
        (void)m0_gfx_measure_utf8(&gtmp, "Z", 22, M0_WEIGHT_SEMIBOLD);
        gtmp.font = saved_font;
        glyph_ok = (gtmp.glyph_cache[lru_idx].valid == 1) &&
                   (gtmp.glyph_cache[lru_idx].bmp.advance_x == orig_adv);
    }
    if (!glyph_ok) {
        fprintf(stderr, "DIAG-FIX33-GLYPH: used=%u hits=%u->%u misses=%u->%u\n",
                gtmp.glyph_used, hits_before, gtmp.glyph_hits, misses_before, gtmp.glyph_misses);
        return false;
    }

    /* 2) Settled Now Playing zero-ghosting partial redraw: bit-exact match vs full render */
    static uint32_t snap_fb[M0_W * M0_H];
    static uint16_t snap_565[M0_W * M0_H];
    static m0_real_catalog fcat;
    memset(&fcat, 0, sizeof(fcat));
    fcat.track_count = 2;
    fcat.track_titles[0] = "Short Title";
    fcat.track_artist[0] = 0;
    fcat.track_album[0] = 0;
    fcat.track_titles[1] = "超长测试曲目名称 Very Long Marquee Track Title For Bit Exact Partial Redraw";
    fcat.track_artist[1] = 1;
    fcat.track_album[1] = 1;
    fcat.artist_count = 2;
    fcat.artist_names[0] = "Artist A";
    fcat.artist_names[1] = "Very Long Artist Name For Marquee Subtitle Check";
    fcat.album_count = 2;
    fcat.album_names[0] = "Album A";
    fcat.album_names[1] = "Very Long Album Name For Marquee Subtitle Verification";
    static const char *const fpaths[2] = {"/tmp/f33_short.flac", "/tmp/f33_long.flac"};

    m0_ui_init(&g_ui, font);
    m0_ui_load_real_tracks(&g_ui, fpaths, 2);
    m0_ui_set_real_catalog(&g_ui, &fcat);
    g_ui.real_duration_sec = 215;
    g_ui.track_pos_sec = 42.0f;
    g_ui.playing = true;
    m0_spring_snap(&g_ui.trans_spring, 1.0f);
    m0_spring_snap(&g_ui.play_morph_spring, 1.0f);
    m0_spring_snap(&g_ui.play_color_spring, 1.0f);
    m0_spring_snap(&g_ui.wave_amp_spring, 1.0f);
    m0_spring_snap(&g_ui.theme_spring, 1.0f);

    bool partial_ok = true;
    float test_bright[2] = {1.0f, 0.65f};
    for (int bi = 0; bi < 2 && partial_ok; bi++) {
        g_ui.active_track = 0;
        g_ui.brightness = test_bright[bi];
        g_ui.np_fast_ready = false;
        g_ui.dirty = true;
        m0_ui_render(&g_ui); /* full frame seeds fb/fb565 & np_fast_ready */
        m0_ui_update(&g_ui, 0.04f);
        m0_ui_render(&g_ui); /* fast partial path */
        bool used_partial = (g_ui.gfx.dirty_y0 == 152 && g_ui.gfx.dirty_y1 == M0_H);
        memcpy(snap_fb, g_ui.gfx.fb, sizeof(snap_fb));
        memcpy(snap_565, g_ui.gfx.fb565, sizeof(snap_565));
        g_ui.np_fast_ready = false;
        g_ui.dirty = true;
        m0_ui_render(&g_ui); /* forced full frame at identical state */
        bool exact = (memcmp(snap_565, g_ui.gfx.fb565, sizeof(snap_565)) == 0) &&
                     (memcmp(snap_fb, g_ui.gfx.fb, sizeof(snap_fb)) == 0);
        if (!used_partial || !exact) {
            int diffs = 0;
            for (int p = 0; p < M0_W * M0_H; p++) if (snap_565[p] != g_ui.gfx.fb565[p]) diffs++;
            fprintf(stderr, "DIAG-FIX33-PARTIAL-SHORT(b=%.2f): used=%d dirty=%d..%d diffs=%d\n",
                    (double)test_bright[bi], (int)used_partial, g_ui.gfx.dirty_y0, g_ui.gfx.dirty_y1, diffs);
            partial_ok = false;
        }
    }
    /* Long marquee title + subtitle partial redraw at brightness = 0.80 */
    if (partial_ok) {
        g_ui.active_track = 1;
        g_ui.brightness = 0.80f;
        g_ui.marquee_phase = 1.2f;
        g_ui.np_fast_ready = false;
        g_ui.dirty = true;
        m0_ui_render(&g_ui);
        m0_ui_update(&g_ui, 0.05f);
        m0_ui_render(&g_ui);
        bool used_mq = (g_ui.gfx.dirty_y0 == 21 && g_ui.gfx.dirty_y1 == M0_H &&
                        g_ui.np_fast_marquee_title && g_ui.np_fast_marquee_sub);
        memcpy(snap_fb, g_ui.gfx.fb, sizeof(snap_fb));
        memcpy(snap_565, g_ui.gfx.fb565, sizeof(snap_565));
        g_ui.np_fast_ready = false;
        g_ui.dirty = true;
        m0_ui_render(&g_ui);
        bool exact = (memcmp(snap_565, g_ui.gfx.fb565, sizeof(snap_565)) == 0) &&
                     (memcmp(snap_fb, g_ui.gfx.fb, sizeof(snap_fb)) == 0);
        if (!used_mq || !exact) {
            int diffs = 0;
            for (int p = 0; p < M0_W * M0_H; p++) if (snap_565[p] != g_ui.gfx.fb565[p]) diffs++;
            fprintf(stderr, "DIAG-FIX33-PARTIAL-MARQUEE: used=%d dirty=%d..%d diffs=%d\n",
                    (int)used_mq, g_ui.gfx.dirty_y0, g_ui.gfx.dirty_y1, diffs);
            partial_ok = false;
        }
    }
    /* Opening overlay (Quick Settings) MUST invalidate fast path and render full 0..240 */
    if (partial_ok) {
        m0_spring_snap(&g_ui.qs_spring, 1.0f);
        m0_ui_render(&g_ui);
        if (g_ui.np_fast_ready || g_ui.gfx.dirty_y0 != 0 || g_ui.gfx.dirty_y1 != M0_H) {
            fprintf(stderr, "DIAG-FIX33-OVERLAY: ready=%d dirty=%d..%d\n",
                    (int)g_ui.np_fast_ready, g_ui.gfx.dirty_y0, g_ui.gfx.dirty_y1);
            partial_ok = false;
        }
        m0_spring_snap(&g_ui.qs_spring, 0.0f);
    }
    m0_ui_set_real_catalog(&g_ui, NULL);
    if (!partial_ok) return false;

    /* 3) Lock screen while playing skips redundant 60fps redraws until minute/track/dirty changes */
    g_ui.playing = true;
    g_ui.screen_locked = true;
    g_ui.toast_timer = 0.0f;
    g_ui.vol_hold_timer = 0.0f;
    m0_spring_snap(&g_ui.vol_spring, 0.0f);
    m0_spring_snap(&g_ui.theme_spring, 1.0f);
    g_ui.dirty = true;
    m0_ui_render(&g_ui);
    m0_ui_update(&g_ui, 0.016f);
    bool lock_skip_ok = !m0_ui_needs_redraw(&g_ui);
    g_ui.clock_min = (g_ui.clock_min + 1) % 60;
    g_ui.dirty = true;
    bool lock_wake_ok = m0_ui_needs_redraw(&g_ui);
    g_ui.screen_locked = false;
    if (!lock_skip_ok || !lock_wake_ok) {
        fprintf(stderr, "DIAG-FIX33-LOCK: skip=%d wake=%d\n", (int)lock_skip_ok, (int)lock_wake_ok);
        return false;
    }

    /* 4) Cover deduplication & anti-thrashing (single decode per unique track + no-art no-retry) */
    static m0_async_cover ac;
    fix33_cov_stats st;
    memset(&st, 0, sizeof(st));
    if (!m0_async_cover_start(&ac, fix33_dedup_decode_cb, &st)) return false;

    static const char *const cpaths[4] = {
        "/tmp/f33_t0.flac", "/tmp/f33_t1.flac", "/tmp/f33_t2.flac", "/tmp/f33_noart3.flac"
    };
    m0_ui_init(&g_ui, font);
    m0_ui_set_async_cover_loader(&g_ui, m0_async_cover_poll, &ac);
    m0_ui_load_real_tracks(&g_ui, cpaths, 4);
    m0_spring_snap(&g_ui.trans_spring, 1.0f);
    for (int i = 0; i < 300; i++) {
        m0_ui_update(&g_ui, 0.016f);
        if (g_ui.real_cover_valid && g_ui.bg_hd_valid && g_ui.bg_hd_track == 0 &&
            g_ui.swipe_prev_track == 3 && g_ui.swipe_next_track == 1) break;
        struct timespec nap = {0, 2000000L};
        (void)nanosleep(&nap, NULL);
    }
    bool step1_ok = g_ui.real_cover_valid && g_ui.bg_hd_valid && g_ui.bg_hd_track == 0 &&
                    g_ui.swipe_prev_track == 3 && !g_ui.swipe_prev_valid &&
                    g_ui.swipe_next_track == 1 && g_ui.swipe_next_valid &&
                    st.per_track[0] == 1 && st.per_track[1] == 1 && st.per_track[3] == 1 &&
                    st.total_calls == 3;
    /* Switch next to track 1: HD upgrade of t1 MUST hit worker 240x240 LRU cache (0 extra decode!) */
    {
        m0_input_event rkey = {M0_IN_KEY, 0, 0, 0, M0_KEY_RIGHT};
        m0_ui_handle_input(&g_ui, &rkey, 0.016f);
        m0_spring_snap(&g_ui.swipe_spring, 0.0f);
    }
    for (int i = 0; i < 300; i++) {
        m0_ui_update(&g_ui, 0.016f);
        if (g_ui.real_cover_valid && g_ui.bg_hd_valid && g_ui.bg_hd_track == 1 &&
            g_ui.swipe_prev_track == 0 && g_ui.swipe_next_track == 2) break;
        struct timespec nap = {0, 2000000L};
        (void)nanosleep(&nap, NULL);
    }
    bool step2_ok = g_ui.bg_hd_valid && g_ui.bg_hd_track == 1 &&
                    g_ui.swipe_prev_track == 0 && g_ui.swipe_next_track == 2 &&
                    st.per_track[0] == 1 && st.per_track[1] == 1 &&
                    st.per_track[2] == 1 && st.per_track[3] == 1 &&
                    st.total_calls == 4;
    /* Preview no-art track in list view across 15 update ticks -> must NOT retry decode! */
    m0_spring_snap(&g_ui.trans_spring, 0.0f);
    g_ui.list_cursor = 3;
    g_ui.preview_cover_want = 3;
    g_ui.preview_cover_timer = 0.0f;
    for (int i = 0; i < 30; i++) {
        m0_ui_update(&g_ui, 0.02f);
        struct timespec nap = {0, 1000000L};
        (void)nanosleep(&nap, NULL);
    }
    bool step3_ok = (st.per_track[3] == 1 && st.total_calls == 4);
    m0_ui_set_async_cover_loader(&g_ui, NULL, NULL);
    m0_async_cover_stop(&ac);
    if (!step1_ok || !step2_ok || !step3_ok) {
        fprintf(stderr, "DIAG-FIX33-DEDUP: s1=%d s2=%d s3=%d total=%d per=[%d,%d,%d,%d]\n",
                (int)step1_ok, (int)step2_ok, (int)step3_ok, st.total_calls,
                st.per_track[0], st.per_track[1], st.per_track[2], st.per_track[3]);
        return false;
    }

    /* 5) Host micro-benchmark: 200 settled Now Playing frames */
    m0_ui_init(&g_ui, font);
    g_ui.playing = true;
    g_ui.real_duration_sec = 200;
    g_ui.track_pos_sec = 60.0f;
    g_ui.brightness = 1.0f;
    m0_spring_snap(&g_ui.trans_spring, 1.0f);
    m0_spring_snap(&g_ui.play_morph_spring, 1.0f);
    m0_spring_snap(&g_ui.play_color_spring, 1.0f);
    m0_spring_snap(&g_ui.wave_amp_spring, 1.0f);
    m0_spring_snap(&g_ui.theme_spring, 1.0f);
    m0_ui_render(&g_ui); /* seed full frame */
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int f = 0; f < 200; f++) {
        m0_ui_update(&g_ui, 0.016f);
        m0_ui_render(&g_ui);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double us_per_frame = ((double)(t1.tv_sec - t0.tv_sec) * 1e6 +
                           (double)(t1.tv_nsec - t0.tv_nsec) * 1e-3) / 200.0;
    printf("[Fix33 Bench] settled NP host=%.1f us/frame (dirty=%d..%d, mem=%zu B)\n",
           us_per_frame, g_ui.gfx.dirty_y0, g_ui.gfx.dirty_y1, m0_ui_core_memory_bytes());
    return true;
}

static bool test_bt_hw_wiring(m0_font_provider font) {
    char cbuf[256];
    bool ok =
        hci_fmt_outputway(cbuf, sizeof(cbuf), false) && strcmp(cbuf, "{mcl-setoutputway\\0}") == 0 &&
        hci_fmt_outputway(cbuf, sizeof(cbuf), true)  && strcmp(cbuf, "{mcl-setoutputway\\1}") == 0 &&
        bt_is_valid_mac("AA:BB:CC:DD:EE:FF") &&
        !bt_is_valid_mac("AA:BB; rm -rf /") &&
        !bt_is_valid_mac("11:22:33:44:55:GG") &&
        bt_format_asound_conf(cbuf, sizeof(cbuf), "AA:BB:CC:DD:EE:FF") &&
        strcmp(cbuf,
               "defaults.bluealsa{\n"
               "interface \"hci0\"\n"
               "device \"AA:BB:CC:DD:EE:FF\"\n"
               "profile \"a2dp\"\n"
               "}\n") == 0 &&
        !bt_format_asound_conf(cbuf, sizeof(cbuf), "bad-mac");
    if (ok) {
        const char *sample =
            "\x1b[0;94m[CHG]\x1b[0m Controller 00:11:22:33:44:55\n"
            "Device AA:BB:CC:DD:EE:FF My Studio Cans\n"
            "Device aa:bb:cc:dd:ee:ff Duplicate Should Skip\n"
            "Device 11:22:33:44:55:66 Pocket Phone\n"
            "Device ZZ:ZZ:ZZ:ZZ:ZZ:ZZ Invalid MAC\n";
        char names[3][28], macs[3][18];
        int cnt = bt_parse_bluetoothctl_devices(sample, names, macs, 3);
        ok = (cnt == 2) &&
             strcmp(macs[0], "AA:BB:CC:DD:EE:FF") == 0 &&
             strcmp(names[0], "My Studio Cans") == 0 &&
             strcmp(macs[1], "11:22:33:44:55:66") == 0 &&
             strcmp(names[1], "Pocket Phone") == 0 &&
             bt_parse_connected_status("Device AA:BB:CC:DD:EE:FF\n\tConnected: yes\n") == 1 &&
             bt_parse_connected_status("Device AA:BB:CC:DD:EE:FF\n\tConnected: no\n") == 0 &&
             bt_parse_connected_status("Device not available\n") == -1;
    }
    if (ok) {
        char dcmd[280];
        ok = bt_format_codec_dbus_cmd(dcmd, sizeof(dcmd), 0) &&
             strstr(dcmd, "shanling.bluez.SetCodecPriority int32:0") != NULL &&
             strstr(dcmd, "shanling.bluealsa.SetLDACQuality int32:2") != NULL &&
             bt_format_codec_dbus_cmd(dcmd, sizeof(dcmd), 3) &&
             strstr(dcmd, "shanling.bluez.SetCodecPriority int32:3") != NULL &&
             !bt_format_codec_dbus_cmd(dcmd, sizeof(dcmd), 9) &&
             bt_format_synclink_dbus_cmd(dcmd, sizeof(dcmd), true) &&
             strstr(dcmd, "shanling.bluez.SetSynclink int32:1") != NULL;
    }
    if (ok) {
        /* Real-device build defaults to BT OFF with zero fake paired devices. */
        m0_ui_init(&g_ui, font);
        ok = (!g_ui.bt_enabled && g_ui.bt_paired_idx == -1 && g_ui.bt_dev_count == 0);
    }
    return ok;
}

/* Fix 40: scrollable 16-device BT list, honest connecting/connected state, standby sleep policy. */
static bool test_fix40_bt_ui_and_standby(m0_font_provider font) {
    bool ok = (bt_poll_interval_ms(true, false) == 1200ULL) &&
              (bt_poll_interval_ms(true, true) == 1200ULL) &&
              (bt_poll_interval_ms(false, false) == 2500ULL) &&
              (bt_poll_interval_ms(false, true) == 6000ULL);
    if (ok) {
        char sample[1024];
        size_t off = 0;
        for (int i = 0; i < 6; i++) {
            int n = snprintf(sample + off, sizeof(sample) - off,
                             "Device AA:BB:CC:DD:EE:%02X Headphone %d\n", i, i);
            if (n <= 0 || off + (size_t)n >= sizeof(sample)) { ok = false; break; }
            off += (size_t)n;
        }
        char names[M0_BT_MAX_DEV][28], macs[M0_BT_MAX_DEV][18];
        int cnt = ok ? bt_parse_bluetoothctl_devices(sample, names, macs, M0_BT_MAX_DEV) : 0;
        ok = ok && cnt == 6 && strcmp(macs[5], "AA:BB:CC:DD:EE:05") == 0;
    }
    if (ok) {
        m0_ui_init(&g_ui, font);
        g_ui.bt_real_active = true;
        g_ui.bt_dev_count = 6;
        for (int i = 0; i < 6; i++) {
            snprintf(g_ui.bt_dev_names[i], sizeof(g_ui.bt_dev_names[i]), "BT Device %d", i);
            snprintf(g_ui.bt_dev_macs[i], sizeof(g_ui.bt_dev_macs[i]), "AA:BB:CC:DD:EE:%02X", i);
        }
        g_ui.settings_page = M0_SET_BT;
        m0_spring_snap(&g_ui.settings_spring, 1.0f);
        g_ui.bt_list_scroll = 0;
        m0_spring_snap(&g_ui.bt_wheel_spring, 0.0f);
        g_ui.bt_paired_idx = -1;
        g_ui.bt_enabled = false;
        g_ui.bt_connecting = false;
        g_ui.bt_connected = false;

        /* Wheel scrolls the 6-device perspective wheel (0 -> 1). */
        m0_input_event wh = {M0_IN_WHEEL, 0, 0, 1, M0_KEY_NONE};
        m0_ui_handle_input(&g_ui, &wh, 0.016f);
        ok = ok && (g_ui.bt_list_scroll == 1);

        /* Drag up scrolls down the perspective wheel without selecting anything. */
        m0_input_event d0 = {M0_IN_POINTER_DOWN, 120.0f, 220.0f, 0, M0_KEY_NONE};
        m0_input_event mv = {M0_IN_POINTER_MOVE, 120.0f, 68.0f, 0, M0_KEY_NONE};
        m0_input_event u0 = {M0_IN_POINTER_UP, 120.0f, 68.0f, 0, M0_KEY_NONE};
        m0_ui_handle_input(&g_ui, &d0, 0.016f);
        m0_ui_handle_input(&g_ui, &mv, 0.016f);
        m0_ui_handle_input(&g_ui, &u0, 0.016f);
        ok = ok && (g_ui.bt_list_scroll == 5) && (g_ui.bt_paired_idx == -1);

        /* Tap centered lens (device index 5): must show connecting, NOT connected. */
        m0_spring_snap(&g_ui.bt_wheel_spring, (float)g_ui.bt_list_scroll);
        float ty = 166.0f;
        m0_input_event d1 = {M0_IN_POINTER_DOWN, 120.0f, ty, 0, M0_KEY_NONE};
        m0_input_event u1 = {M0_IN_POINTER_UP, 120.0f, ty, 0, M0_KEY_NONE};
        m0_ui_handle_input(&g_ui, &d1, 0.016f);
        m0_ui_handle_input(&g_ui, &u1, 0.016f);
        ok = ok && (g_ui.bt_paired_idx == 5) && g_ui.bt_enabled &&
             g_ui.bt_connecting && !g_ui.bt_connected;

        /* Render connecting + connected states (must not crash) then tap again to disconnect. */
        m0_ui_render(&g_ui);
        g_ui.bt_connecting = false;
        g_ui.bt_connected = true;
        m0_ui_render(&g_ui);
        m0_ui_handle_input(&g_ui, &d1, 0.016f);
        m0_ui_handle_input(&g_ui, &u1, 0.016f);
        ok = ok && (g_ui.bt_paired_idx == -1) && !g_ui.bt_enabled &&
             !g_ui.bt_connecting && !g_ui.bt_connected;
    }
    return ok;
}

/* Fix 41: event-driven standby (poll), panel blank, DAC/Bluetooth standby power-off policies. */
static bool test_fix41_standby_power(void) {
    return (standby_wait_ms(false, false, false, false, false) == 16ULL) &&
           (standby_wait_ms(false, true, true, true, true) == 16ULL) &&
           (standby_wait_ms(true, true, false, false, false) == 100ULL) &&
           (standby_wait_ms(true, false, true, false, false) == 16ULL) &&
           (standby_wait_ms(true, false, false, true, false) == 6000ULL) &&
           (standby_wait_ms(true, false, false, false, true) == 200ULL) &&
           (standby_wait_ms(true, false, false, false, false) == 30000ULL) &&
           !dac_standby_should_sleep(false, false, false, false, 999999ULL) &&
           !dac_standby_should_sleep(true, true, false, false, 999999ULL) &&
           dac_standby_should_sleep(true, false, false, false, 15000ULL) &&
           dac_standby_should_sleep(true, true, true, false, 15000ULL) &&
           !dac_standby_should_sleep(true, false, false, false, 14999ULL) &&
           !dac_standby_should_sleep(true, false, true, true, 999999ULL) &&   /* Fix 43: BT Rx active */
           !dac_standby_should_sleep(true, false, false, true, 999999ULL) &&  /* Fix 43: USB DAC active */
           !dac_standby_should_sleep(true, true, true, true, 999999ULL) &&
           !bt_should_auto_off(false, false, false, 999999ULL) &&
           !bt_should_auto_off(true, true, false, 999999ULL) &&
           !bt_should_auto_off(true, false, true, 999999ULL) &&
           bt_should_auto_off(true, false, false, 60000ULL) &&
           !bt_should_auto_off(true, false, false, 59999ULL);
}

/* Fix 42: brightness slider floor + no software double-dim on device. */
static bool test_fix42_brightness_floor(m0_font_provider font) {
    m0_ui_init(&g_ui, font);
    m0_spring_snap(&g_ui.qs_spring, 1.0f);
    m0_input_event dn = {M0_IN_POINTER_DOWN, 12.0f, 170.0f, 0, M0_KEY_NONE};
    m0_ui_handle_input(&g_ui, &dn, 0.016f);
    bool ok = (g_ui.brightness >= M0_BRIGHTNESS_MIN - 0.0001f) &&
              (g_ui.brightness <= M0_BRIGHTNESS_MIN + 0.01f) &&
              (M0_BRIGHTNESS_MIN >= 0.30f);
    m0_input_event up = {M0_IN_POINTER_UP, 12.0f, 170.0f, 0, M0_KEY_NONE};
    m0_ui_handle_input(&g_ui, &up, 0.016f);
    m0_spring_snap(&g_ui.qs_spring, 0.0f);

    static uint16_t snap_a[M0_W * M0_H];
    static uint16_t snap_b[M0_W * M0_H];
    /* Device mode: changing brightness must NOT alter the framebuffer (backlight does the dimming). */
    if (ok) {
        m0_ui_init(&g_ui, font);
        g_ui.hw_backlight = true;
        g_ui.brightness = M0_BRIGHTNESS_MIN;
        m0_ui_render(&g_ui);
        memcpy(snap_a, g_ui.gfx.fb565, sizeof(snap_a));
        g_ui.brightness = 1.0f;
        m0_ui_render(&g_ui);
        ok = (memcmp(snap_a, g_ui.gfx.fb565, sizeof(snap_a)) == 0);
    }
    /* Simulator mode: software dim still works (0.35 vs 1.0 must differ). */
    if (ok) {
        m0_ui_init(&g_ui, font);
        g_ui.hw_backlight = false;
        g_ui.brightness = M0_BRIGHTNESS_MIN;
        m0_ui_render(&g_ui);
        memcpy(snap_b, g_ui.gfx.fb565, sizeof(snap_b));
        g_ui.brightness = 1.0f;
        m0_ui_render(&g_ui);
        ok = (memcmp(snap_b, g_ui.gfx.fb565, sizeof(snap_b)) != 0);
    }
    return ok;
}

/* Fix 44: phone-side AVRCP volume parsers + instant power-press wake. */
static bool test_fix47_audio_formats(void) {
    static const char *const k_yes[] = {
        "a.mp3", "a.mp2", "a.flac", "a.wav", "a.m4a", "a.m4b", "a.aac", "a.alac",
        "a.ogg", "a.opus", "a.OPUS", "a.ape", "a.dsf", "a.dff", "a.aiff", "a.AIFF",
        "a.aif", "a.wma", "a.wv", "a.tta", "a.tak", "a.mpc", "a.dts",
        "a.mp4", "a.MP4", "a.mkv", "a.webm", "a.WEBM"
    };
    static const char *const k_no[] = {
        "a.txt", "a.jpg", "a.lrc", "a.cue", "a.part", "noext", "a.avi", "a.mov"
    };
    for (size_t i = 0; i < sizeof(k_yes) / sizeof(k_yes[0]); i++) {
        if (!is_audio_ext(k_yes[i])) {
            fprintf(stderr, "DIAG-F47: rejected %s\n", k_yes[i]);
            return false;
        }
    }
    for (size_t i = 0; i < sizeof(k_no) / sizeof(k_no[0]); i++) {
        if (is_audio_ext(k_no[i])) {
            fprintf(stderr, "DIAG-F47: accepted %s\n", k_no[i]);
            return false;
        }
    }
    /* Ensure non-MP3 containers with stray 0xFF 0xFB bytes do not get fake MP3 duration */
    const char *fake_mp4 = "/tmp/m0_f47_fake.mp4";
    FILE *fp = fopen(fake_mp4, "wb");
    if (!fp) return false;
    uint8_t junk[256];
    memset(junk, 0, sizeof(junk));
    junk[32] = 0xFFu; junk[33] = 0xFBu; junk[34] = 0x90u; junk[35] = 0x00u;
    fwrite(junk, 1, sizeof(junk), fp);
    fclose(fp);
    int dur = m0_tag_read_duration_sec(fake_mp4);
    remove(fake_mp4);
    if (dur != 0) {
        fprintf(stderr, "DIAG-F47: fake mp4 returned dur=%d\n", dur);
        return false;
    }
    return true;
}

static bool test_fix44_avrcp_and_wake(m0_font_provider font) {
    bool ok = bt_parse_avrcp_volume("   variant uint16 87\n") == 87 &&
              bt_parse_avrcp_volume("   87\n") == 87 &&
              bt_parse_avrcp_volume("   variant uint16 127") == 127 &&
              bt_parse_avrcp_volume("Error org.freedesktop.DBus...") == -1;
    if (ok) {
        const char *typed =
            "   dict entry(\n"
            "      object path \"/org/bluez/hci0/dev_18_67_EF_15_DA_80/fd0\"\n"
            "      array [\n"
            "         dict entry(\n"
            "            string \"org.bluez.MediaTransport1\"\n"
            "            array [\n";
        const char *literal =
            "   /org/bluez/hci0/dev_AA_BB_CC_DD_EE_01/sep2\n"
            "      array [\n"
            "         dict entry(\n"
            "            org.bluez.MediaTransport1\n"
            "            array [\n";
        char path[128];
        ok = bt_parse_transport_path(typed, "18:67:EF:15:DA:80", path, sizeof(path)) &&
             strcmp(path, "/org/bluez/hci0/dev_18_67_EF_15_DA_80/fd0") == 0 &&
             bt_parse_transport_path(literal, "AA:BB:CC:DD:EE:01", path, sizeof(path)) &&
             strcmp(path, "/org/bluez/hci0/dev_AA_BB_CC_DD_EE_01/sep2") == 0 &&
             !bt_parse_transport_path(typed, "AA:BB:CC:DD:EE:FF", path, sizeof(path));
    }
    if (ok) {
        /* Instant wake: the press itself lights the screen; the pending single-press
         * must not re-lock it 0.3 s later. */
        m0_ui_init(&g_ui, font);
        g_ui.screen_locked = true;
        m0_input_event pk = {M0_IN_KEY, 0, 0, 0, M0_KEY_POWER};
        m0_ui_handle_input(&g_ui, &pk, 0.016f);
        bool wake_ok = (!g_ui.screen_locked && g_ui.pwr_wake_press);
        for (int i = 0; i < 30; i++) m0_ui_update(&g_ui, 0.016f);
        wake_ok = wake_ok && !g_ui.screen_locked && !g_ui.pwr_wake_press;
        /* Double press while locked: wake instantly, shortcut still fires, no re-lock. */
        bool dbl_ok = true;
        m0_ui_init(&g_ui, font);
        g_ui.screen_locked = true;
        bool was_playing = g_ui.playing;
        m0_ui_handle_input(&g_ui, &pk, 0.016f);
        m0_ui_handle_input(&g_ui, &pk, 0.016f);
        for (int i = 0; i < 30; i++) m0_ui_update(&g_ui, 0.016f);
        dbl_ok = !g_ui.screen_locked && (g_ui.playing != was_playing);
        if (!wake_ok || !dbl_ok) {
            fprintf(stderr, "DIAG-FIX44-WAKE: wake=%d dbl=%d\n", (int)wake_ok, (int)dbl_ok);
        }
        ok = ok && wake_ok && dbl_ok;
    }
    return ok;
}

static int run_self_test(const char *font_path) {
    if (!m0_spring_self_check() || !m0_theme_self_check() || !m0_lyrics_tag_self_check()) {
        fprintf(stderr, "ERROR: core self-check failed\n");
        return 1;
    }

    m0_font_provider font = m0_platform_ft_font_init(font_path);
    if (!font.rasterize) {
        fprintf(stderr, "ERROR: FreeType2 font backend init failed (try M0_FONT_PATH=...)\n");
        return 1;
    }

    /* Smoke-test Chinese glyph rasterization (海 / 声 / 播放) */
    const uint32_t samples[] = {0x6D77u, 0x58F0u, 0x64ADu, 0x653Eu};
    int nonzero_total = 0;
    for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
        m0_glyph_bitmap bm;
        if (!font.rasterize(font.ctx, samples[i], 14, M0_WEIGHT_REGULAR, &bm) || bm.width <= 0 || bm.height <= 0) {
            fprintf(stderr, "ERROR: glyph U+%04X rasterized empty\n", samples[i]);
            m0_platform_ft_font_shutdown();
            return 1;
        }
        int nz = 0;
        for (int p = 0; p < bm.width * bm.height; p++) {
            if (bm.alpha[p] > 0) nz++;
        }
        nonzero_total += nz;
    }

    m0_ui_init(&g_ui, font);
    m0_ui_update(&g_ui, 1.0f / 60.0f);
    m0_ui_render(&g_ui);

    uint16_t px565 = argb32_to_rgb565(g_ui.gfx.fb[M0_W * 120 + 120]);
    m0_ui_print_memory_budget(&g_ui);

    /* Self-test recursive TF card audio scanner & hciplayer command formatters (heap-allocated so
     * MIPS binary wastes zero static BSS on test_lib when running normally). */
    m0_tf_library *test_lib = (m0_tf_library *)calloc(1, sizeof(*test_lib));
    char tmp_dir[64];
    snprintf(tmp_dir, sizeof(tmp_dir), "/tmp/m0pro-tf-qa-%ld", (long)getpid());
    char cache_tmp[80];
    snprintf(cache_tmp, sizeof(cache_tmp), "/tmp/m0pro-lib-qa-%ld.idx", (long)getpid());
    int scan_cnt = -1;
    bool cache_ok = false;
    if (test_lib && mkdir(tmp_dir, 0755) == 0) {
        char p[320];
        snprintf(p, sizeof(p), "%s/.rockbox", tmp_dir);
        mkdir(p, 0755);
        snprintf(p, sizeof(p), "%s/Albums", tmp_dir);
        mkdir(p, 0755);
        const char *files[] = {
            "c.wav", "Albums/b.FLAC", "a.mp3",
            ".rockbox/skip.mp3", "._junk.mp3", "notes.txt"
        };
        for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
            snprintf(p, sizeof(p), "%s/%s", tmp_dir, files[i]);
            FILE *fp = fopen(p, "wb");
            if (fp) fclose(fp);
        }
        scan_cnt = m0_tf_scan_music(tmp_dir, test_lib);
        if (scan_cnt == 3 && m0_tf_save_cache(cache_tmp, tmp_dir, test_lib)) {
            char first_orig[M0_TF_PATH_CAP];
            snprintf(first_orig, sizeof(first_orig), "%s", test_lib->paths[0]);
            memset(test_lib, 0, sizeof(*test_lib));
            bool hit = m0_tf_load_cache(cache_tmp, tmp_dir, test_lib);
            bool match = hit && test_lib->count == 3 && strcmp(test_lib->paths[0], first_orig) == 0;
            /* Corrupt one byte -> cache loader must reject cleanly */
            FILE *cfp = fopen(cache_tmp, "r+b");
            if (cfp) {
                fseek(cfp, 24, SEEK_SET);
                int b = fgetc(cfp);
                fseek(cfp, 24, SEEK_SET);
                fputc(b ^ 0xFF, cfp);
                fclose(cfp);
            }
            bool bad_rejected = !m0_tf_load_cache(cache_tmp, tmp_dir, test_lib);
            /* Reload clean scan for sort_ok assertion below */
            scan_cnt = m0_tf_scan_music(tmp_dir, test_lib);
            cache_ok = match && bad_rejected;
        }
        remove(cache_tmp);
        for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
            snprintf(p, sizeof(p), "%s/%s", tmp_dir, files[i]);
            remove(p);
        }
        snprintf(p, sizeof(p), "%s/.rockbox", tmp_dir);
        rmdir(p);
        snprintf(p, sizeof(p), "%s/Albums", tmp_dir);
        rmdir(p);
        rmdir(tmp_dir);
    }
    char cbuf[320];
    bool fmt_ok =
        hci_fmt_set_songurl(cbuf, sizeof(cbuf), "/mnt/mmc/test.flac") &&
        strcmp(cbuf, "{set-songurl\\/mnt/mmc/test.flac|ss=0|0|0|0|0|90}") == 0 &&
        hci_fmt_play(cbuf, sizeof(cbuf)) && strcmp(cbuf, "{mcl-play\\null}") == 0 &&
        hci_fmt_pause(cbuf, sizeof(cbuf)) && strcmp(cbuf, "{mcl-pause\\null}") == 0 &&
        hci_fmt_stop(cbuf, sizeof(cbuf)) && strcmp(cbuf, "{mcl-stop\\null}") == 0 &&
        hci_fmt_seek(cbuf, sizeof(cbuf), 98) && strcmp(cbuf, "{mcl-seek\\98}") == 0 &&
        hci_fmt_vol(cbuf, sizeof(cbuf), 50) && strcmp(cbuf, "{mcl-setvol\\12850}") == 0 &&
        hci_fmt_softvolflag(cbuf, sizeof(cbuf), false) && strcmp(cbuf, "{mcl-softvolflag\\0}") == 0 &&
        hci_fmt_softvolflag(cbuf, sizeof(cbuf), true) && strcmp(cbuf, "{mcl-softvolflag\\1}") == 0 &&
        hci_fmt_outputway(cbuf, sizeof(cbuf), false) && strcmp(cbuf, "{mcl-setoutputway\\0}") == 0 &&
        hci_fmt_spectrum(cbuf, sizeof(cbuf)) && strcmp(cbuf, "{mcl-getspectrum\\null}") == 0 &&
        hci_fmt_uvmeter(cbuf, sizeof(cbuf)) && strcmp(cbuf, "{mcl-getuvmeter\\null}") == 0 &&
        hci_fmt_status(cbuf, sizeof(cbuf)) && strcmp(cbuf, "{player-status\\request}") == 0;

    int eq_pop[5] = {3, 2, 0, 2, 3};
    int eq_zero[5] = {0, 0, 0, 0, 0};
    bool audio_hw_ok =
        (m0_dac_pack_lr_vol(50, 0) == ((50u << 8) | 50u)) &&
        (m0_dac_pack_lr_vol(50, -3) == ((50u << 8) | 44u)) &&
        (m0_dac_pack_lr_vol(50, 4) == ((42u << 8) | 50u)) &&
        (m0_dac_pack_lr_vol(4, -6) == ((4u << 8) | 0u)) &&
        (m0_dac_pack_lr_vol(0, 6) == 0u) &&
        hci_fmt_seteq_5band(cbuf, sizeof(cbuf), 0, eq_pop) &&
        strcmp(cbuf, "{mcl-seteq\\0|0|0|0|0|0|0|0|0|0|0}") == 0 &&
        hci_fmt_seteq_5band(cbuf, sizeof(cbuf), 1, eq_zero) &&
        strcmp(cbuf, "{mcl-seteq\\0|0|0|0|0|0|0|0|0|0|0}") == 0 &&
        hci_fmt_seteq_5band(cbuf, sizeof(cbuf), 1, eq_pop) &&
        strcmp(cbuf, "{mcl-seteq\\3.0|3.0|2.5|2.0|1.0|0.0|1.0|2.0|2.5|3.0|2}") == 0 &&
        (M0_DAC_IOCTL_SET_VOL == 0xc0044d00u) &&
        (M0_DAC_IOCTL_SET_GAIN == 0xc0044d0du) &&
        (M0_DAC_IOCTL_SET_FILTER == 0xc0044d19u);

    /* Self-test rotary decoder: 4-edge Gray quadrature + autorepeat + single-key pulse mode */
    m0_rotary_key_state rst = {0, 0, 0, 0, 0};
    int cw_sum = 0, ccw_sum = 0;
    const int cw_seq[4][2]  = {{M0_ROTARY_KEY1, 1}, {M0_ROTARY_KEY2, 1}, {M0_ROTARY_KEY1, 0}, {M0_ROTARY_KEY2, 0}};
    const int ccw_seq[4][2] = {{M0_ROTARY_KEY2, 1}, {M0_ROTARY_KEY1, 1}, {M0_ROTARY_KEY2, 0}, {M0_ROTARY_KEY1, 0}};
    for (int i = 0; i < 4; i++) cw_sum += m0_rotary_key_step(&rst, cw_seq[i][0], cw_seq[i][1]);
    cw_sum += m0_rotary_key_step(&rst, M0_ROTARY_KEY1, 2); /* autorepeat ignored */
    for (int i = 0; i < 4; i++) ccw_sum += m0_rotary_key_step(&rst, ccw_seq[i][0], ccw_seq[i][1]);
    int pulse_cw = 0, pulse_ccw = 0;
    pulse_cw += m0_rotary_key_step(&rst, M0_ROTARY_KEY1, 1);
    pulse_cw += m0_rotary_key_step(&rst, M0_ROTARY_KEY1, 0);
    pulse_ccw += m0_rotary_key_step(&rst, M0_ROTARY_KEY2, 1);
    pulse_ccw += m0_rotary_key_step(&rst, M0_ROTARY_KEY2, 0);
    bool rotary_ok = (cw_sum == (M0_ROTARY_INVERT ? -1 : 1)) &&
                     (ccw_sum == (M0_ROTARY_INVERT ? 1 : -1)) &&
                     (pulse_cw == (M0_ROTARY_INVERT ? -1 : 1)) &&
                     (pulse_ccw == (M0_ROTARY_INVERT ? 1 : -1));

    /* Verify zero demo data in real-device build + sorted TF scan + v2 state favorites +
     * folders create-playlist hit + unknown real duration (no 240s cutoff) + player-nextstatus IPC */
    bool sort_ok = (test_lib && scan_cnt == 3 &&
                    strcmp(tf_basename(test_lib->paths[0]), "a.mp3") == 0 &&
                    strcmp(tf_basename(test_lib->paths[1]), "b.FLAC") == 0 &&
                    strcmp(tf_basename(test_lib->paths[2]), "c.wav") == 0);
    free(test_lib);
    test_lib = NULL;
    bool no_demo_ok = (m0_ui_track_count(&g_ui) == 0 &&
                       !g_ui.playing &&
                       !g_ui.output_balanced &&
                       !g_ui.favorites[0] &&
                       g_ui.recent_count == 0 &&
                       !g_ui.playlists[0].active);
    /* Verify v2 state roundtrip preserves high-index favorites without polluting neighbors */
    bool state_fav_ok = false;
    {
        char spath[64];
        snprintf(spath, sizeof(spath), "/tmp/m0pro-state-qa-%ld.bin", (long)getpid());
        g_ui.favorites[2500] = true;
        g_ui.playlists[0].active = true;
        snprintf(g_ui.playlists[0].name, sizeof(g_ui.playlists[0].name), "TestPL");
        if (m0_ui_save_state(&g_ui, spath)) {
            m0_ui_init(&g_ui, font);
            if (m0_ui_load_state(&g_ui, spath)) {
                state_fav_ok = g_ui.favorites[2500] && !g_ui.favorites[12] && !g_ui.favorites[13] &&
                               g_ui.playlists[0].active && strcmp(g_ui.playlists[0].name, "TestPL") == 0;
            }
        }
        remove(spath);
    }
    /* Verify real-device folder tab row 2 opens create-playlist modal (no ghost demo dirs) */
    m0_ui_init(&g_ui, font);
    g_ui.lib_tab = M0_TAB_FOLDERS;
    g_ui.filter_mode = M0_FILTER_NONE;
    m0_input_event k_ent_f = {M0_IN_KEY, 0, 0, 0, M0_KEY_ENTER};
    g_ui.list_cursor = 2; /* row 0=fav, 1=recent, 2=+新建歌单 */
    m0_ui_handle_input(&g_ui, &k_ent_f, 1.0f / 60.0f);
    for (int k = 0; k < 25; k++) m0_ui_update(&g_ui, 0.02f);
    bool folder_create_ok = g_ui.pl_create_open && (g_ui.filter_mode == M0_FILTER_NONE);
    g_ui.pl_create_open = false;

    /* Verify real track unknown duration (0) never auto-cuts at 240s, and nextstatus\exit advances */
    const char *rtracks[2] = {"/mnt/mmc/01.flac", "/mnt/mmc/02.flac"};
    m0_ui_init(&g_ui, font);
    m0_ui_load_real_tracks(&g_ui, rtracks, 2);
    g_ui.playing = true;
    g_ui.track_pos_sec = 250.0f;
    m0_ui_update(&g_ui, 0.05f);
    bool no_cutoff_ok = (g_ui.active_track == 0 && g_ui.real_duration_sec == 0);
    bool ipc_next_ok = m0_ui_apply_ipc_reply(&g_ui, "player-nextstatus\\exit") &&
                       (g_ui.active_track == 1);
    m0_ui_init(&g_ui, font);

    m0_power_ctx pctx = {NULL, NULL, -1, 0, M0_POWER_NONE};
    m0_ui_set_power_callback(&g_ui, platform_power_action_cb, &pctx);
    m0_ui_trigger_power_button(&g_ui, M0_POWER_POWEROFF);
    bool power_ok = (pctx.call_count == 0);
    m0_ui_trigger_power_button(&g_ui, M0_POWER_POWEROFF);
    power_ok = power_ok && (pctx.call_count == 1 && pctx.last_action == M0_POWER_POWEROFF);
    m0_ui_trigger_power_button(&g_ui, M0_POWER_REBOOT_ROCKBOX);
    m0_ui_trigger_power_button(&g_ui, M0_POWER_REBOOT_ROCKBOX);
    power_ok = power_ok && (pctx.call_count == 2 && pctx.last_action == M0_POWER_REBOOT_ROCKBOX);
    uint32_t dummy_cov[M0_COVER_SIZE * M0_COVER_SIZE];
    bool cover_safe_ok = !platform_load_cover(NULL, "/nonexistent/x.flac", dummy_cov, M0_COVER_SIZE);
    /* Verify boot policies, gapless IPC, .m3u roundtrip, and UTF-8/GBK TXT reader hook */
    bool gapless_ipc_ok =
        hci_fmt_set_gapless(cbuf, sizeof(cbuf), "/mnt/mmc/next.flac") &&
        strcmp(cbuf, "{set-gapless\\/mnt/mmc/next.flac|ss=0|0|0|0|90}") == 0 &&
        hci_fmt_close_gapless(cbuf, sizeof(cbuf)) &&
        strcmp(cbuf, "{mcl-closegapless\\null}") == 0;
    bool boot_pol_ok =
        (m0_apply_boot_vol_policy(false, 80, 100, 0) == 50) &&
        (m0_apply_boot_vol_policy(true, 62, 100, 0) == 62) &&
        (m0_apply_boot_vol_policy(true, 90, 75, 0) == 75) &&
        (m0_apply_boot_vol_policy(true, 62, 100, 1) == 30) &&
        (m0_apply_boot_vol_policy(true, 62, 100, 2) == 50);
    {
        m0_ui_init(&g_ui, font);
        g_ui.resume_playback = false;
        g_ui.track_pos_sec = 42.0f;
        m0_apply_boot_resume_policy(&g_ui, 3, true);
        boot_pol_ok = boot_pol_ok && !g_ui.playing && (g_ui.track_pos_sec == 0.0f);
        g_ui.resume_playback = true;
        g_ui.track_pos_sec = 42.0f;
        m0_apply_boot_resume_policy(&g_ui, 3, true);
        boot_pol_ok = boot_pol_ok && g_ui.playing && (g_ui.track_pos_sec == 42.0f);
        m0_apply_boot_resume_policy(&g_ui, 0, true);
        boot_pol_ok = boot_pol_ok && !g_ui.playing;
    }

    bool m3u_ok = false;
    {
        char mdir[96], pldir[128];
        snprintf(mdir, sizeof(mdir), "/tmp/m0pro-m3u-%ld", (long)getpid());
        snprintf(pldir, sizeof(pldir), "%s/Playlists", mdir);
        mkdir(mdir, 0755);
        mkdir(pldir, 0755);
        const char *lpaths[3] = {"/tmp/m0pro-m3u/a.flac", "/tmp/m0pro-m3u/b.mp3", "/tmp/m0pro-m3u/c.wav"};
        bool sel[M0_REAL_MAX_TRACKS];
        memset(sel, 0, sizeof(sel));
        sel[0] = true;
        sel[2] = true;
        if (m0_m3u_export_playlist(pldir, "夜听", sel, lpaths, 3)) {
            m0_playlist loaded_pls[M0_MAX_PLAYLISTS];
            memset(loaded_pls, 0, sizeof(loaded_pls));
            int imp = m0_m3u_import_dir(pldir, "/tmp/m0pro-m3u", lpaths, 3, loaded_pls, M0_MAX_PLAYLISTS);
            m3u_ok = (imp == 1 && loaded_pls[0].active &&
                      strcmp(loaded_pls[0].name, "夜听") == 0 &&
                      loaded_pls[0].tracks[0] && !loaded_pls[0].tracks[1] && loaded_pls[0].tracks[2]);
        }
        char rm_p[192];
        snprintf(rm_p, sizeof(rm_p), "%s/夜听.m3u", pldir);
        remove(rm_p);
        rmdir(pldir);
        rmdir(mdir);
    }

    bool gbk_reader_ok = false;
    {
        char bdir[96], books_sub[128], u8p[160], gbkp[160];
        snprintf(bdir, sizeof(bdir), "/tmp/m0pro-txt-%ld", (long)getpid());
        snprintf(books_sub, sizeof(books_sub), "%s/Books", bdir);
        snprintf(u8p, sizeof(u8p), "%s/utf8demo.txt", books_sub);
        snprintf(gbkp, sizeof(gbkp), "%s/gbkdemo.txt", books_sub);
        mkdir(bdir, 0755);
        mkdir(books_sub, 0755);
        FILE *f1 = fopen(u8p, "wb");
        if (f1) {
            fputs("第1章 标题\n这是一段 UTF-8 正文。", f1);
            fclose(f1);
        }
        static const uint8_t gbk_sample[] = {
            0xB5, 0xDA, '1', 0xD5, 0xC2, ' ', 0xC4, 0xE3, 0xBA, 0xC3, '\n',
            0xD6, 0xD0, 0xCE, 0xC4, 0xB2, 0xE2, 0xCA, 0xD4
        };
        FILE *f2 = fopen(gbkp, "wb");
        if (f2) {
            fwrite(gbk_sample, 1, sizeof(gbk_sample), f2);
            fclose(f2);
        }
        m0_tf_books bk;
        int bc = m0_books_scan(bdir, &bk);
        if (bc == 2) {
            int gidx = strstr(bk.paths[0], "gbkdemo") ? 0 : 1;
            const char *txt = NULL;
            if (m0_books_load_cb(&bk, gidx, &txt) && txt &&
                strstr(txt, "第1章 你好") != NULL &&
                strstr(txt, "中文测试") != NULL) {
                m0_ui_init(&g_ui, font);
                m0_ui_set_real_books(&g_ui, bk.metas, bk.count, m0_books_load_cb, &bk);
                g_ui.reader_book = gidx;
                g_ui.reader_mode = M0_RDR_READING;
                g_ui.reader_dirty = true;
                m0_ui_render(&g_ui);
                gbk_reader_ok = (g_ui.reader_page_count >= 1 && g_ui.reader_chap_count == 1);
            }
        }
        m0_books_free(&bk);
        remove(u8p);
        remove(gbkp);
        rmdir(books_sub);
        rmdir(bdir);
    }

    m0_lyrics_set_gbk_decoder(m0_gbk_decode_hook);

    /* Self-test KEY_POWER dedupe under simulated 500ms frame stall */
    m0_pwr_dedupe_state pst;
    memset(&pst, 0, sizeof(pst));
    bool pwr_dedupe_ok =
        m0_pwr_dedupe_step(&pst, 1, 1, 1000ULL) &&
        !m0_pwr_dedupe_step(&pst, 2, 1, 1500ULL) && /* duplicate from event2 after 500ms stall! */
        !m0_pwr_dedupe_step(&pst, 1, 2, 1600ULL) && /* autorepeat ignored */
        !m0_pwr_dedupe_step(&pst, 2, 0, 1700ULL) &&
        !m0_pwr_dedupe_step(&pst, 1, 0, 1710ULL) &&
        m0_pwr_dedupe_step(&pst, 1, 1, 2200ULL);    /* next press fires cleanly */

    /* Self-test FLAC/MP3 tag meta reader + '_' fallback + real Artist/Album catalog + preview cover */
    bool tag_cat_ok = false;
    {
        char tdir[96], flp[160], fbp[160];
        snprintf(tdir, sizeof(tdir), "/tmp/m0pro-tag-%ld", (long)getpid());
        snprintf(flp, sizeof(flp), "%s/rawname.flac", tdir);
        snprintf(fbp, sizeof(fbp), "%s/Guiano_舞.flac", tdir);
        mkdir(tdir, 0755);
        FILE *ff = fopen(flp, "wb");
        if (ff) {
            /* Minimal FLAC with VORBIS_COMMENT: TITLE=舞, ARTIST=Guiano, ALBUM=TestLP */
            const char *c1 = "TITLE=\xE8\x88\x9E";
            const char *c2 = "ARTIST=Guiano";
            const char *c3 = "ALBUM=TestLP";
            uint32_t l1 = (uint32_t)strlen(c1), l2 = (uint32_t)strlen(c2), l3 = (uint32_t)strlen(c3);
            uint32_t blen = 4 + 0 + 4 + (4 + l1) + (4 + l2) + (4 + l3);
            uint8_t fh[8] = {'f', 'L', 'a', 'C', 0x84u, (uint8_t)(blen >> 16), (uint8_t)(blen >> 8), (uint8_t)blen};
            uint8_t z4[4] = {0, 0, 0, 0};
            uint8_t cnt[4] = {3, 0, 0, 0};
            fwrite(fh, 1, 8, ff);
            fwrite(z4, 1, 4, ff);
            fwrite(cnt, 1, 4, ff);
            uint8_t ll[4];
            ll[0] = (uint8_t)l1; ll[1] = 0; ll[2] = 0; ll[3] = 0; fwrite(ll, 1, 4, ff); fwrite(c1, 1, l1, ff);
            ll[0] = (uint8_t)l2; fwrite(ll, 1, 4, ff); fwrite(c2, 1, l2, ff);
            ll[0] = (uint8_t)l3; fwrite(ll, 1, 4, ff); fwrite(c3, 1, l3, ff);
            fclose(ff);
        }
        char tt[64], ta[64], tal[64];
        bool meta_hit = m0_tag_read_meta(flp, tt, sizeof(tt), ta, sizeof(ta), tal, sizeof(tal)) &&
                        strcmp(tt, "\xE8\x88\x9E") == 0 && strcmp(ta, "Guiano") == 0 && strcmp(tal, "TestLP") == 0;
        m0_tf_library *mlib = (m0_tf_library *)calloc(1, sizeof(m0_tf_library));
        m0_tf_meta_store *mst = (m0_tf_meta_store *)calloc(1, sizeof(m0_tf_meta_store));
        if (mlib && mst && meta_hit) {
            mlib->count = 2;
            snprintf(mlib->paths[0], M0_TF_PATH_CAP, "%s", flp);
            snprintf(mlib->paths[1], M0_TF_PATH_CAP, "%s", fbp);
            m0_meta_scan_library(mlib, mst, NULL, NULL);
            const char *pt[2] = {mlib->paths[0], mlib->paths[1]};
            m0_ui_init(&g_ui, font);
            m0_ui_load_real_tracks(&g_ui, pt, 2);
            m0_ui_set_real_catalog(&g_ui, &mst->cat);
            /* Regression: tapping bottom-left pill must cycle Tracks -> Artists -> Albums -> Folders -> Tracks */
            g_ui.lib_tab = M0_TAB_TRACKS;
            g_ui.filter_mode = M0_FILTER_NONE;
            g_ui.screen_locked = false;
            m0_spring_snap(&g_ui.trans_spring, 0.0f);
            m0_input_event tap_pill = {M0_IN_POINTER_DOWN, 36.0f, 218.0f, 0, M0_KEY_NONE};
            m0_ui_handle_input(&g_ui, &tap_pill, 0.016f);
            bool cyc1 = (g_ui.lib_tab == M0_TAB_ARTISTS);
            m0_ui_render(&g_ui);
            m0_ui_handle_input(&g_ui, &tap_pill, 0.016f);
            bool cyc2 = (g_ui.lib_tab == M0_TAB_ALBUMS);
            m0_ui_render(&g_ui);
            m0_ui_handle_input(&g_ui, &tap_pill, 0.016f);
            bool cyc3 = (g_ui.lib_tab == M0_TAB_FOLDERS);
            m0_ui_handle_input(&g_ui, &tap_pill, 0.016f);
            bool cyc4 = (g_ui.lib_tab == M0_TAB_TRACKS);
            tag_cat_ok = cyc1 && cyc2 && cyc3 && cyc4 &&
                         (strcmp(m0_ui_track_title(&g_ui, 0), "\xE8\x88\x9E") == 0) &&
                         (strcmp(m0_ui_track_artist(&g_ui, 0), "Guiano") == 0) &&
                         (strcmp(m0_ui_track_title(&g_ui, 1), "\xE8\x88\x9E") == 0) &&
                         (mst->cat.artist_count == 1) && (mst->cat.album_count == 1) &&
                         (mst->cat.artist_track_cnt[0] == 2);
            /* Verify >256 unique artists do NOT truncate (M0_REAL_MAX_GROUPS == 4096) */
            mlib->count = 320;
            for (int k = 0; k < 320; k++) {
                snprintf(mlib->paths[k], M0_TF_PATH_CAP, "/nonexistent/Artist%03d_Song%03d.flac", k, k);
            }
            m0_meta_scan_library(mlib, mst, NULL, NULL);
            /* Regression: fast-scroll index HUD on real Artists/Albums/UTF-8 tracks must NOT show '?' */
            const char *pt5[5] = {mlib->paths[0], mlib->paths[1], mlib->paths[2], mlib->paths[3], mlib->paths[4]};
            m0_ui_load_real_tracks(&g_ui, pt5, 5);
            snprintf(mst->artist_names[3], sizeof(mst->artist_names[3]), "\xE7\x8E\x89\xE7\xBD\xAE\xE6\xB5\xA9\xE4\xBA\x8C");
            snprintf(mst->titles[3], sizeof(mst->titles[3]), "\xE8\x88\x9E");
            m0_ui_set_real_catalog(&g_ui, &mst->cat);
            g_ui.lib_tab = M0_TAB_ARTISTS;
            g_ui.list_cursor = 0;
            g_ui.filter_mode = M0_FILTER_NONE;
            g_ui.wheel_last_time = -1.0f;
            m0_input_event w_dn = {M0_IN_WHEEL, 0, 0, 1, M0_KEY_NONE};
            m0_ui_handle_input(&g_ui, &w_dn, 0.016f);
            m0_ui_update(&g_ui, 0.05f);
            m0_ui_handle_input(&g_ui, &w_dn, 0.016f);
            bool idx_artist_ok = (g_ui.list_cursor == 4 || g_ui.list_cursor == 3) &&
                                 (g_ui.index_letter[0] != '?') && (g_ui.index_letter[0] != '\0');
            /* Force cursor=0 and exact burst to hit index 3 = 玉置浩二 / 舞 */
            g_ui.list_cursor = 0;
            g_ui.wheel_last_time = -1.0f;
            m0_ui_handle_input(&g_ui, &w_dn, 0.016f); /* -> 1 */
            m0_ui_update(&g_ui, 0.05f);
            m0_ui_update(&g_ui, 0.05f);                /* gap=0.10 -> burst=2 -> 1+2=3 */
            m0_ui_handle_input(&g_ui, &w_dn, 0.016f);
            idx_artist_ok = idx_artist_ok && (strcmp(g_ui.index_letter, "Y") == 0);
            g_ui.lib_tab = M0_TAB_TRACKS;
            g_ui.list_cursor = 0;
            g_ui.wheel_last_time = -1.0f;
            m0_ui_handle_input(&g_ui, &w_dn, 0.016f); /* -> 1 */
            m0_ui_update(&g_ui, 0.05f);
            m0_ui_update(&g_ui, 0.05f);                /* gap=0.10 -> burst=2 -> 1+2=3 */
            m0_ui_handle_input(&g_ui, &w_dn, 0.016f);
            bool idx_track_ok = (strcmp(g_ui.index_letter, "W") == 0);
            if (!idx_artist_ok || !idx_track_ok) {
                fprintf(stderr, "DIAG: cur=%d idx='%s' artist_ok=%d track_ok=%d\n",
                        g_ui.list_cursor, g_ui.index_letter, (int)idx_artist_ok, (int)idx_track_ok);
            }
            tag_cat_ok = tag_cat_ok && (M0_REAL_MAX_GROUPS == 4096) && (mst->cat.artist_count == 320) &&
                         idx_artist_ok && idx_track_ok;
            /* Regression: Tracks & Artists must sort A-Z mixed with Hanzi Pinyin -> Kana Gojuon -> digits */
            mlib->count = 7;
            snprintf(mlib->paths[0], M0_TF_PATH_CAP, "/nonexistent/Zzz_beta.flac");
            snprintf(mlib->paths[1], M0_TF_PATH_CAP, "/nonexistent/Aaa_\xE7\x81\xB0\xE6\xBE\x88.flac"); /* 灰澈 H */
            snprintf(mlib->paths[2], M0_TF_PATH_CAP, "/nonexistent/Mmm_apple.flac");
            snprintf(mlib->paths[3], M0_TF_PATH_CAP, "/nonexistent/Bbb_\xE8\x88\x9E.flac"); /* 舞 W */
            snprintf(mlib->paths[4], M0_TF_PATH_CAP, "/nonexistent/Ccc_\xE3\x83\xA8\xE3\x83\xAB\xE3\x82\xB7\xE3\x82\xAB.flac"); /* ヨルシカ や */
            snprintf(mlib->paths[5], M0_TF_PATH_CAP, "/nonexistent/Ddd_\xE3\x81\x84\xE3\x81\xAE\xE3\x81\xA1.flac"); /* いのち あ */
            snprintf(mlib->paths[6], M0_TF_PATH_CAP, "/nonexistent/Eee_17song.flac");
            m0_meta_scan_library(mlib, mst, NULL, NULL);
            bool sort_title_ok = (strcmp(mst->titles[0], "apple") == 0) &&
                                 (strcmp(mst->titles[1], "beta") == 0) &&
                                 (strcmp(mst->titles[2], "\xE7\x81\xB0\xE6\xBE\x88") == 0) && /* H */
                                 (strcmp(mst->titles[3], "\xE8\x88\x9E") == 0) && /* W */
                                 (strcmp(mst->titles[4], "\xE3\x81\x84\xE3\x81\xAE\xE3\x81\xA1") == 0) && /* あ */
                                 (strcmp(mst->titles[5], "\xE3\x83\xA8\xE3\x83\xAB\xE3\x82\xB7\xE3\x82\xAB") == 0) && /* や */
                                 (strcmp(mst->titles[6], "17song") == 0);
            bool sort_artist_ok = (mst->cat.artist_count == 7) &&
                                  (strcmp(mst->artist_names[0], "Aaa") == 0) &&
                                  (strcmp(mst->artist_names[6], "Zzz") == 0) &&
                                  (strstr(mlib->paths[mst->path_index[0]], "Mmm_apple.flac") != NULL);
            if (!sort_title_ok || !sort_artist_ok) {
                fprintf(stderr, "DIAG-SORT: t=[%s,%s,%s,%s,%s,%s,%s]\n",
                        mst->titles[0], mst->titles[1], mst->titles[2], mst->titles[3],
                        mst->titles[4], mst->titles[5], mst->titles[6]);
            }
            tag_cat_ok = tag_cat_ok && sort_title_ok && sort_artist_ok;
            /* Regression: List <-> Now Playing two-stage transition
             * t=0.00 -> right panel covers (220,120)
             * t=0.42 -> right panel retracted off right edge, NP bottom controls NOT yet visible at (120,210)
             * t=1.00 -> NP bottom controls fully settled at (120,210) */
            {
                m0_ui_set_real_catalog(&g_ui, &mst->cat);
                g_ui.reduced_motion = false;
                g_ui.screen_locked = false;
                g_ui.lib_tab = M0_TAB_TRACKS;
                g_ui.filter_mode = M0_FILTER_NONE;
                g_ui.active_track = 0;
                g_ui.list_cursor = 0;
                g_ui.real_cover_valid = false;
                g_ui.preview_cover_valid = false;
                for (int p = 0; p < M0_COVER_SIZE * M0_COVER_SIZE; p++) {
                    g_ui.covers[0][p] = 0xFF00E000u;
                }
                m0_spring_snap(&g_ui.lyrics_spring, 0.0f);
                m0_spring_snap(&g_ui.trans_spring, 0.0f);
                m0_ui_render(&g_ui);
                uint32_t r0 = g_ui.gfx.fb[120 * M0_W + 220];

                m0_spring_snap(&g_ui.trans_spring, 0.42f);
                m0_ui_render(&g_ui);
                uint32_t r42 = g_ui.gfx.fb[120 * M0_W + 220];
                uint32_t b42 = g_ui.gfx.fb[210 * M0_W + 120];

                m0_spring_snap(&g_ui.trans_spring, 1.0f);
                m0_ui_render(&g_ui);
                uint32_t b100 = g_ui.gfx.fb[210 * M0_W + 120];

                /* Verify green dominance: at t=0 panel obscures right edge; at t=0.42 BOTH right & bottom show clean green cover */
                bool panel_on_0 = (((r0 >> 8) & 0xFFu) < 180u);
                bool panel_off_42 = (((r42 >> 8) & 0xFFu) > 200u) && (((r42 >> 16) & 0xFFu) < 40u);
                bool ctrl_off_42 = (((b42 >> 8) & 0xFFu) > 200u) && (((b42 >> 16) & 0xFFu) < 40u);
                bool ctrl_on_100 = (((b100 >> 8) & 0xFFu) < 180u) || (((b100 >> 16) & 0xFFu) > 60u);
                if (!(panel_on_0 && panel_off_42 && ctrl_off_42 && ctrl_on_100)) {
                    fprintf(stderr, "DIAG-TRANS: r0=%08x r42=%08x b42=%08x b100=%08x ok=%d%d%d%d\n",
                            r0, r42, b42, b100, (int)panel_on_0, (int)panel_off_42,
                            (int)ctrl_off_42, (int)ctrl_on_100);
                }
                tag_cat_ok = tag_cat_ok && panel_on_0 && panel_off_42 && ctrl_off_42 && ctrl_on_100;
            }
            /* Regression: Play Queue must load & render real covers for ALL visible rows (not demo placeholders) */
            {
                const char *qptrs[3] = {
                    mlib->paths[mst->path_index[0]], /* Mmm_apple -> blue */
                    mlib->paths[mst->path_index[1]], /* Zzz_beta -> red */
                    mlib->paths[mst->path_index[2]]  /* Aaa_灰澈 -> green */
                };
                m0_ui_load_real_tracks(&g_ui, qptrs, 3);
                int qhits[3] = {0, 0, 0};
                m0_ui_set_cover_loader(&g_ui, dummy_queue_cover_loader, qhits);
                g_ui.queue_open = true;
                g_ui.queue_count = 3;
                g_ui.queue_order[0] = 0;
                g_ui.queue_order[1] = 1;
                g_ui.queue_order[2] = 2;
                g_ui.queue_cursor = 1;
                g_ui.active_track = 0;
                m0_spring_snap(&g_ui.trans_spring, 1.0f);
                m0_spring_snap(&g_ui.queue_spring, 1.0f);
                m0_spring_snap(&g_ui.queue_wheel_spring, 1.0f);
                for (int f = 0; f < 6; f++) {
                    m0_ui_update(&g_ui, 0.016f);
                    m0_ui_render(&g_ui);
                }
                bool q_loaded_all = (qhits[0] > 0 && qhits[1] > 0 && qhits[2] > 0);
                /* Check center of row 1 (focused) thumbnail around x=39, y=144 is red (0xFFFF3030) */
                uint32_t px_mid = g_ui.gfx.fb[144 * M0_W + 39];
                bool q_mid_red = (((px_mid >> 16) & 0xFFu) > 200u) && (((px_mid >> 8) & 0xFFu) < 90u);
                if (!q_loaded_all || !q_mid_red) {
                    fprintf(stderr, "DIAG-QCOV: hits=[%d,%d,%d] mid=%08x loaded=%d red=%d\n",
                            qhits[0], qhits[1], qhits[2], px_mid, (int)q_loaded_all, (int)q_mid_red);
                }
                /* Regression: Queue near-big/far-small perspective must be strong (hero red >= 48px, neighbor green <= 31px) */
                int hero_h = 0, nbr_h = 0;
                for (int y = 90; y < 240; y++) {
                    uint32_t p_hero = g_ui.gfx.fb[y * M0_W + 39];
                    if (((p_hero >> 16) & 0xFFu) > 200u && ((p_hero >> 8) & 0xFFu) < 90u) hero_h++;
                    uint32_t p_nbr = g_ui.gfx.fb[y * M0_W + 52];
                    if (((p_nbr >> 8) & 0xFFu) > 120u && ((p_nbr >> 16) & 0xFFu) < 80u) nbr_h++;
                }
                bool q_persp_ok = (hero_h >= 48 && nbr_h > 0 && nbr_h <= 31);
                if (!q_persp_ok) {
                    fprintf(stderr, "DIAG-QPERSP: hero_h=%d nbr_h=%d (want hero>=48, 0<nbr<=31)\n", hero_h, nbr_h);
                }
                tag_cat_ok = tag_cat_ok && q_loaded_all && q_mid_red && q_persp_ok;
                m0_ui_set_cover_loader(&g_ui, NULL, NULL);
                g_ui.queue_open = false;
                m0_spring_snap(&g_ui.queue_spring, 0.0f);
            }
            /* Regression: Swipe carousel must slide title 1:1 with cover;
             * keep artist stationary if identical, slide artist if different. */
            {
                const char *sptrs[3] = {
                    "/nonexistent/SameArt_LongTitleA.flac",
                    "/nonexistent/SameArt_LongTitleB.flac",
                    "/nonexistent/DiffArt_LongTitleC.flac"
                };
                m0_ui_load_real_tracks(&g_ui, sptrs, 3);
                memset(&mst->cat, 0, sizeof(mst->cat));
                mst->cat.track_count = 3;
                mst->cat.artist_count = 2;
                snprintf(mst->artist_names[0], 64, "SameArt");
                snprintf(mst->artist_names[1], 64, "DiffArt");
                mst->cat.artist_names[0] = mst->artist_names[0];
                mst->cat.artist_names[1] = mst->artist_names[1];
                snprintf(mst->titles[0], 96, "WWWWWW");
                snprintf(mst->titles[1], 96, "MMMMMM");
                snprintf(mst->titles[2], 96, "HHHHHH");
                mst->cat.track_titles[0] = mst->titles[0];
                mst->cat.track_titles[1] = mst->titles[1];
                mst->cat.track_titles[2] = mst->titles[2];
                mst->cat.track_artist[0] = 0;
                mst->cat.track_artist[1] = 0; /* same artist as 0 */
                mst->cat.track_artist[2] = 1; /* different artist */
                m0_ui_set_real_catalog(&g_ui, &mst->cat);
                g_ui.real_cover_valid = false;
                g_ui.preview_cover_valid = false;
                for (int p = 0; p < M0_COVER_SIZE * M0_COVER_SIZE; p++) g_ui.covers[0][p] = 0xFF000000u;
                g_ui.screen_locked = false;
                g_ui.queue_open = false;
                g_ui.active_track = 0;
                m0_spring_snap(&g_ui.trans_spring, 1.0f);
                m0_spring_snap(&g_ui.lyrics_spring, 0.0f);
                g_ui.gest = M0_GEST_NONE;

                /* Baseline at rest (swipe_x = 0) */
                m0_spring_snap(&g_ui.swipe_spring, 0.0f);
                m0_ui_render(&g_ui);
                double base_t_cx = 0, base_t_w = 0, base_a_cx = 0, base_a_w = 0;
                for (int y = 24; y < 46; y++) for (int x = 0; x < M0_W; x++) {
                    uint32_t px = g_ui.gfx.fb[y * M0_W + x];
                    int lum = (int)((px >> 16) & 0xFFu) + (int)((px >> 8) & 0xFFu) + (int)(px & 0xFFu);
                    if (lum > 320) { base_t_cx += x; base_t_w += 1; }
                }
                for (int y = 50; y < 68; y++) for (int x = 0; x < M0_W; x++) {
                    uint32_t px = g_ui.gfx.fb[y * M0_W + x];
                    int lum = (int)((px >> 16) & 0xFFu) + (int)((px >> 8) & 0xFFu) + (int)(px & 0xFFu);
                    if (lum > 240) { base_a_cx += x; base_a_w += 1; }
                }
                double bt = base_t_w > 0 ? base_t_cx / base_t_w : 120.0;
                double ba = base_a_w > 0 ? base_a_cx / base_a_w : 120.0;

                /* Swipe left (swipe_x = -36 -> sx = -70.2) with SAME artist */
                g_ui.swipe_from_track = 1;
                m0_spring_snap(&g_ui.swipe_spring, -36.0f);
                m0_ui_render(&g_ui);
                double same_t_cx = 0, same_t_w = 0, same_a_cx = 0, same_a_w = 0;
                for (int y = 24; y < 46; y++) for (int x = 0; x < 160; x++) {
                    uint32_t px = g_ui.gfx.fb[y * M0_W + x];
                    int lum = (int)((px >> 16) & 0xFFu) + (int)((px >> 8) & 0xFFu) + (int)(px & 0xFFu);
                    if (lum > 320) { same_t_cx += x; same_t_w += 1; }
                }
                for (int y = 50; y < 68; y++) for (int x = 0; x < M0_W; x++) {
                    uint32_t px = g_ui.gfx.fb[y * M0_W + x];
                    int lum = (int)((px >> 16) & 0xFFu) + (int)((px >> 8) & 0xFFu) + (int)(px & 0xFFu);
                    if (lum > 240) { same_a_cx += x; same_a_w += 1; }
                }
                double st = same_t_w > 0 ? same_t_cx / same_t_w : 120.0;
                double sa = same_a_w > 0 ? same_a_cx / same_a_w : 120.0;

                /* Swipe left with DIFFERENT artist */
                g_ui.swipe_from_track = 2;
                m0_ui_render(&g_ui);
                double diff_a_cx = 0, diff_a_w = 0;
                for (int y = 50; y < 68; y++) for (int x = 0; x < 160; x++) {
                    uint32_t px = g_ui.gfx.fb[y * M0_W + x];
                    int lum = (int)((px >> 16) & 0xFFu) + (int)((px >> 8) & 0xFFu) + (int)(px & 0xFFu);
                    if (lum > 240) { diff_a_cx += x; diff_a_w += 1; }
                }
                double da = diff_a_w > 0 ? diff_a_cx / diff_a_w : 120.0;

                bool title_moved = (st < bt - 35.0);
                bool same_artist_still = (fabs(sa - ba) < 3.0);
                bool diff_artist_moved = (da < ba - 35.0);
                if (!title_moved || !same_artist_still || !diff_artist_moved) {
                    fprintf(stderr, "DIAG-SWIPE: bt=%.1f st=%.1f ba=%.1f sa=%.1f da=%.1f ok=%d%d%d\n",
                            bt, st, ba, sa, da, (int)title_moved, (int)same_artist_still, (int)diff_artist_moved);
                }
                tag_cat_ok = tag_cat_ok && title_moved && same_artist_still && diff_artist_moved;
            }
            /* Regression: Library tab switch (Tracks -> Artists) 3-beat choreography:
             * 1) Right panel retracts offscreen RIGHT while old RED cover slides LEFT & new GREEN cover slides IN from RIGHT
             * 2) New GREEN cover settles centered with right panel still offscreen
             * 3) Right panel slides back IN from RIGHT showing new tab */
            {
                const char *tptrs[2] = {
                    "/nonexistent/Zzz_beta.flac", /* RED */
                    "/nonexistent/Aaa_gray.flac"  /* GREEN */
                };
                m0_ui_load_real_tracks(&g_ui, tptrs, 2);
                memset(&mst->cat, 0, sizeof(mst->cat));
                mst->cat.track_count = 2;
                mst->cat.artist_count = 2;
                snprintf(mst->artist_names[0], 64, "Aaa");
                snprintf(mst->artist_names[1], 64, "Zzz");
                mst->cat.artist_names[0] = mst->artist_names[0];
                mst->cat.artist_names[1] = mst->artist_names[1];
                mst->cat.artist_rep_track[0] = 1; /* Aaa -> GREEN */
                mst->cat.artist_rep_track[1] = 0; /* Zzz -> RED */
                mst->cat.artist_track_cnt[0] = 1;
                mst->cat.artist_track_cnt[1] = 1;
                mst->cat.artist_album_cnt[0] = 1;
                mst->cat.artist_album_cnt[1] = 1;
                snprintf(mst->titles[0], 96, "Zeta");
                snprintf(mst->titles[1], 96, "Alpha");
                mst->cat.track_titles[0] = mst->titles[0];
                mst->cat.track_titles[1] = mst->titles[1];
                mst->cat.track_artist[0] = 1;
                mst->cat.track_artist[1] = 0;
                m0_ui_set_real_catalog(&g_ui, &mst->cat);
                int thits[3] = {0, 0, 0};
                m0_ui_set_cover_loader(&g_ui, dummy_queue_cover_loader, thits);
                g_ui.reduced_motion = false;
                g_ui.screen_locked = false;
                g_ui.queue_open = false;
                g_ui.settings_page = M0_SET_CLOSED;
                g_ui.filter_mode = M0_FILTER_NONE;
                g_ui.lib_tab = M0_TAB_TRACKS;
                g_ui.active_track = 0;
                g_ui.list_cursor = 0;
                g_ui.real_cover_valid = false;
                g_ui.preview_cover_valid = false;
                g_ui.preview_cover_want = -1;
                m0_spring_snap(&g_ui.trans_spring, 0.0f);
                m0_spring_snap(&g_ui.lyrics_spring, 0.0f);
                m0_spring_snap(&g_ui.qs_spring, 0.0f);
                m0_spring_snap(&g_ui.settings_spring, 0.0f);
                m0_spring_snap(&g_ui.queue_spring, 0.0f);
                m0_spring_snap(&g_ui.wheel_scroll_spring, 0.0f);
                for (int f = 0; f < 10; f++) {
                    m0_ui_update(&g_ui, 0.02f);
                    m0_ui_render(&g_ui);
                }
                uint32_t rest_l = g_ui.gfx.fb[120 * M0_W + 40];
                uint32_t rest_r = g_ui.gfx.fb[120 * M0_W + 220];

                /* Tap bottom-left tab pill (36, 218) -> M0_TAB_ARTISTS */
                m0_input_event tap_dn = {M0_IN_POINTER_DOWN, 36.0f, 218.0f, 0, M0_KEY_NONE};
                m0_input_event tap_up = {M0_IN_POINTER_UP, 36.0f, 218.0f, 0, M0_KEY_NONE};
                m0_ui_handle_input(&g_ui, &tap_dn, 0.016f);
                m0_ui_handle_input(&g_ui, &tap_up, 0.016f);

                /* Step ~0.128s (t ~ 0.34 of 0.38s): panel offscreen RIGHT, old RED cover on left, new GREEN cover on right */
                for (int f = 0; f < 8; f++) m0_ui_update(&g_ui, 0.016f);
                m0_ui_render(&g_ui);
                uint32_t mid_l = g_ui.gfx.fb[120 * M0_W + 40];
                uint32_t mid_r = g_ui.gfx.fb[120 * M0_W + 220];

                /* Step +0.096s (total ~0.224s, t ~ 0.59): new GREEN cover settled centered, panel still offscreen */
                for (int f = 0; f < 6; f++) m0_ui_update(&g_ui, 0.016f);
                m0_ui_render(&g_ui);
                uint32_t beat2_l = g_ui.gfx.fb[120 * M0_W + 40];
                uint32_t beat2_r = g_ui.gfx.fb[120 * M0_W + 220];

                /* Step +0.256s (total ~0.48s, t = 1.00): panel back over (220,120), cover GREEN at (40,120) */
                for (int f = 0; f < 16; f++) m0_ui_update(&g_ui, 0.016f);
                m0_ui_render(&g_ui);
                uint32_t end_l = g_ui.gfx.fb[120 * M0_W + 40];
                uint32_t end_r = g_ui.gfx.fb[120 * M0_W + 220];

                bool rest_ok = (((rest_l >> 16) & 0xFFu) > 200u) && (((rest_l >> 8) & 0xFFu) < 90u) &&
                               (((rest_r >> 16) & 0xFFu) < 200u);
                bool mid_ok = (((mid_l >> 16) & 0xFFu) > 200u) && (((mid_l >> 8) & 0xFFu) < 90u) &&
                              (((mid_r >> 8) & 0xFFu) > 190u) && (((mid_r >> 16) & 0xFFu) < 50u);
                bool beat2_ok = (((beat2_l >> 8) & 0xFFu) > 190u) && (((beat2_l >> 16) & 0xFFu) < 50u) &&
                                (((beat2_r >> 8) & 0xFFu) > 190u) && (((beat2_r >> 16) & 0xFFu) < 50u);
                bool end_ok = (((end_l >> 8) & 0xFFu) > 190u) && (((end_l >> 16) & 0xFFu) < 50u) &&
                              (((end_r >> 8) & 0xFFu) < 180u);
                if (!(rest_ok && mid_ok && beat2_ok && end_ok)) {
                    fprintf(stderr, "DIAG-TABTRANS: rest=(%08x,%08x) mid=(%08x,%08x) b2=(%08x,%08x) end=(%08x,%08x) ok=%d%d%d%d\n",
                            rest_l, rest_r, mid_l, mid_r, beat2_l, beat2_r, end_l, end_r,
                            (int)rest_ok, (int)mid_ok, (int)beat2_ok, (int)end_ok);
                }
                tag_cat_ok = tag_cat_ok && rest_ok && mid_ok && beat2_ok && end_ok;
                m0_ui_set_cover_loader(&g_ui, NULL, NULL);
            }
            /* Fix 23 QA: fast continuous wheel spin must still refresh covers live (non-resetting throttle) */
            {
                static char fbuf[160][40];
                const char *fptrs[160];
                const char *tags[3] = {"Zzz_b", "Aaa_g", "Mmm_a"};
                for (int i = 0; i < 160; i++) {
                    snprintf(fbuf[i], sizeof(fbuf[i]), "/nonexistent/%s%03d.flac", tags[i % 3], i);
                    fptrs[i] = fbuf[i];
                }
                int fhits[3] = {0, 0, 0};
                m0_ui_load_real_tracks(&g_ui, fptrs, 160);
                m0_ui_set_cover_loader(&g_ui, dummy_queue_cover_loader, fhits);
                g_ui.lib_tab = M0_TAB_TRACKS;
                g_ui.filter_mode = M0_FILTER_NONE;
                g_ui.list_cursor = 0;
                m0_spring_snap(&g_ui.trans_spring, 0.0f);
                g_ui.preview_cover_timer = 0.0f;
                /* Spin every 0.05s (< old 0.12s reset!) for 12 steps = 0.60s */
                for (int s = 0; s < 12; s++) {
                    m0_input_event w1 = {M0_IN_WHEEL, 0, 0, 1, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &w1, 0.016f);
                    m0_ui_update(&g_ui, 0.05f);
                    m0_ui_render(&g_ui);
                }
                int total_hits = fhits[0] + fhits[1] + fhits[2];
                bool live_cov_ok = (total_hits >= 4);
                if (!live_cov_ok) {
                    fprintf(stderr, "DIAG-LIVECOV: hits=%d (want >=4 during fast spin)\n", total_hits);
                }
                /* Fix 23 QA: FLAC STREAMINFO duration parser (48kHz, 10s = 480000 samples) */
                char fdur_path[128];
                snprintf(fdur_path, sizeof(fdur_path), "%s/dur_test.flac", tdir);
                FILE *df = fopen(fdur_path, "wb");
                bool dur_ok = false;
                if (df) {
                    uint8_t fh[42];
                    memset(fh, 0, sizeof(fh));
                    memcpy(fh, "fLaC", 4);
                    fh[4] = 0x80u; fh[7] = 34u; /* last block, STREAMINFO, len=34 */
                    /* si = fh + 8; sample_rate = 48000 (0x0BB80) @ si[10..12] = fh[18..20] */
                    fh[18] = 0x0Bu; fh[19] = 0xB8u; fh[20] = 0x00u;
                    /* total_samples = 480000 (0x000075300) @ si[13..17] = fh[21..25] */
                    fh[21] = 0x00u; fh[22] = 0x00u; fh[23] = 0x07u; fh[24] = 0x53u; fh[25] = 0x00u;
                    fwrite(fh, 1, sizeof(fh), df);
                    fclose(df);
                    int ds = m0_tag_read_duration_sec(fdur_path);
                    dur_ok = (ds == 10);
                    if (!dur_ok) fprintf(stderr, "DIAG-DUR: got %d expect 10\n", ds);
                    remove(fdur_path);
                }
                tag_cat_ok = tag_cat_ok && live_cov_ok && dur_ok;
                m0_ui_set_cover_loader(&g_ui, NULL, NULL);
            }
            /* Fix 24 QA: render NP (red cover) then 30 frames of Lyrics — must NOT smear/burn-in red glow! */
            {
                g_ui.screen_locked = false;
                g_ui.queue_open = false;
                g_ui.settings_page = M0_SET_CLOSED;
                g_ui.real_cover_valid = false;
                g_ui.preview_cover_valid = false;
                for (int p = 0; p < M0_COVER_SIZE * M0_COVER_SIZE; p++) {
                    g_ui.covers[0][p] = 0xFFFF0000u;
                }
                g_ui.cover_gen++;
                g_ui.active_track = 0;
                g_ui.theme_cur.surface = 0xFF121010u;
                g_ui.theme_cur.ambient_glow = 0xFFFF4040u;
                m0_spring_snap(&g_ui.trans_spring, 1.0f);
                m0_spring_snap(&g_ui.lyrics_spring, 0.0f);
                m0_ui_render(&g_ui); /* seed fb with bright red cover from Now Playing */
                m0_spring_snap(&g_ui.lyrics_spring, 1.0f);
                for (int f = 0; f < 30; f++) m0_ui_render(&g_ui);
                uint32_t mid_px = g_ui.gfx.fb[120 * M0_W + 92];
                int mid_r = (int)((mid_px >> 16) & 0xFFu);
                bool lyr_bg_ok = (mid_r < 90);
                if (!lyr_bg_ok) {
                    fprintf(stderr, "DIAG-LYRBG: 30-frame burn-in mid=%08x(r=%d, want <90)\n", mid_px, mid_r);
                }
                tag_cat_ok = tag_cat_ok && lyr_bg_ok;
                m0_spring_snap(&g_ui.lyrics_spring, 0.0f);
            }
            /* Fix 25 QA: In Now Playing, preloaded neighbor cover must show REAL cover during swipe (never fallback!) */
            {
                const char *nptrs[3] = {
                    "/nonexistent/Zzz_beta.flac", /* RED */
                    "/nonexistent/Aaa_gray.flac", /* GREEN */
                    "/nonexistent/Mmm_apple.flac" /* BLUE */
                };
                int nhits[3] = {0, 0, 0};
                m0_ui_load_real_tracks(&g_ui, nptrs, 3);
                m0_ui_set_cover_loader(&g_ui, dummy_queue_cover_loader, nhits);
                for (int p = 0; p < M0_COVER_SIZE * M0_COVER_SIZE; p++) {
                    g_ui.covers[0][p] = 0xFF101010u; /* distinct dark fallback */
                }
                g_ui.cover_gen++;
                g_ui.screen_locked = false;
                g_ui.queue_open = false;
                g_ui.settings_page = M0_SET_CLOSED;
                g_ui.active_track = 0; /* RED */
                g_ui.preview_cover_valid = false;
                g_ui.real_cover_valid = false;
                m0_spring_snap(&g_ui.trans_spring, 1.0f);
                m0_spring_snap(&g_ui.lyrics_spring, 0.0f);
                m0_spring_snap(&g_ui.swipe_spring, 0.0f);
                /* Give 6 frames so active + prev + next neighbors preload */
                for (int f = 0; f < 6; f++) {
                    m0_ui_update(&g_ui, 0.016f);
                    m0_ui_render(&g_ui);
                }
                /* Drag left: peek track 1 (GREEN) on unobstructed mid-cover right edge (225, 112) */
                m0_input_event dn = {M0_IN_POINTER_DOWN, 180.0f, 112.0f, 0, M0_KEY_NONE};
                m0_input_event mv = {M0_IN_POINTER_MOVE, 130.0f, 112.0f, 0, M0_KEY_NONE};
                m0_ui_handle_input(&g_ui, &dn, 0.016f);
                m0_ui_handle_input(&g_ui, &mv, 0.016f);
                m0_ui_render(&g_ui);
                uint32_t peek_r = g_ui.gfx.fb[112 * M0_W + 225];
                bool swipe_real_ok = (((peek_r >> 8) & 0xFFu) > 180u) && (((peek_r >> 16) & 0xFFu) < 50u);
                if (!swipe_real_ok) {
                    fprintf(stderr, "DIAG-SWIPECOV: peek_r=%08x (want GREEN, not fallback)\n", peek_r);
                }
                m0_input_event up = {M0_IN_POINTER_UP, 130.0f, 80.0f, 0, M0_KEY_NONE};
                m0_ui_handle_input(&g_ui, &up, 0.016f);
                tag_cat_ok = tag_cat_ok && swipe_real_ok;
                m0_ui_set_cover_loader(&g_ui, NULL, NULL);
            }
            /* Fix 26 QA: 5-gear accel + tap cover plays highlighted track + top title & Scheme A sheet */
            {
                /* 1) 5-gear wheel acceleration (1->2->4->8->16, reset after 0.18s idle) */
                static char apaths[200][40];
                static const char *aptrs[200];
                for (int i = 0; i < 200; i++) {
                    snprintf(apaths[i], sizeof(apaths[i]), "/nonexistent/Trk_%03d.flac", i);
                    aptrs[i] = apaths[i];
                }
                m0_ui_load_real_tracks(&g_ui, aptrs, 200);
                g_ui.screen_locked = false;
                g_ui.queue_open = false;
                g_ui.settings_page = M0_SET_CLOSED;
                g_ui.reader_mode = M0_RDR_CLOSED;
                g_ui.filter_mode = M0_FILTER_NONE;
                g_ui.lib_tab = M0_TAB_TRACKS;
                g_ui.list_cursor = 0;
                g_ui.wheel_last_time = -10.0f;
                g_ui.wheel_last_dir = 0;
                m0_spring_snap(&g_ui.trans_spring, 0.0f);
                m0_spring_snap(&g_ui.qs_spring, 0.0f);
                m0_spring_snap(&g_ui.wheel_scroll_spring, 0.0f);
                for (int s = 0; s < 5; s++) {
                    m0_ui_update(&g_ui, 0.05f);
                    m0_input_event wh = {M0_IN_WHEEL, 0.0f, 0.0f, 1, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &wh, 0.016f);
                }
                int after_burst = g_ui.list_cursor;
                for (int w = 0; w < 6; w++) m0_ui_update(&g_ui, 0.05f); /* 0.30s idle > 0.18s reset */
                {
                    m0_input_event wh1 = {M0_IN_WHEEL, 0.0f, 0.0f, 1, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &wh1, 0.016f);
                }
                int after_reset_delta = g_ui.list_cursor - after_burst;
                bool accel_ok = (after_burst >= 30 && after_reset_delta == 1);
                if (!accel_ok) {
                    fprintf(stderr, "DIAG-ACCEL5: after_burst=%d (want >=30), reset_delta=%d (want 1)\n",
                            after_burst, after_reset_delta);
                }

                /* 2) Tap left displayed cover in list -> plays highlighted cursor track, not row at ev->y */
                g_ui.list_cursor = 4;
                m0_spring_snap(&g_ui.wheel_scroll_spring, 4.0f);
                m0_spring_snap(&g_ui.trans_spring, 0.0f);
                g_ui.active_track = 0;
                {
                    m0_input_event dn = {M0_IN_POINTER_DOWN, 36.0f, 74.0f, 0, M0_KEY_NONE};
                    m0_input_event up = {M0_IN_POINTER_UP, 36.0f, 74.0f, 0, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &dn, 0.016f);
                    m0_ui_handle_input(&g_ui, &up, 0.016f);
                }
                bool covplay_ok = (g_ui.active_track == 4 && g_ui.trans_spring.target > 0.5f);
                if (!covplay_ok) {
                    fprintf(stderr, "DIAG-COVPLAY: active_track=%d (want 4) trans_target=%.2f\n",
                            g_ui.active_track, g_ui.trans_spring.target);
                }

                /* 3) Top title + Scheme A 2-card bottom sheet on REAL catalog */
                static m0_real_catalog scat;
                memset(&scat, 0, sizeof(scat));
                scat.track_count = 3;
                scat.track_titles[0] = "Song A"; scat.track_artist[0] = 0; scat.track_album[0] = 0;
                scat.track_titles[1] = "Song B"; scat.track_artist[1] = 0; scat.track_album[1] = 1;
                scat.track_titles[2] = "Song C"; scat.track_artist[2] = 1; scat.track_album[2] = 2;
                scat.artist_count = 2;
                scat.artist_names[0] = "Artist Zero"; scat.artist_rep_track[0] = 0; scat.artist_track_cnt[0] = 2; scat.artist_album_cnt[0] = 2;
                scat.artist_names[1] = "Artist One";  scat.artist_rep_track[1] = 2; scat.artist_track_cnt[1] = 1; scat.artist_album_cnt[1] = 1;
                scat.album_count = 3;
                scat.album_names[0] = "Album Zero"; scat.album_artist[0] = 0; scat.album_rep_track[0] = 0; scat.album_track_cnt[0] = 1;
                scat.album_names[1] = "Album One";  scat.album_artist[1] = 0; scat.album_rep_track[1] = 1; scat.album_track_cnt[1] = 1;
                scat.album_names[2] = "Album Two";  scat.album_artist[2] = 1; scat.album_rep_track[2] = 2; scat.album_track_cnt[2] = 1;
                const char *cptrs[3] = {"/nonexistent/0.flac", "/nonexistent/1.flac", "/nonexistent/2.flac"};
                m0_ui_load_real_tracks(&g_ui, cptrs, 3);
                m0_ui_set_real_catalog(&g_ui, &scat);
                g_ui.active_track = 0;
                g_ui.filter_mode = M0_FILTER_NONE;
                m0_spring_snap(&g_ui.trans_spring, 1.0f);
                m0_spring_snap(&g_ui.lyrics_spring, 0.0f);
                /* Tap middle open cover (120, 112) -> must enter Synced Lyrics */
                {
                    m0_input_event dn = {M0_IN_POINTER_DOWN, 120.0f, 112.0f, 0, M0_KEY_NONE};
                    m0_input_event up = {M0_IN_POINTER_UP, 120.0f, 112.0f, 0, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &dn, 0.016f);
                    m0_ui_handle_input(&g_ui, &up, 0.016f);
                }
                bool mid_lyr_ok = (g_ui.lyrics_spring.target > 0.5f);
                m0_spring_snap(&g_ui.lyrics_spring, 0.0f);
                /* Tap top artist·album row (120, 58), then tap blank area (120, 36) -> stay in NP */
                {
                    m0_input_event dn1 = {M0_IN_POINTER_DOWN, 120.0f, 58.0f, 0, M0_KEY_NONE};
                    m0_input_event up1 = {M0_IN_POINTER_UP, 120.0f, 58.0f, 0, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &dn1, 0.016f);
                    m0_ui_handle_input(&g_ui, &up1, 0.016f);
                    for (int f = 0; f < 10; f++) m0_ui_update(&g_ui, 0.016f);
                    m0_input_event dn2 = {M0_IN_POINTER_DOWN, 120.0f, 36.0f, 0, M0_KEY_NONE};
                    m0_input_event up2 = {M0_IN_POINTER_UP, 120.0f, 36.0f, 0, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &dn2, 0.016f);
                    m0_ui_handle_input(&g_ui, &up2, 0.016f);
                    for (int f = 0; f < 10; f++) m0_ui_update(&g_ui, 0.016f);
                }
                /* Tap top row -> tap Artist card (120, 152) -> must enter M0_FILTER_ARTIST id=0 */
                {
                    m0_input_event dn1 = {M0_IN_POINTER_DOWN, 120.0f, 58.0f, 0, M0_KEY_NONE};
                    m0_input_event up1 = {M0_IN_POINTER_UP, 120.0f, 58.0f, 0, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &dn1, 0.016f);
                    m0_ui_handle_input(&g_ui, &up1, 0.016f);
                    for (int f = 0; f < 10; f++) m0_ui_update(&g_ui, 0.016f);
                    m0_input_event dn2 = {M0_IN_POINTER_DOWN, 120.0f, 152.0f, 0, M0_KEY_NONE};
                    m0_input_event up2 = {M0_IN_POINTER_UP, 120.0f, 152.0f, 0, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &dn2, 0.016f);
                    m0_ui_handle_input(&g_ui, &up2, 0.016f);
                }
                bool art_jump_ok = (g_ui.filter_mode == M0_FILTER_ARTIST && g_ui.filter_id == 0 &&
                                    g_ui.trans_spring.target < 0.5f);
                /* Re-open NP -> tap top row -> tap Album card (120, 208) -> must enter M0_FILTER_ALBUM id=0 */
                g_ui.filter_mode = M0_FILTER_NONE;
                m0_spring_snap(&g_ui.trans_spring, 1.0f);
                m0_spring_snap(&g_ui.lyrics_spring, 0.0f);
                m0_spring_snap(&g_ui.np_meta_sheet_spring, 0.0f);
                {
                    m0_input_event dn1 = {M0_IN_POINTER_DOWN, 120.0f, 58.0f, 0, M0_KEY_NONE};
                    m0_input_event up1 = {M0_IN_POINTER_UP, 120.0f, 58.0f, 0, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &dn1, 0.016f);
                    m0_ui_handle_input(&g_ui, &up1, 0.016f);
                    for (int f = 0; f < 10; f++) m0_ui_update(&g_ui, 0.016f);
                    m0_input_event dn2 = {M0_IN_POINTER_DOWN, 120.0f, 208.0f, 0, M0_KEY_NONE};
                    m0_input_event up2 = {M0_IN_POINTER_UP, 120.0f, 208.0f, 0, M0_KEY_NONE};
                    m0_ui_handle_input(&g_ui, &dn2, 0.016f);
                    m0_ui_handle_input(&g_ui, &up2, 0.016f);
                }
                bool alb_jump_ok = (g_ui.filter_mode == M0_FILTER_ALBUM && g_ui.filter_id == 0 &&
                                    g_ui.trans_spring.target < 0.5f);
                if (!mid_lyr_ok || !art_jump_ok || !alb_jump_ok) {
                    fprintf(stderr, "DIAG-TOPTITLE-SHEET: mid_lyr=%d art_jump=%d alb_jump=%d (mode=%d id=%d trans=%.2f)\n",
                            mid_lyr_ok, art_jump_ok, alb_jump_ok,
                            (int)g_ui.filter_mode, g_ui.filter_id, g_ui.trans_spring.target);
                }
                tag_cat_ok = tag_cat_ok && accel_ok && covplay_ok && mid_lyr_ok && art_jump_ok && alb_jump_ok;
            }
            m0_ui_set_real_catalog(&g_ui, NULL);
        }
        free(mlib);
        free(mst);
        remove(flp);
        rmdir(tdir);
    }

    /* Verify native 240x240 HD cover cache path & streaming box/bilinear resampler */
    bool hd_cover_ok = test_hd_cover_and_resampler(font);
    /* Verify Bluetooth hardware wiring helpers & zero fake devices on real build */
    bool bt_hw_ok = test_bt_hw_wiring(font);
    /* Verify async background pthread cover decoder state machine */
    bool async_cover_ok = test_async_cover_state_machine(font);
    /* Verify Fix 31 remaining stock features (CUE/RG/DSD/RTC/USB/Jack/SleepOff/OTA/BAL) */
    bool fix31_ok = test_fix31_stock_features(font);
    /* Verify Fix 32 CUE whole-image expansion to virtual tracks + 0ms same-file seek */
    bool cue_expand_ok = test_cue_expand_library(font);
    /* Verify Fix 33 perf hotpath, zero-ghosting partial redraw, lock idle skip & cover dedup */
    bool fix33_ok = test_fix33_perf(font);
    /* Verify Fix 40 scrollable BT list, honest connect state & standby sleep policy */
    bool fix40_ok = test_fix40_bt_ui_and_standby(font);
    /* Verify Fix 41 event-driven standby, panel blank, DAC/BT standby power-off policies */
    bool fix41_ok = test_fix41_standby_power();
    /* Verify Fix 42 brightness floor + no double dim on device */
    bool fix42_ok = test_fix42_brightness_floor(font);
    /* Verify Fix 44 AVRCP volume parsing + instant power-press wake */
    bool fix44_ok = test_fix44_avrcp_and_wake(font);
    /* Verify Fix 47 extended audio formats + mp4/mkv/webm audio-only scan + duration guard */
    bool fix47_ok = test_fix47_audio_formats();

    /* Verify UI core memory strictly < 1.50 MB */
    bool mem_ok = (m0_ui_core_memory_bytes() < (size_t)(1.50 * 1024.0 * 1024.0));

    if (scan_cnt != 3 || !sort_ok || !cache_ok || !fmt_ok || !audio_hw_ok || !gapless_ipc_ok || !boot_pol_ok ||
        !m3u_ok || !gbk_reader_ok || !pwr_dedupe_ok || !tag_cat_ok || !rotary_ok || !no_demo_ok || !state_fav_ok ||
        !folder_create_ok || !no_cutoff_ok || !ipc_next_ok || !power_ok || !cover_safe_ok || !hd_cover_ok || !bt_hw_ok || !async_cover_ok || !fix31_ok || !cue_expand_ok || !fix33_ok || !fix40_ok || !fix41_ok || !fix42_ok || !fix44_ok || !fix47_ok || !mem_ok) {
        fprintf(stderr, "ERROR: self-test failed (scan=%d sort=%d cache=%d fmt=%d hw=%d gap=%d boot=%d m3u=%d gbk=%d pwrdedup=%d tagcat=%d rot=%d[%d,%d,%d,%d] nodemo=%d fav=%d fld=%d nocut=%d ipcnext=%d pwr=%d cov=%d hd=%d bt=%d async=%d f31=%d cue=%d f33=%d f40=%d f41=%d f42=%d f44=%d f47=%d mem=%d)\n",
                scan_cnt, (int)sort_ok, (int)cache_ok, (int)fmt_ok, (int)audio_hw_ok,
                (int)gapless_ipc_ok, (int)boot_pol_ok, (int)m3u_ok, (int)gbk_reader_ok,
                (int)pwr_dedupe_ok, (int)tag_cat_ok,
                (int)rotary_ok, cw_sum, ccw_sum, pulse_cw, pulse_ccw,
                (int)no_demo_ok, (int)state_fav_ok, (int)folder_create_ok, (int)no_cutoff_ok,
                (int)ipc_next_ok, (int)power_ok, (int)cover_safe_ok, (int)hd_cover_ok, (int)bt_hw_ok, (int)async_cover_ok, (int)fix31_ok, (int)cue_expand_ok, (int)fix33_ok, (int)fix40_ok, (int)fix41_ok, (int)fix42_ok, (int)fix44_ok, (int)fix47_ok, (int)mem_ok);
        m0_platform_ft_font_shutdown();
        return 1;
    }

    printf("[Linux Backend Self-Test] PASS: FT2 CJK=4 nonzero=%d rgb565=0x%04X | TF=%d/3(sorted+cache) | IPC=12/12+eq+gapless+nextstatus | dac-hw=bal+gain+flt | boot-pol=OK | m3u=OK | txt-gbk=OK | pwr-dedupe=OK | tag+artist+album=OK | rotary=quad(%d/%d)+pulse(%d/%d) | no-demo=OK | fav-v2=OK | fld-create=OK | no-240s-cut=OK | power-2tap=OK | cover-safe=OK | hd-cover=OK | bt-hw=OK | async-cover=OK | fix31-stock=OK | cue-expand=OK | fix33-perf=OK | fix40=OK | fix41=OK | fix42=OK | fix44=OK | fix47=OK | mem=%.2fMB\n",
           nonzero_total, px565, scan_cnt, cw_sum, ccw_sum, pulse_cw, pulse_ccw,
           (double)m0_ui_core_memory_bytes() / (1024.0 * 1024.0));

    m0_platform_ft_font_shutdown();
    return 0;
}

int main(int argc, char **argv) {
    const char *font_path = NULL;
    bool self_test = false;
    bool spawn_hci = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--self-test") == 0) {
            self_test = true;
        } else if (strcmp(argv[i], "--spawn-hciplayer") == 0) {
            spawn_hci = true;
        } else if (strcmp(argv[i], "--font") == 0 && i + 1 < argc) {
            font_path = argv[++i];
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("Shanling M0 Pro Linux Backend (Route A)\n");
            printf("  %s --self-test [--font <path.ttf>]   Run headless FT2 + TF + IPC self-test\n", argv[0]);
            printf("  %s [--font <path.ttf>] [--spawn-hciplayer]   Start /dev/fb0 + /dev/input loop (Linux)\n", argv[0]);
            return 0;
        }
    }
    (void)spawn_hci;

    if (self_test) {
        return run_self_test(font_path);
    }

#if defined(__linux__) && !defined(M0_PLATFORM_DRYRUN)
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    /* Mount persistent NAND /mnt/data partition if not already mounted (for ALSA & state) */
    (void)system("grep -q ' /mnt/data ' /proc/mounts || { ubiattach /dev/ubi_ctrl -m 6 2>/dev/null; mount -t ubifs ubi1_0 /mnt/data 2>/dev/null; } || true");
    (void)system("echo '[SND]' && ls -la /dev/snd /mnt/data 2>&1 || true");
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGSEGV, on_signal);
    signal(SIGABRT, on_signal);
    signal(SIGBUS, on_signal);

    m0_font_provider font = m0_platform_ft_font_init(font_path);
    if (!font.rasterize) {
        return 1;
    }

    linux_hw hw;
    memset(&hw, 0, sizeof(hw));
    hw.fb_fd = -1;
    hw.dac_fd = -1;
    if (!hw_open_fb(&hw)) {
        m0_platform_ft_font_shutdown();
        return 1;
    }
    hw_open_inputs(&hw);

    m0_lyrics_set_gbk_decoder(m0_gbk_decode_hook);
    m0_ui_init(&g_ui, font);
    static m0_async_cover async_cov;
    if (m0_async_cover_start(&async_cov, platform_load_cover, NULL)) {
        m0_ui_set_async_cover_loader(&g_ui, m0_async_cover_poll, &async_cov);
        fprintf(stdout, "[Cover] async pthread worker started (240x240, latest-wins)\n");
    } else {
        m0_ui_set_cover_loader(&g_ui, platform_load_cover, NULL);
        fprintf(stdout, "[Cover] async worker failed, fallback to sync decoder\n");
    }
    const char *state_path = pick_state_path();
    const char *lib_cache_path = pick_lib_cache_path();
    const char *meta_cache_path = pick_meta_cache_path();
    m0_power_ctx power_ctx = {state_path, NULL, -1, 0, M0_POWER_NONE};
    m0_ui_set_power_callback(&g_ui, platform_power_action_cb, &power_ctx);

    static m0_tf_library tf_lib;
    static const char *ptrs[M0_TF_MAX_TRACKS];
    uint64_t scan_t0 = monotonic_ms();
    int tf_cnt = 0;
    if (m0_tf_load_cache(lib_cache_path, M0_TF_MUSIC_ROOT, &tf_lib)) {
        tf_cnt = tf_lib.count;
        fprintf(stdout, "[TF] Cache HIT: loaded %d tracks from %s in %llums\n",
                tf_cnt, lib_cache_path, (unsigned long long)(monotonic_ms() - scan_t0));
    } else {
        draw_boot_splash(&hw, &g_ui, "正在扫卡...", "首次建立曲库索引");
        tf_cnt = m0_tf_scan_music(M0_TF_MUSIC_ROOT, &tf_lib);
        bool saved = m0_tf_save_cache(lib_cache_path, M0_TF_MUSIC_ROOT, &tf_lib);
        {
            const char *otg_roots[2] = {M0_TF_MUSIC_ROOT, "/mnt/usb"};
            struct stat ust;
            if (stat("/mnt/usb", &ust) == 0 && S_ISDIR(ust.st_mode)) {
                tf_cnt = m0_tf_scan_music_multi(otg_roots, 2, &tf_lib);
            }
        }
        fprintf(stdout, "[TF] Cache MISS: scanned %d tracks from %s in %llums (saved=%d %s)\n",
                tf_cnt, M0_TF_MUSIC_ROOT, (unsigned long long)(monotonic_ms() - scan_t0),
                (int)saved, lib_cache_path);
    }

    static m0_tf_meta_store meta_store;
    if (tf_cnt > 0) {
        for (int i = 0; i < tf_cnt; i++) ptrs[i] = tf_lib.paths[i];
        uint64_t mt0 = monotonic_ms();
        if (m0_meta_load_cache(meta_cache_path, &tf_lib, &meta_store)) {
            fprintf(stdout, "[META] Cache HIT: %d tracks, %d artists, %d albums in %llums\n",
                    meta_store.cat.track_count, meta_store.cat.artist_count, meta_store.cat.album_count,
                    (unsigned long long)(monotonic_ms() - mt0));
        } else {
            meta_splash_ctx msc = {&hw, &g_ui};
            m0_meta_scan_library(&tf_lib, &meta_store, meta_splash_cb, &msc);
            bool msaved = m0_meta_save_cache(meta_cache_path, &tf_lib, &meta_store);
            fprintf(stdout, "[META] Scanned %d tracks -> %d artists, %d albums in %llums (saved=%d)\n",
                    meta_store.cat.track_count, meta_store.cat.artist_count, meta_store.cat.album_count,
                    (unsigned long long)(monotonic_ms() - mt0), (int)msaved);
        }
        tf_cnt = m0_cue_expand_sorted(&tf_lib, &meta_store, g_cue_spans);
        g_cue_span_count = tf_cnt;
        for (int i = 0; i < tf_cnt; i++) ptrs[i] = tf_lib.paths[meta_store.path_index[i]];
        int loaded = m0_ui_load_real_tracks(&g_ui, ptrs, tf_cnt);
        m0_ui_set_real_catalog(&g_ui, &meta_store.cat);
        fprintf(stdout, "[TF] Loaded %d real tracks into UI library\n", loaded);
    }
    bool loaded_state = m0_ui_load_state(&g_ui, state_path);
    /* Fix 42: on device the PWM backlight is the only brightness dimmer (no software double-dim). */
    g_ui.hw_backlight = true;
    g_ui.volume = m0_apply_boot_vol_policy(loaded_state, g_ui.volume, g_ui.vol_limit, g_ui.boot_vol_mode);
    m0_apply_boot_resume_policy(&g_ui, tf_cnt, loaded_state);
    fprintf(stdout, "[BOOT] vol_mode=%d -> vol=%d%% (limit=%d%%) | resume=%d -> playing=%d pos=%.1fs\n",
            g_ui.boot_vol_mode, g_ui.volume, g_ui.vol_limit,
            (int)g_ui.resume_playback, (int)g_ui.playing, (double)g_ui.track_pos_sec);

    if (tf_cnt > 0) {
        int m3u_imp = m0_m3u_import_dir(M0_TF_MUSIC_ROOT "/Playlists", M0_TF_MUSIC_ROOT,
                                        ptrs, tf_cnt, g_ui.playlists, M0_MAX_PLAYLISTS);
        if (m3u_imp > 0) fprintf(stdout, "[M3U] Imported %d playlist(s) from /mnt/mmc/Playlists\n", m3u_imp);
    }
    static m0_tf_books tf_books;
    int book_cnt = m0_books_scan(M0_TF_MUSIC_ROOT, &tf_books);
    m0_ui_set_real_books(&g_ui, tf_books.metas, book_cnt, m0_books_load_cb, &tf_books);
    fprintf(stdout, "[TXT] Scanned %d book(s) from TF /Books,/TXT,root\n", book_cnt);
    hw_open_dac(&hw, g_ui.volume, g_ui.high_gain, g_ui.dac_filter, g_ui.lr_balance);
    power_ctx.dac_fd = hw.dac_fd;
    m0_alsa_mixer alsa_mx;
    bool has_hw_mixer = alsa_mixer_init(&alsa_mx, g_ui.volume);

    hci_ipc_server ipc;
    bool ipc_ok = hci_ipc_start_server(&ipc);
    power_ctx.ipc = &ipc;
    if (ipc_ok && spawn_hci) {
        int rc = system("nice -n -10 /usr/bin/hciplayer -ao alsa &");
        fprintf(stdout, "[IPC] Spawned hciplayer rc=%d\n", rc);
    }

    hci_sync_state sync_st;
    memset(&sync_st, 0, sizeof(sync_st));
    sync_st.last_client_fd = -1;
    sync_st.last_track = -1;
    sync_st.last_vol = g_ui.volume;
    sync_st.last_balance = g_ui.lr_balance;
    sync_st.last_dac_filter = (g_ui.dac_filter != 0) ? 1 : 0;
    sync_st.last_high_gain = g_ui.high_gain ? 1 : 0;
    sync_st.has_hw_mixer = has_hw_mixer;
    m0_bt_sync_state bt_st;
    memset(&bt_st, 0, sizeof(bt_st));
    bt_st.last_mode = (int)g_ui.bt_mode;
    bt_st.last_codec = (int)g_ui.bt_codec;
    bt_st.last_paired_idx = -1;
    int last_usb_mode = (int)g_ui.usb_mode;
    bool last_balanced = g_ui.output_balanced;
    int last_rg = g_ui.replaygain_mode;
    int last_dsd = g_ui.dsd_mode;
    bool last_synclink = g_ui.synclink_on;
    uint64_t last_clk_ms = 0;
    {
        struct stat ost;
        g_ui.ota_available = (stat(M0_TF_MUSIC_ROOT "/update.bin", &ost) == 0);
        (void)system("hwclock -s >/dev/null 2>&1 || true");
    }
    int last_bl = -1;
    uint64_t last_ms = monotonic_ms();
    uint64_t last_bat_ms = 0;
    bool first_frame = true;
    int last_bat_pct = g_ui.battery_pct;
    bool last_chg = g_ui.charging;
    uint64_t perf_win_ms = last_ms;
    uint32_t perf_frames = 0, perf_skipped = 0;
    uint64_t perf_sum_ms = 0, perf_max_ms = 0;
    int last_blank = 0;
    bool prev_locked = g_ui.screen_locked;
    bool dac_on = true;
    uint64_t dac_idle_since_ms = 0;
    uint64_t lock_started_ms = 0;
    uint32_t lock_loops = 0;
    long lock_hci_ticks = -1;

    while (g_running) {
        uint64_t now_ms = monotonic_ms();
        float dt = (float)(now_ms - last_ms) / 1000.0f;
        last_ms = now_ms;
        if (dt <= 0.0f) dt = 1.0f / 60.0f;
        float dt_cap = g_ui.screen_locked ? 0.25f : 0.05f;
        if (dt > dt_cap) dt = dt_cap;

        if (g_ui.lib_rescan_requested) {
            g_ui.lib_rescan_requested = false;
            draw_boot_splash(&hw, &g_ui, "正在重新扫卡...", "完成后自动返回");
            uint64_t rt0 = monotonic_ms();
            tf_cnt = m0_tf_scan_music(M0_TF_MUSIC_ROOT, &tf_lib);
            bool saved = m0_tf_save_cache(lib_cache_path, M0_TF_MUSIC_ROOT, &tf_lib);
            fprintf(stdout, "[TF] Rescan: %d tracks in %llums (saved=%d)\n",
                    tf_cnt, (unsigned long long)(monotonic_ms() - rt0), (int)saved);
            for (int i = 0; i < tf_cnt; i++) ptrs[i] = tf_lib.paths[i];
            if (tf_cnt > 0) {
                meta_splash_ctx msc = {&hw, &g_ui};
                m0_meta_scan_library(&tf_lib, &meta_store, meta_splash_cb, &msc);
                (void)m0_meta_save_cache(meta_cache_path, &tf_lib, &meta_store);
                for (int i = 0; i < tf_cnt; i++) ptrs[i] = tf_lib.paths[meta_store.path_index[i]];
            }
            (void)m0_ui_load_real_tracks(&g_ui, tf_cnt > 0 ? ptrs : NULL, tf_cnt);
            m0_ui_set_real_catalog(&g_ui, tf_cnt > 0 ? &meta_store.cat : NULL);
            g_ui.lib_scanning = false;
            g_ui.lib_scan_prog = 1.0f;
            snprintf(g_ui.toast_text, sizeof(g_ui.toast_text), "扫卡完成：%d 首", tf_cnt);
            g_ui.toast_timer = 1.8f;
            first_frame = true;
        }
        hci_ipc_poll(&ipc);
        hw_poll_inputs(&hw, &g_ui, dt);
        /* Waking from a long locked poll: keep the first unlocked animation step small. */
        if (!g_ui.screen_locked && dt > 0.05f) dt = 0.05f;
        m0_ui_update(&g_ui, dt);

        /* Fix 41: lock/unlock diagnostics only (no periodic TF-card log writes during standby). */
        if (!prev_locked && g_ui.screen_locked) {
            lock_started_ms = now_ms;
            lock_loops = 0;
            lock_hci_ticks = proc_pid_cpu_ticks("hciplayer");
            fprintf(stdout, "[PWR] locked: bat=%d%% hci_cpu_ticks=%ld\n", g_ui.battery_pct, lock_hci_ticks);
        } else if (prev_locked && !g_ui.screen_locked) {
            uint64_t dur = lock_started_ms ? (now_ms - lock_started_ms) : 0;
            double rate = dur ? ((double)lock_loops * 1000.0 / (double)dur) : 0.0;
            long t1 = proc_pid_cpu_ticks("hciplayer");
            long dtk = (t1 >= 0 && lock_hci_ticks >= 0) ? (t1 - lock_hci_ticks) : -1;
            fprintf(stdout, "[PWR] unlocked after %llums: loops=%u (%.2f/s) bat=%d%% hci_cpu_ticks=%ld\n",
                    (unsigned long long)dur, lock_loops, rate, g_ui.battery_pct, dtk);
            lock_started_ms = 0;
            lock_loops = 0;
            lock_hci_ticks = -1;
            last_clk_ms = 0;   /* refresh clock + battery immediately on wake */
            last_bat_ms = 0;
        }
        if (g_ui.screen_locked) lock_loops++;
        prev_locked = g_ui.screen_locked;

        if (first_frame || m0_ui_needs_redraw(&g_ui)) {
            uint64_t r0 = monotonic_ms();
            m0_ui_render(&g_ui);
            hw_blit(&hw, &g_ui.gfx, first_frame);
            uint64_t r_ms = monotonic_ms() - r0;
            perf_frames++;
            perf_sum_ms += r_ms;
            if (r_ms > perf_max_ms) perf_max_ms = r_ms;
            first_frame = false;
        } else {
            perf_skipped++;
        }

        /* Fix 41/43: power the ES9219C down after 15 s locked standby; never while external audio
         * (Bluetooth Rx usbdacbtplay or USB DAC) still decodes through the DAC. */
        {
            bool bt_link = bt_is_valid_mac(bt_st.connected_mac);
            bool ext_audio = bt_st.rx_running || (bt_link && g_ui.bt_mode == M0_BT_RX) ||
                             (g_ui.usb_mode == M0_USB_DAC);
            bool need_dac = !g_ui.screen_locked || (g_ui.playing && !bt_link) || ext_audio;
            if (need_dac) {
                if (!dac_on) {
                    hw_dac_set_output_mode(hw.dac_fd, g_ui.output_balanced, g_ui.volume,
                                           g_ui.high_gain, g_ui.dac_filter, g_ui.lr_balance);
                    dac_on = true;
                }
                dac_idle_since_ms = 0;
            } else if (dac_on) {
                if (dac_idle_since_ms == 0) {
                    dac_idle_since_ms = now_ms;
                } else if (dac_standby_should_sleep(true, g_ui.playing, bt_link, ext_audio,
                                                    now_ms - dac_idle_since_ms)) {
                    hw_dac_standby_sleep(hw.dac_fd);
                    dac_on = false;
                    dac_idle_since_ms = 0;
                }
            }
        }

        hci_sync_tick(&ipc, hw.dac_fd, &g_ui, &tf_lib, &alsa_mx, &sync_st, now_ms, dt);
        bt_sync_tick(&ipc, hw.dac_fd, &g_ui, &sync_st, &bt_st, now_ms);
        if (g_ui.output_balanced != last_balanced) {
            last_balanced = g_ui.output_balanced;
            hw_dac_set_output_mode(hw.dac_fd, last_balanced, g_ui.volume,
                                   g_ui.high_gain, g_ui.dac_filter, g_ui.lr_balance);
        }
        if (g_ui.replaygain_mode != last_rg) {
            last_rg = g_ui.replaygain_mode;
            char fcmd[48];
            if (ipc.client_fd >= 0 && hci_fmt_replaygain(fcmd, sizeof(fcmd), last_rg)) {
                (void)hci_ipc_send_cmd(&ipc, fcmd, true);
            }
            fprintf(stdout, "[AUDIO] replaygain=%d\n", last_rg);
        }
        if (g_ui.dsd_mode != last_dsd) {
            last_dsd = g_ui.dsd_mode;
            char fcmd[48];
            if (ipc.client_fd >= 0 && hci_fmt_dsdmode(fcmd, sizeof(fcmd), last_dsd)) {
                (void)hci_ipc_send_cmd(&ipc, fcmd, true);
            }
            fprintf(stdout, "[AUDIO] dsdmode=%d\n", last_dsd);
        }
        if ((int)g_ui.usb_mode != last_usb_mode) {
            last_usb_mode = (int)g_ui.usb_mode;
            char ucmd[320];
            if (usb_format_switch_cmd(g_ui.usb_mode, "/dev/mmcblk0p1", ucmd, sizeof(ucmd))) {
                fprintf(stdout, "[USB] switching mode=%d\n", last_usb_mode);
                (void)system(ucmd);
            }
        }
        if (g_ui.synclink_on != last_synclink) {
            last_synclink = g_ui.synclink_on;
#if !defined(M0_PLATFORM_DRYRUN)
            {
                char scmd[160];
                if (bt_format_synclink_dbus_cmd(scmd, sizeof(scmd), last_synclink)) {
                    (void)system(scmd);
                }
            }
#endif
            fprintf(stdout, "[BT] synclink=%d applied via D-Bus shanling.bluez SetSynclink\n", (int)last_synclink);
        }
        if (g_ui.clock_dirty) {
            g_ui.clock_dirty = false;
            time_t nowt = time(NULL);
            struct tm *lt = localtime(&nowt);
            char ccmd[96];
            int yr = lt ? (lt->tm_year + 1900) : 2026;
            int mo = lt ? (lt->tm_mon + 1) : 12;
            int dy = lt ? lt->tm_mday : 30;
            if (rtc_format_set_cmd(ccmd, sizeof(ccmd), yr, mo, dy, g_ui.clock_hour, g_ui.clock_min)) {
                fprintf(stdout, "[RTC] %s\n", ccmd);
                (void)system(ccmd);
            }
        } else if (now_ms - last_clk_ms >= 30000ULL) {
            last_clk_ms = now_ms;
            time_t nowt = time(NULL);
            struct tm *lt = localtime(&nowt);
            if (lt && (lt->tm_hour != g_ui.clock_hour || lt->tm_min != g_ui.clock_min)) {
                g_ui.clock_hour = lt->tm_hour;
                g_ui.clock_min = lt->tm_min;
                if (!g_ui.screen_locked) g_ui.dirty = true;
            }
        }
        if (g_ui.sleep_poweroff_req) {
            g_ui.sleep_poweroff_req = false;
            platform_power_action_cb(&power_ctx, M0_POWER_POWEROFF);
        }
        if (g_ui.ota_update_req) {
            g_ui.ota_update_req = false;
            fprintf(stdout, "[OTA] update.bin confirmed: saving state & rebooting safely (remove m0pro-ui.marker or use stock UI to apply update.bin)\n");
            (void)m0_ui_save_state(&g_ui, state_path);
            (void)system("sync && reboot");
            g_running = 0;
        }
        /* Fix 41: backlight off first, then sleep the panel itself; wake order reversed. */
        if (g_ui.screen_locked) {
            apply_backlight(&g_ui, &last_bl);
            apply_panel_blank(&hw, true, &last_blank);
        } else {
            apply_panel_blank(&hw, false, &last_blank);
            apply_backlight(&g_ui, &last_bl);
        }
        uint64_t bat_interval = g_ui.screen_locked ? 60000ULL : 5000ULL;
        if (now_ms - last_bat_ms >= bat_interval) {
            last_bat_ms = now_ms;
            poll_battery_status(&g_ui);
            if (g_ui.battery_pct != last_bat_pct || g_ui.charging != last_chg) {
                last_bat_pct = g_ui.battery_pct;
                last_chg = g_ui.charging;
                if (!g_ui.screen_locked) g_ui.dirty = true;
            }
        }
        /* Fix 41: no TF-card writes while locked (perf counters just roll over silently). */
        if (g_ui.screen_locked) {
            if (now_ms - perf_win_ms >= 15000ULL) {
                perf_win_ms = now_ms;
                perf_frames = 0;
                perf_skipped = 0;
                perf_sum_ms = 0;
                perf_max_ms = 0;
            }
        } else if (now_ms - perf_win_ms >= 3000ULL && (perf_frames > 0 || perf_skipped > 0)) {
            double win_s = (double)(now_ms - perf_win_ms) / 1000.0;
            double avg = (perf_frames > 0) ? ((double)perf_sum_ms / (double)perf_frames) : 0.0;
            fprintf(stdout, "[Perf] fps=%.1f frames=%u skipped=%u avg=%.2fms max=%llums\n",
                    (double)perf_frames / (win_s > 0.001 ? win_s : 1.0),
                    perf_frames, perf_skipped, avg, (unsigned long long)perf_max_ms);
            perf_win_ms = now_ms;
            perf_frames = 0;
            perf_skipped = 0;
            perf_sum_ms = 0;
            perf_max_ms = 0;
        }

        /* Fix 41: event-driven sleep via poll() on evdev + IPC; zero timer wakeups in locked idle. */
        uint64_t target_ms = standby_wait_ms(g_ui.screen_locked, g_ui.playing,
                                             m0_ui_needs_redraw(&g_ui),
                                             bt_is_valid_mac(bt_st.connected_mac),
                                             g_ui.sleep_remain_sec > 0.0f);
        uint64_t spent = monotonic_ms() - now_ms;
        if (spent < target_ms) {
            uint64_t remain = target_ms - spent;
            if (remain > 60000ULL) remain = 60000ULL;
            struct pollfd pfds[1 + M0_MAX_EVENT_FDS + 2];
            nfds_t nfds = 0;
            for (int i = 0; i < hw.ev_count; i++) {
                pfds[nfds].fd = hw.ev_fds[i];
                pfds[nfds].events = POLLIN;
                pfds[nfds].revents = 0;
                nfds++;
            }
            if (ipc.listen_fd >= 0) {
                pfds[nfds].fd = ipc.listen_fd;
                pfds[nfds].events = POLLIN;
                pfds[nfds].revents = 0;
                nfds++;
            }
            if (ipc.client_fd >= 0) {
                pfds[nfds].fd = ipc.client_fd;
                pfds[nfds].events = POLLIN;
                pfds[nfds].revents = 0;
                nfds++;
            }
            if (nfds > 0) {
                (void)poll(pfds, nfds, (int)remain);
            } else {
                struct timespec nap = {0, (long)(remain * 1000000ULL)};
                (void)nanosleep(&nap, NULL);
            }
        }
    }

    (void)m0_ui_save_state(&g_ui, state_path);
    if (tf_cnt > 0) {
        m0_m3u_export_all(M0_TF_MUSIC_ROOT "/Playlists", &g_ui, ptrs, tf_cnt);
    }
    m0_async_cover_stop(&async_cov);
    m0_books_free(&tf_books);
    hci_ipc_close(&ipc);
    hw_close(&hw);
    m0_platform_ft_font_shutdown();
    return 0;
#else
    (void)on_signal;
    (void)monotonic_ms;
    (void)hci_ipc_start_server;
    (void)hci_ipc_poll;
    (void)hci_ipc_close;
    (void)hci_sync_tick;
    (void)alsa_mixer_init;
    (void)poll_battery_status;
    (void)hw_dac_set_output_mode;
    (void)hw_dac_standby_sleep;
    (void)apply_backlight;
    (void)pick_state_path;
    (void)pick_lib_cache_path;
    (void)pick_meta_cache_path;
    (void)m0_meta_load_cache;
    (void)m0_meta_save_cache;
    (void)m0_m3u_export_all;
    (void)g_running;
    return run_self_test(font_path);
#endif
}
