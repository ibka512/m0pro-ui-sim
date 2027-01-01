#ifndef M0_UI_H
#define M0_UI_H

#include "m0_gfx.h"
#include "m0_lyrics_tag.h"
#include "m0_platform.h"
#include "m0_spring.h"
#include "m0_theme.h"

#define M0_TRACK_COUNT     12
#define M0_REAL_MAX_TRACKS 4096
#define M0_ARTIST_COUNT    4
#define M0_ALBUM_COUNT     5
#define M0_FOLDER_COUNT    6
#define M0_MAX_PLAYLISTS   6
#define M0_LYRIC_MAX_LINES 8
#define M0_COVER_SIZE      112
#define M0_QTHUMB_SLOTS    7
#define M0_QTHUMB_SIZE     52
#define M0_READER_MAX_BOOKS 8
#define M0_REAL_MAX_GROUPS 4096
#define M0_BT_MAX_DEV      16
#define M0_BRIGHTNESS_MIN  0.35f  /* Fix 42: floor so the slider can never make the screen black */

typedef struct {
    int track_count;
    const char *track_titles[M0_REAL_MAX_TRACKS];
    uint16_t track_artist[M0_REAL_MAX_TRACKS];
    uint16_t track_album[M0_REAL_MAX_TRACKS];
    int artist_count;
    const char *artist_names[M0_REAL_MAX_GROUPS];
    uint16_t artist_rep_track[M0_REAL_MAX_GROUPS];
    uint16_t artist_track_cnt[M0_REAL_MAX_GROUPS];
    uint16_t artist_album_cnt[M0_REAL_MAX_GROUPS];
    int album_count;
    const char *album_names[M0_REAL_MAX_GROUPS];
    uint16_t album_artist[M0_REAL_MAX_GROUPS];
    uint16_t album_rep_track[M0_REAL_MAX_GROUPS];
    uint16_t album_track_cnt[M0_REAL_MAX_GROUPS];
} m0_real_catalog;

typedef struct {
    bool active;
    char name[32];
    bool tracks[M0_REAL_MAX_TRACKS];
} m0_playlist;

typedef enum {
    M0_POWER_NONE           = 0,
    M0_POWER_POWEROFF       = 1,
    M0_POWER_REBOOT_ROCKBOX = 2
} m0_power_action;

typedef void (*m0_power_action_fn)(void *ctx, m0_power_action action);
typedef bool (*m0_cover_loader_fn)(void *ctx, const char *audio_path,
                                   uint32_t *out_argb, int dst_size);
/* Optional non-blocking async cover hook: returns 1=ready, 0=pending(retry next tick), -1=none/error */
typedef int (*m0_cover_async_fn)(void *ctx, const char *audio_path,
                                 uint32_t *out_argb, int dst_size);
typedef bool (*m0_reader_load_fn)(void *ctx, int book_idx, const char **out_utf8_text);
typedef struct {
    const char *title;
    const char *tag;
} m0_reader_book_meta;

typedef enum {
    M0_PLAY_REPEAT_ALL = 0,
    M0_PLAY_REPEAT_ONE = 1,
    M0_PLAY_SHUFFLE    = 2
} m0_play_mode;

typedef enum {
    M0_SET_CLOSED  = -1,
    M0_SET_ROOT    = 0,
    M0_SET_AUDIO   = 1,
    M0_SET_BT      = 2,
    M0_SET_USB     = 3,
    M0_SET_LIBRARY = 4,
    M0_SET_SYSTEM  = 5,
    M0_SET_WHEEL   = 6,
    M0_SET_ADVANCED= 7,
    M0_SET_PREFS   = 8,
    M0_SET_EQ      = 9
} m0_settings_page;

typedef enum {
    M0_WS_OFF        = 0,
    M0_WS_PLAY_PAUSE = 1,
    M0_WS_NEXT       = 2,
    M0_WS_PREV       = 3
} m0_wheel_shortcut;

typedef enum {
    M0_RDR_CLOSED   = 0,
    M0_RDR_SHELF    = 1,
    M0_RDR_READING  = 2,
    M0_RDR_MENU     = 3,
    M0_RDR_CHAPTERS = 4
} m0_reader_mode;

typedef enum {
    M0_APP_CLOSED = 0,
    M0_APP_MENU   = 1,
    M0_APP_BRICK  = 2
} m0_app_mode;

typedef enum {
    M0_BRICK_READY   = 0,
    M0_BRICK_PLAYING = 1,
    M0_BRICK_WIN     = 2,
    M0_BRICK_OVER    = 3
} m0_brick_state;

#define M0_BRICK_ROWS 5
#define M0_BRICK_COLS 6

typedef enum {
    M0_BT_TX = 0, /* Transmit to headphones */
    M0_BT_RX = 1  /* Receive from phone */
} m0_bt_mode;

typedef enum {
    M0_BT_CODEC_LDAC = 0,
    M0_BT_CODEC_APTX = 1,
    M0_BT_CODEC_AAC  = 2,
    M0_BT_CODEC_SBC  = 3
} m0_bt_codec;

typedef enum {
    M0_USB_STORAGE = 0,
    M0_USB_DAC     = 1,
    M0_USB_OUT     = 2
} m0_usb_mode;

typedef struct {
    float time_sec;
    const char *text;
} m0_lyric_line;

typedef struct {
    const char *name;
    int rep_album;
} m0_artist;

typedef struct {
    const char *title;
    int artist_idx;
} m0_album;

typedef struct {
    const char *title;
    int artist_idx;
    int album_idx;
    int duration_sec;
    int lyric_count;
    m0_lyric_line lyrics[M0_LYRIC_MAX_LINES];
} m0_track;

typedef enum {
    M0_TAB_TRACKS = 0,
    M0_TAB_ARTISTS = 1,
    M0_TAB_ALBUMS = 2,
    M0_TAB_FOLDERS = 3
} m0_lib_tab;

typedef enum {
    M0_FILTER_NONE = 0,
    M0_FILTER_ARTIST = 1,
    M0_FILTER_ALBUM = 2,
    M0_FILTER_FAVORITES = 3,
    M0_FILTER_RECENT = 4,
    M0_FILTER_PLAYLIST = 5,
    M0_FILTER_FOLDER = 6
} m0_filter_mode;

typedef enum {
    M0_GEST_NONE = 0,
    M0_GEST_PENDING_LIST,
    M0_GEST_LIST_SCROLL,
    M0_GEST_LIST_FAST_SCRUB,
    M0_GEST_FILTER_DISMISS,
    M0_GEST_PENDING_NP,
    M0_GEST_NP_DISMISS,
    M0_GEST_NP_SWIPE,
    M0_GEST_NP_SCRUB,
    M0_GEST_NP_QUEUE_OPEN,
    M0_GEST_PENDING_LYRICS,
    M0_GEST_LYRICS_SCROLL,
    M0_GEST_LYRICS_SCRUB,
    M0_GEST_LYRICS_DISMISS,
    M0_GEST_QS_OPEN,
    M0_GEST_QS_CLOSE,
    M0_GEST_QS_BRIGHTNESS,
    M0_GEST_TAP_QS,
    M0_GEST_EDGE_BACK,
    M0_GEST_RDR_CHAPS,
    M0_GEST_RDR_SHELF,
    M0_GEST_SETTINGS_WHEEL,
    M0_GEST_QUEUE_WHEEL,
    M0_GEST_BT_LIST,
    M0_GEST_EQ_DRAG,
    M0_GEST_APPS_WHEEL,
    M0_GEST_BRICK_PAD
} m0_gesture_state;

typedef struct {
    m0_gfx gfx;
    /* Shared fallback procedural covers: 5 x 112x112 ARGB32 (~245 KB) */
    uint32_t covers[M0_ALBUM_COUNT][M0_COVER_SIZE * M0_COVER_SIZE];
    /* Active decoded real embedded cover art (JPEG/PNG -> 112x112 ARGB32, ~49 KB) */
    uint32_t real_cover[M0_COVER_SIZE * M0_COVER_SIZE];
    bool real_cover_valid;
    bool real_cover_pending;
    int real_cover_track;
    m0_theme real_cover_theme;
    /* Preview cover slot for highlighted song in list (debounced, +49 KB, instant open hit) */
    uint32_t preview_cover[M0_COVER_SIZE * M0_COVER_SIZE];
    bool preview_cover_valid;
    int preview_cover_track;
    int preview_cover_want;
    float preview_cover_timer;
    m0_theme preview_cover_theme;
    /* Outgoing cover snapshot for 3-beat library tab switch transition (+49 KB) */
    uint32_t tab_out_cover[M0_COVER_SIZE * M0_COVER_SIZE];
    bool tab_trans_active;
    float tab_trans_t;
    m0_lib_tab tab_out_tab;
    int tab_out_cursor;
    bool tab_decode_pending;
    int tab_decode_tid;
    /* Preloaded prev/next neighbor covers for flash-free Now Playing swipe (+98 KB) */
    uint32_t swipe_prev_cover[M0_COVER_SIZE * M0_COVER_SIZE];
    uint32_t swipe_next_cover[M0_COVER_SIZE * M0_COVER_SIZE];
    int swipe_prev_track;
    int swipe_next_track;
    bool swipe_prev_valid;
    bool swipe_next_valid;
    int swipe_out_track; /* reuses tab_out_cover as outgoing slide snapshot (0 extra RAM) */
    /* Pre-scaled 240x240 full-bleed background cache (+225 KB: also holds native 240x240 HD cover!) */
    uint32_t bg_scaled[M0_W * M0_H];
    const uint32_t *bg_scaled_src;
    uint32_t bg_scaled_gen;
    bool bg_hd_valid;
    int bg_hd_track;
    int bg_hd_tried_track;
    uint32_t cover_gen;
    bool dirty;
    /* Settled Now Playing zero-ghosting partial-redraw state (~36 B, zero extra framebuffers) */
    bool np_fast_ready;
    bool np_fast_marquee_title;
    bool np_fast_marquee_sub;
    int np_fast_track;
    int np_fast_dur;
    uint32_t np_fast_cover_gen;
    uint32_t np_fast_surface;
    uint32_t np_fast_primary;
    uint8_t np_fast_brightness_q;
    uint8_t np_fast_clock_h;
    uint8_t np_fast_clock_m;
    uint8_t np_fast_bat;
    uint8_t np_fast_flags;
    /* Tiny 7-slot 44x44 LRU thumbnail cache for Play Queue visible rows (52.9 KB total) */
    uint32_t qthumb_px[M0_QTHUMB_SLOTS][M0_QTHUMB_SIZE * M0_QTHUMB_SIZE];
    int qthumb_track[M0_QTHUMB_SLOTS];
    bool qthumb_has_art[M0_QTHUMB_SLOTS];
    uint32_t qthumb_age[M0_QTHUMB_SLOTS];
    uint32_t qthumb_clock;
    m0_cover_loader_fn cover_loader;
    void *cover_loader_ctx;
    m0_cover_async_fn cover_async_loader;
    void *cover_async_ctx;
    const m0_real_catalog *real_catalog;

    /* Power actions (two-tap confirmation anti-misclick) */
    m0_power_action_fn power_cb;
    void *power_cb_ctx;
    m0_power_action power_confirm_action;
    float power_confirm_timer;
    bool force_empty_library;

    /* Dynamic MD3E tonal themes extracted from each shared album cover */
    m0_theme album_themes[M0_ALBUM_COUNT];
    m0_theme theme_from;
    m0_theme theme_to;
    m0_theme theme_cur;

    /* Playback state */
    int active_track;
    int swipe_from_track;   /* outgoing cover during track-switch slide */
    int swipe_dir;          /* +1 = next (from right), -1 = prev (from left) */
    bool playing;
    float track_pos_sec;
    float eq_phase;
    float wave_phase;
    float marquee_phase;
    /* Live 12-band spectrum + L/R VU meter (matches hciplayer /tmp/sock_play protocol) */
    float spectrum[12];        /* smoothed 0..1 bar height */
    float spectrum_peak[12];   /* peak-hold 0..1 */
    float spectrum_target[12]; /* target 0..1 from live IPC or synth envelope */
    float vu[2];               /* smoothed L/R 0..1 */
    float vu_peak[2];          /* L/R peak-hold 0..1 */
    float vu_target[2];        /* L/R target 0..1 */
    float ipc_meter_hold;      /* >0 while fed by real hciplayer IPC frames */
    m0_play_mode play_mode;
    bool favorites[M0_REAL_MAX_TRACKS];
    uint32_t shuffle_rng;

    /* Library navigation & tag filter state */
    m0_lib_tab lib_tab;
    m0_lib_tab prev_tab_before_filter;
    m0_filter_mode filter_mode;
    int filter_id;
    int list_cursor;      /* wheel-selected row index in active list */
    int recent_tracks[M0_TRACK_COUNT];
    int recent_count;
    /* Dynamic custom playlists (Round 13, up to M0_MAX_PLAYLISTS) */
    m0_playlist playlists[M0_MAX_PLAYLISTS];
    bool pl_picker_open;
    int pl_picker_track;
    bool pl_create_open;

    /* Real TF card track override (up to 4096 songs; titles/artists derived on-the-fly) */
    bool real_tracks_active;
    int real_track_count;
    int real_duration_sec; /* 0 = unknown (no fake 240s cutoff on real device) */
    const char *real_path_ptrs[M0_REAL_MAX_TRACKS];

    /* Screen sleep / accidental-touch lock state */
    bool screen_locked;

    /* Embedded lyrics source indicator + live parsed document (Round 15 wired!) */
    uint8_t lyrics_source;
    bool lyrics_synced;
    m0_lyrics_doc active_lyrics;

    /* Playback queue (Up Next) state */
    bool queue_open;
    int queue_order[M0_TRACK_COUNT];
    int queue_count;
    int queue_cursor;

    /* Settings hub & stock MTouch OS core preferences (Round 8, no A-B repeat) */
    m0_settings_page settings_page;
    int settings_cursor;
    int settings_prefs_cursor;
    int settings_adv_cursor;
    int eq_preset;        /* 0=关, 1=流行, 2=摇滚, 3=人声, 4=爵士, 5=自定义 */
    int eq_bands[5];      /* -6..+6 dB (60/230/910/3.6k/14k) */
    int eq_sel_band;      /* 0..4 selected band on M0_SET_EQ */
    int dac_filter;       /* 0..1 ES9219C filters supported by stock kernel 0xc0044d19 */
    int lr_balance;       /* -6..+6 (L..C..R) */
    bool gapless;
    m0_bt_mode bt_mode;
    m0_bt_codec bt_codec;
    int bt_paired_idx;    /* -1 or 0..M0_BT_MAX_DEV-1 */
    bool bt_scanning;
    float bt_scan_timer;
    bool bt_scan_requested;
    bool bt_real_active;
    int bt_dev_count;
    char bt_dev_names[M0_BT_MAX_DEV][28];
    char bt_dev_macs[M0_BT_MAX_DEV][18];
    int bt_list_scroll;   /* first visible row in the scrollable BT device list */
    bool bt_connecting;   /* tapped, waiting for real link confirmation */
    bool bt_connected;    /* verified Connected: yes from bluetoothctl info */
    m0_usb_mode usb_mode;
    bool resume_playback;
    int boot_vol_mode;    /* 0=记住上次, 1=固定 30%, 2=固定 50% */
    bool lib_scanning;
    bool lib_rescan_requested;
    float lib_scan_prog;  /* 0..1 */
    int clock_hour;       /* 0..23 */
    int clock_min;        /* 0..59 */
    int clock_face;       /* 0=Digital, 1=Analog (Nano 6), 2=Ambient Glow */
    bool clock_dirty;     /* user adjusted clock -> sync date & hwclock -w */
    int replaygain_mode;  /* 0=Off, 1=Track, 2=Album ({mcl-replaygain\%d}) */
    int dsd_mode;         /* 0=D2P, 1=DoP, 2=Native ({mcl-dsdmode\%d}) */
    bool jack_auto_pause; /* pause playback on headphone eject (EV_SW) */
    bool sleep_poweroff;  /* false=pause+lock, true=poweroff on sleep timer */
    bool sleep_poweroff_req;
    bool synclink_on;     /* Eddict Synclink toggle (libbtctl pending struct check) */
    bool ota_available;   /* /mnt/mmc/update.bin detected */
    bool ota_confirm_arm; /* two-tap guard for TF update reboot */
    bool ota_update_req;

    /* Wheel button double/triple-click shortcuts (Round 10, stock M0 Pro feature) */
    m0_wheel_shortcut wheel_dbl_action; /* default: PLAY_PAUSE */
    m0_wheel_shortcut wheel_tpl_action; /* default: NEXT */
    int enter_click_count;
    float enter_click_timer;
    int pwr_click_count;
    float pwr_click_timer;

    /* Pocket TXT Reader (Round 11 + real TF card .txt hook, compact pointers only) */
    m0_reader_mode reader_mode;
    int reader_book;            /* 0..count-1 */
    int reader_shelf_cursor;
    int reader_font_size;       /* 0=小(11px), 1=中(12px), 2=大(14px) */
    int reader_theme;           /* 0=纯黑 OLED, 1=暖灰暗底, 2=随封面色 */
    int reader_page_count;
    int reader_page_starts[256]; /* byte offset into active book text (up to 256 pages) */
    int reader_book_page[M0_READER_MAX_BOOKS];     /* per-book saved page index */
    int reader_book_total[M0_READER_MAX_BOOKS];    /* cached total pages per book for shelf % */
    bool reader_dirty;           /* rebuild pagination before render */
    bool reader_real_active;
    int reader_real_count;
    const char *reader_real_titles[M0_READER_MAX_BOOKS];
    const char *reader_real_tags[M0_READER_MAX_BOOKS];
    const char *reader_active_text;
    m0_reader_load_fn reader_loader;
    void *reader_loader_ctx;

    /* Novel Chapter Perspective Wheel Picker + Bookmarks (Round 15 expanded) */
    int reader_chap_count;
    int reader_chap_starts[64];  /* byte offset of chapter heading line */
    int reader_chap_page[64];    /* starting page index of chapter */
    char reader_chap_title[64][48];
    int reader_chap_cursor;
    int reader_chap_tab;         /* 0=章节, 1=书签 */
    int reader_bm_count[M0_READER_MAX_BOOKS];
    int reader_bm_offset[M0_READER_MAX_BOOKS][8];  /* saved byte offsets per book */
    int reader_bm_page[M0_READER_MAX_BOOKS][8];    /* cached page numbers */
    float reader_chap_drag_start;
    m0_spring reader_chap_spring;
    bool reader_from_apps;

    /* Apps launcher (perspective wheel: Brick Breaker / TXT Reader) + iPod Brick Breaker game */
    m0_app_mode app_mode;
    int apps_cursor;
    m0_spring apps_wheel_spring;
    m0_brick_state brick_state;
    uint8_t brick_alive[M0_BRICK_ROWS][M0_BRICK_COLS];
    float brick_ball_x;
    float brick_ball_y;
    float brick_ball_vx;
    float brick_ball_vy;
    float brick_paddle_x;
    int brick_score;
    int brick_best;
    int brick_lives;
    int brick_level;
    int brick_left;

    /* iPod Classic + Nano 6 UX enhancements (Round 9) */
    float sim_time;
    float wheel_last_time;
    int wheel_last_dir;
    uint8_t wheel_burst_gear; /* 0..5 -> 1/3/8/16/32/64 tracks per tick on rapid spin */
    bool np_meta_sheet_open;  /* Scheme A bottom sheet for Artist/Album jump */
    char index_letter[8];
    float index_hud_timer;
    float list_hold_timer;
    bool onthego_open;
    int onthego_track;
    float edge_back_dx;

    /* System controls */
    int volume;           /* 0..vol_limit */
    int vol_limit;        /* 60 / 75 / 85 / 100 max safe volume cap */
    bool bt_enabled;
    bool output_balanced; /* false = SE, true = BAL */
    bool high_gain;       /* false = Low Gain, true = High Gain */
    int sleep_timer_min;  /* 0 = Off, 15 / 30 / 60 min */
    float sleep_remain_sec; /* real countdown seconds (Round 16) */
    int auto_sleep_sec;   /* 0 = Always On, 30 / 60 / 120 sec */
    float idle_timer;     /* seconds since last user input while unlocked */
    float brightness;     /* M0_BRIGHTNESS_MIN..1.00 */
    bool hw_backlight;    /* true on device: platform backlight does the dimming, no software dim */
    bool pwr_wake_press;  /* Fix 44: this power press already woke the screen; skip re-lock */
    int battery_pct;
    bool charging;
    bool reduced_motion;

    /* Transitions & Physics (Spatial vs Effects springs) */
    m0_spring trans_spring;         /* Spatial: 0 = List, 1 = Now Playing */
    m0_spring swipe_spring;         /* Spatial: horizontal cover offset in px */
    m0_spring qs_spring;            /* Spatial: 0 = closed, 1 = Quick Settings open */
    m0_spring queue_spring;         /* Spatial: 0 = closed, 1 = Queue sheet open */
    m0_spring np_meta_sheet_spring; /* Spatial: 0 = closed, 1 = Artist/Album jump sheet open */
    m0_spring settings_spring;      /* Spatial: 0 = closed, 1 = Settings hub open */
    m0_spring index_hud_spring;     /* Effects: 0 = hidden, 1 = Alphabet Jump HUD visible */
    m0_spring play_morph_spring;    /* Spatial: 0 = paused rrect, 1 = playing cookie */
    m0_spring tab_pill_spring;      /* Spatial: 0..2 segmented capsule indicator */
    m0_spring lyrics_spring;        /* Spatial: 0 = Now Playing, 1 = Synced Lyrics */
    m0_spring lyrics_scroll_spring; /* Spatial: auto-centering lyric scroll offset */
    m0_spring wheel_scroll_spring;  /* Spatial: centered perspective wheel row index */
    m0_spring settings_wheel_spring;/* Spatial: centered settings root wheel index */
    m0_spring settings_prefs_spring;/* Spatial: centered settings prefs wheel index */
    m0_spring settings_adv_spring;  /* Spatial: centered advanced settings wheel index */
    m0_spring bt_wheel_spring;      /* Spatial: centered BT device wheel index */
    m0_spring reader_shelf_spring;  /* Spatial: centered reader shelf book wheel index */
    m0_spring queue_wheel_spring;   /* Spatial: centered play queue wheel index */
    m0_spring theme_spring;         /* Effects: 0..1 OKLab tonal palette crossfade */
    m0_spring vol_spring;           /* Effects: 0 = hidden, 1 = Volume HUD visible */
    m0_spring wave_amp_spring;      /* Effects: 0 = straight paused bar, 1 = playing wave */
    m0_spring play_color_spring;    /* Effects: 0 = primaryContainer, 1 = primary */

    float vol_hold_timer;           /* counts down from 1.5s */
    float lyrics_manual_timer;      /* manual browse hold before auto-follow */
    float lyrics_drag_start_pos;
    float wheel_drag_start_idx;
    float wheel_aux_drag_start;

    /* Inline toast feedback (non-blocking) */
    char toast_text[64];
    float toast_timer;

    /* Pointer gesture tracking */
    m0_gesture_state gest;
    float down_x, down_y;
    float last_x, last_y;
    float vel_x, vel_y;
    int pressed_btn;                /* 0=none, 1=prev, 2=play, 3=next */
    float morph_row_y;              /* exact Y of active row in list at morph start */
} m0_ui;

void m0_ui_init(m0_ui *ui, m0_font_provider font);
void m0_ui_handle_input(m0_ui *ui, const m0_input_event *ev, float dt);
void m0_ui_update(m0_ui *ui, float dt);
void m0_ui_render(m0_ui *ui);
bool m0_ui_needs_redraw(const m0_ui *ui);

/* Feed a raw hciplayer "/tmp/sock_play" frame (without outer '{' '}'), e.g.
 *   "mcl-getspectrum\\12|45|68|..."  or  "mcl-getuvmeter\\42|38"
 * Returns true if the frame was recognized and applied. */
bool m0_ui_apply_ipc_reply(m0_ui *ui, const char *frame);

/* Override library track titles/artists/paths from real TF card scan (up to M0_REAL_MAX_TRACKS).
 * When M0_ENABLE_DEMO_DATA == 0 (real device), count <= 0 shows honest empty state (zero fake songs). */
int m0_ui_load_real_tracks(m0_ui *ui, const char *const *paths, int count);
const char *m0_ui_track_title(const m0_ui *ui, int idx);
const char *m0_ui_track_artist(const m0_ui *ui, int idx);
const char *m0_ui_track_path(const m0_ui *ui, int idx);
int m0_ui_track_count(const m0_ui *ui);

/* Platform hooks for safe power actions & on-demand embedded album artwork decoding. */
void m0_ui_set_power_callback(m0_ui *ui, m0_power_action_fn cb, void *ctx);
void m0_ui_set_cover_loader(m0_ui *ui, m0_cover_loader_fn fn, void *ctx);
void m0_ui_set_async_cover_loader(m0_ui *ui, m0_cover_async_fn fn, void *ctx);
void m0_ui_set_real_cover(m0_ui *ui, int track_idx, const uint32_t *argb);
void m0_ui_set_real_catalog(m0_ui *ui, const m0_real_catalog *cat);
void m0_ui_set_real_books(m0_ui *ui, const m0_reader_book_meta *books, int count,
                          m0_reader_load_fn loader, void *ctx);
void m0_ui_trigger_power_button(m0_ui *ui, m0_power_action action);

/* Memory budget report, state persistence & headless still export helpers. */
size_t m0_ui_core_memory_bytes(void);
void m0_ui_print_memory_budget(const m0_ui *ui);
bool m0_ui_save_state(const m0_ui *ui, const char *path);
bool m0_ui_load_state(m0_ui *ui, const char *path);
bool m0_ui_dump_all_stills(m0_ui *ui, const char *out_dir);

#endif
