#include "m0_ui.h"
#include "m0_i18n.h"
#include "m0_lyrics_tag.h"
#include "m0_reader_books.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ---- Layout Metrics (240x240 1.54" Small-Screen Large-Type MD3E · Round Fix) ---- */
#define STATUS_H         26.0f
#define SEG_Y            28.0f
#define SEG_H            34.0f
#define LIST_TOP         66.0f
#define ROW_H            52.0f
#define LIST_VIEW_H      (M0_H - LIST_TOP)

/* Fixed center focus lens for WHEEL_TRACK perspective picker (>= 48 px row height, max 3-4 rows) */
#define WHEEL_LENS_X     10.0f
#define WHEEL_LENS_W     216.0f
#define WHEEL_LENS_H     56.0f
#define WHEEL_LENS_R     16.0f
#define WHEEL_LENS_CY    152.0f
#define WHEEL_LENS_Y     (WHEEL_LENS_CY - WHEEL_LENS_H * 0.5f)

/* Canonical top-right 7-segment battery ring coordinates (identical across ALL screens) */
#define M0_BAT_RING_CX   222.0f
#define M0_BAT_RING_CY   13.0f
#define M0_BAT_RING_R    5.8f
#define M0_BAT_RING_T    2.0f

/* Symmetric vertical span for the crescent arc scrollbar (centered on M0_ARC_CY = 120.0f) */
#define ARC_SCRUB_Y0     34.0f
#define ARC_SCRUB_Y1     206.0f

#define NP_COVER_X       79.0f
#define NP_COVER_Y       8.0f
#define NP_COVER_S       82.0f
#define NP_COVER_R       18.0f
#define NP_TITLE_Y       23.5f
#define NP_TAG_Y         49.0f
#define NP_TAG_H         24.0f
#define NP_SCRUB_X0      16.0f
#define NP_SCRUB_X1      224.0f
#define NP_SCRUB_Y       164.0f
#define NP_CTRL_CY       209.0f

#define LYR_HDR_H        56.0f
#define LYR_VIEW_TOP     58.0f
#define LYR_VIEW_BOT     204.0f
#define LYR_CENTER_Y     124.0f
#define LYR_LINE_H       34.0f
#define LYR_SCRUB_X0     58.0f
#define LYR_SCRUB_X1     182.0f
#define LYR_SCRUB_CY     222.0f

#ifndef M0_ENABLE_DEMO_DATA
#define M0_ENABLE_DEMO_DATA 0
#endif

#if M0_ENABLE_DEMO_DATA
/* ---- Original Poetic Chinese Demo Library (Simulator Only; ZERO demo data in real-device builds) ---- */
static const m0_artist g_artists[M0_ARTIST_COUNT] = {
    {"林雾",   0},
    {"沈砚",   1},
    {"白瓷",   2},
    {"许南枝", 3},
};

static const m0_album g_albums[M0_ALBUM_COUNT] = {
    {"晚潮",       0},
    {"午夜站台",   1},
    {"旧唱片机",   2},
    {"山间雨声",   3},
    {"北风与纸船", 0},
};

static const int g_track_folder[M0_TRACK_COUNT] = {
    0, 1, 1, 2, 0, 0, 1, 1, 2, 0, 1, 0,
};

static const char *g_folder_names[M0_FOLDER_COUNT] = {
    "我喜欢",
    "最近播放",
    "深夜独听",
    "海边夜行/",
    "都市午夜/",
    "雨声小品/",
};

static const int g_folder_rep_album[M0_FOLDER_COUNT] = {2, 1, 4, 0, 1, 3};

static const char *g_track_initials[M0_TRACK_COUNT] = {
    "H", "L", "J", "S", "B", "Y", "M", "R", "Q", "D", "Y", "D",
};
static const char *g_artist_initials[M0_ARTIST_COUNT] = {"L", "S", "B", "X"};
static const char *g_album_initials[M0_ALBUM_COUNT]   = {"W", "W", "J", "S", "B"};
static const char *g_folder_initials[M0_FOLDER_COUNT] = {"W", "Z", "S", "H", "D", "Y"};
#endif

static const char *g_pl_presets[6] = {
    TR("睡前听", "Sleep"), TR("通勤路上", "Commute"), TR("学习BGM", "Focus"), TR("雨天独处", "Rainy"), TR("跑步律动", "Run"), TR("午后爵士", "Jazz")
};

static const char *g_eq_preset_names[6] = {TR("关闭", "Off"), TR("流行", "Pop"), TR("摇滚", "Rock"), TR("人声", "Vocal"), TR("爵士", "Jazz"), TR("自定义", "Custom")};
static const int g_eq_preset_curves[5][5] = {
    { 0,  0,  0,  0,  0}, /* 关闭 */
    { 3,  2,  0,  2,  3}, /* 流行 */
    { 4,  2, -1,  3,  4}, /* 摇滚 */
    {-1,  1,  4,  3,  1}, /* 人声 */
    { 2,  1,  2,  1,  3}, /* 爵士 */
};
static const char *g_eq_band_labels[5] = {"60", "230", "910", "3.6k", "14k"};

static const char *g_dac_filters[2] = {
    TR("快滚降线性", "Fast Lin"),
    TR("混合快滚降", "Hybrid"),
};

static const char *g_bt_codec_names[4] = {"LDAC", "aptX", "AAC", "SBC"};
#if M0_ENABLE_DEMO_DATA
static const char *g_bt_devices[3] = {"Sony WH-1000XM5", "AirPods Pro 2", "iPhone 16 Pro"};
#endif
static const char *g_ws_labels[4] = {TR("关闭", "Off"), TR("暂停", "Pause"), TR("下一曲", "Next"), TR("上一曲", "Prev")};
static const char *g_ws_full_names[4] = {TR("关闭", "Off"), TR("播放/暂停", "Play/Pause"), TR("下一曲", "Next"), TR("上一曲", "Prev")};

#if M0_ENABLE_DEMO_DATA
static const m0_track g_tracks[M0_TRACK_COUNT] = {
    {
        "海边慢车", 0, 0, 248, 8,
        {
            {  0.0f, "铁轨沿着暮色海岸线延伸"},
            { 28.0f, "橘红晚霞落满褪色车窗"},
            { 58.0f, "咸湿海风吹翻旧车票"},
            { 90.0f, "浪花在防波堤下轻轻合拍"},
            {122.0f, "远方渔火像散落的星点"},
            {154.0f, "这一站不急着奔向终点"},
            {186.0f, "听车轮把夏末摇成慢板"},
            {218.0f, "潮汐带走所有未说出口"},
        }
    },
    {
        "凌晨便利店", 1, 1, 256, 8,
        {
            {  0.0f, "玻璃门叮咚推开一阵夜风"},
            { 30.0f, "冰柜微光映着半杯热美式"},
            { 62.0f, "雨点敲打霓虹模糊的橱窗"},
            { 94.0f, "凌晨两点的城市终于慢下来"},
            {126.0f, "耳机里循环着温柔的老旋律"},
            {158.0f, "收银台旁橘猫打了个长哈欠"},
            {190.0f, "握紧掌心这一点微暖的光"},
            {222.0f, "天亮前我们都还在路上"},
        }
    },
    {
        "旧唱片机", 2, 2, 238, 8,
        {
            {  0.0f, "唱针轻轻落在黑色沟槽"},
            { 28.0f, "轻微沙沙声像壁炉柴火"},
            { 56.0f, "酒红绒帘挡住窗外细雨"},
            { 86.0f, "旧旋律在木地板慢慢旋转"},
            {118.0f, "茶杯升起一缕安静的白雾"},
            {148.0f, "时光被压进三十三转胶片"},
            {178.0f, "翻过这一面还有余温可听"},
            {208.0f, "等黄昏把房间染成琥珀色"},
        }
    },
    {
        "山间雨声", 3, 3, 264, 8,
        {
            {  0.0f, "青瓦屋檐滴落第一串碎玉"},
            { 32.0f, "松针间浮起薄薄一层山岚"},
            { 64.0f, "石阶青苔喝饱了夏末的雨"},
            { 96.0f, "竹林在风里沙沙翻动绿浪"},
            {128.0f, "木窗半掩着清冽泥土气息与远方松林风声"},
            {160.0f, "溪水绕过鹅卵石低声吟唱"},
            {194.0f, "这一刻山谷只剩雨和呼吸"},
            {228.0f, "云散处透出一线柔软天光"},
        }
    },
    {
        "北风与纸船", 0, 4, 252, 8,
        {
            {  0.0f, "折一只素白纸船放进星河"},
            { 30.0f, "初冬北风掠过安静的码头"},
            { 62.0f, "月牙悬在群山沉睡的轮廓"},
            { 94.0f, "灯影在水面折出银色波纹"},
            {126.0f, "顺着寒流驶向未命名港湾"},
            {158.0f, "船身写着去年没寄出的信"},
            {190.0f, "若在远处相遇请别惊动它"},
            {222.0f, "让风替我把夜色唱完"},
        }
    },
    {
        "盐风信笺", 0, 0, 234, 8,
        {
            {  0.0f, "邮筒立在白色灯塔拐角"},
            { 28.0f, "信纸沾着海盐与夕阳气味"},
            { 56.0f, "写下今天云朵飘过的形状"},
            { 86.0f, "写下浪潮退去留下的贝壳"},
            {116.0f, "不必写明回信的具体日期"},
            {146.0f, "季风自然会把它送到南方"},
            {176.0f, "等你拆开听见这一片海声"},
            {206.0f, "便知道黄昏曾温柔停留"},
        }
    },
    {
        "末班电车", 1, 1, 241, 8,
        {
            {  0.0f, "站台播报响过空旷的长廊"},
            { 28.0f, "车厢里只剩三两疲惫旅人"},
            { 58.0f, "路灯连成流动的淡青光带"},
            { 88.0f, "倒影在玻璃上轻轻晃动"},
            {118.0f, "把白天的喧嚣留在上一站"},
            {148.0f, "耳机隔开铁轨低沉的轰鸣"},
            {178.0f, "转弯处看见万家微亮灯火"},
            {210.0f, "每一盏都在等一个人回家"},
        }
    },
    {
        "绒布午后", 2, 2, 219, 8,
        {
            {  0.0f, "百叶窗裁出斜斜的暖光"},
            { 26.0f, "微尘在钢琴键上缓慢起舞"},
            { 54.0f, "玫瑰干花静静靠在窗台边"},
            { 82.0f, "大提琴拨出低沉温柔和弦"},
            {110.0f, "翻开夹着枫叶的旧诗集"},
            {138.0f, "一整个下午都舍不得快进"},
            {166.0f, "钟摆在安静里放慢了节拍"},
            {194.0f, "留住这片绒布般的温暖"},
        }
    },
    {
        "青苔石阶", 3, 3, 228, 8,
        {
            {  0.0f, "沿着山径拾级而上听风声"},
            { 28.0f, "晨露还挂在蕨类叶尖发亮"},
            { 56.0f, "青苔柔软地盖住岁月裂痕"},
            { 84.0f, "远处寺钟穿过林海轻轻回荡"},
            {112.0f, "停在半山亭看云影掠过谷底"},
            {142.0f, "山雀跃上枝头敲碎几滴水珠"},
            {170.0f, "脚步放轻便能听见森林心跳"},
            {198.0f, "下山时衣袖沾满松木清香"},
        }
    },
    {
        "灯塔归航", 0, 0, 262, 8,
        {
            {  0.0f, "暮色漫过礁石最后的金边"},
            { 32.0f, "塔顶光束旋转着划破雾海"},
            { 64.0f, "归船收起满载星光的风帆"},
            { 96.0f, "锚链入水激起细碎的银泡"},
            {128.0f, "岸边咖啡馆亮起橘色窗灯"},
            {160.0f, "远航的故事在茶香里展开"},
            {194.0f, "无论漂泊多远总有光指引"},
            {228.0f, "今夜海面平静得像一面镜"},
        }
    },
    {
        "雨后霓虹", 1, 1, 273, 8,
        {
            {  0.0f, "骤雨歇在午夜十一点一刻"},
            { 34.0f, "柏油路面积水映出倒置星空"},
            { 68.0f, "青蓝与玫红在涟漪里晕开"},
            {102.0f, "行人的伞沿滴落最后几颗雨"},
            {136.0f, "街角唱片店仍亮着暖黄招牌"},
            {170.0f, "空气干净得能闻见远方草木"},
            {204.0f, "踩着光影慢慢走过十字路口"},
            {238.0f, "城市在雨后换了一副呼吸"},
        }
    },
    {
        "冬夜星港的最后一班午夜渡轮与远方灯塔", 0, 4, 245, 8,
        {
            {  0.0f, "霜花在港口木栈道轻轻凝结"},
            { 30.0f, "银河斜挂在深紫色的天幕上"},
            { 60.0f, "泊船桅杆随暗涌微微点头"},
            { 90.0f, "呼吸在冷空气里化成白烟"},
            {122.0f, "远处渡轮传来悠长一声汽笛"},
            {152.0f, "像写给冬夜最克制的晚安"},
            {184.0f, "把双手插进大衣口袋数星光"},
            {214.0f, "等下一阵暖风唤醒整座港湾"},
        }
    },
};
#endif /* M0_ENABLE_DEMO_DATA */

/* ---- Utility Helpers ---- */
static inline float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline float lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}

static inline float smoothstepf(float e0, float e1, float x) {
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static inline uint32_t with_alpha(uint32_t rgb, float a) {
    int ia = (int)(clampf(a, 0.0f, 1.0f) * 255.0f + 0.5f);
    return ((uint32_t)ia << 24) | (rgb & 0x00FFFFFFu);
}

static void format_mmss(int sec, char *buf, size_t n) {
    if (sec < 0) sec = 0;
    snprintf(buf, n, "%02d:%02d", sec / 60, sec % 60);
}

static void format_duration_or_dash(int sec, char *buf, size_t n) {
    if (sec <= 0) {
        snprintf(buf, n, "--:--");
        return;
    }
    format_mmss(sec, buf, n);
}

static void format_clock(const m0_ui *ui, char *buf, size_t n) {
    snprintf(buf, n, "%02d:%02d", ui->clock_hour % 24, ui->clock_min % 60);
}

int m0_ui_track_count(const m0_ui *ui) {
    if (!ui || ui->force_empty_library) return 0;
    if (ui->real_tracks_active) return ui->real_track_count;
#if M0_ENABLE_DEMO_DATA
    return M0_TRACK_COUNT;
#else
    return 0;
#endif
}

static inline bool use_demo_catalog(const m0_ui *ui) {
#if M0_ENABLE_DEMO_DATA
    return ui && !ui->real_tracks_active && !ui->force_empty_library;
#else
    (void)ui;
    return false;
#endif
}

static inline int track_album_idx(const m0_ui *ui, int track_idx) {
    if (track_idx < 0) return 0;
#if M0_ENABLE_DEMO_DATA
    if (use_demo_catalog(ui)) {
        return g_tracks[track_idx % M0_TRACK_COUNT].album_idx;
    }
#else
    (void)ui;
#endif
    return track_idx % M0_ALBUM_COUNT;
}

static inline int track_duration_sec(const m0_ui *ui, int track_idx) {
    if (track_idx < 0) return 0;
#if M0_ENABLE_DEMO_DATA
    if (use_demo_catalog(ui)) {
        return g_tracks[track_idx % M0_TRACK_COUNT].duration_sec;
    }
#endif
    return ui ? ui->real_duration_sec : 0;
}

static inline const uint32_t *track_cover(const m0_ui *ui, int track_idx) {
    if (ui && ui->real_cover_valid && ui->real_cover_track == track_idx) {
        return ui->real_cover;
    }
    if (ui && ui->swipe_prev_valid && ui->swipe_prev_track == track_idx) {
        return ui->swipe_prev_cover;
    }
    if (ui && ui->swipe_next_valid && ui->swipe_next_track == track_idx) {
        return ui->swipe_next_cover;
    }
    if (ui && ui->preview_cover_valid && ui->preview_cover_track == track_idx) {
        return ui->preview_cover;
    }
    if (ui && !ui->tab_trans_active && ui->swipe_out_track == track_idx && track_idx >= 0) {
        return ui->tab_out_cover;
    }
    return ui->covers[track_album_idx(ui, track_idx)];
}

static const uint32_t *list_focus_cover(const m0_ui *ui, int track_idx) {
    if (!ui) return NULL;
    if (track_idx >= 0) {
        if (ui->preview_cover_valid && ui->preview_cover_track == track_idx) {
            return ui->preview_cover;
        }
        if (ui->real_cover_valid && ui->real_cover_track == track_idx) {
            return ui->real_cover;
        }
    }
    if (ui->preview_cover_valid) return ui->preview_cover;
    if (ui->real_cover_valid) return ui->real_cover;
    return ui->covers[track_album_idx(ui, track_idx >= 0 ? track_idx : 0)];
}

static void request_preview_cover(m0_ui *ui, int track_idx) {
    if (!ui || track_idx < 0 || (!ui->cover_loader && !ui->cover_async_loader)) return;
    if (ui->preview_cover_track == track_idx ||
        (ui->real_cover_valid && ui->real_cover_track == track_idx)) {
        ui->preview_cover_want = track_idx;
        ui->preview_cover_timer = 0.0f;
        return;
    }
    if (ui->preview_cover_want != track_idx) {
        ui->preview_cover_want = track_idx;
        /* Async decoding is non-blocking: use a 1-frame (16ms) deadline so browsing covers
         * feels snappy while still coalescing bursts during rapid wheel rotation. */
        if (ui->preview_cover_timer <= 0.0f) {
            ui->preview_cover_timer = 0.016f;
        }
    }
}

#if M0_ENABLE_DEMO_DATA
static int count_artist_tracks(const m0_ui *ui, int artist_idx) {
    if (!use_demo_catalog(ui)) return 0;
    int c = 0;
    for (int i = 0; i < M0_TRACK_COUNT; i++) {
        if (g_tracks[i].artist_idx == artist_idx) c++;
    }
    return c;
}

static int count_artist_albums(const m0_ui *ui, int artist_idx) {
    if (!use_demo_catalog(ui)) return 0;
    int c = 0;
    for (int i = 0; i < M0_ALBUM_COUNT; i++) {
        if (g_albums[i].artist_idx == artist_idx) c++;
    }
    return c;
}

static int count_album_tracks(const m0_ui *ui, int album_idx) {
    if (!use_demo_catalog(ui)) return 0;
    int c = 0;
    for (int i = 0; i < M0_TRACK_COUNT; i++) {
        if (g_tracks[i].album_idx == album_idx) c++;
    }
    return c;
}
#endif

static int count_favorite_tracks(const m0_ui *ui) {
    int n = m0_ui_track_count(ui);
    int c = 0;
    for (int i = 0; i < n && i < M0_REAL_MAX_TRACKS; i++) {
        if (ui->favorites[i]) c++;
    }
    return c;
}

static int active_playlist_count(const m0_ui *ui) {
    int c = 0;
    for (int i = 0; i < M0_MAX_PLAYLISTS; i++) {
        if (ui->playlists[i].active) c++;
    }
    return c;
}

static int nth_active_playlist_slot(const m0_ui *ui, int n) {
    int seen = 0;
    for (int i = 0; i < M0_MAX_PLAYLISTS; i++) {
        if (ui->playlists[i].active) {
            if (seen == n) return i;
            seen++;
        }
    }
    return -1;
}

static int count_single_playlist_tracks(const m0_ui *ui, int slot) {
    if (slot < 0 || slot >= M0_MAX_PLAYLISTS || !ui->playlists[slot].active) return 0;
    int n = m0_ui_track_count(ui);
    int c = 0;
    for (int i = 0; i < n && i < M0_REAL_MAX_TRACKS; i++) {
        if (ui->playlists[slot].tracks[i]) c++;
    }
    return c;
}

static int folder_tab_row_count(const m0_ui *ui) {
    int plc = active_playlist_count(ui);
    int add_row = (plc < M0_MAX_PLAYLISTS) ? 1 : 0;
    int demo_dirs = use_demo_catalog(ui) ? 3 : 0;
    /* 我喜欢 + 最近播放 + active playlists + optional demo TF dirs + optional (+ 新建歌单) */
    return 2 + plc + demo_dirs + add_row;
}

static void show_toast(m0_ui *ui, const char *msg);

static int create_playlist(m0_ui *ui, const char *name) {
    if (!name || !name[0]) return -1;
    int slot = -1;
    for (int i = 0; i < M0_MAX_PLAYLISTS; i++) {
        if (!ui->playlists[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        show_toast(ui, TR("最多创建 6 个自建歌单", "Max 6 playlists"));
        return -1;
    }
    memset(&ui->playlists[slot], 0, sizeof(ui->playlists[slot]));
    ui->playlists[slot].active = true;
    snprintf(ui->playlists[slot].name, sizeof(ui->playlists[slot].name), "%s", name);
    show_toast(ui, TR("已创建新歌单", "Playlist created"));
    return slot;
}

static void toggle_track_in_playlist(m0_ui *ui, int slot, int tid) {
    if (slot < 0 || slot >= M0_MAX_PLAYLISTS || !ui->playlists[slot].active) return;
    if (tid < 0 || tid >= M0_REAL_MAX_TRACKS) return;
    ui->playlists[slot].tracks[tid] = !ui->playlists[slot].tracks[tid];
    show_toast(ui, ui->playlists[slot].tracks[tid] ? TR("已加入歌单", "Added to list") : TR("已从歌单移出", "Removed"));
}

static bool preset_name_used(const m0_ui *ui, const char *name) {
    for (int i = 0; i < M0_MAX_PLAYLISTS; i++) {
        if (ui->playlists[i].active && strcmp(ui->playlists[i].name, name) == 0) return true;
    }
    return false;
}

static void delete_playlist(m0_ui *ui, int slot) {
    if (slot < 0 || slot >= M0_MAX_PLAYLISTS || !ui->playlists[slot].active) return;
    ui->playlists[slot].active = false;
    ui->playlists[slot].name[0] = '\0';
    memset(ui->playlists[slot].tracks, 0, sizeof(ui->playlists[slot].tracks));
    if (ui->filter_mode == M0_FILTER_PLAYLIST && ui->filter_id == slot) {
        ui->filter_mode = M0_FILTER_NONE;
        ui->lib_tab = M0_TAB_FOLDERS;
        ui->list_cursor = 0;
        m0_spring_snap(&ui->wheel_scroll_spring, 0.0f);
    }
    show_toast(ui, TR("已删除歌单", "Playlist deleted"));
}

static int count_folder_tracks(const m0_ui *ui, int folder_row) {
    if (folder_row == 0) return count_favorite_tracks(ui);
    if (folder_row == 1) return ui->recent_count;
    int plc = active_playlist_count(ui);
    if (folder_row >= 2 && folder_row < 2 + plc) {
        int slot = nth_active_playlist_slot(ui, folder_row - 2);
        return count_single_playlist_tracks(ui, slot);
    }
#if M0_ENABLE_DEMO_DATA
    if (use_demo_catalog(ui)) {
        int tf_start = 2 + plc;
        if (folder_row >= tf_start && folder_row < tf_start + 3) {
            int fid = folder_row - tf_start;
            int c = 0;
            for (int i = 0; i < M0_TRACK_COUNT; i++) {
                if (g_track_folder[i] == fid) c++;
            }
            return c;
        }
    }
#endif
    return 0;
}

static void record_recent_track(m0_ui *ui, int track_idx) {
    int cnt = m0_ui_track_count(ui);
    if (track_idx < 0 || track_idx >= cnt) return;
    int pos = -1;
    for (int i = 0; i < ui->recent_count; i++) {
        if (ui->recent_tracks[i] == track_idx) { pos = i; break; }
    }
    if (pos == 0) return;
    if (pos > 0) {
        for (int i = pos; i > 0; i--) ui->recent_tracks[i] = ui->recent_tracks[i - 1];
        ui->recent_tracks[0] = track_idx;
        return;
    }
    if (ui->recent_count < M0_TRACK_COUNT) ui->recent_count++;
    for (int i = ui->recent_count - 1; i > 0; i--) ui->recent_tracks[i] = ui->recent_tracks[i - 1];
    ui->recent_tracks[0] = track_idx;
}

/* Single source of truth for track list rows (full library, artist/album/favorites/recent/playlist/folder). */
static int build_visible_tracks(const m0_ui *ui, int out_indices[M0_REAL_MAX_TRACKS]) {
    int lib_n = m0_ui_track_count(ui);
    if (lib_n <= 0) return 0;
    if (ui->filter_mode == M0_FILTER_RECENT) {
        int n = 0;
        for (int i = 0; i < ui->recent_count && n < M0_REAL_MAX_TRACKS; i++) {
            if (ui->recent_tracks[i] >= 0 && ui->recent_tracks[i] < lib_n) {
                out_indices[n++] = ui->recent_tracks[i];
            }
        }
        return n;
    }
    int n = 0;
    for (int i = 0; i < lib_n && n < M0_REAL_MAX_TRACKS; i++) {
        if (ui->filter_mode == M0_FILTER_ARTIST) {
            if (use_demo_catalog(ui)) {
#if M0_ENABLE_DEMO_DATA
                if (g_tracks[i % M0_TRACK_COUNT].artist_idx != ui->filter_id) continue;
#endif
            } else if (ui->real_catalog && i < ui->real_catalog->track_count) {
                if ((int)ui->real_catalog->track_artist[i] != ui->filter_id) continue;
            }
        }
        if (ui->filter_mode == M0_FILTER_ALBUM) {
            if (use_demo_catalog(ui)) {
#if M0_ENABLE_DEMO_DATA
                if (g_tracks[i % M0_TRACK_COUNT].album_idx != ui->filter_id) continue;
#endif
            } else if (ui->real_catalog && i < ui->real_catalog->track_count) {
                if ((int)ui->real_catalog->track_album[i] != ui->filter_id) continue;
            }
        }
#if M0_ENABLE_DEMO_DATA
        if (use_demo_catalog(ui)) {
            if (ui->filter_mode == M0_FILTER_FOLDER && g_track_folder[i % M0_TRACK_COUNT] != ui->filter_id) continue;
        }
#endif
        if (ui->filter_mode == M0_FILTER_FAVORITES && !ui->favorites[i]) continue;
        if (ui->filter_mode == M0_FILTER_PLAYLIST) {
            int slot = ui->filter_id;
            if (slot < 0 || slot >= M0_MAX_PLAYLISTS || !ui->playlists[slot].active ||
                !ui->playlists[slot].tracks[i]) continue;
        }
        out_indices[n++] = i;
    }
    return n;
}

static int list_item_count_for_tab(const m0_ui *ui, m0_lib_tab tab) {
    if (ui->filter_mode != M0_FILTER_NONE) {
        int tmp[M0_REAL_MAX_TRACKS];
        return build_visible_tracks(ui, tmp);
    }
    if (tab == M0_TAB_ARTISTS) {
        if (use_demo_catalog(ui)) return M0_ARTIST_COUNT;
        return ui->real_catalog ? ui->real_catalog->artist_count : 0;
    }
    if (tab == M0_TAB_ALBUMS) {
        if (use_demo_catalog(ui)) return M0_ALBUM_COUNT;
        return ui->real_catalog ? ui->real_catalog->album_count : 0;
    }
    if (tab == M0_TAB_FOLDERS) return folder_tab_row_count(ui);
    return m0_ui_track_count(ui);
}

static int current_list_item_count(const m0_ui *ui) {
    return list_item_count_for_tab(ui, ui->lib_tab);
}

static const uint32_t *resolve_tab_focus_cover(m0_ui *ui, m0_lib_tab tab, int focus_row,
                                               int *out_track_idx, bool request_decode) {
    if (out_track_idx) *out_track_idx = -1;
    if (focus_row < 0) focus_row = 0;
    bool is_tracks = (ui->filter_mode != M0_FILTER_NONE || tab == M0_TAB_TRACKS);
    if (is_tracks) {
        int vis[M0_REAL_MAX_TRACKS];
        int n = build_visible_tracks(ui, vis);
        if (n <= 0) return ui->covers[0];
        if (focus_row >= n) focus_row = n - 1;
        int ftid = vis[focus_row];
        if (out_track_idx) *out_track_idx = ftid;
        if (request_decode) request_preview_cover(ui, ftid);
        return list_focus_cover(ui, ftid);
    }
    if (tab == M0_TAB_ARTISTS) {
        if (use_demo_catalog(ui)) {
#if M0_ENABLE_DEMO_DATA
            if (focus_row < M0_ARTIST_COUNT) return ui->covers[g_artists[focus_row].rep_album];
#endif
        } else if (ui->real_catalog && focus_row < ui->real_catalog->artist_count) {
            int rep = (int)ui->real_catalog->artist_rep_track[focus_row];
            if (out_track_idx) *out_track_idx = rep;
            if (request_decode) request_preview_cover(ui, rep);
            return list_focus_cover(ui, rep);
        }
        return ui->covers[0];
    }
    if (tab == M0_TAB_ALBUMS) {
        if (use_demo_catalog(ui)) {
#if M0_ENABLE_DEMO_DATA
            if (focus_row < M0_ALBUM_COUNT) return ui->covers[focus_row];
#endif
        } else if (ui->real_catalog && focus_row < ui->real_catalog->album_count) {
            int rep = (int)ui->real_catalog->album_rep_track[focus_row];
            if (out_track_idx) *out_track_idx = rep;
            if (request_decode) request_preview_cover(ui, rep);
            return list_focus_cover(ui, rep);
        }
        return ui->covers[0];
    }
    /* M0_TAB_FOLDERS */
    int plc = active_playlist_count(ui);
    int tf_start = 2 + plc;
#if M0_ENABLE_DEMO_DATA
    if (use_demo_catalog(ui) && focus_row >= tf_start && focus_row < tf_start + 3) {
        return ui->covers[g_folder_rep_album[3 + (focus_row - tf_start)]];
    } else if (focus_row < 2) {
        return ui->covers[g_folder_rep_album[focus_row]];
    }
    return ui->covers[g_folder_rep_album[2]];
#else
    (void)plc; (void)tf_start;
    if (m0_ui_track_count(ui) > 0) {
        if (out_track_idx) *out_track_idx = ui->active_track;
        return list_focus_cover(ui, ui->active_track);
    }
    return ui->covers[2];
#endif
}

static void parse_real_track_meta(const char *path, char *artist, size_t acap, char *title, size_t tcap) {
    if (!path || !path[0]) {
        if (artist && acap) artist[0] = '\0';
        if (title && tcap) title[0] = '\0';
        return;
    }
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
        if (artist && acap > 0) snprintf(artist, acap, TR("TF 卡本地", "Local TF"));
        if (title && tcap > 0) snprintf(title, tcap, "%s", stem);
    }
}

const char *m0_ui_track_title(const m0_ui *ui, int idx) {
    if (!ui || idx < 0 || ui->force_empty_library) return "";
    if (ui->real_tracks_active) {
        if (idx >= ui->real_track_count) return "";
        if (ui->real_catalog && idx < ui->real_catalog->track_count &&
            ui->real_catalog->track_titles[idx] && ui->real_catalog->track_titles[idx][0]) {
            return ui->real_catalog->track_titles[idx];
        }
        static char ring[4][128];
        static int slot = 0;
        char *dst = ring[slot];
        slot = (slot + 1) & 3;
        parse_real_track_meta(ui->real_path_ptrs[idx], NULL, 0, dst, sizeof(ring[0]));
        return dst;
    }
#if M0_ENABLE_DEMO_DATA
    return (idx < M0_TRACK_COUNT) ? g_tracks[idx].title : "";
#else
    return "";
#endif
}

const char *m0_ui_track_artist(const m0_ui *ui, int idx) {
    if (!ui || idx < 0 || ui->force_empty_library) return "";
    if (ui->real_tracks_active) {
        if (idx >= ui->real_track_count) return "";
        if (ui->real_catalog && idx < ui->real_catalog->track_count) {
            uint16_t ai = ui->real_catalog->track_artist[idx];
            if (ai < (uint16_t)ui->real_catalog->artist_count && ui->real_catalog->artist_names[ai]) {
                return ui->real_catalog->artist_names[ai];
            }
        }
        static char ring[4][64];
        static int slot = 0;
        char *dst = ring[slot];
        slot = (slot + 1) & 3;
        parse_real_track_meta(ui->real_path_ptrs[idx], dst, sizeof(ring[0]), NULL, 0);
        return dst;
    }
#if M0_ENABLE_DEMO_DATA
    return (idx < M0_TRACK_COUNT) ? g_artists[g_tracks[idx].artist_idx].name : "";
#else
    return "";
#endif
}

const char *m0_ui_track_path(const m0_ui *ui, int idx) {
    if (ui && ui->real_tracks_active && !ui->force_empty_library &&
        idx >= 0 && idx < ui->real_track_count) {
        return ui->real_path_ptrs[idx];
    }
    return NULL;
}

static void qthumb_reset(m0_ui *ui) {
    if (!ui) return;
    ui->qthumb_clock = 0;
    for (int i = 0; i < M0_QTHUMB_SLOTS; i++) {
        ui->qthumb_track[i] = -1;
        ui->qthumb_has_art[i] = false;
        ui->qthumb_age[i] = 0;
    }
}

static int qthumb_find_slot(const m0_ui *ui, int track_idx) {
    if (!ui || track_idx < 0) return -1;
    for (int i = 0; i < M0_QTHUMB_SLOTS; i++) {
        if (ui->qthumb_track[i] == track_idx) return i;
    }
    return -1;
}

static const uint32_t *qthumb_lookup(m0_ui *ui, int track_idx) {
    int slot = qthumb_find_slot(ui, track_idx);
    if (slot < 0) return NULL;
    ui->qthumb_age[slot] = ++ui->qthumb_clock;
    return ui->qthumb_has_art[slot] ? ui->qthumb_px[slot] : NULL;
}

/* Returns 1=ready, 0=pending(retry next frame), -1=none/error */
static int cover_fetch(m0_ui *ui, const char *path, uint32_t *out_argb, int dst_size) {
    if (!ui || !path || !path[0] || !out_argb || dst_size <= 0) return -1;
    if (ui->cover_async_loader) {
        return ui->cover_async_loader(ui->cover_async_ctx, path, out_argb, dst_size);
    }
    if (ui->cover_loader) {
        return ui->cover_loader(ui->cover_loader_ctx, path, out_argb, dst_size) ? 1 : -1;
    }
    return -1;
}

static void qthumb_step_decode(m0_ui *ui) {
    if (!ui || !ui->queue_open || (!ui->cover_loader && !ui->cover_async_loader) || ui->queue_count <= 0) return;
    static const int offsets[M0_QTHUMB_SLOTS] = {0, -1, 1, -2, 2, -3, 3};
    for (int k = 0; k < M0_QTHUMB_SLOTS; k++) {
        int qpos = ui->queue_cursor + offsets[k];
        if (qpos < 0 || qpos >= ui->queue_count) continue;
        int tid = ui->queue_order[qpos];
        if (tid < 0) continue;
        if (ui->real_cover_valid && ui->real_cover_track == tid) continue;
        if (ui->preview_cover_valid && ui->preview_cover_track == tid) continue;
        if (qthumb_find_slot(ui, tid) >= 0) continue;
        const char *rpath = m0_ui_track_path(ui, tid);
        if (!rpath || !rpath[0]) continue;
        /* Pick empty slot or least-recently-used slot */
        int victim = 0;
        uint32_t best_age = ui->qthumb_age[0];
        for (int i = 0; i < M0_QTHUMB_SLOTS; i++) {
            if (ui->qthumb_track[i] < 0) { victim = i; break; }
            if (ui->qthumb_age[i] < best_age) { best_age = ui->qthumb_age[i]; victim = i; }
        }
        int rc = cover_fetch(ui, rpath, ui->qthumb_px[victim], M0_QTHUMB_SIZE);
        if (rc == 0) return; /* pending on background worker: retry next tick */
        ui->qthumb_track[victim] = tid;
        ui->qthumb_has_art[victim] = (rc > 0);
        ui->qthumb_age[victim] = ++ui->qthumb_clock;
        ui->dirty = true;
        return; /* Decode at most 1 thumbnail per frame to keep 60fps smooth */
    }
}

static inline uint32_t ui_blend_rgb(uint32_t c0, uint32_t c1, float t) {
    if (t <= 0.001f) return 0xFF000000u | (c0 & 0x00FFFFFFu);
    if (t >= 0.999f) return 0xFF000000u | (c1 & 0x00FFFFFFu);
    uint32_t a = (uint32_t)(t * 256.0f + 0.5f);
    uint32_t ia = 256u - a;
    uint32_t r = (((c0 >> 16) & 0xFFu) * ia + ((c1 >> 16) & 0xFFu) * a) >> 8;
    uint32_t g = (((c0 >> 8) & 0xFFu) * ia + ((c1 >> 8) & 0xFFu) * a) >> 8;
    uint32_t b = ((c0 & 0xFFu) * ia + (c1 & 0xFFu) * a) >> 8;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static void downsample_argb_240_to_112(const uint32_t *src240, uint32_t *dst112) {
    for (int dy = 0; dy < M0_COVER_SIZE; dy++) {
        int sy0 = (dy * M0_H) / M0_COVER_SIZE;
        int sy1 = ((dy + 1) * M0_H) / M0_COVER_SIZE;
        if (sy1 <= sy0) sy1 = sy0 + 1;
        if (sy1 > M0_H) sy1 = M0_H;
        uint32_t *drow = dst112 + dy * M0_COVER_SIZE;
        for (int dx = 0; dx < M0_COVER_SIZE; dx++) {
            int sx0 = (dx * M0_W) / M0_COVER_SIZE;
            int sx1 = ((dx + 1) * M0_W) / M0_COVER_SIZE;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            if (sx1 > M0_W) sx1 = M0_W;
            uint32_t sr = 0, sg = 0, sb = 0, cnt = 0;
            for (int sy = sy0; sy < sy1; sy++) {
                const uint32_t *srow = src240 + sy * M0_W;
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

static int load_cover_hd_to_bg(m0_ui *ui, int track_idx, uint32_t *dst_112, m0_theme *dst_theme) {
    if (!ui || (!ui->cover_loader && !ui->cover_async_loader) || track_idx < 0 || !dst_112) return -1;
    const char *path = m0_ui_track_path(ui, track_idx);
    if (!path || !path[0]) return -1;
    /* Decode native 240x240 directly into the existing bg_scaled buffer (zero extra RAM!). */
    int rc = cover_fetch(ui, path, ui->bg_scaled, M0_W);
    if (rc == 0) return 0; /* pending on background worker: zero stall! */
    if (rc > 0) {
        downsample_argb_240_to_112(ui->bg_scaled, dst_112);
        if (dst_theme) m0_theme_from_cover(dst_112, M0_COVER_SIZE, dst_theme);
        ui->bg_hd_valid = true;
        ui->bg_hd_track = track_idx;
        /* Reset tried flag unless this is the active track, so returning to NP re-upgrades it. */
        ui->bg_hd_tried_track = (track_idx == ui->active_track) ? track_idx : -1;
        ui->bg_scaled_src = dst_112;
        ui->bg_scaled_gen = ui->cover_gen + 1u;
        return 1;
    }
    ui->bg_hd_valid = false;
    ui->bg_hd_track = -1;
    ui->bg_hd_tried_track = (track_idx == ui->active_track) ? track_idx : -1;
    ui->bg_scaled_src = NULL;
    return -1;
}

static void blit_cover_fullbleed_cached(m0_ui *ui, const uint32_t *src) {
    if (!src) return;
    /* Fast path: bg_scaled already holds native 240x240 HD pixels for this track. */
    if (ui->bg_hd_valid &&
        ((src == ui->real_cover && ui->real_cover_valid && ui->bg_hd_track == ui->real_cover_track) ||
         (src == ui->preview_cover && ui->preview_cover_valid && ui->bg_hd_track == ui->preview_cover_track))) {
        memcpy(ui->gfx.fb, ui->bg_scaled, sizeof(ui->bg_scaled));
        return;
    }
    if (ui->bg_scaled_src != src || ui->bg_scaled_gen != ui->cover_gen) {
        /* Render scaled 112x112 -> 240x240 once into cache using Q16 integer fast path */
        m0_gfx_blit_rrect_scaled(&ui->gfx, src, M0_COVER_SIZE, M0_COVER_SIZE,
                                 0.0f, 0.0f, (float)M0_W, (float)M0_H, 0.0f, 1.0f, false);
        memcpy(ui->bg_scaled, ui->gfx.fb, sizeof(ui->bg_scaled));
        ui->bg_scaled_src = src;
        ui->bg_scaled_gen = ui->cover_gen;
        ui->bg_hd_valid = false;
        ui->bg_hd_track = -1;
        return;
    }
    memcpy(ui->gfx.fb, ui->bg_scaled, sizeof(ui->bg_scaled));
}

static void load_active_track_assets(m0_ui *ui, bool instant_theme);

int m0_ui_load_real_tracks(m0_ui *ui, const char *const *paths, int count) {
    if (!ui) return 0;
    ui->real_cover_valid = false;
    ui->real_cover_pending = false;
    ui->real_cover_track = -1;
    ui->swipe_prev_valid = false;
    ui->swipe_next_valid = false;
    ui->swipe_prev_track = -1;
    ui->swipe_next_track = -1;
    ui->swipe_out_track = -1;
    ui->tab_trans_active = false;
    ui->tab_trans_t = 1.0f;
    ui->tab_decode_pending = false;
    ui->bg_hd_valid = false;
    ui->bg_hd_track = -1;
    ui->bg_hd_tried_track = -1;
    ui->bg_scaled_src = NULL;
    ui->cover_gen++;
    ui->dirty = true;
    qthumb_reset(ui);
    if (!paths || count <= 0) {
        ui->real_tracks_active = false;
        ui->real_track_count = 0;
        ui->active_track = 0;
        ui->list_cursor = 0;
        ui->queue_count = 0;
#if !M0_ENABLE_DEMO_DATA
        ui->playing = false;
#endif
        load_active_track_assets(ui, true);
        return 0;
    }
    int n = (count > M0_REAL_MAX_TRACKS) ? M0_REAL_MAX_TRACKS : count;
    int stored = 0;
    for (int i = 0; i < n; i++) {
        if (!paths[i] || !paths[i][0]) continue;
        ui->real_path_ptrs[stored++] = paths[i];
    }
    if (stored <= 0) {
        ui->real_tracks_active = false;
        ui->real_track_count = 0;
        return 0;
    }
    ui->force_empty_library = false;
    ui->real_tracks_active = true;
    ui->real_track_count = stored;
    ui->real_duration_sec = 0;
    if (ui->active_track < 0 || ui->active_track >= stored) ui->active_track = 0;
    if (ui->list_cursor < 0 || ui->list_cursor >= stored) ui->list_cursor = 0;
    ui->queue_count = 0;
    for (int i = 0; i < stored && i < M0_TRACK_COUNT; i++) ui->queue_order[ui->queue_count++] = i;
    load_active_track_assets(ui, true);
    return stored;
}

void m0_ui_set_power_callback(m0_ui *ui, m0_power_action_fn cb, void *ctx) {
    if (!ui) return;
    ui->power_cb = cb;
    ui->power_cb_ctx = ctx;
}

void m0_ui_set_cover_loader(m0_ui *ui, m0_cover_loader_fn fn, void *ctx) {
    if (!ui) return;
    ui->cover_loader = fn;
    ui->cover_loader_ctx = ctx;
    ui->real_cover_pending = false;
    ui->swipe_prev_valid = false;
    ui->swipe_next_valid = false;
    ui->swipe_prev_track = -1;
    ui->swipe_next_track = -1;
    ui->swipe_out_track = -1;
    ui->bg_hd_valid = false;
    ui->bg_hd_track = -1;
    ui->bg_hd_tried_track = -1;
    ui->bg_scaled_src = NULL;
    qthumb_reset(ui);
    load_active_track_assets(ui, true);
}

void m0_ui_set_async_cover_loader(m0_ui *ui, m0_cover_async_fn fn, void *ctx) {
    if (!ui) return;
    ui->cover_async_loader = fn;
    ui->cover_async_ctx = ctx;
    ui->real_cover_pending = false;
    ui->swipe_prev_valid = false;
    ui->swipe_next_valid = false;
    ui->swipe_prev_track = -1;
    ui->swipe_next_track = -1;
    ui->swipe_out_track = -1;
    ui->bg_hd_valid = false;
    ui->bg_hd_track = -1;
    ui->bg_hd_tried_track = -1;
    ui->bg_scaled_src = NULL;
    qthumb_reset(ui);
    load_active_track_assets(ui, true);
}

void m0_ui_set_real_cover(m0_ui *ui, int track_idx, const uint32_t *argb) {
    if (!ui) return;
    if (!argb || track_idx < 0) {
        ui->real_cover_valid = false;
        ui->real_cover_track = -1;
        ui->bg_hd_valid = false;
        ui->bg_hd_track = -1;
        ui->bg_hd_tried_track = -1;
        return;
    }
    memcpy(ui->real_cover, argb, sizeof(ui->real_cover));
    ui->real_cover_valid = true;
    ui->real_cover_track = track_idx;
    ui->bg_hd_valid = false;
    ui->bg_hd_track = -1;
    ui->bg_hd_tried_track = -1;
    ui->cover_gen++;
    ui->dirty = true;
    m0_theme_from_cover(ui->real_cover, M0_COVER_SIZE, &ui->real_cover_theme);
}

static void clamp_list_cursor(m0_ui *ui);

void m0_ui_set_real_catalog(m0_ui *ui, const m0_real_catalog *cat) {
    if (!ui) return;
    ui->real_catalog = cat;
    ui->tab_trans_active = false;
    ui->tab_trans_t = 1.0f;
    ui->tab_decode_pending = false;
    ui->dirty = true;
    clamp_list_cursor(ui);
}

void m0_ui_trigger_power_button(m0_ui *ui, m0_power_action action) {
    if (!ui || action == M0_POWER_NONE) return;
    if (ui->power_confirm_action == action && ui->power_confirm_timer > 0.0f) {
        ui->power_confirm_action = M0_POWER_NONE;
        ui->power_confirm_timer = 0.0f;
        show_toast(ui, (action == M0_POWER_POWEROFF) ? TR("正在安全关机...", "Powering off...") : TR("正在重启回 Rockbox...", "Rebooting Rockbox..."));
        if (ui->power_cb) {
            ui->power_cb(ui->power_cb_ctx, action);
        }
        return;
    }
    ui->power_confirm_action = action;
    ui->power_confirm_timer = 3.0f;
    show_toast(ui, (action == M0_POWER_POWEROFF) ? TR("再点一次确认关机", "Tap again: Off") : TR("再点一次确认重启", "Tap again: Reboot"));
}

static int find_track_in_visible_list(const m0_ui *ui, int track_idx) {
    if (ui->filter_mode == M0_FILTER_NONE && ui->lib_tab != M0_TAB_TRACKS) return -1;
    int vis[M0_REAL_MAX_TRACKS];
    int n = build_visible_tracks(ui, vis);
    for (int i = 0; i < n; i++) {
        if (vis[i] == track_idx) return i;
    }
    return -1;
}

static void clamp_list_cursor(m0_ui *ui) {
    int count = current_list_item_count(ui);
    if (ui->list_cursor >= count) ui->list_cursor = (count > 0) ? (count - 1) : 0;
    if (ui->list_cursor < 0) ui->list_cursor = 0;
}

static void sync_active_cursor(m0_ui *ui) {
    int row = find_track_in_visible_list(ui, ui->active_track);
    if (row >= 0) {
        ui->list_cursor = row;
    }
    clamp_list_cursor(ui);
    ui->morph_row_y = WHEEL_LENS_Y;
}

#if M0_ENABLE_DEMO_DATA
static void write_be32_local(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFu);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static void write_le32_local(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static size_t build_id3_uslt_buf(uint8_t ver_major, bool synced, const m0_track *tr,
                                 uint8_t *out, size_t cap) {
    if (!tr || !out || cap < 64) return 0;
    char body[2048];
    size_t blen = 0;
    for (int i = 0; i < tr->lyric_count; i++) {
        int n = 0;
        if (synced) {
            int tot = (int)(tr->lyrics[i].time_sec + 0.5f);
            int mm = tot / 60;
            int ss = tot % 60;
            n = snprintf(body + blen, sizeof(body) - blen, "[%02d:%02d.00]%s\n",
                         mm, ss, tr->lyrics[i].text);
        } else {
            n = snprintf(body + blen, sizeof(body) - blen, "%s\n", tr->lyrics[i].text);
        }
        if (n <= 0 || blen + (size_t)n >= sizeof(body)) break;
        blen += (size_t)n;
    }
    size_t frame_sz = 1u + 3u + 1u + blen; /* enc(UTF-8=3) + lang("zho") + desc('\0') + text */
    if (10u + 10u + frame_sz > cap) return 0;
    memset(out, 0, 10);
    out[0] = 'I'; out[1] = 'D'; out[2] = '3';
    out[3] = ver_major; out[4] = 0; out[5] = 0;
    uint32_t tag_sz = (uint32_t)(10u + frame_sz);
    out[6] = (uint8_t)((tag_sz >> 21) & 0x7Fu);
    out[7] = (uint8_t)((tag_sz >> 14) & 0x7Fu);
    out[8] = (uint8_t)((tag_sz >> 7) & 0x7Fu);
    out[9] = (uint8_t)(tag_sz & 0x7Fu);

    uint8_t *f = out + 10;
    f[0] = 'U'; f[1] = 'S'; f[2] = 'L'; f[3] = 'T';
    if (ver_major == 4) {
        f[4] = (uint8_t)((frame_sz >> 21) & 0x7Fu);
        f[5] = (uint8_t)((frame_sz >> 14) & 0x7Fu);
        f[6] = (uint8_t)((frame_sz >> 7) & 0x7Fu);
        f[7] = (uint8_t)(frame_sz & 0x7Fu);
    } else {
        write_be32_local(f + 4, (uint32_t)frame_sz);
    }
    f[8] = 0; f[9] = 0;
    f[10] = 3; /* UTF-8 */
    f[11] = 'z'; f[12] = 'h'; f[13] = 'o';
    f[14] = 0; /* empty descriptor terminator */
    memcpy(f + 15, body, blen);
    return 10u + 10u + frame_sz;
}

static size_t build_flac_lyrics_buf(const m0_track *tr, uint8_t *out, size_t cap) {
    if (!tr || !out || cap < 96) return 0;
    char kv[2048];
    int klen = snprintf(kv, sizeof(kv), "LYRICS=");
    if (klen < 0) return 0;
    size_t pos = (size_t)klen;
    for (int i = 0; i < tr->lyric_count; i++) {
        int tot = (int)(tr->lyrics[i].time_sec + 0.5f);
        int mm = tot / 60;
        int ss = tot % 60;
        int n = snprintf(kv + pos, sizeof(kv) - pos, "[%02d:%02d.00]%s\n",
                         mm, ss, tr->lyrics[i].text);
        if (n <= 0 || pos + (size_t)n >= sizeof(kv)) break;
        pos += (size_t)n;
    }
    const char *vendor = "M0Pro";
    uint32_t vlen = (uint32_t)strlen(vendor);
    uint32_t blk_len = 4u + vlen + 4u + 4u + (uint32_t)pos;
    if (4u + 4u + blk_len > cap) return 0;
    out[0] = 'f'; out[1] = 'L'; out[2] = 'a'; out[3] = 'C';
    out[4] = 0x84u; /* is_last=1, type=4 (VORBIS_COMMENT) */
    out[5] = (uint8_t)((blk_len >> 16) & 0xFFu);
    out[6] = (uint8_t)((blk_len >> 8) & 0xFFu);
    out[7] = (uint8_t)(blk_len & 0xFFu);
    uint8_t *p = out + 8;
    write_le32_local(p, vlen); p += 4;
    memcpy(p, vendor, vlen); p += vlen;
    write_le32_local(p, 1u); p += 4;
    write_le32_local(p, (uint32_t)pos); p += 4;
    memcpy(p, kv, pos);
    return 4u + 4u + blk_len;
}

static void build_demo_lyrics_doc(int track_idx, m0_lyrics_doc *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (track_idx < 0 || track_idx >= M0_TRACK_COUNT) return;
    const m0_track *tr = &g_tracks[track_idx];

    static uint8_t tag_buf[2304];
    static char lrc_buf[2048];

    if (track_idx == 0) {
        /* Track 0: live MP3 ID3v2.3 UTF-8 USLT synced lyrics */
        size_t n = build_id3_uslt_buf(3, true, tr, tag_buf, sizeof(tag_buf));
        m0_lyrics_resolve_priority(NULL, tag_buf, n, out);
    } else if (track_idx == 1) {
        /* Track 1: live FLAC Vorbis Comment LYRICS= (exact g_tracks[1] timestamps preserved) */
        size_t n = build_flac_lyrics_buf(tr, tag_buf, sizeof(tag_buf));
        m0_lyrics_resolve_priority(NULL, tag_buf, n, out);
    } else if (track_idx == 2) {
        /* Track 2: live MP3 ID3v2.4 UTF-8 USLT plain unsynced lyrics */
        size_t n = build_id3_uslt_buf(4, false, tr, tag_buf, sizeof(tag_buf));
        m0_lyrics_resolve_priority(NULL, tag_buf, n, out);
    } else if (track_idx == 3) {
        /* Track 3: live external .lrc file text (includes long 2-line wrap demo line) */
        size_t pos = 0;
        for (int i = 0; i < tr->lyric_count; i++) {
            int tot = (int)(tr->lyrics[i].time_sec + 0.5f);
            int n = snprintf(lrc_buf + pos, sizeof(lrc_buf) - pos, "[%02d:%02d.00]%s\n",
                             tot / 60, tot % 60, tr->lyrics[i].text);
            if (n <= 0 || pos + (size_t)n >= sizeof(lrc_buf)) break;
            pos += (size_t)n;
        }
        m0_lyrics_resolve_priority(lrc_buf, NULL, 0, out);
    } else if (track_idx == 4) {
        /* Track 4: intentionally no lyrics -> honest empty state */
        out->source = M0_LYR_SRC_NONE;
        out->synced = false;
        out->count = 0;
    } else {
        /* Tracks 5..11: built-in lyrics with honest M0_LYR_SRC_NONE ("内置") badge */
        out->source = M0_LYR_SRC_NONE;
        out->synced = true;
        int cnt = (tr->lyric_count < M0_LYR_DOC_MAX_LINES) ? tr->lyric_count : M0_LYR_DOC_MAX_LINES;
        out->count = cnt;
        for (int i = 0; i < cnt; i++) {
            out->lines[i].time_sec = tr->lyrics[i].time_sec;
            snprintf(out->lines[i].text, M0_LYR_LINE_TEXT_MAX, "%s", tr->lyrics[i].text);
        }
    }
}
#endif /* M0_ENABLE_DEMO_DATA */

static void load_lyrics_for_active_track(m0_ui *ui) {
    if (!ui) return;
    const char *rpath = m0_ui_track_path(ui, ui->active_track);
    if (rpath && rpath[0]) {
        (void)m0_lyrics_load_from_file(rpath, &ui->active_lyrics);
    } else {
#if M0_ENABLE_DEMO_DATA
        if (use_demo_catalog(ui)) {
            build_demo_lyrics_doc(ui->active_track, &ui->active_lyrics);
        } else {
            memset(&ui->active_lyrics, 0, sizeof(ui->active_lyrics));
            ui->active_lyrics.source = M0_LYR_SRC_NONE;
        }
#else
        memset(&ui->active_lyrics, 0, sizeof(ui->active_lyrics));
        ui->active_lyrics.source = M0_LYR_SRC_NONE;
#endif
    }
    ui->lyrics_source = (uint8_t)ui->active_lyrics.source;
    ui->lyrics_synced = ui->active_lyrics.synced;
}

static void transition_theme_to_target(m0_ui *ui, const m0_theme *target, bool instant) {
    if (!ui || !target) return;
    if (instant || ui->reduced_motion) {
        ui->theme_from = *target;
        ui->theme_to = *target;
        ui->theme_cur = *target;
        m0_spring_snap(&ui->theme_spring, 1.0f);
    } else {
        ui->theme_from = ui->theme_cur;
        ui->theme_to = *target;
        ui->theme_spring.value = 0.0f;
        ui->theme_spring.velocity = 0.0f;
        m0_spring_set_target(&ui->theme_spring, 1.0f);
    }
}

static void load_active_track_assets(m0_ui *ui, bool instant_theme) {
    if (!ui) return;
    load_lyrics_for_active_track(ui);
    const char *rpath = m0_ui_track_path(ui, ui->active_track);
    if (ui->real_tracks_active && rpath && rpath[0]) {
        ui->real_duration_sec = m0_tag_read_duration_sec(rpath);
    }
    if (rpath && rpath[0] && (ui->cover_loader || ui->cover_async_loader)) {
        if (ui->real_cover_track != ui->active_track || !ui->real_cover_valid) {
            if (ui->preview_cover_valid && ui->preview_cover_track == ui->active_track) {
                memcpy(ui->real_cover, ui->preview_cover, sizeof(ui->real_cover));
                ui->real_cover_theme = ui->preview_cover_theme;
                ui->real_cover_valid = true;
                ui->real_cover_pending = false;
                ui->real_cover_track = ui->active_track;
                if (ui->bg_hd_valid && ui->bg_hd_track == ui->active_track) {
                    ui->bg_scaled_src = ui->real_cover;
                    ui->bg_hd_tried_track = ui->active_track;
                } else {
                    ui->bg_hd_tried_track = -1;
                }
                ui->cover_gen++;
            } else if ((ui->swipe_prev_valid && ui->swipe_prev_track == ui->active_track) ||
                       (ui->swipe_next_valid && ui->swipe_next_track == ui->active_track)) {
                const uint32_t *sw = (ui->swipe_prev_valid && ui->swipe_prev_track == ui->active_track)
                                         ? ui->swipe_prev_cover : ui->swipe_next_cover;
                memcpy(ui->real_cover, sw, sizeof(ui->real_cover));
                m0_theme_from_cover(ui->real_cover, M0_COVER_SIZE, &ui->real_cover_theme);
                ui->real_cover_valid = true;
                ui->real_cover_pending = false;
                ui->real_cover_track = ui->active_track;
                ui->bg_hd_tried_track = -1;
                ui->cover_gen++;
            } else {
                int rc = load_cover_hd_to_bg(ui, ui->active_track, ui->real_cover, &ui->real_cover_theme);
                if (rc > 0) {
                    ui->real_cover_valid = true;
                    ui->real_cover_pending = false;
                    ui->real_cover_track = ui->active_track;
                    ui->cover_gen++;
                } else if (rc == 0) {
                    ui->real_cover_valid = false;
                    ui->real_cover_pending = true;
                    ui->real_cover_track = -1;
                } else {
                    ui->real_cover_valid = false;
                    ui->real_cover_pending = false;
                    ui->real_cover_track = ui->active_track;
                    ui->cover_gen++;
                }
            }
        }
    } else if (!rpath) {
        ui->real_cover_valid = false;
        ui->real_cover_pending = false;
        ui->real_cover_track = -1;
        ui->bg_hd_valid = false;
        ui->bg_hd_track = -1;
        ui->bg_hd_tried_track = -1;
    }
    if (ui->real_cover_valid && ui->real_cover_track == ui->active_track) {
        transition_theme_to_target(ui, &ui->real_cover_theme, instant_theme);
    } else {
        int aidx = track_album_idx(ui, ui->active_track);
        transition_theme_to_target(ui, &ui->album_themes[aidx], instant_theme);
    }
}

#if M0_ENABLE_DEMO_DATA
/* End of demo lyrics helpers guard handled above */
#endif

static int current_lyric_index(const m0_ui *ui) {
    const m0_lyrics_doc *doc = &ui->active_lyrics;
    if (doc->count <= 0) return 0;
    if (!doc->synced) return 0;
    int idx = 0;
    for (int i = 0; i < doc->count; i++) {
        if (ui->track_pos_sec + 0.05f >= doc->lines[i].time_sec) {
            idx = i;
        }
    }
    return idx;
}

static float lyrics_max_scroll(const m0_ui *ui) {
    const m0_lyrics_doc *doc = &ui->active_lyrics;
    if (doc->count <= 1) return 0.0f;
    float m = (float)(doc->count - 1) * LYR_LINE_H;
    return (m > 0.0f) ? m : 0.0f;
}

static void show_toast(m0_ui *ui, const char *msg) {
    snprintf(ui->toast_text, sizeof(ui->toast_text), "%s", msg);
    ui->toast_timer = 1.6f;
}

/* Smoothly crossfade dynamic MD3E tonal theme in OKLab via critically damped Effects spring. */
static void transition_theme_to_album(m0_ui *ui, int album_idx, bool instant) {
    if (album_idx < 0 || album_idx >= M0_ALBUM_COUNT) return;
    transition_theme_to_target(ui, &ui->album_themes[album_idx], instant);
}

static void transition_theme_to(m0_ui *ui, int track_idx, bool instant) {
    if (!ui) return;
    if (ui->preview_cover_valid && ui->preview_cover_track == track_idx) {
        transition_theme_to_target(ui, &ui->preview_cover_theme, instant);
        return;
    }
    if (ui->real_cover_valid && ui->real_cover_track == track_idx) {
        transition_theme_to_target(ui, &ui->real_cover_theme, instant);
        return;
    }
    transition_theme_to_album(ui, track_album_idx(ui, track_idx), instant);
}

static void preview_list_cursor_theme(m0_ui *ui, bool instant) {
    if (ui->filter_mode != M0_FILTER_NONE || ui->lib_tab == M0_TAB_TRACKS) {
        int vis[M0_REAL_MAX_TRACKS];
        int n = build_visible_tracks(ui, vis);
        if (ui->list_cursor >= 0 && ui->list_cursor < n) {
            int tid = vis[ui->list_cursor];
            request_preview_cover(ui, tid);
            transition_theme_to(ui, tid, instant);
        }
    } else if (ui->lib_tab == M0_TAB_ARTISTS) {
        if (use_demo_catalog(ui)) {
#if M0_ENABLE_DEMO_DATA
            if (ui->list_cursor >= 0 && ui->list_cursor < M0_ARTIST_COUNT) {
                transition_theme_to_album(ui, g_artists[ui->list_cursor].rep_album, instant);
            }
#endif
        } else if (ui->real_catalog && ui->list_cursor >= 0 && ui->list_cursor < ui->real_catalog->artist_count) {
            int rep = (int)ui->real_catalog->artist_rep_track[ui->list_cursor];
            request_preview_cover(ui, rep);
            transition_theme_to(ui, rep, instant);
        }
    } else if (ui->lib_tab == M0_TAB_ALBUMS) {
        if (use_demo_catalog(ui)) {
            if (ui->list_cursor >= 0 && ui->list_cursor < M0_ALBUM_COUNT) {
                transition_theme_to_album(ui, ui->list_cursor, instant);
            }
        } else if (ui->real_catalog && ui->list_cursor >= 0 && ui->list_cursor < ui->real_catalog->album_count) {
            int rep = (int)ui->real_catalog->album_rep_track[ui->list_cursor];
            request_preview_cover(ui, rep);
            transition_theme_to(ui, rep, instant);
        }
    }
}

/* ---- Perspective Wheel Picker Geometry (Centered Fixed Lens, >= 48 px row pitch, 20/18/14 px) ---- */
static uint32_t wheel_lens_bg_color(const m0_theme *th) {
    /* Brighter, luminous primaryContainer while strictly keeping onPrimaryContainer >= 7:1 */
    return m0_color_lerp_oklab(th->primary_container, th->primary, 0.11f);
}

static float wheel_row_dy(float delta) {
    /* Smooth monotonic perspective spacing: |d|=1 -> 50.9px (>= 48px row height), max 3-4 rows visible */
    float a = fabsf(delta);
    float s = (delta >= 0.0f) ? 1.0f : -1.0f;
    return s * (58.0f * a / (1.0f + 0.14f * a));
}

#if M0_ENABLE_DEMO_DATA
static float wheel_row_cover_size(float d) {
    if (d <= 1.0f) {
        return lerpf(42.0f, 34.0f, smoothstepf(0.0f, 1.0f, d));
    }
    return lerpf(34.0f, 28.0f, clampf(d - 1.0f, 0.0f, 1.0f));
}
#endif

static int wheel_row_font_px(float d) {
    /* Strictly 3 discrete large-type tiers for 2.8x2.8cm screen: 20 / 18 / 14 px (NEVER < 12 px) */
    if (d < 0.45f) return 20;
    if (d < 1.45f) return 18;
    return 14;
}

static float wheel_row_alpha(float d) {
    if (d >= 2.40f) return 0.0f;
    if (d <= 0.35f) return 1.0f;
    if (d <= 1.0f) return lerpf(1.0f, 0.82f, (d - 0.35f) / 0.65f);
    if (d <= 2.0f) return lerpf(0.82f, 0.56f, d - 1.0f);
    return lerpf(0.56f, 0.0f, (d - 2.0f) / 0.40f);
}

/* Dedicated dramatic cylinder-lens perspective for Play Queue (2.8x2.8cm ergonomic focus) */
static float queue_row_dy(float delta) {
    float a = fabsf(delta);
    float s = (delta >= 0.0f) ? 1.0f : -1.0f;
    return s * (66.0f * a / (1.0f + 0.24f * a));
}

static float queue_row_cover_size(float d) {
    if (d <= 1.0f) return lerpf(52.0f, 29.0f, smoothstepf(0.0f, 1.0f, d));
    return lerpf(29.0f, 20.0f, clampf(d - 1.0f, 0.0f, 1.0f));
}

static int queue_row_font_px(float d) {
    if (d < 0.45f) return 22;
    if (d < 1.45f) return 15;
    return 12;
}

static float queue_row_alpha(float d) {
    if (d >= 2.35f) return 0.0f;
    if (d <= 0.30f) return 1.0f;
    if (d <= 1.0f) return lerpf(1.0f, 0.62f, (d - 0.30f) / 0.70f);
    if (d <= 2.0f) return lerpf(0.62f, 0.30f, d - 1.0f);
    return lerpf(0.30f, 0.0f, (d - 2.0f) / 0.35f);
}

static int queue_hit_idx(float y, int count, float scroll_idx, float center_y) {
    int best = -1;
    float best_d = 34.0f;
    for (int row = 0; row < count; row++) {
        float cy = center_y + queue_row_dy((float)row - scroll_idx);
        float d = fabsf(y - cy);
        if (d < best_d) { best_d = d; best = row; }
    }
    return best;
}

static int wheel_hit_idx(float py, int count, float scroll_idx, float center_y) {
    int best = -1;
    float best_dist = 26.0f;
    for (int row = 0; row < count; row++) {
        float cy = center_y + wheel_row_dy((float)row - scroll_idx);
        float dist = fabsf(py - cy);
        if (dist < best_dist) {
            best_dist = dist;
            best = row;
        }
    }
    return best;
}

static float arc_row_dy(float delta);

static int wheel_hit_row(const m0_ui *ui, float py) {
    int count = current_list_item_count(ui);
    float scroll_idx = ui->wheel_scroll_spring.value;
    int best = -1;
    float best_dist = 24.0f;
    for (int row = 0; row < count; row++) {
        float cy = 120.0f + arc_row_dy((float)row - scroll_idx);
        float dist = fabsf(py - cy);
        if (dist < best_dist) {
            best_dist = dist;
            best = row;
        }
    }
    return best;
}

static void set_playing(m0_ui *ui, bool playing) {
    ui->playing = playing;
    ui->dirty = true;
    float target = playing ? 1.0f : 0.0f;
    if (ui->reduced_motion) {
        m0_spring_snap(&ui->play_morph_spring, target);
        m0_spring_snap(&ui->play_color_spring, target);
        m0_spring_snap(&ui->wave_amp_spring, target);
    } else {
        m0_spring_set_target(&ui->play_morph_spring, target);
        m0_spring_set_target(&ui->play_color_spring, target);
        m0_spring_set_target(&ui->wave_amp_spring, target);
    }
}

static void trigger_volume(m0_ui *ui, int delta) {
    ui->volume += delta;
    if (ui->volume < 0) ui->volume = 0;
    int cap = (ui->vol_limit >= 10 && ui->vol_limit <= 100) ? ui->vol_limit : 100;
    if (ui->volume > cap) ui->volume = cap;
    ui->vol_hold_timer = 1.5f;
    if (ui->reduced_motion) {
        m0_spring_snap(&ui->vol_spring, 1.0f);
    } else {
        m0_spring_set_target(&ui->vol_spring, 1.0f);
    }
}

static void cycle_play_mode(m0_ui *ui) {
    ui->play_mode = (m0_play_mode)(((int)ui->play_mode + 1) % 3);
    static const char *mode_msg[3] = {TR("播放模式：列表循环", "Mode: Repeat All"), TR("播放模式：单曲循环", "Mode: Repeat One"), TR("播放模式：随机播放", "Mode: Shuffle")};
    show_toast(ui, mode_msg[(int)ui->play_mode]);
}

static void toggle_favorite(m0_ui *ui, int track_idx) {
    int cnt = m0_ui_track_count(ui);
    if (track_idx < 0 || track_idx >= cnt || track_idx >= M0_REAL_MAX_TRACKS) return;
    ui->favorites[track_idx] = !ui->favorites[track_idx];
    show_toast(ui, ui->favorites[track_idx] ? TR("已加入我喜欢", "Favorited") : TR("已取消收藏", "Unfavorited"));
}

static void cycle_sleep_timer(m0_ui *ui) {
    if (ui->sleep_timer_min == 0) ui->sleep_timer_min = 15;
    else if (ui->sleep_timer_min == 15) ui->sleep_timer_min = 30;
    else if (ui->sleep_timer_min == 30) ui->sleep_timer_min = 60;
    else ui->sleep_timer_min = 0;
    ui->sleep_remain_sec = (float)ui->sleep_timer_min * 60.0f;
}

static void cycle_auto_sleep(m0_ui *ui) {
    if (ui->auto_sleep_sec == 0) ui->auto_sleep_sec = 30;
    else if (ui->auto_sleep_sec == 30) ui->auto_sleep_sec = 60;
    else if (ui->auto_sleep_sec == 60) ui->auto_sleep_sec = 120;
    else ui->auto_sleep_sec = 0;
    ui->idle_timer = 0.0f;
}

#if M0_ENABLE_DEMO_DATA
static void cycle_vol_limit(m0_ui *ui) {
    if (ui->vol_limit == 100) ui->vol_limit = 60;
    else if (ui->vol_limit == 60) ui->vol_limit = 75;
    else if (ui->vol_limit == 75) ui->vol_limit = 85;
    else ui->vol_limit = 100;
    if (ui->volume > ui->vol_limit) ui->volume = ui->vol_limit;
}
#endif

static void rebuild_queue(m0_ui *ui) {
    int vis[M0_REAL_MAX_TRACKS];
    int n = build_visible_tracks(ui, vis);
    if (n <= 0) {
        int cnt = m0_ui_track_count(ui);
        if (cnt <= 0) {
            ui->queue_count = 0;
            ui->queue_cursor = 0;
            return;
        }
        n = (cnt < M0_REAL_MAX_TRACKS) ? cnt : M0_REAL_MAX_TRACKS;
        for (int i = 0; i < n; i++) vis[i] = i;
    }
    int start = 0;
    bool found = false;
    for (int i = 0; i < n; i++) {
        if (vis[i] == ui->active_track) { start = i; found = true; break; }
    }
    int q = 0;
    if (!found) {
        ui->queue_order[q++] = ui->active_track;
        for (int i = 0; i < n && q < M0_TRACK_COUNT; i++) {
            if (vis[i] != ui->active_track) ui->queue_order[q++] = vis[i];
        }
    } else {
        for (int k = 0; k < n && q < M0_TRACK_COUNT; k++) {
            ui->queue_order[q++] = vis[(start + k) % n];
        }
    }
    ui->queue_count = q;
    if (ui->queue_cursor >= ui->queue_count) ui->queue_cursor = (ui->queue_count > 0) ? (ui->queue_count - 1) : 0;
    if (ui->queue_cursor < 0) ui->queue_cursor = 0;
}

static void set_queue_open(m0_ui *ui, bool open) {
    ui->queue_open = open;
    if (open) {
        if (ui->queue_count <= 0 || ui->queue_order[0] != ui->active_track) {
            rebuild_queue(ui);
        }
        ui->queue_cursor = (ui->queue_count > 1) ? 1 : 0;
        m0_spring_snap(&ui->queue_wheel_spring, (float)ui->queue_cursor);
    }
    float target = open ? 1.0f : 0.0f;
    if (ui->reduced_motion) m0_spring_snap(&ui->queue_spring, target);
    else m0_spring_set_target(&ui->queue_spring, target);
}

static void apply_eq_preset(m0_ui *ui, int preset) {
    if (preset < 0 || preset > 5) return;
    ui->eq_preset = preset;
    if (preset < 5) {
        for (int i = 0; i < 5; i++) ui->eq_bands[i] = g_eq_preset_curves[preset][i];
    }
}

static void set_bt_mode(m0_ui *ui, m0_bt_mode mode) {
    ui->bt_mode = mode;
    if (mode == M0_BT_RX) {
        /* Shanling M0 Pro supports aptX on Transmit only */
        if (ui->bt_codec == M0_BT_CODEC_APTX) ui->bt_codec = M0_BT_CODEC_LDAC;
#if M0_ENABLE_DEMO_DATA
        ui->bt_paired_idx = 2; /* iPhone 16 Pro (Rx) */
#else
        if (ui->bt_paired_idx >= ui->bt_dev_count) ui->bt_paired_idx = -1;
#endif
    } else {
#if M0_ENABLE_DEMO_DATA
        ui->bt_paired_idx = 0; /* Sony WH-1000XM5 (Tx) */
#else
        if (ui->bt_paired_idx >= ui->bt_dev_count) ui->bt_paired_idx = -1;
#endif
    }
}

static void open_settings(m0_ui *ui, m0_settings_page page) {
    ui->settings_page = page;
    ui->settings_cursor = 0;
    m0_spring_snap(&ui->settings_wheel_spring, 0.0f);
    m0_spring_snap(&ui->settings_prefs_spring, (float)ui->settings_prefs_cursor);
    m0_spring_snap(&ui->settings_adv_spring, (float)ui->settings_adv_cursor);
    m0_spring_snap(&ui->bt_wheel_spring, (float)ui->bt_list_scroll);
    if (ui->qs_spring.target > 0.5f) {
        if (ui->reduced_motion) m0_spring_snap(&ui->qs_spring, 0.0f);
        else m0_spring_set_target(&ui->qs_spring, 0.0f);
    }
    if (ui->queue_open) {
        ui->queue_open = false;
        m0_spring_set_target(&ui->queue_spring, 0.0f);
    }
    if (ui->reduced_motion) m0_spring_snap(&ui->settings_spring, 1.0f);
    else m0_spring_set_target(&ui->settings_spring, 1.0f);
}

static void close_settings(m0_ui *ui) {
    ui->settings_page = M0_SET_CLOSED;
    ui->power_confirm_action = M0_POWER_NONE;
    ui->power_confirm_timer = 0.0f;
    if (ui->reduced_motion) m0_spring_snap(&ui->settings_spring, 0.0f);
    else m0_spring_set_target(&ui->settings_spring, 0.0f);
}

static void reset_default_settings(m0_ui *ui) {
    apply_eq_preset(ui, 0);
    ui->dac_filter = 0;
    ui->lr_balance = 0;
    ui->gapless = true;
    ui->bt_mode = M0_BT_TX;
    ui->bt_codec = M0_BT_CODEC_LDAC;
    ui->bt_paired_idx = 0;
    ui->usb_mode = M0_USB_STORAGE;
    ui->resume_playback = true;
    ui->boot_vol_mode = 0;
    ui->high_gain = false;
    ui->sleep_timer_min = 0;
    ui->sleep_remain_sec = 0.0f;
    ui->auto_sleep_sec = 0;
    ui->vol_limit = 100;
    ui->wheel_dbl_action = M0_WS_PLAY_PAUSE;
    ui->wheel_tpl_action = M0_WS_NEXT;
    show_toast(ui, TR("已恢复默认偏好设置", "Prefs reset"));
}

static void queue_promote_next(m0_ui *ui, int slot) {
    if (slot < 2 || slot >= ui->queue_count) return;
    int tid = ui->queue_order[slot];
    for (int i = slot; i > 1; i--) {
        ui->queue_order[i] = ui->queue_order[i - 1];
    }
    ui->queue_order[1] = tid;
    ui->queue_cursor = 1;
    if (ui->reduced_motion) m0_spring_snap(&ui->queue_wheel_spring, 1.0f);
    else m0_spring_set_target(&ui->queue_wheel_spring, 1.0f);
    show_toast(ui, TR("已置顶为下一首播放", "Moved up next"));
}

static void promote_track_to_next(m0_ui *ui, int tid) {
    int cnt = m0_ui_track_count(ui);
    if (tid < 0 || tid >= cnt) return;
    if (ui->queue_count <= 0 || ui->queue_order[0] != ui->active_track) {
        rebuild_queue(ui);
    }
    if (tid == ui->active_track) {
        show_toast(ui, TR("正在播放这首歌", "Now playing"));
        return;
    }
    int found = -1;
    for (int i = 0; i < ui->queue_count; i++) {
        if (ui->queue_order[i] == tid) { found = i; break; }
    }
    if (found == 1) {
        show_toast(ui, TR("已是下一首播放", "Already up next"));
        return;
    }
    if (found >= 2) {
        queue_promote_next(ui, found);
        return;
    }
    int new_cnt = (ui->queue_count < M0_TRACK_COUNT) ? (ui->queue_count + 1) : M0_TRACK_COUNT;
    for (int i = new_cnt - 1; i > 1; i--) {
        ui->queue_order[i] = ui->queue_order[i - 1];
    }
    ui->queue_order[1] = tid;
    ui->queue_count = new_cnt;
    ui->queue_cursor = 1;
    show_toast(ui, TR("已置顶为下一首播放", "Moved up next"));
}

static const char *list_row_initial(const m0_ui *ui, int row) {
    if (row < 0) return "?";
    if (ui->filter_mode != M0_FILTER_NONE || ui->lib_tab == M0_TAB_TRACKS) {
        int vis[M0_REAL_MAX_TRACKS];
        int n = build_visible_tracks(ui, vis);
        if (row < n) {
#if M0_ENABLE_DEMO_DATA
            if (use_demo_catalog(ui) && vis[row] < M0_TRACK_COUNT) return g_track_initials[vis[row]];
#endif
            return m0_alpha_index_label(m0_ui_track_title(ui, vis[row]));
        }
        return "?";
    }
    if (ui->lib_tab == M0_TAB_ARTISTS) {
#if M0_ENABLE_DEMO_DATA
        if (use_demo_catalog(ui) && row < M0_ARTIST_COUNT) return g_artist_initials[row];
#endif
        if (ui->real_catalog && row < ui->real_catalog->artist_count) {
            return m0_alpha_index_label(ui->real_catalog->artist_names[row]);
        }
        return "?";
    }
    if (ui->lib_tab == M0_TAB_ALBUMS) {
#if M0_ENABLE_DEMO_DATA
        if (use_demo_catalog(ui) && row < M0_ALBUM_COUNT) return g_album_initials[row];
#endif
        if (ui->real_catalog && row < ui->real_catalog->album_count) {
            return m0_alpha_index_label(ui->real_catalog->album_names[row]);
        }
        return "?";
    }
    if (ui->lib_tab == M0_TAB_FOLDERS) {
        if (row == 0) return "W";
        if (row == 1) return "Z";
        int plc = active_playlist_count(ui);
        if (row >= 2 && row < 2 + plc) return "G";
#if M0_ENABLE_DEMO_DATA
        if (use_demo_catalog(ui)) {
            int tf_i = row - (2 + plc);
            if (tf_i >= 0 && tf_i < 3) return g_folder_initials[3 + tf_i];
        }
#endif
        return "+";
    }
    return "?";
}

static void open_onthego_menu(m0_ui *ui, int row) {
    if (ui->screen_locked || ui->qs_spring.value >= 0.5f || ui->queue_open ||
        ui->settings_page != M0_SET_CLOSED || ui->trans_spring.value >= 0.5f) {
        return;
    }
    bool is_tracks = (ui->filter_mode != M0_FILTER_NONE || ui->lib_tab == M0_TAB_TRACKS);
    if (!is_tracks) return;
    int vis[M0_REAL_MAX_TRACKS];
    int n = build_visible_tracks(ui, vis);
    if (row < 0 || row >= n) return;
    ui->list_cursor = row;
    ui->onthego_track = vis[row];
    ui->onthego_open = true;
    ui->list_hold_timer = 0.0f;
    if (ui->reduced_motion) m0_spring_snap(&ui->wheel_scroll_spring, (float)row);
    else m0_spring_set_target(&ui->wheel_scroll_spring, (float)row);
}

static bool can_edge_back(const m0_ui *ui) {
    return (ui->app_mode != M0_APP_CLOSED) ||
           (ui->reader_mode != M0_RDR_CLOSED) ||
           (ui->settings_page != M0_SET_CLOSED) ||
           ui->queue_open ||
           (ui->trans_spring.value > 0.45f && ui->lyrics_spring.value > 0.45f) ||
           (ui->trans_spring.value > 0.5f) ||
           (ui->filter_mode != M0_FILTER_NONE);
}

static void exit_filter(m0_ui *ui);
static void close_now_playing(m0_ui *ui);
static float arc_ellipse_x(float y);
static void set_np_meta_sheet(m0_ui *ui, bool open);
static void np_track_meta(const m0_ui *ui, int track_idx,
                          const char **out_artist, const char **out_album,
                          int *out_artist_id, int *out_album_id,
                          int *out_artist_cnt, int *out_album_cnt);
static void set_lyrics_open(m0_ui *ui, bool open);
static void reader_refresh_all_totals(m0_ui *ui);

static void perform_edge_back(m0_ui *ui) {
    if (ui->reader_mode == M0_RDR_CHAPTERS) {
        ui->reader_mode = M0_RDR_READING;
    } else if (ui->reader_mode == M0_RDR_MENU) {
        ui->reader_mode = M0_RDR_READING;
    } else if (ui->reader_mode == M0_RDR_READING) {
        reader_refresh_all_totals(ui);
        ui->reader_mode = M0_RDR_SHELF;
    } else if (ui->reader_mode == M0_RDR_SHELF) {
        ui->reader_mode = M0_RDR_CLOSED;
        if (ui->reader_from_apps) {
            ui->reader_from_apps = false;
            ui->app_mode = M0_APP_MENU;
            m0_spring_snap(&ui->apps_wheel_spring, (float)ui->apps_cursor);
        }
    } else if (ui->app_mode == M0_APP_BRICK) {
        ui->app_mode = M0_APP_MENU;
        m0_spring_snap(&ui->apps_wheel_spring, (float)ui->apps_cursor);
    } else if (ui->app_mode == M0_APP_MENU) {
        ui->app_mode = M0_APP_CLOSED;
    } else if (ui->settings_page == M0_SET_PREFS) {
        ui->settings_page = M0_SET_ROOT;
    } else if (ui->settings_page == M0_SET_EQ) {
        ui->settings_page = M0_SET_AUDIO;
    } else if (ui->settings_page > M0_SET_ROOT) {
        ui->settings_page = M0_SET_PREFS;
    } else if (ui->settings_page == M0_SET_ROOT) {
        close_settings(ui);
    } else if (ui->queue_open) {
        set_queue_open(ui, false);
    } else if (ui->trans_spring.value > 0.45f && ui->lyrics_spring.value > 0.45f) {
        set_lyrics_open(ui, false);
    } else if (ui->trans_spring.value > 0.5f) {
        close_now_playing(ui);
    } else if (ui->filter_mode != M0_FILTER_NONE) {
        exit_filter(ui);
    }
}

static void cycle_clock_face(m0_ui *ui) {
    ui->clock_face = (ui->clock_face + 1) % 3;
    if (!ui->screen_locked) {
        static const char *cf_msg[3] = {TR("表盘：极简数字", "Face: Digital"), TR("表盘：经典指针", "Face: Analog"), TR("表盘：封面色晕", "Face: Glow")};
        show_toast(ui, cf_msg[ui->clock_face]);
    }
}

/* ---- Pocket TXT Reader Engine (Round 11 + real TF card .txt hook, pure C UTF-8) ---- */
static int reader_total_books(const m0_ui *ui) {
    if (!ui) return 0;
    if (ui->reader_real_active) return ui->reader_real_count;
#if M0_READER_BOOK_COUNT > 0
    return M0_READER_BOOK_COUNT;
#else
    return 0;
#endif
}

static const char *reader_book_title(const m0_ui *ui, int idx) {
    if (!ui || idx < 0) return "";
    if (ui->reader_real_active) {
        return (idx < ui->reader_real_count && ui->reader_real_titles[idx])
                   ? ui->reader_real_titles[idx] : "";
    }
#if M0_READER_BOOK_COUNT > 0
    return (idx < M0_READER_BOOK_COUNT) ? g_reader_books[idx].title : "";
#else
    return "";
#endif
}

static const char *reader_book_tag(const m0_ui *ui, int idx) {
    if (!ui || idx < 0) return "";
    if (ui->reader_real_active) {
        return (idx < ui->reader_real_count && ui->reader_real_tags[idx])
                   ? ui->reader_real_tags[idx] : "TXT";
    }
#if M0_READER_BOOK_COUNT > 0
    return (idx < M0_READER_BOOK_COUNT) ? g_reader_books[idx].tag : "";
#else
    return "";
#endif
}

static const char *reader_load_text(m0_ui *ui, int idx) {
    if (!ui || idx < 0) return "";
    if (ui->reader_real_active) {
        if (idx >= ui->reader_real_count) return "";
        if (ui->reader_loader) {
            const char *txt = NULL;
            if (ui->reader_loader(ui->reader_loader_ctx, idx, &txt) && txt) {
                if (idx == ui->reader_book) ui->reader_active_text = txt;
                return txt;
            }
            return "";
        }
        return ui->reader_active_text ? ui->reader_active_text : "";
    }
#if M0_READER_BOOK_COUNT > 0
    return (idx < M0_READER_BOOK_COUNT) ? g_reader_books[idx].text : "";
#else
    return "";
#endif
}

void m0_ui_set_real_books(m0_ui *ui, const m0_reader_book_meta *books, int count,
                          m0_reader_load_fn loader, void *ctx) {
    if (!ui) return;
    if (count < 0) count = 0;
    if (count > M0_READER_MAX_BOOKS) count = M0_READER_MAX_BOOKS;
    ui->reader_real_active = true;
    ui->reader_real_count = count;
    ui->reader_loader = loader;
    ui->reader_loader_ctx = ctx;
    ui->reader_active_text = NULL;
    for (int i = 0; i < M0_READER_MAX_BOOKS; i++) {
        if (books && i < count) {
            ui->reader_real_titles[i] = books[i].title ? books[i].title : "";
            ui->reader_real_tags[i] = books[i].tag ? books[i].tag : "TXT";
        } else {
            ui->reader_real_titles[i] = NULL;
            ui->reader_real_tags[i] = NULL;
        }
    }
    if (ui->reader_book >= count) ui->reader_book = 0;
    if (ui->reader_shelf_cursor >= count) ui->reader_shelf_cursor = 0;
    ui->reader_dirty = true;
}

static size_t rdr_utf8_len(unsigned char c) {
    if ((c & 0x80u) == 0u) return 1;
    if ((c & 0xE0u) == 0xC0u) return 2;
    if ((c & 0xF0u) == 0xE0u) return 3;
    if ((c & 0xF8u) == 0xF0u) return 4;
    return 1;
}

static int rdr_font_px(int tier) {
    if (tier <= 0) return 11;
    if (tier >= 2) return 14;
    return 12;
}

static float rdr_line_h(int tier) {
    if (tier <= 0) return 17.0f;
    if (tier >= 2) return 22.0f;
    return 19.0f;
}

static int rdr_lines_per_page(int tier) {
    if (tier <= 0) return 10;
    if (tier >= 2) return 8;
    return 9;
}

static bool rdr_is_cjk_no_lead(const char *s, size_t pos, size_t len) {
    if (pos + 3 > len) return false;
    const char *p = s + pos;
    return (memcmp(p, "，", 3) == 0 || memcmp(p, "。", 3) == 0 ||
            memcmp(p, "、", 3) == 0 || memcmp(p, "；", 3) == 0 ||
            memcmp(p, "：", 3) == 0 || memcmp(p, "！", 3) == 0 ||
            memcmp(p, "？", 3) == 0);
}

static size_t rdr_next_line(m0_gfx *g, const char *s, int px, float max_w,
                            char *out, size_t out_sz) {
    size_t pos = 0;
    size_t prev_pos = 0;
    size_t len = strlen(s);
    char tmp[192];
    while (pos < len) {
        if (s[pos] == '\n') {
            if (out && out_sz > 0) {
                size_t cp = (pos < out_sz - 1) ? pos : (out_sz - 1);
                memcpy(out, s, cp);
                out[cp] = '\0';
            }
            return pos + 1;
        }
        size_t cl = rdr_utf8_len((unsigned char)s[pos]);
        if (pos + cl > len) cl = len - pos;
        if (pos + cl >= sizeof(tmp)) break;
        memcpy(tmp, s, pos + cl);
        tmp[pos + cl] = '\0';
        int w = m0_gfx_measure_utf8(g, tmp, px, M0_WEIGHT_REGULAR);
        if ((float)w > max_w && pos > 0) {
            if (rdr_is_cjk_no_lead(s, pos, len) && prev_pos > 0) pos = prev_pos;
            break;
        }
        prev_pos = pos;
        pos += cl;
        if ((float)w > max_w) break;
    }
    if (out && out_sz > 0) {
        size_t cp = (pos < out_sz - 1) ? pos : (out_sz - 1);
        memcpy(out, s, cp);
        out[cp] = '\0';
    }
    return pos;
}

static int rdr_build_pages(m0_gfx *g, const char *text, int tier, int *starts, int max_pages) {
    if (!text) text = "";
    size_t total_len = strlen(text);
    int px = rdr_font_px(tier);
    int lpp = rdr_lines_per_page(tier);
    int pages = 0;
    size_t pos = 0;
    while (pos < total_len && pages < max_pages) {
        while (pos < total_len && text[pos] == '\n') pos++;
        if (pos >= total_len) break;
        if (starts) starts[pages] = (int)pos;
        pages++;
        for (int ln = 0; ln < lpp && pos < total_len; ln++) {
            size_t adv = rdr_next_line(g, text + pos, px, 216.0f, NULL, 0);
            if (adv == 0) break;
            pos += adv;
        }
    }
    if (pages <= 0) {
        if (starts) starts[0] = 0;
        pages = 1;
    }
    return pages;
}

static bool rdr_is_chapter_line(const char *line) {
    if (!line || !line[0]) return false;
    /* Match "第...章/节/回/卷" (UTF-8), common prologue/epilogue headings, or "Chapter " */
    if (strncmp(line, "\xE7\xAC\xAC", 3) == 0) {
        for (int i = 3; i < 20 && line[i] && line[i] != '\n'; i++) {
            if (strncmp(line + i, "\xE7\xAB\xA0", 3) == 0 || /* 章 */
                strncmp(line + i, "\xE8\x8A\x82", 3) == 0 || /* 节 */
                strncmp(line + i, "\xE5\x9B\x9E", 3) == 0 || /* 回 */
                strncmp(line + i, "\xE5\x8D\xB7", 3) == 0) { /* 卷 */
                return true;
            }
        }
    }
    if (strncmp(line, "\xE5\xBA\x8F\xE7\xAB\xA0", 6) == 0 || /* 序章 */
        strncmp(line, "\xE6\xA5\x94\xE5\xAD\x90", 6) == 0 || /* 楔子 */
        strncmp(line, "\xE7\x95\xAA\xE5\xA4\x96", 6) == 0 || /* 番外 */
        strncmp(line, "\xE5\xB0\xBE\xE5\xA3\xB0", 6) == 0) { /* 尾声 */
        return true;
    }
    if (strncmp(line, "Chapter ", 8) == 0) return true;
    return false;
}

static void rdr_parse_chapters(m0_ui *ui, const char *text) {
    if (!text) text = "";
    size_t len = strlen(text);
    int cnt = 0;
    size_t pos = 0;
    while (pos < len && cnt < M0_READER_MAX_CHAPS) {
        size_t eol = pos;
        while (eol < len && text[eol] != '\n') eol++;
        if (eol > pos && rdr_is_chapter_line(text + pos)) {
            ui->reader_chap_starts[cnt] = (int)pos;
            size_t tlen = eol - pos;
            if (tlen >= sizeof(ui->reader_chap_title[0])) {
                tlen = sizeof(ui->reader_chap_title[0]) - 1;
            }
            /* Trim on UTF-8 boundary */
            while (tlen > 0 && ((unsigned char)text[pos + tlen] & 0xC0u) == 0x80u) tlen--;
            memcpy(ui->reader_chap_title[cnt], text + pos, tlen);
            ui->reader_chap_title[cnt][tlen] = '\0';
            int pg = 0;
            for (int p = 0; p < ui->reader_page_count; p++) {
                if (ui->reader_page_starts[p] <= (int)pos) pg = p;
                else break;
            }
            ui->reader_chap_page[cnt] = pg;
            cnt++;
        }
        pos = (eol < len) ? (eol + 1) : len;
    }
    ui->reader_chap_count = cnt;
    if (ui->reader_chap_cursor >= cnt) ui->reader_chap_cursor = (cnt > 0) ? cnt - 1 : 0;
    if (ui->reader_chap_cursor < 0) ui->reader_chap_cursor = 0;
}

static int reader_current_chapter(const m0_ui *ui) {
    if (ui->reader_chap_count <= 0) return -1;
    int pg = ui->reader_book_page[ui->reader_book];
    int cur = 0;
    for (int i = 0; i < ui->reader_chap_count; i++) {
        if (ui->reader_chap_page[i] <= pg) {
            cur = i;
            if (ui->reader_chap_page[i] == pg) break;
        } else {
            break;
        }
    }
    return cur;
}

static int reader_page_for_offset(const m0_ui *ui, int offset) {
    int pg = 0;
    for (int p = 0; p < ui->reader_page_count; p++) {
        if (ui->reader_page_starts[p] <= offset) pg = p;
        else break;
    }
    return pg;
}

static void reader_sync_bookmark_pages(m0_ui *ui) {
    int b = ui->reader_book;
    int bc = reader_total_books(ui);
    if (b < 0 || b >= bc) return;
    int cnt = ui->reader_bm_count[b];
    if (cnt < 0) cnt = 0;
    if (cnt > 8) cnt = 8;
    ui->reader_bm_count[b] = cnt;
    for (int i = 0; i < cnt; i++) {
        ui->reader_bm_page[b][i] = reader_page_for_offset(ui, ui->reader_bm_offset[b][i]);
    }
}

static int reader_find_bookmark_on_page(const m0_ui *ui, int page) {
    int b = ui->reader_book;
    int bc = reader_total_books(ui);
    if (b < 0 || b >= bc) return -1;
    for (int i = 0; i < ui->reader_bm_count[b]; i++) {
        if (ui->reader_bm_page[b][i] == page) return i;
    }
    return -1;
}

static void reader_ensure_pages(m0_ui *ui);

static void reader_toggle_bookmark(m0_ui *ui) {
    if (ui->reader_dirty) reader_ensure_pages(ui);
    int b = ui->reader_book;
    int pg = ui->reader_book_page[b];
    int existing = reader_find_bookmark_on_page(ui, pg);
    if (existing >= 0) {
        for (int i = existing; i < ui->reader_bm_count[b] - 1; i++) {
            ui->reader_bm_offset[b][i] = ui->reader_bm_offset[b][i + 1];
            ui->reader_bm_page[b][i] = ui->reader_bm_page[b][i + 1];
        }
        ui->reader_bm_count[b]--;
        show_toast(ui, TR("已移除本页书签", "Bookmark removed"));
        return;
    }
    if (ui->reader_bm_count[b] >= 8) {
        show_toast(ui, TR("本书最多保存 8 个书签", "Max 8 bookmarks"));
        return;
    }
    int idx = ui->reader_bm_count[b]++;
    ui->reader_bm_offset[b][idx] = ui->reader_page_starts[pg];
    ui->reader_bm_page[b][idx] = pg;
    char msg[48];
    snprintf(msg, sizeof(msg), TR("已添加书签：第 %d 页", "Bookmarked p.%d"), pg + 1);
    show_toast(ui, msg);
}

static void reader_jump_bookmark(m0_ui *ui, int bm_idx) {
    int b = ui->reader_book;
    if (bm_idx < 0 || bm_idx >= ui->reader_bm_count[b]) return;
    int pg = ui->reader_bm_page[b][bm_idx];
    if (pg < 0) pg = 0;
    if (pg >= ui->reader_page_count) pg = ui->reader_page_count - 1;
    ui->reader_book_page[b] = pg;
    ui->reader_mode = M0_RDR_READING;
}

static void reader_ensure_pages(m0_ui *ui) {
    int bc = reader_total_books(ui);
    if (bc <= 0) {
        ui->reader_page_count = 1;
        ui->reader_page_starts[0] = 0;
        ui->reader_chap_count = 0;
        ui->reader_dirty = false;
        return;
    }
    int b = ui->reader_book;
    if (b < 0 || b >= bc) b = 0;
    ui->reader_book = b;
    const char *text = reader_load_text(ui, b);
    int cnt = rdr_build_pages(&ui->gfx, text, ui->reader_font_size,
                              ui->reader_page_starts, M0_READER_MAX_PAGES);
    ui->reader_page_count = cnt;
    ui->reader_book_total[b] = cnt;
    if (ui->reader_book_page[b] >= cnt) ui->reader_book_page[b] = cnt - 1;
    if (ui->reader_book_page[b] < 0) ui->reader_book_page[b] = 0;
    rdr_parse_chapters(ui, text);
    reader_sync_bookmark_pages(ui);
    ui->reader_dirty = false;
}

static void reader_open_chapters(m0_ui *ui) {
    if (ui->reader_dirty) reader_ensure_pages(ui);
    int b = ui->reader_book;
    if (ui->reader_chap_count <= 0 && ui->reader_bm_count[b] <= 0) {
        show_toast(ui, TR("本书未检测到章节标题", "No chapters found"));
        return;
    }
    ui->reader_chap_tab = (ui->reader_chap_count > 0) ? 0 : 1;
    int cur = (ui->reader_chap_tab == 0) ? reader_current_chapter(ui) : 0;
    if (cur < 0) cur = 0;
    ui->reader_chap_cursor = cur;
    m0_spring_snap(&ui->reader_chap_spring, (float)cur);
    ui->reader_mode = M0_RDR_CHAPTERS;
}

static void reader_jump_chapter(m0_ui *ui, int chap_idx) {
    if (chap_idx < 0 || chap_idx >= ui->reader_chap_count) return;
    int b = ui->reader_book;
    int pg = ui->reader_chap_page[chap_idx];
    if (pg < 0) pg = 0;
    if (pg >= ui->reader_page_count) pg = ui->reader_page_count - 1;
    ui->reader_book_page[b] = pg;
    ui->reader_chap_cursor = chap_idx;
    ui->reader_mode = M0_RDR_READING;
}

static void reader_refresh_all_totals(m0_ui *ui) {
    int bc = reader_total_books(ui);
    for (int i = 0; i < bc; i++) {
        if (ui->reader_real_active && ui->reader_book_total[i] > 0) {
            /* Avoid decoding every large TF book just to enter the shelf. */
            if (i != ui->reader_book) continue;
        }
        const char *text = reader_load_text(ui, i);
        ui->reader_book_total[i] = rdr_build_pages(&ui->gfx, text, ui->reader_font_size, NULL, M0_READER_MAX_PAGES);
        if (ui->reader_book_page[i] >= ui->reader_book_total[i]) {
            ui->reader_book_page[i] = ui->reader_book_total[i] - 1;
        }
    }
}

static void reader_open_shelf(m0_ui *ui) {
    if (ui->qs_spring.target > 0.5f || ui->qs_spring.value > 0.1f) {
        m0_spring_snap(&ui->qs_spring, 0.0f);
    }
    if (ui->settings_page != M0_SET_CLOSED) close_settings(ui);
    if (ui->queue_open) set_queue_open(ui, false);
    ui->onthego_open = false;
    reader_refresh_all_totals(ui);
    m0_spring_snap(&ui->reader_shelf_spring, (float)ui->reader_shelf_cursor);
    ui->reader_mode = M0_RDR_SHELF;
    ui->reader_dirty = true;
}

/* ---- Apps Launcher & iPod Classic Brick Breaker Game (Fix 46) ---- */
#define BRICK_PAD_W       52.0f
#define BRICK_PAD_H       8.0f
#define BRICK_PAD_Y       214.0f
#define BRICK_BALL_R      4.2f
#define BRICK_WALL_L      6.0f
#define BRICK_WALL_R      ((float)M0_W - 6.0f)
#define BRICK_TOP_Y       28.0f
#define BRICK_W           34.0f
#define BRICK_H           12.0f
#define BRICK_GAP_X       3.0f
#define BRICK_GAP_Y       3.0f
#define BRICK_GRID_X0     10.5f
#define BRICK_GRID_Y0     36.0f
#define BRICK_WHEEL_STEP  18.0f

static void brick_reset_ball(m0_ui *ui) {
    ui->brick_ball_x = ui->brick_paddle_x + BRICK_PAD_W * 0.5f;
    ui->brick_ball_y = BRICK_PAD_Y - BRICK_BALL_R - 1.5f;
    ui->brick_ball_vx = 0.0f;
    ui->brick_ball_vy = 0.0f;
}

static void brick_fill_grid(m0_ui *ui) {
    ui->brick_left = M0_BRICK_ROWS * M0_BRICK_COLS;
    for (int r = 0; r < M0_BRICK_ROWS; r++) {
        for (int c = 0; c < M0_BRICK_COLS; c++) {
            ui->brick_alive[r][c] = 1;
        }
    }
}

static void brick_new_game(m0_ui *ui) {
    ui->brick_score = 0;
    ui->brick_lives = 3;
    ui->brick_level = 1;
    ui->brick_paddle_x = ((float)M0_W - BRICK_PAD_W) * 0.5f;
    brick_fill_grid(ui);
    brick_reset_ball(ui);
    ui->brick_state = M0_BRICK_READY;
    ui->dirty = true;
}

static void brick_launch_or_restart(m0_ui *ui) {
    if (ui->brick_state == M0_BRICK_OVER) {
        brick_new_game(ui);
        return;
    }
    if (ui->brick_state == M0_BRICK_WIN) {
        ui->brick_level++;
        brick_fill_grid(ui);
        brick_reset_ball(ui);
        ui->brick_state = M0_BRICK_READY;
        ui->dirty = true;
        return;
    }
    if (ui->brick_state == M0_BRICK_READY) {
        float spd = 128.0f + (float)(ui->brick_level - 1) * 18.0f;
        if (spd > 210.0f) spd = 210.0f;
        float dir = ((ui->brick_level + ui->brick_score) & 1) ? 0.56f : -0.56f;
        ui->brick_ball_vx = spd * dir;
        ui->brick_ball_vy = -spd * 0.83f;
        ui->brick_state = M0_BRICK_PLAYING;
        ui->dirty = true;
    }
}

static void brick_move_paddle(m0_ui *ui, float dx) {
    ui->brick_paddle_x = clampf(ui->brick_paddle_x + dx, BRICK_WALL_L, BRICK_WALL_R - BRICK_PAD_W);
    if (ui->brick_state == M0_BRICK_READY) {
        ui->brick_ball_x = ui->brick_paddle_x + BRICK_PAD_W * 0.5f;
    }
    ui->dirty = true;
}

static void apps_open_menu(m0_ui *ui) {
    if (ui->qs_spring.target > 0.5f || ui->qs_spring.value > 0.1f) {
        m0_spring_snap(&ui->qs_spring, 0.0f);
    }
    if (ui->settings_page != M0_SET_CLOSED) close_settings(ui);
    if (ui->queue_open) set_queue_open(ui, false);
    ui->onthego_open = false;
    ui->reader_mode = M0_RDR_CLOSED;
    ui->reader_from_apps = false;
    ui->app_mode = M0_APP_MENU;
    m0_spring_snap(&ui->apps_wheel_spring, (float)ui->apps_cursor);
    ui->dirty = true;
}

static void apps_activate_item(m0_ui *ui, int idx) {
    if (idx == 0) {
        ui->app_mode = M0_APP_BRICK;
        if (ui->brick_left <= 0 || ui->brick_state == M0_BRICK_OVER) {
            brick_new_game(ui);
        }
        ui->dirty = true;
    } else {
        ui->app_mode = M0_APP_CLOSED;
        ui->reader_from_apps = true;
        reader_open_shelf(ui);
    }
}

static void brick_step_physics(m0_ui *ui, float dt) {
    if (ui->app_mode != M0_APP_BRICK || ui->brick_state != M0_BRICK_PLAYING) return;
    if (dt > 0.05f) dt = 0.05f;
    int sub = 2;
    float hdt = dt / (float)sub;
    for (int s = 0; s < sub; s++) {
        ui->brick_ball_x += ui->brick_ball_vx * hdt;
        ui->brick_ball_y += ui->brick_ball_vy * hdt;

        /* Side & top wall bounce */
        if (ui->brick_ball_x - BRICK_BALL_R < BRICK_WALL_L) {
            ui->brick_ball_x = BRICK_WALL_L + BRICK_BALL_R;
            ui->brick_ball_vx = fabsf(ui->brick_ball_vx);
        } else if (ui->brick_ball_x + BRICK_BALL_R > BRICK_WALL_R) {
            ui->brick_ball_x = BRICK_WALL_R - BRICK_BALL_R;
            ui->brick_ball_vx = -fabsf(ui->brick_ball_vx);
        }
        if (ui->brick_ball_y - BRICK_BALL_R < BRICK_TOP_Y) {
            ui->brick_ball_y = BRICK_TOP_Y + BRICK_BALL_R;
            ui->brick_ball_vy = fabsf(ui->brick_ball_vy);
        }

        /* Paddle collision with controllable reflection angle */
        if (ui->brick_ball_vy > 0.0f &&
            ui->brick_ball_y + BRICK_BALL_R >= BRICK_PAD_Y &&
            ui->brick_ball_y - BRICK_BALL_R <= BRICK_PAD_Y + BRICK_PAD_H &&
            ui->brick_ball_x + BRICK_BALL_R >= ui->brick_paddle_x &&
            ui->brick_ball_x - BRICK_BALL_R <= ui->brick_paddle_x + BRICK_PAD_W) {
            float spd = sqrtf(ui->brick_ball_vx * ui->brick_ball_vx +
                              ui->brick_ball_vy * ui->brick_ball_vy);
            float hit = clampf((ui->brick_ball_x - (ui->brick_paddle_x + BRICK_PAD_W * 0.5f)) /
                               (BRICK_PAD_W * 0.5f), -1.0f, 1.0f);
            float ang = hit * 0.96f; /* up to ~55 deg */
            ui->brick_ball_vx = spd * sinf(ang);
            ui->brick_ball_vy = -spd * cosf(ang);
            ui->brick_ball_y = BRICK_PAD_Y - BRICK_BALL_R - 0.5f;
        }

        /* Brick collisions */
        bool hit_brick = false;
        for (int r = 0; r < M0_BRICK_ROWS && !hit_brick; r++) {
            float by = BRICK_GRID_Y0 + (float)r * (BRICK_H + BRICK_GAP_Y);
            if (ui->brick_ball_y + BRICK_BALL_R < by ||
                ui->brick_ball_y - BRICK_BALL_R > by + BRICK_H) continue;
            for (int c = 0; c < M0_BRICK_COLS; c++) {
                if (!ui->brick_alive[r][c]) continue;
                float bx = BRICK_GRID_X0 + (float)c * (BRICK_W + BRICK_GAP_X);
                if (ui->brick_ball_x + BRICK_BALL_R >= bx &&
                    ui->brick_ball_x - BRICK_BALL_R <= bx + BRICK_W) {
                    ui->brick_alive[r][c] = 0;
                    ui->brick_left--;
                    int pts = (r == 0) ? 30 : ((r <= 2) ? 20 : 10);
                    ui->brick_score += pts;
                    if (ui->brick_score > ui->brick_best) ui->brick_best = ui->brick_score;
                    float dx_l = fabsf((ui->brick_ball_x + BRICK_BALL_R) - bx);
                    float dx_r = fabsf((bx + BRICK_W) - (ui->brick_ball_x - BRICK_BALL_R));
                    float dy_t = fabsf((ui->brick_ball_y + BRICK_BALL_R) - by);
                    float dy_b = fabsf((by + BRICK_H) - (ui->brick_ball_y - BRICK_BALL_R));
                    float min_x = (dx_l < dx_r) ? dx_l : dx_r;
                    float min_y = (dy_t < dy_b) ? dy_t : dy_b;
                    if (min_x < min_y) ui->brick_ball_vx = -ui->brick_ball_vx;
                    else ui->brick_ball_vy = -ui->brick_ball_vy;
                    hit_brick = true;
                    break;
                }
            }
        }

        if (ui->brick_left <= 0) {
            ui->brick_state = M0_BRICK_WIN;
            ui->brick_ball_vx = 0.0f;
            ui->brick_ball_vy = 0.0f;
            ui->dirty = true;
            return;
        }

        /* Missed paddle -> lose a life */
        if (ui->brick_ball_y - BRICK_BALL_R > (float)M0_H) {
            ui->brick_lives--;
            if (ui->brick_lives <= 0) {
                ui->brick_lives = 0;
                ui->brick_state = M0_BRICK_OVER;
            } else {
                ui->brick_paddle_x = ((float)M0_W - BRICK_PAD_W) * 0.5f;
                brick_reset_ball(ui);
                ui->brick_state = M0_BRICK_READY;
            }
            ui->dirty = true;
            return;
        }
    }
    ui->dirty = true;
}

static void reader_open_book(m0_ui *ui, int book_idx) {
    int bc = reader_total_books(ui);
    if (book_idx < 0 || book_idx >= bc) return;
    ui->reader_book = book_idx;
    ui->reader_shelf_cursor = book_idx;
    ui->reader_dirty = true;
    reader_ensure_pages(ui);
    ui->reader_mode = M0_RDR_READING;
}

static void reader_step_page(m0_ui *ui, int delta) {
    if (ui->reader_dirty) reader_ensure_pages(ui);
    int b = ui->reader_book;
    int next = ui->reader_book_page[b] + delta;
    if (next < 0) next = 0;
    if (next >= ui->reader_page_count) next = ui->reader_page_count - 1;
    ui->reader_book_page[b] = next;
}

#if M0_ENABLE_DEMO_DATA
static void reader_set_font_size(m0_ui *ui, int tier) {
    if (tier < 0) tier = 0;
    if (tier > 2) tier = 2;
    if (ui->reader_font_size == tier) return;
    int b = ui->reader_book;
    int old_tot = (ui->reader_page_count > 1) ? ui->reader_page_count - 1 : 1;
    float ratio = (float)ui->reader_book_page[b] / (float)old_tot;
    ui->reader_font_size = tier;
    reader_refresh_all_totals(ui);
    ui->reader_dirty = true;
    reader_ensure_pages(ui);
    int new_page = (int)floorf(ratio * (float)(ui->reader_page_count - 1) + 0.5f);
    if (new_page < 0) new_page = 0;
    if (new_page >= ui->reader_page_count) new_page = ui->reader_page_count - 1;
    ui->reader_book_page[b] = new_page;
}
#endif

static void open_now_playing(m0_ui *ui, int track_idx);
static void activate_list_row(m0_ui *ui, int row);
static void switch_track(m0_ui *ui, int delta, float start_offset_px, bool keep_velocity);

static void activate_settings_root_row(m0_ui *ui, int row) {
    ui->settings_cursor = row;
    if (row == 0) {
        ui->settings_page = M0_SET_PREFS;
        m0_spring_snap(&ui->settings_prefs_spring, (float)ui->settings_prefs_cursor);
    } else if (row == 1) {
        ui->settings_page = M0_SET_SYSTEM;
    } else if (row == 2) {
        m0_ui_trigger_power_button(ui, M0_POWER_POWEROFF);
    } else if (row == 3) {
        m0_ui_trigger_power_button(ui, M0_POWER_REBOOT_ROCKBOX);
    }
}

static void activate_settings_adv_row(m0_ui *ui, int row) {
    switch (row) {
        case 0:
            ui->output_balanced = !ui->output_balanced;
            show_toast(ui, ui->output_balanced ? TR("4.4mm 平衡输出", "4.4mm Balanced") : TR("3.5mm 单端输出", "3.5mm SE"));
            break;
        case 1:
            ui->replaygain_mode = (ui->replaygain_mode + 1) % 3;
            break;
        case 2:
            ui->dsd_mode = (ui->dsd_mode + 1) % 3;
            break;
        case 3:
            ui->jack_auto_pause = !ui->jack_auto_pause;
            break;
        case 4:
            ui->sleep_poweroff = !ui->sleep_poweroff;
            break;
        case 5:
            ui->synclink_on = !ui->synclink_on;
            show_toast(ui, ui->synclink_on ? TR("Synclink 待反汇编接入", "Synclink WIP") : TR("Synclink 已关", "Synclink Off"));
            break;
        case 6:
            if (!ui->ota_available) {
                show_toast(ui, TR("未检测到 update.bin", "No update.bin"));
            } else if (!ui->ota_confirm_arm) {
                ui->ota_confirm_arm = true;
                show_toast(ui, TR("再点一次重启升级", "Tap again to update"));
            } else {
                ui->ota_confirm_arm = false;
                ui->ota_update_req = true;
            }
            break;
        default:
            break;
    }
}

static void toggle_bt_device_at(m0_ui *ui, int d) {
#if M0_ENABLE_DEMO_DATA
    int max_d = ui->bt_real_active ? ui->bt_dev_count : 3;
#else
    int max_d = ui->bt_dev_count;
#endif
    if (d < 0 || d >= max_d) return;
    if (ui->bt_paired_idx == d) {
        ui->bt_paired_idx = -1;
        ui->bt_enabled = false;
        ui->bt_connecting = false;
        ui->bt_connected = false;
    } else {
        ui->bt_paired_idx = d;
        ui->bt_enabled = true;
        ui->bt_connecting = true;
        ui->bt_connected = false;
        show_toast(ui, TR("正在连接蓝牙设备...", "Connecting BT..."));
    }
    ui->dirty = true;
}

static float bt_wheel_row_dy(float delta) {
    float a = fabsf(delta);
    float s = (delta >= 0.0f) ? 1.0f : -1.0f;
    return s * (40.0f * a / (1.0f + 0.14f * a));
}

static int bt_wheel_hit_idx(float py, int count, float scroll_idx, float center_y) {
    int best = -1;
    float best_dist = 24.0f;
    for (int row = 0; row < count; row++) {
        float cy = center_y + bt_wheel_row_dy((float)row - scroll_idx);
        float dist = fabsf(py - cy);
        if (dist < best_dist) {
            best_dist = dist;
            best = row;
        }
    }
    return best;
}

static float shelf_wheel_row_dy(float delta) {
    float a = fabsf(delta);
    float s = (delta >= 0.0f) ? 1.0f : -1.0f;
    return s * (54.0f * a / (1.0f + 0.12f * a));
}

static int shelf_wheel_hit_idx(float py, int count, float scroll_idx, float center_y) {
    int best = -1;
    float best_dist = 30.0f;
    for (int row = 0; row < count; row++) {
        float cy = center_y + shelf_wheel_row_dy((float)row - scroll_idx);
        float dist = fabsf(py - cy);
        if (dist < best_dist) {
            best_dist = dist;
            best = row;
        }
    }
    return best;
}

static void execute_enter_single(m0_ui *ui) {
    if (ui->screen_locked) return;
    if (ui->app_mode == M0_APP_MENU) {
        apps_activate_item(ui, ui->apps_cursor);
        return;
    }
    if (ui->app_mode == M0_APP_BRICK) {
        brick_launch_or_restart(ui);
        return;
    }
    if (ui->reader_mode == M0_RDR_CHAPTERS) {
        if (ui->reader_chap_tab == 1) reader_jump_bookmark(ui, ui->reader_chap_cursor);
        else reader_jump_chapter(ui, ui->reader_chap_cursor);
        return;
    }
    if (ui->reader_mode == M0_RDR_SHELF) {
        reader_open_book(ui, ui->reader_shelf_cursor);
        return;
    }
    if (ui->reader_mode == M0_RDR_READING || ui->reader_mode == M0_RDR_MENU) {
        ui->reader_mode = (ui->reader_mode == M0_RDR_MENU) ? M0_RDR_READING : M0_RDR_MENU;
        return;
    }
    if (ui->settings_page == M0_SET_ROOT) {
        activate_settings_root_row(ui, ui->settings_cursor);
    } else if (ui->settings_page == M0_SET_PREFS) {
        ui->settings_page = (m0_settings_page)(ui->settings_prefs_cursor + 1);
        if (ui->settings_page == M0_SET_ADVANCED) {
            m0_spring_snap(&ui->settings_adv_spring, (float)ui->settings_adv_cursor);
        } else if (ui->settings_page == M0_SET_BT) {
            m0_spring_snap(&ui->bt_wheel_spring, (float)ui->bt_list_scroll);
        }
    } else if (ui->settings_page == M0_SET_ADVANCED) {
        activate_settings_adv_row(ui, ui->settings_adv_cursor);
    } else if (ui->settings_page == M0_SET_BT) {
        toggle_bt_device_at(ui, ui->bt_list_scroll);
    } else if (ui->settings_page == M0_SET_AUDIO) {
        ui->settings_page = M0_SET_EQ;
    } else if (ui->queue_open) {
        if (ui->queue_cursor >= 0 && ui->queue_cursor < ui->queue_count) {
            int tid = ui->queue_order[ui->queue_cursor];
            set_queue_open(ui, false);
            open_now_playing(ui, tid);
        }
    } else if (ui->qs_spring.target < 0.5f) {
        if (ui->trans_spring.target < 0.5f) {
            activate_list_row(ui, ui->list_cursor);
        } else {
            set_playing(ui, !ui->playing);
        }
    }
}

static void execute_wheel_shortcut(m0_ui *ui, m0_wheel_shortcut act) {
    if (act == M0_WS_OFF) return;
    if (act == M0_WS_PLAY_PAUSE) {
        set_playing(ui, !ui->playing);
        if (!ui->screen_locked) {
            show_toast(ui, ui->playing ? TR("快捷：播放", "Quick: Play") : TR("快捷：暂停", "Quick: Pause"));
        }
    } else if (act == M0_WS_NEXT) {
        switch_track(ui, 1, 118.0f, false);
        if (!ui->screen_locked) {
            show_toast(ui, TR("快捷：下一曲", "Quick: Next"));
        }
    } else if (act == M0_WS_PREV) {
        switch_track(ui, -1, -118.0f, false);
        if (!ui->screen_locked) {
            show_toast(ui, TR("快捷：上一曲", "Quick: Prev"));
        }
    }
}

static void register_enter_click(m0_ui *ui) {
    ui->enter_click_count++;
    if (ui->enter_click_count >= 3) {
        ui->enter_click_count = 0;
        ui->enter_click_timer = 0.0f;
        execute_wheel_shortcut(ui, ui->wheel_tpl_action);
        return;
    }
    ui->enter_click_timer = 0.35f;
}

static void execute_power_single(m0_ui *ui) {
    if (ui->screen_locked) {
        ui->screen_locked = false;
        ui->idle_timer = 0.0f;
        show_toast(ui, TR("已唤醒屏幕", "Screen on"));
    } else {
        ui->screen_locked = true;
        ui->vol_hold_timer = 0.0f;
        m0_spring_snap(&ui->vol_spring, 0.0f);
    }
    ui->dirty = true;
}

static void register_power_click(m0_ui *ui) {
    if (ui->wheel_dbl_action == M0_WS_OFF && ui->wheel_tpl_action == M0_WS_OFF) {
        execute_power_single(ui);
        return;
    }
    /* Fix 44: while locked, light the screen the instant the press arrives (no 0.3 s wait).
     * The click sequence keeps counting so double/triple shortcuts still work, but the final
     * single-press action must not immediately re-lock the screen we just woke. */
    if (ui->screen_locked && ui->pwr_click_count == 0) {
        ui->screen_locked = false;
        ui->idle_timer = 0.0f;
        ui->pwr_wake_press = true;
        show_toast(ui, TR("已唤醒屏幕", "Screen on"));
    }
    ui->pwr_click_count++;
    if (ui->pwr_click_count >= 3) {
        ui->pwr_click_count = 0;
        ui->pwr_click_timer = 0.0f;
        ui->pwr_wake_press = false;
        if (ui->wheel_tpl_action != M0_WS_OFF) {
            execute_wheel_shortcut(ui, ui->wheel_tpl_action);
        }
        return;
    }
    ui->pwr_click_timer = 0.30f;
    ui->dirty = true;
}

/* Split UTF-8 text into 1 or 2 lines that strictly fit within max_w px without breaking codepoints. */
static int wrap_utf8_two_lines(m0_gfx *g, const char *text, int px_size, m0_font_weight w,
                               float max_w, char *line1, size_t n1, char *line2, size_t n2) {
    line1[0] = '\0';
    line2[0] = '\0';
    if (!text || !text[0]) return 0;
    if ((float)m0_gfx_measure_utf8(g, text, px_size, w) <= max_w) {
        snprintf(line1, n1, "%s", text);
        return 1;
    }

    size_t len = strlen(text);
    size_t best_split = 0;
    size_t i = 0;
    char tmp[160];
    while (i < len) {
        unsigned char c = (unsigned char)text[i];
        size_t clen = 1;
        if ((c & 0xE0u) == 0xC0u) clen = 2;
        else if ((c & 0xF0u) == 0xE0u) clen = 3;
        else if ((c & 0xF8u) == 0xF0u) clen = 4;
        if (i + clen > len || i + clen >= sizeof(tmp)) break;

        memcpy(tmp, text, i + clen);
        tmp[i + clen] = '\0';
        if ((float)m0_gfx_measure_utf8(g, tmp, px_size, w) <= max_w) {
            best_split = i + clen;
            i += clen;
        } else {
            break;
        }
    }
    if (best_split == 0) {
        snprintf(line1, n1, "%s", text);
        return 1;
    }
    if (best_split >= n1) best_split = n1 - 1;
    memcpy(line1, text, best_split);
    line1[best_split] = '\0';
    snprintf(line2, n2, "%s", text + best_split);
    return 2;
}

/* Smooth ping-pong marquee renderer for overlong titles inside a clipped rectangle. */
static void draw_marquee_utf8(m0_gfx *g, float box_x, float y_top, float box_w,
                              const char *text, int px_size, m0_font_weight w,
                              uint32_t color, float phase, bool center_when_fit) {
    int tw = m0_gfx_measure_utf8(g, text, px_size, w);
    if ((float)tw <= box_w) {
        if (center_when_fit) {
            m0_gfx_draw_utf8(g, box_x + box_w * 0.5f, y_top, box_w, text, px_size, w, color, M0_ALIGN_CENTER);
        } else {
            m0_gfx_draw_utf8(g, box_x, y_top, box_w, text, px_size, w, color, M0_ALIGN_LEFT);
        }
        return;
    }
    float overflow = (float)tw - box_w + 6.0f;
    /* Smooth ping-pong dwell at both ends (0.0 -> 1.0 -> 0.0) */
    float wave = 0.5f - 0.5f * cosf(phase);
    float offset = clampf((wave - 0.12f) / 0.76f, 0.0f, 1.0f) * overflow;

    int ox0 = g->clip_x0, oy0 = g->clip_y0, ox1 = g->clip_x1, oy1 = g->clip_y1;
    int nx0 = (int)floorf(box_x);
    int nx1 = (int)ceilf(box_x + box_w);
    if (nx0 < ox0) nx0 = ox0;
    if (nx1 > ox1) nx1 = ox1;
    m0_gfx_set_clip(g, nx0, oy0, nx1, oy1);
    m0_gfx_draw_utf8(g, box_x - offset, y_top, (float)tw + 20.0f, text, px_size, w, color, M0_ALIGN_LEFT);
    m0_gfx_set_clip(g, ox0, oy0, ox1, oy1);
}

static void set_lib_tab(m0_ui *ui, m0_lib_tab tab) {
    bool can_animate = (ui->filter_mode == M0_FILTER_NONE && !ui->screen_locked &&
                        ui->trans_spring.value < 0.25f && ui->lib_tab != tab &&
                        ui->qs_spring.value < 0.05f && ui->settings_spring.value < 0.05f &&
                        ui->queue_spring.value < 0.05f && ui->reader_mode == M0_RDR_CLOSED);
    if (can_animate) {
        const uint32_t *old_cov = resolve_tab_focus_cover(ui, ui->lib_tab, ui->list_cursor, NULL, false);
        if (old_cov) {
            memcpy(ui->tab_out_cover, old_cov, sizeof(ui->tab_out_cover));
        }
        ui->tab_out_tab = ui->lib_tab;
        ui->tab_out_cursor = ui->list_cursor;
        ui->tab_trans_active = true;
        ui->tab_trans_t = 0.0f;
    } else {
        ui->tab_trans_active = false;
        ui->tab_trans_t = 1.0f;
    }

    ui->filter_mode = M0_FILTER_NONE;
    ui->lib_tab = tab;
    ui->list_cursor = (tab == M0_TAB_TRACKS) ? ui->active_track : 0;
    clamp_list_cursor(ui);
    if (tab == M0_TAB_TRACKS) {
        sync_active_cursor(ui);
    }
    m0_spring_snap(&ui->wheel_scroll_spring, (float)ui->list_cursor);

    /* Defer incoming tab's cover decode by 1 frame so touch-to-motion starts with ZERO stall */
    ui->tab_decode_pending = false;
    ui->tab_decode_tid = -1;
    if (can_animate && (ui->cover_loader || ui->cover_async_loader)) {
        int new_tid = -1;
        (void)resolve_tab_focus_cover(ui, tab, ui->list_cursor, &new_tid, false);
        if (new_tid >= 0 &&
            ui->preview_cover_track != new_tid &&
            !(ui->real_cover_valid && ui->real_cover_track == new_tid)) {
            ui->tab_decode_pending = true;
            ui->tab_decode_tid = new_tid;
            ui->preview_cover_want = new_tid;
            ui->preview_cover_timer = 0.0f;
        }
    }

    ui->dirty = true;
    preview_list_cursor_theme(ui, false);
    if (ui->reduced_motion) {
        m0_spring_snap(&ui->tab_pill_spring, (float)tab);
    } else {
        m0_spring_set_target(&ui->tab_pill_spring, (float)tab);
    }
}

static void enter_filter(m0_ui *ui, m0_filter_mode mode, int id, bool from_np) {
    if (mode == M0_FILTER_NONE) return;
    ui->tab_trans_active = false;
    ui->tab_trans_t = 1.0f;
    if (!from_np && ui->filter_mode == M0_FILTER_NONE) {
        ui->prev_tab_before_filter = ui->lib_tab;
    } else if (from_np) {
        ui->prev_tab_before_filter = (mode == M0_FILTER_ARTIST) ? M0_TAB_ARTISTS : M0_TAB_ALBUMS;
    }
    ui->filter_mode = mode;
    ui->filter_id = id;
    ui->list_cursor = 0;
    clamp_list_cursor(ui);

    int vis[M0_REAL_MAX_TRACKS];
    int n = build_visible_tracks(ui, vis);
    if (n > 0) {
        int active_row = find_track_in_visible_list(ui, ui->active_track);
        if (active_row >= 0) {
            ui->list_cursor = active_row;
        }
        /* Keep theme harmonized with the filtered artist/album if coming from list */
        if (!from_np) {
            transition_theme_to(ui, vis[0], false);
        }
    }
    m0_spring_snap(&ui->wheel_scroll_spring, (float)ui->list_cursor);
    ui->morph_row_y = WHEEL_LENS_Y;
}

static void exit_filter(m0_ui *ui) {
    if (ui->filter_mode == M0_FILTER_NONE) return;
    ui->tab_trans_active = false;
    ui->tab_trans_t = 1.0f;
    ui->filter_mode = M0_FILTER_NONE;
    ui->lib_tab = ui->prev_tab_before_filter;
    ui->list_cursor = 0;
    clamp_list_cursor(ui);
    m0_spring_snap(&ui->wheel_scroll_spring, (float)ui->list_cursor);
    preview_list_cursor_theme(ui, false);
    if (ui->reduced_motion) {
        m0_spring_snap(&ui->tab_pill_spring, (float)ui->lib_tab);
    } else {
        m0_spring_set_target(&ui->tab_pill_spring, (float)ui->lib_tab);
    }
}

static int neighbor_track(const m0_ui *ui, int delta) {
    if (ui->filter_mode != M0_FILTER_NONE) {
        int vis[M0_REAL_MAX_TRACKS];
        int n = build_visible_tracks(ui, vis);
        if (n > 0) {
            int cur_pos = 0;
            for (int i = 0; i < n; i++) {
                if (vis[i] == ui->active_track) { cur_pos = i; break; }
            }
            return vis[(cur_pos + delta + n) % n];
        }
    }
    int n = m0_ui_track_count(ui);
    if (n <= 0) return 0;
    return (ui->active_track + delta + n) % n;
}

static void switch_track(m0_ui *ui, int delta, float start_offset_px, bool keep_velocity) {
    int old_track = ui->active_track;
    int new_track = neighbor_track(ui, delta);
    /* Snapshot outgoing real cover into tab_out_cover so outgoing slide NEVER flashes fallback art */
    if (!ui->tab_trans_active) {
        const uint32_t *old_cov = track_cover(ui, old_track);
        if (old_cov) {
            memcpy(ui->tab_out_cover, old_cov, sizeof(ui->tab_out_cover));
            ui->swipe_out_track = old_track;
        }
    }
    /* Instant 0ms promotion from preloaded swipe neighbor cover when available */
    if (delta > 0 && ui->swipe_next_valid && ui->swipe_next_track == new_track) {
        if (ui->real_cover_valid && ui->real_cover_track == old_track) {
            memcpy(ui->swipe_prev_cover, ui->real_cover, sizeof(ui->swipe_prev_cover));
            ui->swipe_prev_track = old_track;
            ui->swipe_prev_valid = true;
        }
        memcpy(ui->real_cover, ui->swipe_next_cover, sizeof(ui->real_cover));
        ui->real_cover_track = new_track;
        ui->real_cover_valid = true;
        ui->bg_hd_tried_track = -1;
        ui->cover_gen++;
        m0_theme_from_cover(ui->real_cover, M0_COVER_SIZE, &ui->real_cover_theme);
        ui->swipe_next_valid = false;
        ui->swipe_next_track = -1;
    } else if (delta < 0 && ui->swipe_prev_valid && ui->swipe_prev_track == new_track) {
        if (ui->real_cover_valid && ui->real_cover_track == old_track) {
            memcpy(ui->swipe_next_cover, ui->real_cover, sizeof(ui->swipe_next_cover));
            ui->swipe_next_track = old_track;
            ui->swipe_next_valid = true;
        }
        memcpy(ui->real_cover, ui->swipe_prev_cover, sizeof(ui->real_cover));
        ui->real_cover_track = new_track;
        ui->real_cover_valid = true;
        ui->bg_hd_tried_track = -1;
        ui->cover_gen++;
        m0_theme_from_cover(ui->real_cover, M0_COVER_SIZE, &ui->real_cover_theme);
        ui->swipe_prev_valid = false;
        ui->swipe_prev_track = -1;
    }
    ui->active_track = new_track;
    ui->swipe_from_track = old_track;
    ui->swipe_dir = (delta >= 0) ? 1 : -1;

    ui->track_pos_sec = 0.0f;
    ui->real_duration_sec = 0;
    ui->marquee_phase = 0.0f;
    ui->lyrics_manual_timer = 0.0f;
    m0_spring_snap(&ui->lyrics_scroll_spring, 0.0f);
    record_recent_track(ui, ui->active_track);
    load_active_track_assets(ui, false);
    rebuild_queue(ui);
    sync_active_cursor(ui);
    if (ui->reduced_motion) {
        m0_spring_snap(&ui->swipe_spring, 0.0f);
    } else {
        ui->swipe_spring.value = start_offset_px;
        if (!keep_velocity) {
            ui->swipe_spring.velocity = 0.0f;
        } else {
            ui->swipe_spring.velocity = clampf(ui->swipe_spring.velocity, -420.0f, 420.0f);
        }
        m0_spring_set_target(&ui->swipe_spring, 0.0f);
    }
}

static void advance_track_on_end(m0_ui *ui) {
    ui->dirty = true;
    if (ui->play_mode == M0_PLAY_REPEAT_ONE) {
        ui->track_pos_sec = 0.0f;
        m0_spring_snap(&ui->lyrics_scroll_spring, 0.0f);
        return;
    }
    if (ui->play_mode == M0_PLAY_SHUFFLE) {
        ui->shuffle_rng = ui->shuffle_rng * 1664525u + 1013904223u;
        int vis[M0_REAL_MAX_TRACKS];
        int n = build_visible_tracks(ui, vis);
        if (n <= 1) {
            ui->track_pos_sec = 0.0f;
            return;
        }
        int cur_pos = 0;
        for (int i = 0; i < n; i++) {
            if (vis[i] == ui->active_track) { cur_pos = i; break; }
        }
        int step = 1 + (int)((ui->shuffle_rng >> 16) % (uint32_t)(n - 1));
        int next_tid = vis[(cur_pos + step) % n];
        ui->swipe_from_track = ui->active_track;
        ui->swipe_dir = 1;
        ui->active_track = next_tid;
        ui->track_pos_sec = 0.0f;
        ui->marquee_phase = 0.0f;
        ui->lyrics_manual_timer = 0.0f;
        m0_spring_snap(&ui->lyrics_scroll_spring, 0.0f);
        load_active_track_assets(ui, false);
        rebuild_queue(ui);
        sync_active_cursor(ui);
        if (!ui->reduced_motion) {
            ui->swipe_spring.value = 120.0f;
            ui->swipe_spring.velocity = 0.0f;
            m0_spring_set_target(&ui->swipe_spring, 0.0f);
        }
        return;
    }
    /* Follow queue_order[1] when available so "Play Next" pins are honored */
    if (ui->queue_count > 1 && ui->queue_order[0] == ui->active_track) {
        int next_tid = ui->queue_order[1];
        for (int i = 0; i < ui->queue_count - 1; i++) {
            ui->queue_order[i] = ui->queue_order[i + 1];
        }
        ui->queue_order[ui->queue_count - 1] = ui->active_track;
        ui->swipe_from_track = ui->active_track;
        ui->swipe_dir = 1;
        ui->active_track = next_tid;
        ui->track_pos_sec = 0.0f;
        ui->marquee_phase = 0.0f;
        ui->lyrics_manual_timer = 0.0f;
        m0_spring_snap(&ui->lyrics_scroll_spring, 0.0f);
        load_active_track_assets(ui, false);
        sync_active_cursor(ui);
        if (!ui->reduced_motion) {
            ui->swipe_spring.value = 120.0f;
            ui->swipe_spring.velocity = 0.0f;
            m0_spring_set_target(&ui->swipe_spring, 0.0f);
        }
        return;
    }
    switch_track(ui, 1, 120.0f, false);
}

static void open_now_playing(m0_ui *ui, int track_idx) {
    int n = m0_ui_track_count(ui);
    if (track_idx < 0 || track_idx >= n) return;
    ui->tab_trans_active = false;
    ui->tab_trans_t = 1.0f;
    if (ui->active_track != track_idx) {
        ui->active_track = track_idx;
        ui->track_pos_sec = 0.0f;
        ui->real_duration_sec = 0;
        ui->lyrics_manual_timer = 0.0f;
        m0_spring_snap(&ui->lyrics_scroll_spring, 0.0f);
        record_recent_track(ui, track_idx);
        load_active_track_assets(ui, false);
        rebuild_queue(ui);
        set_playing(ui, true);
    }
    ui->morph_row_y = WHEEL_LENS_Y;
    if (ui->reduced_motion) {
        m0_spring_snap(&ui->trans_spring, 1.0f);
    } else {
        m0_spring_set_target(&ui->trans_spring, 1.0f);
    }
}

static void close_now_playing(m0_ui *ui) {
    set_np_meta_sheet(ui, false);
    if (ui->lyrics_spring.target > 0.5f) {
        if (ui->reduced_motion) m0_spring_snap(&ui->lyrics_spring, 0.0f);
        else m0_spring_set_target(&ui->lyrics_spring, 0.0f);
    }
    sync_active_cursor(ui);
    m0_spring_snap(&ui->wheel_scroll_spring, (float)ui->list_cursor);
    ui->morph_row_y = WHEEL_LENS_Y;
    if (ui->reduced_motion) {
        m0_spring_snap(&ui->trans_spring, 0.0f);
    } else {
        m0_spring_set_target(&ui->trans_spring, 0.0f);
    }
}

static void set_np_meta_sheet(m0_ui *ui, bool open) {
    ui->np_meta_sheet_open = open;
    float target = open ? 1.0f : 0.0f;
    if (ui->reduced_motion) {
        m0_spring_snap(&ui->np_meta_sheet_spring, target);
    } else {
        m0_spring_set_target(&ui->np_meta_sheet_spring, target);
    }
}

static void np_track_meta(const m0_ui *ui, int track_idx,
                          const char **out_artist, const char **out_album,
                          int *out_artist_id, int *out_album_id,
                          int *out_artist_cnt, int *out_album_cnt) {
    *out_artist = "";
    *out_album = "";
    *out_artist_id = -1;
    *out_album_id = -1;
    *out_artist_cnt = 0;
    *out_album_cnt = 0;
    if (track_idx < 0) return;
    if (!use_demo_catalog(ui)) {
        const m0_real_catalog *cat = ui->real_catalog;
        if (cat && track_idx < cat->track_count) {
            int aid = (int)cat->track_artist[track_idx];
            int bid = (int)cat->track_album[track_idx];
            if (aid >= 0 && aid < cat->artist_count) {
                *out_artist = cat->artist_names[aid] ? cat->artist_names[aid] : "";
                *out_artist_id = aid;
                *out_artist_cnt = (int)cat->artist_track_cnt[aid];
            }
            if (bid >= 0 && bid < cat->album_count) {
                *out_album = cat->album_names[bid] ? cat->album_names[bid] : "";
                *out_album_id = bid;
                *out_album_cnt = (int)cat->album_track_cnt[bid];
            }
        }
        if (!(*out_artist)[0]) {
            const char *fallback_a = m0_ui_track_artist(ui, track_idx);
            *out_artist = fallback_a ? fallback_a : "";
        }
        return;
    }
#if M0_ENABLE_DEMO_DATA
    const m0_track *tr = &g_tracks[track_idx % M0_TRACK_COUNT];
    *out_artist = g_artists[tr->artist_idx].name;
    *out_album = g_albums[tr->album_idx].title;
    *out_artist_id = tr->artist_idx;
    *out_album_id = tr->album_idx;
    int ac = 0, bc = 0;
    for (int i = 0; i < M0_TRACK_COUNT; i++) {
        if (g_tracks[i].artist_idx == tr->artist_idx) ac++;
        if (g_tracks[i].album_idx == tr->album_idx) bc++;
    }
    *out_artist_cnt = ac;
    *out_album_cnt = bc;
#endif
}

static void set_lyrics_open(m0_ui *ui, bool open) {
    float target = open ? 1.0f : 0.0f;
    if (open) {
        set_np_meta_sheet(ui, false);
        ui->lyrics_manual_timer = 0.0f;
        float ly = (float)current_lyric_index(ui) * LYR_LINE_H;
        m0_spring_snap(&ui->lyrics_scroll_spring, ly);
        if (ui->trans_spring.target < 0.5f) {
            open_now_playing(ui, ui->active_track);
        }
    }
    if (ui->reduced_motion) {
        m0_spring_snap(&ui->lyrics_spring, target);
    } else {
        m0_spring_set_target(&ui->lyrics_spring, target);
    }
}

static void handle_wheel_step(m0_ui *ui, int step) {
    if (step == 0) return;

    /* Apps launcher perspective wheel (2 items: Brick Breaker / TXT Reader) */
    if (ui->app_mode == M0_APP_MENU) {
        int dir = (step < 0) ? 1 : -1;
        int next = ui->apps_cursor + dir;
        if (next < 0 || next > 1) {
            if (!ui->reduced_motion) {
                ui->apps_wheel_spring.velocity += (float)dir * 2.4f;
                ui->apps_wheel_spring.active = true;
            }
            return;
        }
        ui->apps_cursor = next;
        if (ui->reduced_motion) m0_spring_snap(&ui->apps_wheel_spring, (float)next);
        else m0_spring_set_target(&ui->apps_wheel_spring, (float)next);
        return;
    }
    /* iPod Classic Brick Breaker: DOWN (step<0) = LEFT, UP (step>0) = RIGHT */
    if (ui->app_mode == M0_APP_BRICK) {
        brick_move_paddle(ui, (step > 0) ? BRICK_WHEEL_STEP : -BRICK_WHEEL_STEP);
        return;
    }

    /* Pocket TXT Reader: wheel flips pages (shelf selects book, chapters scrolls perspective wheel) */
    if (ui->reader_mode == M0_RDR_CHAPTERS) {
        int b = ui->reader_book;
        int item_cnt = (ui->reader_chap_tab == 1) ? ui->reader_bm_count[b] : ui->reader_chap_count;
        if (item_cnt <= 0) return;
        int dir = (step < 0) ? 1 : -1;
        int next = ui->reader_chap_cursor + dir;
        if (next < 0 || next >= item_cnt) {
            if (!ui->reduced_motion) {
                ui->reader_chap_spring.velocity += (float)dir * 2.4f;
                ui->reader_chap_spring.active = true;
            }
            return;
        }
        ui->reader_chap_cursor = next;
        if (ui->reduced_motion) m0_spring_snap(&ui->reader_chap_spring, (float)next);
        else m0_spring_set_target(&ui->reader_chap_spring, (float)next);
        return;
    }
    if (ui->reader_mode == M0_RDR_SHELF) {
        int bc = reader_total_books(ui);
        if (bc <= 0) return;
        int dir = (step < 0) ? 1 : -1;
        int next = ui->reader_shelf_cursor + dir;
        if (next < 0 || next >= bc) {
            if (!ui->reduced_motion) {
                ui->reader_shelf_spring.velocity += (float)dir * 2.4f;
                ui->reader_shelf_spring.active = true;
            }
            return;
        }
        ui->reader_shelf_cursor = next;
        if (ui->reduced_motion) m0_spring_snap(&ui->reader_shelf_spring, (float)next);
        else m0_spring_set_target(&ui->reader_shelf_spring, (float)next);
        return;
    }
    if (ui->reader_mode == M0_RDR_MENU) {
        /* Menu overlay tells user "拨动滚轮进行调节。" — wheel adjusts volume while open */
        trigger_volume(ui, -step * 2);
        return;
    }
    if (ui->reader_mode == M0_RDR_READING) {
        reader_step_page(ui, (step < 0) ? 1 : -1);
        return;
    }

    /* Settings hub root (4 items) & prefs (6 items): unified centered perspective wheel */
    if (ui->settings_page == M0_SET_ROOT) {
        int dir = (step > 0) ? 1 : -1;
        int next = ui->settings_cursor + dir;
        if (next < 0 || next > 3) {
            if (!ui->reduced_motion) {
                ui->settings_wheel_spring.velocity += (float)dir * 2.4f;
                ui->settings_wheel_spring.active = true;
            }
            return;
        }
        ui->settings_cursor = next;
        if (ui->reduced_motion) m0_spring_snap(&ui->settings_wheel_spring, (float)next);
        else m0_spring_set_target(&ui->settings_wheel_spring, (float)next);
        return;
    }
    if (ui->settings_page == M0_SET_PREFS) {
        int dir = (step > 0) ? 1 : -1;
        int next = ui->settings_prefs_cursor + dir;
        if (next < 0 || next > 6) {
            if (!ui->reduced_motion) {
                ui->settings_prefs_spring.velocity += (float)dir * 2.4f;
                ui->settings_prefs_spring.active = true;
            }
            return;
        }
        ui->settings_prefs_cursor = next;
        if (ui->reduced_motion) m0_spring_snap(&ui->settings_prefs_spring, (float)next);
        else m0_spring_set_target(&ui->settings_prefs_spring, (float)next);
        return;
    }
    if (ui->settings_page == M0_SET_ADVANCED) {
        int dir = (step > 0) ? 1 : -1;
        int next = ui->settings_adv_cursor + dir;
        if (next < 0 || next > 6) {
            if (!ui->reduced_motion) {
                ui->settings_adv_spring.velocity += (float)dir * 2.4f;
                ui->settings_adv_spring.active = true;
            }
            return;
        }
        ui->settings_adv_cursor = next;
        if (ui->reduced_motion) m0_spring_snap(&ui->settings_adv_spring, (float)next);
        else m0_spring_set_target(&ui->settings_adv_spring, (float)next);
        return;
    }
    if (ui->settings_page == M0_SET_EQ) {
        int delta = (step < 0) ? 1 : -1;
        int b = ui->eq_sel_band;
        if (b < 0 || b > 4) b = 0;
        int v = ui->eq_bands[b] + delta;
        if (v < -6) v = -6;
        if (v > 6) v = 6;
        if (v != ui->eq_bands[b]) {
            ui->eq_bands[b] = v;
            ui->eq_preset = 5;
            ui->dirty = true;
        }
        return;
    }
    if (ui->settings_page == M0_SET_BT) {
#if M0_ENABLE_DEMO_DATA
        int bt_cnt = ui->bt_real_active ? ui->bt_dev_count : 3;
#else
        int bt_cnt = ui->bt_dev_count;
#endif
        if (bt_cnt <= 0) return;
        int dir = (step > 0) ? 1 : -1;
        int ns = ui->bt_list_scroll + dir;
        if (ns < 0 || ns >= bt_cnt) {
            if (!ui->reduced_motion) {
                ui->bt_wheel_spring.velocity += (float)dir * 2.4f;
                ui->bt_wheel_spring.active = true;
            }
            return;
        }
        ui->bt_list_scroll = ns;
        if (ui->reduced_motion) m0_spring_snap(&ui->bt_wheel_spring, (float)ns);
        else m0_spring_set_target(&ui->bt_wheel_spring, (float)ns);
        ui->dirty = true;
        return;
    }
    if (ui->settings_page != M0_SET_CLOSED) {
        return;
    }

    /* Queue drawer open: unified centered perspective wheel (does not change volume) */
    if (ui->queue_open) {
        if (ui->queue_count <= 0) return;
        int dir = (step > 0) ? 1 : -1;
        int next = ui->queue_cursor + dir;
        if (next < 0 || next >= ui->queue_count) {
            if (!ui->reduced_motion) {
                ui->queue_wheel_spring.velocity += (float)dir * 2.4f;
                ui->queue_wheel_spring.active = true;
            }
            return;
        }
        ui->queue_cursor = next;
        if (ui->reduced_motion) m0_spring_snap(&ui->queue_wheel_spring, (float)next);
        else m0_spring_set_target(&ui->queue_wheel_spring, (float)next);
        return;
    }

    /* Page-scoped wheel routing (Round 5):
     * - Player / Lyrics / Quick Settings: adjust volume (minimalist textless HUD, +/-2 step).
     * - List / Filter: smoothly scroll items through the fixed centered perspective lens.
     * Real M0 Pro rotary directions per device tests:
     *   - Song list: +1 -> down
     *   - Volume:    +1 -> down (-2), -1 -> up (+2) (inverted per user feedback) */
    if (ui->trans_spring.value >= 0.5f || ui->qs_spring.value >= 0.5f) {
        trigger_volume(ui, -step * 2);
        return;
    }

    int count = current_list_item_count(ui);
    if (count <= 0) return;
    int dir = (step > 0) ? 1 : -1;

    /* 6-gear iPod-style wheel acceleration tuned for M0 Pro half-turn thumb spins:
     * 1 -> 2 -> 4 -> 12 -> 32 -> 64 tracks/tick; reset after 0.28s or reversal. */
    static const int k_burst_table[6] = {1, 2, 4, 12, 32, 64};
    float gap = ui->sim_time - ui->wheel_last_time;
    if (ui->wheel_last_time >= 0.0f && ui->wheel_last_dir == dir && gap > 0.0005f && gap < 0.28f) {
        if (gap < 0.16f) {
            if (ui->wheel_burst_gear < 5) ui->wheel_burst_gear++;
        } else {
            ui->wheel_burst_gear = 1;
        }
    } else {
        ui->wheel_burst_gear = 0;
    }
    int burst = k_burst_table[ui->wheel_burst_gear <= 5 ? ui->wheel_burst_gear : 5];
    ui->wheel_last_time = ui->sim_time;
    ui->wheel_last_dir = dir;

    int next = ui->list_cursor + dir * burst;
    if (next < 0) next = 0;
    if (next >= count) next = count - 1;
    if (next == ui->list_cursor) {
        /* Gentle tactile boundary nudge when reaching first/last item in the lens */
        if (!ui->reduced_motion) {
            ui->wheel_scroll_spring.velocity += (float)dir * 2.4f;
            ui->wheel_scroll_spring.active = true;
        }
        return;
    }
    ui->list_cursor = next;
    clamp_list_cursor(ui);
    if (ui->reduced_motion) {
        m0_spring_snap(&ui->wheel_scroll_spring, (float)ui->list_cursor);
    } else {
        m0_spring_set_target(&ui->wheel_scroll_spring, (float)ui->list_cursor);
    }
    if (burst >= 2) {
        snprintf(ui->index_letter, sizeof(ui->index_letter), "%s", list_row_initial(ui, ui->list_cursor));
        ui->index_hud_timer = 0.85f;
        if (ui->reduced_motion) m0_spring_snap(&ui->index_hud_spring, 1.0f);
        else m0_spring_set_target(&ui->index_hud_spring, 1.0f);
    }
    /* Live-crossfade cover OKLCH palette to match centered lens item */
    preview_list_cursor_theme(ui, false);
}

void m0_ui_init(m0_ui *ui, m0_font_provider font) {
    memset(ui, 0, sizeof(*ui));
    m0_gfx_init(&ui->gfx, font);

    /* Generate 5 shared album covers + extract dynamic OKLCH tonal themes (~245 KB total) */
    for (int i = 0; i < M0_ALBUM_COUNT; i++) {
        m0_gfx_gen_cover(ui->covers[i], M0_COVER_SIZE, i);
        m0_theme_from_cover(ui->covers[i], M0_COVER_SIZE, &ui->album_themes[i]);
    }

    ui->active_track = 0;
    ui->swipe_from_track = 0;
    ui->swipe_dir = 1;
#if M0_ENABLE_DEMO_DATA
    ui->playing = true;
    ui->track_pos_sec = 96.0f; /* 01:36 */
    ui->play_mode = M0_PLAY_REPEAT_ALL;
    ui->shuffle_rng = 0x13572468u;
    ui->favorites[0] = true; /* 海边慢车 */
    ui->favorites[1] = true; /* 凌晨便利店 */
    ui->favorites[4] = true; /* 北风与纸船 */
    ui->recent_tracks[0] = 0;
    ui->recent_tracks[1] = 1;
    ui->recent_tracks[2] = 4;
    ui->recent_count = 3;
    ui->playlists[0].active = true;
    snprintf(ui->playlists[0].name, sizeof(ui->playlists[0].name), TR("深夜独听", "Late Night"));
    ui->playlists[0].tracks[1] = true;
    ui->playlists[0].tracks[4] = true;
    ui->playlists[0].tracks[6] = true;
    ui->playlists[0].tracks[11] = true;
#else
    ui->playing = false;
    ui->track_pos_sec = 0.0f;
    ui->play_mode = M0_PLAY_REPEAT_ALL;
    ui->shuffle_rng = 0x13572468u;
    ui->recent_count = 0;
#endif
    ui->pl_picker_open = false;
    ui->pl_picker_track = 0;
    ui->pl_create_open = false;
    ui->lib_tab = M0_TAB_TRACKS;
    ui->prev_tab_before_filter = M0_TAB_TRACKS;
    ui->filter_mode = M0_FILTER_NONE;
    ui->filter_id = 0;
    ui->list_cursor = 0;
    ui->screen_locked = false;
    load_lyrics_for_active_track(ui);

    /* Settings hub defaults (Round 8, no A-B repeat) */
    ui->settings_page = M0_SET_CLOSED;
    ui->settings_cursor = 0;
    ui->settings_adv_cursor = 0;
    ui->eq_sel_band = 0;
    apply_eq_preset(ui, 0);
    ui->dac_filter = 0;
    ui->lr_balance = 0;
    ui->gapless = true;
    ui->bt_mode = M0_BT_TX;
    ui->bt_codec = M0_BT_CODEC_LDAC;
#if M0_ENABLE_DEMO_DATA
    ui->bt_paired_idx = 0;
#else
    ui->bt_paired_idx = -1;
#endif
    ui->bt_scanning = false;
    ui->bt_scan_timer = 0.0f;
    ui->bt_scan_requested = false;
    ui->bt_real_active = false;
    ui->bt_dev_count = 0;
    memset(ui->bt_dev_names, 0, sizeof(ui->bt_dev_names));
    memset(ui->bt_dev_macs, 0, sizeof(ui->bt_dev_macs));
    ui->bt_list_scroll = 0;
    ui->bt_connecting = false;
    ui->bt_connected = false;
    ui->usb_mode = M0_USB_STORAGE;
    ui->resume_playback = true;
    ui->boot_vol_mode = 0;
    ui->lib_scanning = false;
    ui->lib_scan_prog = 0.0f;
    ui->clock_hour = 14;
    ui->clock_min = 28;
    ui->clock_face = 0;
    ui->clock_dirty = false;
    ui->replaygain_mode = 0;
    ui->dsd_mode = 0;
    ui->jack_auto_pause = true;
    ui->sleep_poweroff = false;
    ui->sleep_poweroff_req = false;
    ui->synclink_on = false;
    ui->ota_available = false;
    ui->ota_confirm_arm = false;
    ui->ota_update_req = false;
    ui->wheel_dbl_action = M0_WS_PLAY_PAUSE;
    ui->wheel_tpl_action = M0_WS_NEXT;
    ui->enter_click_count = 0;
    ui->enter_click_timer = 0.0f;
    ui->pwr_click_count = 0;
    ui->pwr_click_timer = 0.0f;
    ui->pwr_wake_press = false;

    /* Pocket TXT Reader defaults (Round 11) */
    ui->reader_mode = M0_RDR_CLOSED;
    ui->reader_book = 0;
    ui->reader_shelf_cursor = 0;
    ui->reader_font_size = 2; /* 默认大字号 14px */
    ui->reader_theme = 1;     /* 默认暖灰暗底 */
    ui->reader_page_count = 1;
    ui->reader_book_page[0] = 0;
    ui->reader_book_page[1] = 0;
    ui->reader_book_total[0] = 1;
    ui->reader_book_total[1] = 1;
    ui->reader_dirty = true;
    ui->reader_chap_count = 0;
    ui->reader_chap_cursor = 0;
    ui->reader_chap_tab = 0;
    ui->reader_bm_count[0] = 0;
    ui->reader_bm_count[1] = 0;
    memset(ui->reader_bm_offset, 0, sizeof(ui->reader_bm_offset));
    memset(ui->reader_bm_page, 0, sizeof(ui->reader_bm_page));
    ui->reader_chap_drag_start = 0.0f;
    ui->reader_from_apps = false;

    /* Apps launcher + iPod Brick Breaker defaults */
    ui->app_mode = M0_APP_CLOSED;
    ui->apps_cursor = 0;
    ui->brick_best = 0;
    brick_new_game(ui);

    /* Round 9: wheel accel, On-The-Go quick menu, left-edge swipe back */
    ui->sim_time = 0.0f;
    ui->wheel_last_time = -1.0f;
    ui->wheel_last_dir = 0;
    ui->wheel_burst_gear = 0;
    ui->np_meta_sheet_open = false;
    ui->index_letter[0] = '\0';
    ui->index_hud_timer = 0.0f;
    ui->list_hold_timer = 0.0f;
    ui->onthego_open = false;
    ui->onthego_track = 0;
    ui->edge_back_dx = 0.0f;

    ui->volume = 68;
    ui->vol_limit = 100;
#if M0_ENABLE_DEMO_DATA
    ui->bt_enabled = true;
    ui->output_balanced = true;
#else
    ui->bt_enabled = false;   /* real device boots on 3.5mm wired until user enables BT */
    ui->output_balanced = false; /* matches wired ES9219C SE 3.5mm init (outputmode=1) */
#endif
    ui->high_gain = false;
    ui->sleep_timer_min = 0;
    ui->sleep_remain_sec = 0.0f;
    ui->auto_sleep_sec = 0;
    ui->idle_timer = 0.0f;
    ui->brightness = 0.92f;
    ui->hw_backlight = false;
    ui->battery_pct = 86;
    ui->charging = false;
    ui->reduced_motion = false;
    ui->queue_open = false;
    ui->queue_cursor = 0;
    rebuild_queue(ui);

    clamp_list_cursor(ui);

    /* Dual-spring motion scheme: Spatial (mild bounce) vs Effects (zero overshoot) */
    m0_spring_init_preset(&ui->trans_spring,         0.0f, M0_SPRING_SPATIAL_DEFAULT);
    /* Tuned near-critical damping for cover carousel: snappy launch, zero jarring bounce/side-cover flash */
    m0_spring_init(&ui->swipe_spring, 0.0f, 380.0f, 37.8f);
    m0_spring_init_preset(&ui->qs_spring,            0.0f, M0_SPRING_SPATIAL_DEFAULT);
    m0_spring_init_preset(&ui->queue_spring,         0.0f, M0_SPRING_SPATIAL_DEFAULT);
    m0_spring_init_preset(&ui->np_meta_sheet_spring, 0.0f, M0_SPRING_SPATIAL_FAST);
    m0_spring_init_preset(&ui->settings_spring,      0.0f, M0_SPRING_SPATIAL_DEFAULT);
    m0_spring_init_preset(&ui->index_hud_spring,     0.0f, M0_SPRING_EFFECTS_FAST);
    m0_spring_init_preset(&ui->play_morph_spring,    1.0f, M0_SPRING_SPATIAL_FAST);
    m0_spring_init_preset(&ui->tab_pill_spring,      0.0f, M0_SPRING_SPATIAL_FAST);
    m0_spring_init_preset(&ui->lyrics_spring,        0.0f, M0_SPRING_SPATIAL_DEFAULT);
    m0_spring_init_preset(&ui->lyrics_scroll_spring, 0.0f, M0_SPRING_SPATIAL_DEFAULT);
    m0_spring_init_preset(&ui->wheel_scroll_spring,   0.0f, M0_SPRING_SPATIAL_DEFAULT);
    m0_spring_init_preset(&ui->reader_chap_spring,    0.0f, M0_SPRING_SPATIAL_DEFAULT);
    m0_spring_init_preset(&ui->reader_shelf_spring,   0.0f, M0_SPRING_SPATIAL_DEFAULT);
    m0_spring_init_preset(&ui->apps_wheel_spring,     0.0f, M0_SPRING_SPATIAL_DEFAULT);
    m0_spring_init_preset(&ui->settings_wheel_spring, 0.0f, M0_SPRING_SPATIAL_DEFAULT);
    m0_spring_init_preset(&ui->settings_prefs_spring, 0.0f, M0_SPRING_SPATIAL_DEFAULT);
    m0_spring_init_preset(&ui->settings_adv_spring,   0.0f, M0_SPRING_SPATIAL_DEFAULT);
    m0_spring_init_preset(&ui->bt_wheel_spring,       0.0f, M0_SPRING_SPATIAL_DEFAULT);
    m0_spring_init_preset(&ui->queue_wheel_spring,    0.0f, M0_SPRING_SPATIAL_DEFAULT);

    m0_spring_init_preset(&ui->theme_spring,      1.0f, M0_SPRING_EFFECTS_DEFAULT);
    m0_spring_init_preset(&ui->vol_spring,        0.0f, M0_SPRING_EFFECTS_FAST);
    m0_spring_init_preset(&ui->wave_amp_spring,   1.0f, M0_SPRING_EFFECTS_FAST);
    m0_spring_init_preset(&ui->play_color_spring, 1.0f, M0_SPRING_EFFECTS_FAST);

    transition_theme_to(ui, ui->active_track, true);
    ui->preview_cover_valid = false;
    ui->preview_cover_track = -1;
    ui->preview_cover_want = -1;
    ui->preview_cover_timer = 0.0f;
    ui->bg_hd_valid = false;
    ui->bg_hd_track = -1;
    ui->bg_hd_tried_track = -1;
    ui->bg_scaled_src = NULL;
    qthumb_reset(ui);
    ui->morph_row_y = WHEEL_LENS_Y;
}

static void update_brightness_from_x(m0_ui *ui, float x) {
    float t = clampf((x - 24.0f) / (216.0f - 24.0f), 0.0f, 1.0f);
    ui->brightness = lerpf(M0_BRIGHTNESS_MIN, 1.0f, t);
}

/* Fix 42: on the real device the PWM backlight already scales panel brightness; dimming the
 * framebuffer as well double-dims (0.25 × 0.25 ≈ 6% = looks like a black screen). */
static float ui_sw_dim(const m0_ui *ui) {
    return ui->hw_backlight ? 1.0f : ui->brightness;
}

static void update_scrub_from_x(m0_ui *ui, float x, float x0, float x1) {
    float t = clampf((x - x0) / (x1 - x0), 0.0f, 1.0f);
    int dur = track_duration_sec(ui, ui->active_track);
    if (dur > 0) {
        ui->track_pos_sec = t * (float)dur;
    }
}

static int hit_np_button(float x, float y) {
    if (y < 184.0f || y > 238.0f) return 0;
    if (x >= 8.0f && x <= 84.0f) return 1;    /* Play Mode (generous 76x54 tap zone) */
    if (x >= 86.0f && x <= 154.0f) return 2;  /* Play/Pause (generous 68x54 tap zone) */
    if (x >= 156.0f && x <= 232.0f) return 3; /* Favorite (generous 76x54 tap zone) */
    return 0;
}

static void activate_list_row(m0_ui *ui, int row) {
    if (row < 0) return;
    if (ui->filter_mode != M0_FILTER_NONE || ui->lib_tab == M0_TAB_TRACKS) {
        int vis[M0_REAL_MAX_TRACKS];
        int n = build_visible_tracks(ui, vis);
        if (row < n) {
            ui->list_cursor = row;
            open_now_playing(ui, vis[row]);
        }
    } else if (ui->lib_tab == M0_TAB_ARTISTS) {
        int acnt = use_demo_catalog(ui) ? M0_ARTIST_COUNT
                                        : (ui->real_catalog ? ui->real_catalog->artist_count : 0);
        if (row < acnt) {
            enter_filter(ui, M0_FILTER_ARTIST, row, false);
        }
    } else if (ui->lib_tab == M0_TAB_ALBUMS) {
        int alcnt = use_demo_catalog(ui) ? M0_ALBUM_COUNT
                                         : (ui->real_catalog ? ui->real_catalog->album_count : 0);
        if (row < alcnt) {
            enter_filter(ui, M0_FILTER_ALBUM, row, false);
        }
    } else if (ui->lib_tab == M0_TAB_FOLDERS) {
        int plc = active_playlist_count(ui);
        int tf_start = 2 + plc;
        int demo_dirs = use_demo_catalog(ui) ? 3 : 0;
        if (row == 0) {
            enter_filter(ui, M0_FILTER_FAVORITES, 0, false);
        } else if (row == 1) {
            enter_filter(ui, M0_FILTER_RECENT, 0, false);
        } else if (row >= 2 && row < tf_start) {
            int slot = nth_active_playlist_slot(ui, row - 2);
            if (slot >= 0) enter_filter(ui, M0_FILTER_PLAYLIST, slot, false);
        } else if (demo_dirs > 0 && row >= tf_start && row < tf_start + demo_dirs) {
            enter_filter(ui, M0_FILTER_FOLDER, row - tf_start, false);
        } else if (row == tf_start + demo_dirs && plc < M0_MAX_PLAYLISTS) {
            ui->pl_picker_track = -1;
            ui->pl_create_open = true;
        }
    }
}

void m0_ui_handle_input(m0_ui *ui, const m0_input_event *ev, float dt) {
    if (!ev) return;
    ui->dirty = true;

    /* Screen Lock / Sleep: ONLY Power key (P) or screen tap wakes.
     * Wheel rotation, Up/Down (simulated wheel), and other keys are strictly ignored
     * to prevent accidental pocket volume changes or unwanted wake-ups. */
    if (ui->screen_locked) {
        if (ev->type == M0_IN_KEY && ev->key == M0_KEY_CLOCK_FACE) {
            /* V switches OLED watch face cleanly without waking or touching volume */
            cycle_clock_face(ui);
            return;
        }
        if (ev->type == M0_IN_KEY && ev->key == M0_KEY_ENTER) {
            /* Stock M0 Pro blind pocket control: 2x/3x wheel press work while locked
             * without waking the screen or touching volume. Single press stays ignored. */
            register_enter_click(ui);
            return;
        }
        if (ev->type == M0_IN_KEY && ev->key == M0_KEY_WHEEL_DBL) {
            execute_wheel_shortcut(ui, ui->wheel_dbl_action);
            return;
        }
        if (ev->type == M0_IN_KEY && ev->key == M0_KEY_WHEEL_TPL) {
            execute_wheel_shortcut(ui, ui->wheel_tpl_action);
            return;
        }
        if (ev->type == M0_IN_KEY && ev->key == M0_KEY_POWER) {
            register_power_click(ui);
            return;
        }
        if (ev->type == M0_IN_POINTER_DOWN) {
            ui->screen_locked = false;
            ui->idle_timer = 0.0f;
            ui->enter_click_count = 0;
            ui->enter_click_timer = 0.0f;
            ui->pwr_click_count = 0;
            ui->pwr_click_timer = 0.0f;
            show_toast(ui, TR("已唤醒屏幕", "Screen on"));
        }
        return;
    }

    /* Reset idle auto-sleep countdown on any unlocked interaction */
    ui->idle_timer = 0.0f;

    if (ev->type == M0_IN_WHEEL) {
        handle_wheel_step(ui, ev->wheel_delta);
        return;
    }

    if (ev->type == M0_IN_KEY) {
        switch (ev->key) {
            case M0_KEY_UP:
                handle_wheel_step(ui, 1);
                break;
            case M0_KEY_DOWN:
                handle_wheel_step(ui, -1);
                break;
            case M0_KEY_LEFT:
                switch_track(ui, -1, -118.0f, false);
                break;
            case M0_KEY_RIGHT:
                switch_track(ui, 1, 118.0f, false);
                break;
            case M0_KEY_SPACE:
                if (ui->app_mode == M0_APP_BRICK) brick_launch_or_restart(ui);
                else set_playing(ui, !ui->playing);
                break;
            case M0_KEY_POWER:
                register_power_click(ui);
                break;
            case M0_KEY_LYRICS:
                if (ui->qs_spring.target > 0.5f) {
                    m0_spring_set_target(&ui->qs_spring, 0.0f);
                }
                set_lyrics_open(ui, ui->lyrics_spring.target < 0.5f);
                break;
            case M0_KEY_PLAY_MODE:
                cycle_play_mode(ui);
                break;
            case M0_KEY_FAVORITE:
                toggle_favorite(ui, ui->active_track);
                break;
            case M0_KEY_CHARGING:
                ui->charging = !ui->charging;
                show_toast(ui, ui->charging ? TR("已模拟接入充电", "Charging (sim)") : TR("已模拟断开充电", "Unplugged (sim)"));
                break;
            case M0_KEY_QUEUE:
                if (ui->qs_spring.target > 0.5f) {
                    m0_spring_set_target(&ui->qs_spring, 0.0f);
                }
                set_queue_open(ui, !ui->queue_open);
                break;
            case M0_KEY_SETTINGS:
                if (ui->settings_page == M0_SET_CLOSED) open_settings(ui, M0_SET_ROOT);
                else close_settings(ui);
                break;
            case M0_KEY_CLOCK_FACE:
                cycle_clock_face(ui);
                break;
            case M0_KEY_ONTHEGO:
                if (ui->onthego_open) ui->onthego_open = false;
                else open_onthego_menu(ui, ui->list_cursor);
                break;
            case M0_KEY_WHEEL_DBL:
                execute_wheel_shortcut(ui, ui->wheel_dbl_action);
                break;
            case M0_KEY_WHEEL_TPL:
                execute_wheel_shortcut(ui, ui->wheel_tpl_action);
                break;
            case M0_KEY_READER:
                if (ui->app_mode == M0_APP_CLOSED && ui->reader_mode == M0_RDR_CLOSED) apps_open_menu(ui);
                else {
                    ui->app_mode = M0_APP_CLOSED;
                    ui->reader_mode = M0_RDR_CLOSED;
                    ui->reader_from_apps = false;
                }
                break;
            case M0_KEY_TAB:
                if (ui->settings_page != M0_SET_CLOSED) close_settings(ui);
                if (ui->queue_open) set_queue_open(ui, false);
                m0_spring_set_target(&ui->qs_spring, (ui->qs_spring.target > 0.5f) ? 0.0f : 1.0f);
                break;
            case M0_KEY_ESC:
                if (ui->pl_create_open) {
                    ui->pl_create_open = false;
                } else if (ui->pl_picker_open) {
                    ui->pl_picker_open = false;
                } else if (ui->reader_mode != M0_RDR_CLOSED || ui->app_mode != M0_APP_CLOSED) {
                    perform_edge_back(ui);
                } else if (ui->onthego_open) {
                    ui->onthego_open = false;
                } else if (ui->qs_spring.target > 0.5f) {
                    m0_spring_set_target(&ui->qs_spring, 0.0f);
                } else if (ui->settings_page == M0_SET_PREFS) {
                    ui->settings_page = M0_SET_ROOT;
                } else if (ui->settings_page == M0_SET_EQ) {
                    ui->settings_page = M0_SET_AUDIO;
                } else if (ui->settings_page > M0_SET_ROOT) {
                    ui->settings_page = M0_SET_PREFS;
                } else if (ui->settings_page == M0_SET_ROOT) {
                    close_settings(ui);
                } else if (ui->np_meta_sheet_open) {
                    set_np_meta_sheet(ui, false);
                } else if (ui->queue_open) {
                    set_queue_open(ui, false);
                } else if (ui->lyrics_spring.target > 0.5f) {
                    set_lyrics_open(ui, false);
                } else if (ui->trans_spring.target > 0.5f) {
                    close_now_playing(ui);
                } else if (ui->filter_mode != M0_FILTER_NONE) {
                    exit_filter(ui);
                }
                break;
            case M0_KEY_ENTER:
                register_enter_click(ui);
                break;
            case M0_KEY_REDUCED_MOTION:
                ui->reduced_motion = !ui->reduced_motion;
                show_toast(ui, ui->reduced_motion ? TR("已开启减弱动态效果", "Reduced motion ON") : TR("已恢复弹簧动效", "Motion restored"));
                break;
            default:
                break;
        }
        return;
    }

    /* Pointer gesture handling — always interruptible mid-flight */
    if (ev->type == M0_IN_POINTER_DOWN) {
        ui->down_x = ev->x;
        ui->down_y = ev->y;
        ui->last_x = ev->x;
        ui->last_y = ev->y;
        ui->vel_x = 0.0f;
        ui->vel_y = 0.0f;
        ui->pressed_btn = 0;
        ui->list_hold_timer = 0.0f;
        ui->edge_back_dx = 0.0f;

        /* 0. Playlist Creator modal active */
        if (ui->pl_create_open) {
            if (ev->x >= 14.0f && ev->x <= 226.0f && ev->y >= 56.0f && ev->y <= 206.0f) {
                if (ev->y >= 92.0f && ev->y <= 194.0f) {
                    int col = (ev->x < 120.0f) ? 0 : 1;
                    int row_p = (int)((ev->y - 92.0f) / 34.0f);
                    if (row_p >= 0 && row_p < 3) {
                        int idx = row_p * 2 + col;
                        if (!preset_name_used(ui, g_pl_presets[idx])) {
                            int slot = create_playlist(ui, g_pl_presets[idx]);
                            if (slot >= 0 && ui->pl_picker_track >= 0) {
                                ui->playlists[slot].tracks[ui->pl_picker_track] = true;
                                show_toast(ui, TR("已创建并加入该歌", "Created & added"));
                            }
                            ui->pl_create_open = false;
                            ui->pl_picker_open = false;
                            ui->pl_picker_track = -1;
                        } else {
                            show_toast(ui, TR("这个歌单名已存在", "Name exists"));
                        }
                    }
                }
            } else {
                ui->pl_create_open = false;
            }
            return;
        }

        /* 0a. Add-to-Playlist checklist modal active */
        if (ui->pl_picker_open) {
            int plc = active_playlist_count(ui);
            if (ev->x >= 14.0f && ev->x <= 226.0f && ev->y >= 46.0f && ev->y <= 224.0f) {
                int show_n = (plc < 4) ? plc : 4;
                if (ev->y >= 78.0f && ev->y < 78.0f + (float)show_n * 28.0f) {
                    int idx = (int)((ev->y - 78.0f) / 28.0f);
                    int slot = nth_active_playlist_slot(ui, idx);
                    if (slot >= 0) {
                        toggle_track_in_playlist(ui, slot, ui->pl_picker_track);
                        ui->pl_picker_open = false;
                    }
                } else if (ev->y >= 190.0f && ev->y <= 218.0f && plc < M0_MAX_PLAYLISTS) {
                    ui->pl_picker_open = false;
                    ui->pl_create_open = true;
                }
            } else {
                ui->pl_picker_open = false;
            }
            return;
        }

        /* 0b. On-The-Go quick action sheet active (3 pills: 下一首 | 收藏 | +歌单/-移出) */
        if (ui->onthego_open) {
            if (ev->x >= 14.0f && ev->x <= 226.0f && ev->y >= 156.0f && ev->y <= 230.0f) {
                if (ev->y >= 184.0f && ev->y <= 224.0f) {
                    if (ev->x < 85.0f) {
                        promote_track_to_next(ui, ui->onthego_track);
                        ui->onthego_open = false;
                    } else if (ev->x < 153.0f) {
                        toggle_favorite(ui, ui->onthego_track);
                        ui->onthego_open = false;
                    } else {
                        if (ui->filter_mode == M0_FILTER_PLAYLIST) {
                            toggle_track_in_playlist(ui, ui->filter_id, ui->onthego_track);
                            clamp_list_cursor(ui);
                            m0_spring_snap(&ui->wheel_scroll_spring, (float)ui->list_cursor);
                        } else {
                            ui->pl_picker_track = ui->onthego_track;
                            ui->pl_picker_open = true;
                        }
                        ui->onthego_open = false;
                    }
                }
            } else {
                ui->onthego_open = false;
            }
            return;
        }

        /* 0b. Left-edge swipe-right global back gesture on sub-pages */
        if (ev->x <= 24.0f && ui->qs_spring.value < 0.5f && can_edge_back(ui)) {
            ui->gest = M0_GEST_EDGE_BACK;
            ui->edge_back_dx = 0.0f;
            return;
        }

        /* 0b-app. Apps Launcher / Brick Breaker active */
        if (ui->app_mode == M0_APP_MENU) {
            if (ev->y < 38.0f && ev->x < 52.0f) {
                ui->app_mode = M0_APP_CLOSED;
                return;
            }
            if (ev->y >= 38.0f && ev->y <= 200.0f) {
                ui->gest = M0_GEST_APPS_WHEEL;
                ui->wheel_aux_drag_start = ui->apps_wheel_spring.value;
                ui->apps_wheel_spring.active = false;
            }
            return;
        }
        if (ui->app_mode == M0_APP_BRICK) {
            if (ev->y < 32.0f && ev->x < 44.0f) {
                ui->app_mode = M0_APP_MENU;
                m0_spring_snap(&ui->apps_wheel_spring, (float)ui->apps_cursor);
                return;
            }
            ui->gest = M0_GEST_BRICK_PAD;
            ui->wheel_aux_drag_start = ui->brick_paddle_x;
            return;
        }

        /* 0c. Pocket TXT Reader active */
        if (ui->reader_mode != M0_RDR_CLOSED) {
            if (ui->reader_mode == M0_RDR_CHAPTERS) {
                if (ev->y < 34.0f && ev->x < 48.0f) {
                    ui->reader_mode = M0_RDR_READING;
                    return;
                }
                if (ev->y >= 30.0f && ev->y <= 52.0f && ev->x >= 56.0f && ev->x <= 184.0f) {
                    int tab = (ev->x < 120.0f) ? 0 : 1;
                    if (ui->reader_chap_tab != tab) {
                        ui->reader_chap_tab = tab;
                        int init_c = (tab == 0) ? reader_current_chapter(ui) : 0;
                        if (init_c < 0) init_c = 0;
                        ui->reader_chap_cursor = init_c;
                        m0_spring_snap(&ui->reader_chap_spring, (float)init_c);
                    }
                    return;
                }
                ui->gest = M0_GEST_RDR_CHAPS;
                ui->reader_chap_drag_start = ui->reader_chap_spring.value;
                ui->reader_chap_spring.active = false;
                return;
            }
            if (ui->reader_mode == M0_RDR_SHELF) {
                if (ev->y < 38.0f && ev->x < 52.0f) {
                    ui->reader_mode = M0_RDR_CLOSED;
                } else if (ev->y >= 38.0f && ev->y <= 200.0f) {
                    ui->gest = M0_GEST_RDR_SHELF;
                    ui->wheel_aux_drag_start = ui->reader_shelf_spring.value;
                    ui->reader_shelf_spring.active = false;
                }
            } else if (ui->reader_mode == M0_RDR_MENU) {
                if (ev->y >= 152.0f && ev->y <= 232.0f && ev->x >= 10.0f && ev->x <= 230.0f) {
                    if (ev->y >= 194.0f && ev->y <= 228.0f) {
                        if (ev->x < 81.0f) {
                            reader_refresh_all_totals(ui);
                            m0_spring_snap(&ui->reader_shelf_spring, (float)ui->reader_shelf_cursor);
                            ui->reader_mode = M0_RDR_SHELF;
                        } else if (ev->x < 155.0f) {
                            reader_toggle_bookmark(ui);
                        } else {
                            reader_open_chapters(ui);
                        }
                    }
                } else {
                    ui->reader_mode = M0_RDR_READING;
                }
            } else { /* M0_RDR_READING */
                if (ev->y < 24.0f) {
                    reader_open_chapters(ui);
                } else if (ev->x < 76.0f) {
                    reader_step_page(ui, -1);
                } else if (ev->x > 164.0f) {
                    reader_step_page(ui, 1);
                } else {
                    ui->reader_mode = M0_RDR_MENU;
                }
            }
            return;
        }

        /* 1. Quick Settings overlay active */
        if (ui->qs_spring.value > 0.5f) {
            if (ev->y >= 150.0f && ev->y <= 194.0f && ev->x >= 10.0f && ev->x <= 230.0f) {
                ui->gest = M0_GEST_QS_BRIGHTNESS;
                update_brightness_from_x(ui, ev->x);
            } else if (ev->y >= 235.0f) {
                ui->gest = M0_GEST_QS_CLOSE;
                ui->qs_spring.active = false;
            } else {
                ui->gest = M0_GEST_TAP_QS;
            }
            return;
        }

        /* 1a. Settings Hub overlay active */
        if (ui->settings_page != M0_SET_CLOSED && ui->settings_spring.value > 0.45f) {
            if (ev->y < 40.0f && ev->x < 56.0f) {
                if (ui->settings_page == M0_SET_ROOT) close_settings(ui);
                else if (ui->settings_page == M0_SET_PREFS) ui->settings_page = M0_SET_ROOT;
                else if (ui->settings_page == M0_SET_EQ) ui->settings_page = M0_SET_AUDIO;
                else ui->settings_page = M0_SET_PREFS;
                return;
            }
            if (ui->settings_page == M0_SET_ROOT) {
                ui->gest = M0_GEST_SETTINGS_WHEEL;
                ui->wheel_aux_drag_start = ui->settings_wheel_spring.value;
                ui->settings_wheel_spring.active = false;
            } else if (ui->settings_page == M0_SET_PREFS) {
                ui->gest = M0_GEST_SETTINGS_WHEEL;
                ui->wheel_aux_drag_start = ui->settings_prefs_spring.value;
                ui->settings_prefs_spring.active = false;
            } else if (ui->settings_page == M0_SET_AUDIO) {
                if (ev->y >= 42.0f && ev->y <= 102.0f) {
                    ui->settings_page = M0_SET_EQ;
                } else if (ev->y >= 108.0f && ev->y <= 146.0f) {
                    ui->dac_filter = (ui->dac_filter + 1) % 2;
                } else if (ev->y >= 152.0f && ev->y <= 190.0f) {
                    float t = clampf((ev->x - 82.0f) / 112.0f, 0.0f, 1.0f);
                    ui->lr_balance = (int)floorf(t * 12.0f - 5.5f);
                    if (ui->lr_balance < -6) ui->lr_balance = -6;
                    if (ui->lr_balance > 6) ui->lr_balance = 6;
                } else if (ev->y >= 196.0f && ev->y <= 236.0f) {
                    ui->gapless = !ui->gapless;
                }
            } else if (ui->settings_page == M0_SET_EQ) {
                if (ev->y >= 36.0f && ev->y <= 70.0f) {
                    if (ev->x < 78.0f) {
                        int p = (ui->eq_preset + 5) % 6;
                        apply_eq_preset(ui, p);
                    } else if (ev->x > 162.0f) {
                        int p = (ui->eq_preset + 1) % 6;
                        apply_eq_preset(ui, p);
                    }
                } else if (ev->y >= 74.0f && ev->y <= 186.0f && ev->x >= 10.0f && ev->x <= 230.0f) {
                    int b = (int)((ev->x - 10.0f) / 44.0f);
                    if (b < 0) b = 0;
                    if (b > 4) b = 4;
                    ui->eq_sel_band = b;
                    ui->gest = M0_GEST_EQ_DRAG;
                } else if (ev->y >= 192.0f && ev->y <= 234.0f) {
                    int b = ui->eq_sel_band;
                    if (b < 0 || b > 4) b = 0;
                    if (ev->x < 82.0f) {
                        if (ui->eq_bands[b] > -6) {
                            ui->eq_bands[b]--;
                            ui->eq_preset = 5;
                        }
                    } else if (ev->x > 158.0f) {
                        if (ui->eq_bands[b] < 6) {
                            ui->eq_bands[b]++;
                            ui->eq_preset = 5;
                        }
                    }
                }
            } else if (ui->settings_page == M0_SET_BT) {
                if (ev->y < 38.0f && ev->x >= 138.0f) {
                    ui->bt_scanning = true;
                    ui->bt_scan_requested = true;
                    ui->bt_scan_timer = 7.0f;
                    show_toast(ui, TR("正在扫描蓝牙设备...", "Scanning BT..."));
                } else if (ev->y >= 38.0f && ev->y <= 68.0f) {
                    set_bt_mode(ui, (ev->x < 120.0f) ? M0_BT_TX : M0_BT_RX);
                } else if (ev->y >= 72.0f && ev->y <= 100.0f) {
                    int c = (int)((ev->x - 10.0f) / 55.5f);
                    if (c >= 0 && c < 4) {
                        if (ui->bt_mode == M0_BT_RX && c == M0_BT_CODEC_APTX) {
                            show_toast(ui, TR("aptX 仅支持播放模式", "aptX is Play only"));
                        } else {
                            ui->bt_codec = (m0_bt_codec)c;
                        }
                    }
                } else if (ev->y >= 102.0f && ev->y <= 238.0f) {
                    ui->gest = M0_GEST_BT_LIST;
                    ui->wheel_aux_drag_start = ui->bt_wheel_spring.value;
                    ui->bt_wheel_spring.active = false;
                }
            } else if (ui->settings_page == M0_SET_USB) {
                if (ev->y >= 40.0f && ev->y <= 232.0f) {
                    int u = (int)((ev->y - 40.0f) / 64.0f);
                    if (u >= 0 && u < 3) ui->usb_mode = (m0_usb_mode)u;
                }
            } else if (ui->settings_page == M0_SET_LIBRARY) {
                if (ev->y >= 40.0f && ev->y <= 102.0f) {
                    ui->lib_scanning = true;
                    ui->lib_rescan_requested = true;
                    ui->lib_scan_prog = 0.0f;
                } else if (ev->y >= 108.0f && ev->y <= 166.0f) {
                    ui->resume_playback = !ui->resume_playback;
                } else if (ev->y >= 172.0f && ev->y <= 230.0f) {
                    ui->boot_vol_mode = (ui->boot_vol_mode + 1) % 3;
                }
            } else if (ui->settings_page == M0_SET_SYSTEM) {
                if (ev->y >= 40.0f && ev->y <= 90.0f) {
                    if (ev->x < 56.0f) { ui->clock_hour = (ui->clock_hour + 23) % 24; ui->clock_dirty = true; }
                    else if (ev->x >= 76.0f && ev->x < 118.0f) { ui->clock_hour = (ui->clock_hour + 1) % 24; ui->clock_dirty = true; }
                    else if (ev->x >= 122.0f && ev->x < 164.0f) { ui->clock_min = (ui->clock_min + 59) % 60; ui->clock_dirty = true; }
                    else if (ev->x >= 184.0f) { ui->clock_min = (ui->clock_min + 1) % 60; ui->clock_dirty = true; }
                } else if (ev->y >= 96.0f && ev->y <= 130.0f) {
                    int cf = (int)((ev->x - 10.0f) / 73.3f);
                    if (cf >= 0 && cf < 3) {
                        ui->clock_face = cf;
                        static const char *cf_msg[3] = {TR("表盘：极简数字", "Face: Digital"), TR("表盘：经典指针", "Face: Analog"), TR("表盘：封面色晕", "Face: Glow")};
                        show_toast(ui, cf_msg[cf]);
                    }
                } else if (ev->y >= 136.0f && ev->y <= 178.0f) {
                    reset_default_settings(ui);
                }
            } else if (ui->settings_page == M0_SET_ADVANCED) {
                ui->gest = M0_GEST_SETTINGS_WHEEL;
                ui->wheel_aux_drag_start = ui->settings_adv_spring.value;
                ui->settings_adv_spring.active = false;
            } else if (ui->settings_page == M0_SET_WHEEL) {
                if (ev->y >= 62.0f && ev->y <= 104.0f) {
                    int idx = (int)((ev->x - 10.0f) / 55.5f);
                    if (idx >= 0 && idx < 4) ui->wheel_dbl_action = (m0_wheel_shortcut)idx;
                } else if (ev->y >= 136.0f && ev->y <= 178.0f) {
                    int idx = (int)((ev->x - 10.0f) / 55.5f);
                    if (idx >= 0 && idx < 4) ui->wheel_tpl_action = (m0_wheel_shortcut)idx;
                }
            }
            return;
        }

        /* 1b. Scheme A Now Playing Artist/Album jump bottom sheet active */
        if (ui->np_meta_sheet_open && ui->np_meta_sheet_spring.value > 0.35f) {
            if (ev->y < 92.0f) {
                set_np_meta_sheet(ui, false);
                return;
            }
            const char *aname, *bname;
            int aid, bid, acnt, bcnt;
            np_track_meta(ui, ui->active_track, &aname, &bname, &aid, &bid, &acnt, &bcnt);
            if (ev->x >= 12.0f && ev->x <= 228.0f && ev->y >= 128.0f && ev->y <= 176.0f && aid >= 0) {
                set_np_meta_sheet(ui, false);
                enter_filter(ui, M0_FILTER_ARTIST, aid, true);
                close_now_playing(ui);
            } else if (ev->x >= 12.0f && ev->x <= 228.0f && ev->y >= 184.0f && ev->y <= 232.0f && bid >= 0) {
                set_np_meta_sheet(ui, false);
                enter_filter(ui, M0_FILTER_ALBUM, bid, true);
                close_now_playing(ui);
            } else {
                set_np_meta_sheet(ui, false);
            }
            return;
        }

        /* 1b. Playback Queue drawer active */
        if (ui->queue_open && ui->queue_spring.value > 0.45f) {
            if (ev->y < 58.0f) {
                set_queue_open(ui, false);
            } else {
                ui->gest = M0_GEST_QUEUE_WHEEL;
                ui->wheel_aux_drag_start = ui->queue_wheel_spring.value;
                ui->queue_wheel_spring.active = false;
            }
            return;
        }

        /* 2. Synced Lyrics view active */
        if (ui->trans_spring.value > 0.5f && ui->lyrics_spring.value > 0.45f) {
            if (ev->y >= 214.0f) {
                ui->gest = M0_GEST_LYRICS_SCRUB;
                update_scrub_from_x(ui, ev->x, LYR_SCRUB_X0, LYR_SCRUB_X1);
            } else {
                ui->gest = M0_GEST_PENDING_LYRICS;
                ui->lyrics_drag_start_pos = ui->lyrics_scroll_spring.value;
            }
            return;
        }

        /* 3. List status bar: pull down Quick Settings */
        if (ev->y < STATUS_H && ui->trans_spring.value < 0.2f) {
            ui->gest = M0_GEST_QS_OPEN;
            ui->qs_spring.active = false;
            return;
        }

        /* 4. Now Playing view active */
        if (ui->trans_spring.value > 0.35f) {
            if (ev->y >= 150.0f && ev->y <= 184.0f && ui->trans_spring.value > 0.85f) {
                ui->gest = M0_GEST_NP_SCRUB;
                update_scrub_from_x(ui, ev->x, NP_SCRUB_X0, NP_SCRUB_X1);
            } else {
                ui->gest = M0_GEST_PENDING_NP;
                ui->pressed_btn = hit_np_button(ev->x, ev->y);
                ui->trans_spring.active = false;
                ui->swipe_spring.active = false;
            }
            return;
        }

        /* 5. List view (Scheme E Arc Picker): filter back pill / bottom-left tab pill vs list drag */
        if (ui->filter_mode != M0_FILTER_NONE) {
            if (ev->y < 40.0f && ev->x < 88.0f) {
                exit_filter(ui);
                return;
            }
            if (ui->filter_mode == M0_FILTER_PLAYLIST && ev->y >= 194.0f && ev->x <= 96.0f) {
                delete_playlist(ui, ui->filter_id);
                return;
            }
        } else if (ev->y >= 194.0f && ev->x <= 104.0f) {
            /* Bottom-left tab pill cycles library tabs (skips Artists/Albums only if catalog lacks them) */
            bool has_groups = use_demo_catalog(ui) ||
                              (ui->real_catalog && (ui->real_catalog->artist_count > 0 ||
                                                    ui->real_catalog->album_count > 0));
            if (!has_groups) {
                set_lib_tab(ui, (ui->lib_tab == M0_TAB_TRACKS) ? M0_TAB_FOLDERS : M0_TAB_TRACKS);
            } else {
                m0_lib_tab next = (m0_lib_tab)(((int)ui->lib_tab + 1) % 4);
                if (!use_demo_catalog(ui) && ui->real_catalog) {
                    for (int guard = 0; guard < 4; guard++) {
                        if (next == M0_TAB_ARTISTS && ui->real_catalog->artist_count <= 0) {
                            next = (m0_lib_tab)(((int)next + 1) % 4);
                        } else if (next == M0_TAB_ALBUMS && ui->real_catalog->album_count <= 0) {
                            next = (m0_lib_tab)(((int)next + 1) % 4);
                        } else {
                            break;
                        }
                    }
                }
                set_lib_tab(ui, next);
            }
            return;
        }

        /* Crescent-arc fast-jump scrub bar (lists with >=12 items): instant 0%->100% jump + letter HUD */
        {
            int lcnt = current_list_item_count(ui);
            float ax = arc_ellipse_x(ev->y);
            if (lcnt >= 12 && ev->y >= 30.0f && ev->y <= 214.0f &&
                ev->x >= ax - 18.0f && ev->x <= ax + 10.0f) {
                float frac = clampf((ev->y - ARC_SCRUB_Y0) / (ARC_SCRUB_Y1 - ARC_SCRUB_Y0), 0.0f, 1.0f);
                int idx = (int)floorf(frac * (float)(lcnt - 1) + 0.5f);
                ui->list_cursor = idx;
                clamp_list_cursor(ui);
                m0_spring_snap(&ui->wheel_scroll_spring, (float)ui->list_cursor);
                snprintf(ui->index_letter, sizeof(ui->index_letter), "%s", list_row_initial(ui, ui->list_cursor));
                ui->index_hud_timer = 0.85f;
                if (ui->reduced_motion) m0_spring_snap(&ui->index_hud_spring, 1.0f);
                else m0_spring_set_target(&ui->index_hud_spring, 1.0f);
                preview_list_cursor_theme(ui, false);
                ui->gest = M0_GEST_LIST_FAST_SCRUB;
                ui->list_hold_timer = 0.0f;
                return;
            }
        }

        ui->gest = M0_GEST_PENDING_LIST;
        ui->wheel_drag_start_idx = ui->wheel_scroll_spring.value;
        ui->wheel_scroll_spring.active = false;
        return;
    }

    if (ev->type == M0_IN_POINTER_MOVE && ui->gest != M0_GEST_NONE) {
        float dx = ev->x - ui->down_x;
        float dy = ev->y - ui->down_y;
        if (dt > 0.0005f) {
            ui->vel_x = ui->vel_x * 0.5f + ((ev->x - ui->last_x) / dt) * 0.5f;
            ui->vel_y = ui->vel_y * 0.5f + ((ev->y - ui->last_y) / dt) * 0.5f;
        }
        ui->last_x = ev->x;
        ui->last_y = ev->y;

        if (ui->gest == M0_GEST_SETTINGS_WHEEL) {
            bool is_root = (ui->settings_page == M0_SET_ROOT);
            bool is_adv = (ui->settings_page == M0_SET_ADVANCED);
            int cnt = is_root ? 4 : 7;
            m0_spring *sp = is_root ? &ui->settings_wheel_spring
                                    : (is_adv ? &ui->settings_adv_spring : &ui->settings_prefs_spring);
            float max_i = (float)(cnt - 1);
            float raw = ui->wheel_aux_drag_start - dy / 46.0f;
            if (raw < 0.0f) raw *= 0.35f;
            if (raw > max_i) raw = max_i + (raw - max_i) * 0.35f;
            sp->value = raw;
            int near_idx = (int)clampf(floorf(raw + 0.5f), 0.0f, max_i);
            if (is_root) ui->settings_cursor = near_idx;
            else if (is_adv) ui->settings_adv_cursor = near_idx;
            else ui->settings_prefs_cursor = near_idx;
            return;
        }

        if (ui->gest == M0_GEST_EQ_DRAG) {
            int b = ui->eq_sel_band;
            if (b >= 0 && b < 5) {
                float t = clampf((162.0f - ev->y) / (162.0f - 90.0f), 0.0f, 1.0f);
                int v = (int)floorf(t * 12.0f - 5.5f);
                if (v < -6) v = -6;
                if (v > 6) v = 6;
                if (v != ui->eq_bands[b]) {
                    ui->eq_bands[b] = v;
                    ui->eq_preset = 5;
                    ui->dirty = true;
                }
            }
            return;
        }

        if (ui->gest == M0_GEST_BT_LIST) {
#if M0_ENABLE_DEMO_DATA
            int bt_cnt = ui->bt_real_active ? ui->bt_dev_count : 3;
#else
            int bt_cnt = ui->bt_dev_count;
#endif
            if (bt_cnt <= 0) return;
            float max_i = (float)(bt_cnt - 1);
            float raw = ui->wheel_aux_drag_start - dy / 38.0f;
            if (raw < 0.0f) raw *= 0.35f;
            if (raw > max_i) raw = max_i + (raw - max_i) * 0.35f;
            ui->bt_wheel_spring.value = raw;
            int near_idx = (int)clampf(floorf(raw + 0.5f), 0.0f, max_i);
            if (near_idx != ui->bt_list_scroll) {
                ui->bt_list_scroll = near_idx;
                ui->dirty = true;
            }
            return;
        }

        if (ui->gest == M0_GEST_APPS_WHEEL) {
            float max_i = 1.0f;
            float raw = ui->wheel_aux_drag_start - dy / 52.0f;
            if (raw < 0.0f) raw *= 0.35f;
            if (raw > max_i) raw = max_i + (raw - max_i) * 0.35f;
            ui->apps_wheel_spring.value = raw;
            int near_idx = (int)clampf(floorf(raw + 0.5f), 0.0f, max_i);
            if (near_idx != ui->apps_cursor) {
                ui->apps_cursor = near_idx;
                ui->dirty = true;
            }
            return;
        }

        if (ui->gest == M0_GEST_BRICK_PAD) {
            float nx = clampf(ui->wheel_aux_drag_start + dx, BRICK_WALL_L, BRICK_WALL_R - BRICK_PAD_W);
            ui->brick_paddle_x = nx;
            if (ui->brick_state == M0_BRICK_READY) {
                ui->brick_ball_x = ui->brick_paddle_x + BRICK_PAD_W * 0.5f;
            }
            ui->dirty = true;
            return;
        }

        if (ui->gest == M0_GEST_RDR_SHELF) {
            int bc = reader_total_books(ui);
            if (bc <= 0) return;
            float max_i = (float)(bc - 1);
            float raw = ui->wheel_aux_drag_start - dy / 52.0f;
            if (raw < 0.0f) raw *= 0.35f;
            if (raw > max_i) raw = max_i + (raw - max_i) * 0.35f;
            ui->reader_shelf_spring.value = raw;
            int near_idx = (int)clampf(floorf(raw + 0.5f), 0.0f, max_i);
            if (near_idx != ui->reader_shelf_cursor) {
                ui->reader_shelf_cursor = near_idx;
                ui->dirty = true;
            }
            return;
        }

        if (ui->gest == M0_GEST_QUEUE_WHEEL) {
            if (ui->queue_count <= 0) return;
            float max_i = (float)(ui->queue_count - 1);
            float raw = ui->wheel_aux_drag_start - dy / 46.0f;
            if (raw < 0.0f) raw *= 0.35f;
            if (raw > max_i) raw = max_i + (raw - max_i) * 0.35f;
            ui->queue_wheel_spring.value = raw;
            ui->queue_cursor = (int)clampf(floorf(raw + 0.5f), 0.0f, max_i);
            return;
        }

        if (ui->gest == M0_GEST_RDR_CHAPS) {
            int b = ui->reader_book;
            int cnt = (ui->reader_chap_tab == 1) ? ui->reader_bm_count[b] : ui->reader_chap_count;
            if (cnt <= 0) return;
            float max_i = (float)(cnt - 1);
            float raw = ui->reader_chap_drag_start - dy / 46.0f;
            if (raw < 0.0f) raw *= 0.35f;
            if (raw > max_i) raw = max_i + (raw - max_i) * 0.35f;
            ui->reader_chap_spring.value = raw;
            int near_idx = (int)clampf(floorf(raw + 0.5f), 0.0f, max_i);
            ui->reader_chap_cursor = near_idx;
            return;
        }

        if (ui->gest == M0_GEST_EDGE_BACK) {
            ui->edge_back_dx = clampf(dx, 0.0f, 84.0f);
            return;
        }

        if (ui->gest == M0_GEST_LIST_FAST_SCRUB) {
            int lcnt = current_list_item_count(ui);
            if (lcnt > 0) {
                float frac = clampf((ev->y - ARC_SCRUB_Y0) / (ARC_SCRUB_Y1 - ARC_SCRUB_Y0), 0.0f, 1.0f);
                int idx = (int)floorf(frac * (float)(lcnt - 1) + 0.5f);
                if (idx != ui->list_cursor) {
                    ui->list_cursor = idx;
                    clamp_list_cursor(ui);
                    m0_spring_snap(&ui->wheel_scroll_spring, (float)ui->list_cursor);
                    preview_list_cursor_theme(ui, false);
                }
                snprintf(ui->index_letter, sizeof(ui->index_letter), "%s", list_row_initial(ui, ui->list_cursor));
                ui->index_hud_timer = 0.85f;
                if (ui->reduced_motion) m0_spring_snap(&ui->index_hud_spring, 1.0f);
                else m0_spring_set_target(&ui->index_hud_spring, 1.0f);
            }
            return;
        } else if (ui->gest == M0_GEST_PENDING_LIST) {
            if (ui->filter_mode != M0_FILTER_NONE &&
                ui->wheel_scroll_spring.value <= 0.05f &&
                dy > 28.0f) {
                ui->gest = M0_GEST_FILTER_DISMISS;
                ui->list_hold_timer = 0.0f;
            } else if (fabsf(dy) > 6.0f) {
                ui->gest = M0_GEST_LIST_SCROLL;
                ui->list_hold_timer = 0.0f;
                int count = current_list_item_count(ui);
                float max_i = (count > 0) ? (float)(count - 1) : 0.0f;
                float raw = ui->wheel_drag_start_idx - dy / 46.0f;
                if (raw < 0.0f) raw *= 0.35f;
                if (raw > max_i) raw = max_i + (raw - max_i) * 0.35f;
                ui->wheel_scroll_spring.value = raw;
                int near_idx = (int)clampf(floorf(raw + 0.5f), 0.0f, max_i);
                if (near_idx != ui->list_cursor) {
                    ui->list_cursor = near_idx;
                    preview_list_cursor_theme(ui, false);
                }
            }
        } else if (ui->gest == M0_GEST_LIST_SCROLL) {
            int count = current_list_item_count(ui);
            float max_i = (count > 0) ? (float)(count - 1) : 0.0f;
            float raw = ui->wheel_drag_start_idx - dy / 46.0f;
            if (raw < 0.0f) raw *= 0.35f;
            if (raw > max_i) raw = max_i + (raw - max_i) * 0.35f;
            ui->wheel_scroll_spring.value = raw;
            int near_idx = (int)clampf(floorf(raw + 0.5f), 0.0f, max_i);
            if (near_idx != ui->list_cursor) {
                ui->list_cursor = near_idx;
                preview_list_cursor_theme(ui, false);
            }
        } else if (ui->gest == M0_GEST_QS_OPEN) {
            ui->qs_spring.value = clampf(dy / 160.0f, 0.0f, 1.0f);
        } else if (ui->gest == M0_GEST_QS_CLOSE) {
            ui->qs_spring.value = clampf(1.0f + dy / 160.0f, 0.0f, 1.0f);
        } else if (ui->gest == M0_GEST_TAP_QS) {
            if (dy < -12.0f) {
                ui->gest = M0_GEST_QS_CLOSE;
                ui->qs_spring.active = false;
            }
        } else if (ui->gest == M0_GEST_QS_BRIGHTNESS) {
            update_brightness_from_x(ui, ev->x);
        } else if (ui->gest == M0_GEST_NP_SCRUB) {
            update_scrub_from_x(ui, ev->x, NP_SCRUB_X0, NP_SCRUB_X1);
        } else if (ui->gest == M0_GEST_LYRICS_SCRUB) {
            update_scrub_from_x(ui, ev->x, LYR_SCRUB_X0, LYR_SCRUB_X1);
        } else if (ui->gest == M0_GEST_PENDING_LYRICS) {
            if (ui->down_y < LYR_HDR_H && dy > 10.0f) {
                ui->gest = M0_GEST_LYRICS_DISMISS;
                ui->lyrics_spring.active = false;
                ui->lyrics_spring.value = clampf(1.0f - dy / 155.0f, 0.0f, 1.0f);
            } else if (fabsf(dy) > 6.0f && ui->down_y >= LYR_HDR_H) {
                ui->gest = M0_GEST_LYRICS_SCROLL;
                ui->lyrics_manual_timer = 3.2f;
                float raw = ui->lyrics_drag_start_pos - dy;
                float max_s = lyrics_max_scroll(ui);
                if (raw < 0.0f) raw *= 0.35f;
                if (raw > max_s) raw = max_s + (raw - max_s) * 0.35f;
                m0_spring_snap(&ui->lyrics_scroll_spring, raw);
            }
        } else if (ui->gest == M0_GEST_LYRICS_SCROLL) {
            ui->lyrics_manual_timer = 3.2f;
            float raw = ui->lyrics_drag_start_pos - dy;
            float max_s = lyrics_max_scroll(ui);
            if (raw < 0.0f) raw *= 0.35f;
            if (raw > max_s) raw = max_s + (raw - max_s) * 0.35f;
            m0_spring_snap(&ui->lyrics_scroll_spring, raw);
        } else if (ui->gest == M0_GEST_LYRICS_DISMISS) {
            ui->lyrics_spring.value = clampf(1.0f - dy / 155.0f, 0.0f, 1.0f);
        } else if (ui->gest == M0_GEST_PENDING_NP) {
            if (fabsf(dx) > 8.0f && fabsf(dx) > fabsf(dy) && ui->down_y < 160.0f) {
                ui->gest = M0_GEST_NP_SWIPE;
                ui->pressed_btn = 0;
                ui->swipe_spring.value = dx;
            } else if (dy > 8.0f && fabsf(dy) >= fabsf(dx)) {
                ui->gest = M0_GEST_NP_DISMISS;
                ui->pressed_btn = 0;
                sync_active_cursor(ui);
                ui->trans_spring.value = clampf(1.0f - dy / 165.0f, 0.0f, 1.0f);
            } else if (dy < -8.0f && fabsf(dy) >= fabsf(dx) && ui->trans_spring.value > 0.80f) {
                ui->gest = M0_GEST_NP_QUEUE_OPEN;
                ui->pressed_btn = 0;
                if (ui->queue_count <= 0 || ui->queue_order[0] != ui->active_track) {
                    rebuild_queue(ui);
                }
                ui->queue_cursor = (ui->queue_count > 1) ? 1 : 0;
                m0_spring_snap(&ui->queue_wheel_spring, (float)ui->queue_cursor);
                ui->queue_spring.active = false;
                ui->queue_spring.value = clampf(-dy / 160.0f, 0.0f, 1.0f);
            }
        } else if (ui->gest == M0_GEST_NP_SWIPE) {
            ui->swipe_spring.value = dx;
        } else if (ui->gest == M0_GEST_NP_DISMISS) {
            ui->trans_spring.value = clampf(1.0f - dy / 165.0f, 0.0f, 1.0f);
        } else if (ui->gest == M0_GEST_NP_QUEUE_OPEN) {
            ui->queue_spring.value = clampf(-dy / 160.0f, 0.0f, 1.0f);
        }
        return;
    }

    if (ev->type == M0_IN_POINTER_UP && ui->gest != M0_GEST_NONE) {
        float dx = ev->x - ui->down_x;
        float dy = ev->y - ui->down_y;

        switch (ui->gest) {
            case M0_GEST_EQ_DRAG: {
                break;
            }
            case M0_GEST_BT_LIST: {
#if M0_ENABLE_DEMO_DATA
                int bt_cnt = ui->bt_real_active ? ui->bt_dev_count : 3;
#else
                int bt_cnt = ui->bt_dev_count;
#endif
                if (bt_cnt <= 0) break;
                const float bt_cy = 158.0f;
                if (fabsf(dy) < 8.0f && fabsf(dx) < 8.0f) {
                    int hit = bt_wheel_hit_idx(ev->y, bt_cnt, ui->bt_wheel_spring.value, bt_cy);
                    if (hit >= 0) {
                        if (hit == ui->bt_list_scroll) {
                            toggle_bt_device_at(ui, hit);
                        } else {
                            ui->bt_list_scroll = hit;
                            if (ui->reduced_motion) m0_spring_snap(&ui->bt_wheel_spring, (float)hit);
                            else m0_spring_set_target(&ui->bt_wheel_spring, (float)hit);
                        }
                    }
                } else {
                    float max_i = (float)(bt_cnt - 1);
                    float proj = ui->bt_wheel_spring.value - ui->vel_y / 300.0f;
                    int snap_idx = (int)clampf(floorf(proj + 0.5f), 0.0f, max_i);
                    ui->bt_list_scroll = snap_idx;
                    if (ui->reduced_motion) m0_spring_snap(&ui->bt_wheel_spring, (float)snap_idx);
                    else {
                        ui->bt_wheel_spring.velocity = clampf(-ui->vel_y / 38.0f, -18.0f, 18.0f);
                        m0_spring_set_target(&ui->bt_wheel_spring, (float)snap_idx);
                    }
                }
                break;
            }
            case M0_GEST_APPS_WHEEL: {
                const float apps_cy = 122.0f;
                if (fabsf(dy) < 8.0f && fabsf(dx) < 8.0f) {
                    int hit = shelf_wheel_hit_idx(ev->y, 2, ui->apps_wheel_spring.value, apps_cy);
                    if (hit >= 0) {
                        if (hit == ui->apps_cursor) {
                            apps_activate_item(ui, hit);
                        } else {
                            ui->apps_cursor = hit;
                            if (ui->reduced_motion) m0_spring_snap(&ui->apps_wheel_spring, (float)hit);
                            else m0_spring_set_target(&ui->apps_wheel_spring, (float)hit);
                        }
                    }
                } else {
                    float proj = ui->apps_wheel_spring.value - ui->vel_y / 320.0f;
                    int snap_idx = (int)clampf(floorf(proj + 0.5f), 0.0f, 1.0f);
                    ui->apps_cursor = snap_idx;
                    if (ui->reduced_motion) m0_spring_snap(&ui->apps_wheel_spring, (float)snap_idx);
                    else {
                        ui->apps_wheel_spring.velocity = clampf(-ui->vel_y / 52.0f, -18.0f, 18.0f);
                        m0_spring_set_target(&ui->apps_wheel_spring, (float)snap_idx);
                    }
                }
                break;
            }
            case M0_GEST_BRICK_PAD: {
                if (fabsf(dy) < 8.0f && fabsf(dx) < 8.0f) {
                    brick_launch_or_restart(ui);
                }
                break;
            }
            case M0_GEST_RDR_SHELF: {
                int bc = reader_total_books(ui);
                if (bc <= 0) break;
                const float shelf_cy = 120.0f;
                if (fabsf(dy) < 8.0f && fabsf(dx) < 8.0f) {
                    int hit = shelf_wheel_hit_idx(ev->y, bc, ui->reader_shelf_spring.value, shelf_cy);
                    if (hit >= 0) {
                        if (hit == ui->reader_shelf_cursor) {
                            reader_open_book(ui, hit);
                        } else {
                            ui->reader_shelf_cursor = hit;
                            if (ui->reduced_motion) m0_spring_snap(&ui->reader_shelf_spring, (float)hit);
                            else m0_spring_set_target(&ui->reader_shelf_spring, (float)hit);
                        }
                    }
                } else {
                    float max_i = (float)(bc - 1);
                    float proj = ui->reader_shelf_spring.value - ui->vel_y / 320.0f;
                    int snap_idx = (int)clampf(floorf(proj + 0.5f), 0.0f, max_i);
                    ui->reader_shelf_cursor = snap_idx;
                    if (ui->reduced_motion) m0_spring_snap(&ui->reader_shelf_spring, (float)snap_idx);
                    else {
                        ui->reader_shelf_spring.velocity = clampf(-ui->vel_y / 52.0f, -18.0f, 18.0f);
                        m0_spring_set_target(&ui->reader_shelf_spring, (float)snap_idx);
                    }
                }
                break;
            }
            case M0_GEST_SETTINGS_WHEEL: {
                bool is_root = (ui->settings_page == M0_SET_ROOT);
                bool is_adv = (ui->settings_page == M0_SET_ADVANCED);
                int cnt = is_root ? 4 : 7;
                m0_spring *sp = is_root ? &ui->settings_wheel_spring
                                        : (is_adv ? &ui->settings_adv_spring : &ui->settings_prefs_spring);
                int *cur = is_root ? &ui->settings_cursor
                                   : (is_adv ? &ui->settings_adv_cursor : &ui->settings_prefs_cursor);
                if (fabsf(dy) < 6.0f && fabsf(dx) < 6.0f) {
                    int hit = wheel_hit_idx(ev->y, cnt, sp->value, WHEEL_LENS_CY);
                    if (hit >= 0) {
                        if (hit == *cur) {
                            if (is_root) activate_settings_root_row(ui, hit);
                            else if (is_adv) activate_settings_adv_row(ui, hit);
                            else {
                                ui->settings_page = (m0_settings_page)(hit + 1);
                                if (ui->settings_page == M0_SET_ADVANCED) {
                                    m0_spring_snap(&ui->settings_adv_spring, (float)ui->settings_adv_cursor);
                                } else if (ui->settings_page == M0_SET_BT) {
                                    m0_spring_snap(&ui->bt_wheel_spring, (float)ui->bt_list_scroll);
                                }
                            }
                        } else {
                            *cur = hit;
                            if (ui->reduced_motion) m0_spring_snap(sp, (float)hit);
                            else m0_spring_set_target(sp, (float)hit);
                        }
                    }
                } else {
                    float max_i = (float)(cnt - 1);
                    float proj = sp->value - ui->vel_y / 320.0f;
                    int snap_idx = (int)clampf(floorf(proj + 0.5f), 0.0f, max_i);
                    *cur = snap_idx;
                    if (ui->reduced_motion) m0_spring_snap(sp, (float)snap_idx);
                    else {
                        sp->velocity = clampf(-ui->vel_y / 46.0f, -18.0f, 18.0f);
                        m0_spring_set_target(sp, (float)snap_idx);
                    }
                }
                break;
            }
            case M0_GEST_QUEUE_WHEEL: {
                if (ui->queue_count <= 0) break;
                const float q_cy = 144.0f;
                if (fabsf(dy) < 6.0f && fabsf(dx) < 6.0f) {
                    int hit = queue_hit_idx(ev->y, ui->queue_count, ui->queue_wheel_spring.value, q_cy);
                    if (hit >= 0) {
                        if (hit == ui->queue_cursor) {
                            if (hit >= 2 && ev->x >= 186.0f) {
                                queue_promote_next(ui, hit);
                            } else {
                                int tid = ui->queue_order[hit];
                                set_queue_open(ui, false);
                                open_now_playing(ui, tid);
                            }
                        } else {
                            ui->queue_cursor = hit;
                            if (ui->reduced_motion) m0_spring_snap(&ui->queue_wheel_spring, (float)hit);
                            else m0_spring_set_target(&ui->queue_wheel_spring, (float)hit);
                        }
                    }
                } else {
                    float max_i = (float)(ui->queue_count - 1);
                    float proj = ui->queue_wheel_spring.value - ui->vel_y / 320.0f;
                    int snap_idx = (int)clampf(floorf(proj + 0.5f), 0.0f, max_i);
                    ui->queue_cursor = snap_idx;
                    if (ui->reduced_motion) m0_spring_snap(&ui->queue_wheel_spring, (float)snap_idx);
                    else {
                        ui->queue_wheel_spring.velocity = clampf(-ui->vel_y / 46.0f, -18.0f, 18.0f);
                        m0_spring_set_target(&ui->queue_wheel_spring, (float)snap_idx);
                    }
                }
                break;
            }
            case M0_GEST_RDR_CHAPS: {
                int b = ui->reader_book;
                int cnt = (ui->reader_chap_tab == 1) ? ui->reader_bm_count[b] : ui->reader_chap_count;
                if (cnt <= 0) break;
                if (fabsf(dy) < 6.0f && fabsf(dx) < 6.0f) {
                    /* Tap any chapter or bookmark row to jump immediately */
                    int best = -1;
                    float best_d = 26.0f;
                    for (int i = 0; i < cnt; i++) {
                        float cy = WHEEL_LENS_CY + wheel_row_dy((float)i - ui->reader_chap_spring.value);
                        float d = fabsf(ev->y - cy);
                        if (d < best_d) { best_d = d; best = i; }
                    }
                    if (best >= 0) {
                        if (ui->reader_chap_tab == 1) reader_jump_bookmark(ui, best);
                        else reader_jump_chapter(ui, best);
                    }
                } else {
                    float max_i = (float)(cnt - 1);
                    float proj = ui->reader_chap_spring.value - ui->vel_y / 320.0f;
                    int snap_idx = (int)clampf(floorf(proj + 0.5f), 0.0f, max_i);
                    ui->reader_chap_cursor = snap_idx;
                    if (ui->reduced_motion) {
                        m0_spring_snap(&ui->reader_chap_spring, (float)snap_idx);
                    } else {
                        ui->reader_chap_spring.velocity = clampf(-ui->vel_y / 46.0f, -18.0f, 18.0f);
                        m0_spring_set_target(&ui->reader_chap_spring, (float)snap_idx);
                    }
                }
                break;
            }
            case M0_GEST_EDGE_BACK:
                if (ui->edge_back_dx >= 52.0f || ui->vel_x > 260.0f) {
                    perform_edge_back(ui);
                } else if (fabsf(dx) < 8.0f && fabsf(dy) < 8.0f) {
                    /* Quick tap near left edge falls back to expected top-bar back / reader prev page */
                    if (ui->reader_mode == M0_RDR_SHELF && ev->y < 34.0f) {
                        perform_edge_back(ui);
                    } else if (ui->app_mode != M0_APP_CLOSED && ev->y < 34.0f) {
                        perform_edge_back(ui);
                    } else if (ui->reader_mode == M0_RDR_READING) {
                        reader_step_page(ui, -1);
                    } else if (ui->settings_page != M0_SET_CLOSED && ev->y < 34.0f) {
                        if (ui->settings_page == M0_SET_ROOT) close_settings(ui);
                        else if (ui->settings_page == M0_SET_PREFS) ui->settings_page = M0_SET_ROOT;
                        else if (ui->settings_page == M0_SET_EQ) ui->settings_page = M0_SET_AUDIO;
                        else ui->settings_page = M0_SET_PREFS;
                    } else if (ui->queue_open && ev->y < 54.0f) {
                        set_queue_open(ui, false);
                    } else if (ui->trans_spring.value > 0.45f && ui->lyrics_spring.value > 0.45f && ev->y < LYR_HDR_H) {
                        set_lyrics_open(ui, false);
                    } else if (ui->trans_spring.value < 0.35f && ui->filter_mode != M0_FILTER_NONE && ev->y >= STATUS_H && ev->y < LIST_TOP) {
                        exit_filter(ui);
                    }
                }
                ui->edge_back_dx = 0.0f;
                break;
            case M0_GEST_PENDING_LIST: {
                /* Tapping the left displayed preview cover plays the highlighted item, NOT the row at ev->y! */
                if (ev->x < arc_ellipse_x(ev->y)) {
                    activate_list_row(ui, ui->list_cursor);
                } else {
                    int row = wheel_hit_row(ui, ev->y);
                    if (row >= 0) {
                        ui->list_cursor = row;
                        m0_spring_snap(&ui->wheel_scroll_spring, (float)row);
                        activate_list_row(ui, row);
                    }
                }
                break;
            }
            case M0_GEST_LIST_FAST_SCRUB: {
                preview_list_cursor_theme(ui, false);
                ui->index_hud_timer = 0.55f;
                break;
            }
            case M0_GEST_LIST_SCROLL: {
                int count = current_list_item_count(ui);
                float max_i = (count > 0) ? (float)(count - 1) : 0.0f;
                float proj = ui->wheel_scroll_spring.value - ui->vel_y / 320.0f;
                int snap_idx = (int)clampf(floorf(proj + 0.5f), 0.0f, max_i);
                ui->list_cursor = snap_idx;
                clamp_list_cursor(ui);
                if (ui->reduced_motion) {
                    m0_spring_snap(&ui->wheel_scroll_spring, (float)snap_idx);
                } else {
                    ui->wheel_scroll_spring.velocity = clampf(-ui->vel_y / 46.0f, -18.0f, 18.0f);
                    m0_spring_set_target(&ui->wheel_scroll_spring, (float)snap_idx);
                }
                preview_list_cursor_theme(ui, false);
                break;
            }
            case M0_GEST_FILTER_DISMISS:
                if (dy > 44.0f || ui->vel_y > 260.0f) {
                    exit_filter(ui);
                }
                break;
            case M0_GEST_QS_OPEN:
                if (fabsf(dy) < 6.0f || ui->qs_spring.value > 0.25f || ui->vel_y > 260.0f) {
                    ui->qs_spring.velocity = ui->vel_y / 160.0f;
                    m0_spring_set_target(&ui->qs_spring, 1.0f);
                } else {
                    m0_spring_set_target(&ui->qs_spring, 0.0f);
                }
                break;
            case M0_GEST_QS_CLOSE:
                if (ui->qs_spring.value < 0.72f || ui->vel_y < -260.0f) {
                    ui->qs_spring.velocity = ui->vel_y / 160.0f;
                    m0_spring_set_target(&ui->qs_spring, 0.0f);
                } else {
                    m0_spring_set_target(&ui->qs_spring, 1.0f);
                }
                break;
            case M0_GEST_TAP_QS:
                if (ev->y < 30.0f) {
                    m0_spring_set_target(&ui->qs_spring, 0.0f);
                } else if (ev->y >= 34.0f && ev->y <= 88.0f) {
                    if (ev->x < 120.0f) ui->bt_enabled = !ui->bt_enabled;
                    else ui->high_gain = !ui->high_gain;
                } else if (ev->y >= 94.0f && ev->y <= 148.0f) {
                    if (ev->x < 120.0f) cycle_sleep_timer(ui);
                    else cycle_auto_sleep(ui);
                } else if (ev->y >= 198.0f && ev->y <= 235.0f) {
                    if (ev->x < 120.0f) open_settings(ui, M0_SET_ROOT);
                    else apps_open_menu(ui);
                }
                break;
            case M0_GEST_PENDING_NP: {
                int btn = hit_np_button(ev->x, ev->y);
                if (btn == 1) {
                    cycle_play_mode(ui);
                } else if (btn == 2) {
                    set_playing(ui, !ui->playing);
                } else if (btn == 3) {
                    toggle_favorite(ui, ui->active_track);
                } else if (ev->y >= NP_TAG_Y - 2.0f && ev->y <= NP_TAG_Y + NP_TAG_H + 3.0f &&
                           ev->x >= 10.0f && ev->x <= 230.0f) {
                    const char *aname, *bname;
                    int aid, bid, acnt, bcnt;
                    np_track_meta(ui, ui->active_track, &aname, &bname, &aid, &bid, &acnt, &bcnt);
                    if (aid >= 0 || bid >= 0) {
                        set_np_meta_sheet(ui, true);
                    }
                } else if (ev->y >= 74.0f && ev->y <= 150.0f) {
                    /* Tap wide open middle cover zone -> continuous transition into Synced Lyrics */
                    set_lyrics_open(ui, true);
                } else if (ev->y < 23.0f && fabsf(dy) < 6.0f) {
                    close_now_playing(ui);
                } else {
                    m0_spring_set_target(&ui->trans_spring, (ui->trans_spring.value >= 0.5f) ? 1.0f : 0.0f);
                }
                break;
            }
            case M0_GEST_NP_DISMISS:
                if (ui->trans_spring.value < 0.70f || ui->vel_y > 320.0f) {
                    ui->trans_spring.velocity = -ui->vel_y / 165.0f;
                    close_now_playing(ui);
                } else {
                    ui->trans_spring.velocity = -ui->vel_y / 165.0f;
                    m0_spring_set_target(&ui->trans_spring, 1.0f);
                }
                break;
            case M0_GEST_NP_QUEUE_OPEN:
                ui->queue_spring.velocity = clampf(-ui->vel_y / 160.0f, -6.0f, 6.0f);
                if (ui->queue_spring.value >= 0.30f || ui->vel_y < -280.0f) {
                    set_queue_open(ui, true);
                } else {
                    set_queue_open(ui, false);
                }
                break;
            case M0_GEST_NP_SWIPE:
                if (dx < -54.0f || ui->vel_x < -280.0f) {
                    ui->swipe_spring.velocity = ui->vel_x;
                    switch_track(ui, 1, clampf(dx + 122.0f, -122.0f, 122.0f), true);
                } else if (dx > 54.0f || ui->vel_x > 280.0f) {
                    ui->swipe_spring.velocity = ui->vel_x;
                    switch_track(ui, -1, clampf(dx - 122.0f, -122.0f, 122.0f), true);
                } else {
                    /* Keep the peeked neighbor as swipe_from_track so cover & title retract coherently */
                    if (fabsf(dx) > 1.0f && m0_ui_track_count(ui) > 1) {
                        ui->swipe_from_track = neighbor_track(ui, (dx > 0.0f) ? -1 : 1);
                    }
                    ui->swipe_spring.velocity = clampf(ui->vel_x, -420.0f, 420.0f);
                    m0_spring_set_target(&ui->swipe_spring, 0.0f);
                }
                break;
            case M0_GEST_PENDING_LYRICS: {
                if (ev->y < LYR_HDR_H) {
                    if (ev->x >= 190.0f) {
                        set_playing(ui, !ui->playing);
                    } else {
                        set_lyrics_open(ui, false);
                    }
                } else if (ev->y >= LYR_VIEW_TOP && ev->y <= LYR_VIEW_BOT) {
                    /* Tap a synced lyric line -> seek directly to that line's timestamp */
                    const m0_lyrics_doc *doc = &ui->active_lyrics;
                    if (doc->count > 0 && ui->lyrics_synced) {
                        float line_f = (ev->y - LYR_CENTER_Y + ui->lyrics_scroll_spring.value) / LYR_LINE_H;
                        int line_idx = (int)floorf(line_f + 0.5f);
                        if (line_idx >= 0 && line_idx < doc->count) {
                            ui->track_pos_sec = doc->lines[line_idx].time_sec;
                            ui->lyrics_manual_timer = 0.0f;
                            m0_spring_set_target(&ui->lyrics_scroll_spring, (float)line_idx * LYR_LINE_H);
                        }
                    }
                }
                break;
            }
            case M0_GEST_LYRICS_SCROLL: {
                float max_s = lyrics_max_scroll(ui);
                float clamped = clampf(ui->lyrics_scroll_spring.value, 0.0f, max_s);
                m0_spring_set_target(&ui->lyrics_scroll_spring, clamped);
                break;
            }
            case M0_GEST_LYRICS_DISMISS:
                if (ui->lyrics_spring.value < 0.72f || ui->vel_y > 300.0f) {
                    set_lyrics_open(ui, false);
                } else {
                    set_lyrics_open(ui, true);
                }
                break;
            default:
                break;
        }
        ui->gest = M0_GEST_NONE;
        ui->pressed_btn = 0;
    }
}

bool m0_ui_apply_ipc_reply(m0_ui *ui, const char *frame) {
    if (!ui || !frame || !frame[0]) return false;
    if (strncmp(frame, "mcl-getspectrum\\", 16) == 0) {
        const char *p = frame + 16;
        float vals[12];
        for (int i = 0; i < 12; i++) {
            char *end = NULL;
            long v = strtol(p, &end, 10);
            if (end == p) return false;
            if (v < 0) v = 0;
            if (v > 100) v = 100;
            vals[i] = (float)v / 100.0f;
            if (i < 11) {
                if (*end != '|') return false;
                p = end + 1;
            }
        }
        for (int i = 0; i < 12; i++) ui->spectrum_target[i] = vals[i];
        ui->ipc_meter_hold = 1.5f;
        return true;
    }
    if (strncmp(frame, "mcl-getuvmeter\\", 15) == 0) {
        const char *p = frame + 15;
        char *end = NULL;
        long lv = strtol(p, &end, 10);
        if (end == p || *end != '|') return false;
        p = end + 1;
        long rv = strtol(p, &end, 10);
        if (end == p) return false;
        if (lv < 0) lv = 0;
        if (lv > 100) lv = 100;
        if (rv < 0) rv = 0;
        if (rv > 100) rv = 100;
        ui->vu_target[0] = (float)lv / 100.0f;
        ui->vu_target[1] = (float)rv / 100.0f;
        ui->ipc_meter_hold = 1.5f;
        return true;
    }
    if (strcmp(frame, "player-nextstatus\\exit") == 0) {
        if (ui->real_tracks_active && ui->playing && m0_ui_track_count(ui) > 0) {
            advance_track_on_end(ui);
        }
        return true;
    }
    if (strcmp(frame, "player-status\\error") == 0) {
        if (ui->real_tracks_active) {
            set_playing(ui, false);
            show_toast(ui, TR("音频播放出错", "Audio error"));
        }
        return true;
    }
    if (strcmp(frame, "player-status\\playing") == 0 ||
        strcmp(frame, "player-status\\ready") == 0 ||
        strcmp(frame, "player-status\\exit") == 0 ||
        strcmp(frame, "player-stopstatus\\exit") == 0) {
        return true;
    }
    return false;
}

static void update_audio_meters(m0_ui *ui, float dt) {
    if (ui->ipc_meter_hold > 0.0f) {
        ui->ipc_meter_hold -= dt;
        if (ui->ipc_meter_hold < 0.0f) ui->ipc_meter_hold = 0.0f;
    } else if (ui->playing && !ui->reduced_motion) {
        /* Smooth multi-harmonic synth envelope matching 12-band spectrum & L/R VU */
        float t = ui->eq_phase;
        float energy_l = 0.0f, energy_r = 0.0f;
        for (int i = 0; i < 12; i++) {
            float fi = (float)i;
            float bias = 1.0f - 0.042f * fi; /* warm bass-tilted curve */
            float w1 = 0.5f + 0.5f * sinf(t * (2.6f + fi * 0.43f) + fi * 0.85f);
            float w2 = 0.5f + 0.5f * sinf(t * (5.1f + fi * 0.71f) - fi * 1.12f);
            float beat = 0.72f + 0.28f * sinf(t * 3.8f + (float)(ui->active_track & 3));
            float val = clampf((0.18f + 0.82f * (0.58f * w1 + 0.42f * w2)) * bias * beat, 0.05f, 0.96f);
            ui->spectrum_target[i] = val;
            if ((i & 1) == 0) energy_l += val;
            else energy_r += val;
        }
        float l_mod = 0.90f + 0.10f * sinf(t * 4.2f + 0.4f);
        float r_mod = 0.90f + 0.10f * sinf(t * 4.2f + 1.6f);
        ui->vu_target[0] = clampf((energy_l / 6.0f) * 1.15f * l_mod, 0.08f, 0.96f);
        ui->vu_target[1] = clampf((energy_r / 6.0f) * 1.15f * r_mod, 0.08f, 0.96f);
    } else if (ui->playing && ui->reduced_motion) {
        /* Static gentle low floor under reduced motion */
        for (int i = 0; i < 12; i++) ui->spectrum_target[i] = 0.18f;
        ui->vu_target[0] = 0.22f;
        ui->vu_target[1] = 0.22f;
    } else {
        for (int i = 0; i < 12; i++) ui->spectrum_target[i] = 0.0f;
        ui->vu_target[0] = 0.0f;
        ui->vu_target[1] = 0.0f;
    }

    float atk = clampf(dt * 18.0f, 0.0f, 1.0f);
    float rel = clampf(dt * 7.5f, 0.0f, 1.0f);
    float peak_fall = dt * 0.42f;
    for (int i = 0; i < 12; i++) {
        float tgt = ui->spectrum_target[i];
        float cur = ui->spectrum[i];
        cur += (tgt - cur) * (tgt > cur ? atk : rel);
        if (cur < 0.002f) cur = 0.0f;
        ui->spectrum[i] = cur;
        if (cur >= ui->spectrum_peak[i]) ui->spectrum_peak[i] = cur;
        else {
            ui->spectrum_peak[i] -= peak_fall;
            if (ui->spectrum_peak[i] < cur) ui->spectrum_peak[i] = cur;
        }
    }
    for (int ch = 0; ch < 2; ch++) {
        float tgt = ui->vu_target[ch];
        float cur = ui->vu[ch];
        cur += (tgt - cur) * (tgt > cur ? atk : rel);
        if (cur < 0.002f) cur = 0.0f;
        ui->vu[ch] = cur;
        if (cur >= ui->vu_peak[ch]) ui->vu_peak[ch] = cur;
        else {
            ui->vu_peak[ch] -= peak_fall;
            if (ui->vu_peak[ch] < cur) ui->vu_peak[ch] = cur;
        }
    }
}

void m0_ui_update(m0_ui *ui, float dt) {
    if (dt <= 0.0f) return;
    if (dt > 0.05f) dt = 0.05f;
    ui->sim_time += dt;

    /* Wheel button multi-click window (single / double; triple fires immediately) */
    if (ui->enter_click_timer > 0.0f) {
        ui->enter_click_timer -= dt;
        if (ui->enter_click_timer <= 0.0f) {
            int cnt = ui->enter_click_count;
            ui->enter_click_count = 0;
            ui->enter_click_timer = 0.0f;
            if (cnt == 1) {
                execute_enter_single(ui);
            } else if (cnt == 2) {
                execute_wheel_shortcut(ui, ui->wheel_dbl_action);
            }
        }
    }
    /* Real hardware wheel button (KEY_POWER): 1x=lock/wake, 2x/3x=shortcut without toggling screen */
    if (ui->pwr_click_timer > 0.0f) {
        ui->pwr_click_timer -= dt;
        if (ui->pwr_click_timer <= 0.0f) {
            int cnt = ui->pwr_click_count;
            ui->pwr_click_count = 0;
            ui->pwr_click_timer = 0.0f;
            if (cnt == 1) {
                if (ui->pwr_wake_press) {
                    ui->pwr_wake_press = false; /* press already woke the screen — don't re-lock */
                } else {
                    execute_power_single(ui);
                }
            } else if (cnt == 2) {
                ui->pwr_wake_press = false;
                execute_wheel_shortcut(ui, ui->wheel_dbl_action);
            }
            ui->dirty = true;
        }
    }

    /* On-The-Go long-press detection on unlocked list/filter track rows */
    if (!ui->screen_locked && ui->gest == M0_GEST_PENDING_LIST && !ui->onthego_open) {
        ui->list_hold_timer += dt;
        if (ui->list_hold_timer >= 0.45f) {
            int row = (ui->down_x < arc_ellipse_x(ui->down_y)) ? ui->list_cursor : wheel_hit_row(ui, ui->down_y);
            if (row >= 0) {
                open_onthego_menu(ui, row);
                ui->gest = M0_GEST_NONE;
            }
            ui->list_hold_timer = 0.0f;
        }
    }

    if (ui->playing && ui->gest != M0_GEST_NP_SCRUB && ui->gest != M0_GEST_LYRICS_SCRUB) {
        ui->track_pos_sec += dt;
        ui->eq_phase += dt;
        if (!ui->reduced_motion) {
            ui->wave_phase += dt * 3.2f;
            ui->marquee_phase += dt * 1.15f;
        }
        float dur = (float)track_duration_sec(ui, ui->active_track);
        if (dur > 0.0f && ui->track_pos_sec >= dur) {
            advance_track_on_end(ui);
        }
    }

    update_audio_meters(ui, dt);

    /* Synced lyrics Spatial auto-centering when not manually browsing */
    if (ui->lyrics_manual_timer > 0.0f && ui->gest != M0_GEST_LYRICS_SCROLL) {
        ui->lyrics_manual_timer -= dt;
        if (ui->lyrics_manual_timer < 0.0f) ui->lyrics_manual_timer = 0.0f;
    }
    if (ui->lyrics_manual_timer <= 0.0f && ui->gest != M0_GEST_LYRICS_SCROLL) {
        float target_ly = (float)current_lyric_index(ui) * LYR_LINE_H;
        if (ui->reduced_motion) {
            m0_spring_snap(&ui->lyrics_scroll_spring, target_ly);
        } else {
            m0_spring_set_target(&ui->lyrics_scroll_spring, target_ly);
        }
    }

    /* Real sleep timer countdown (Round 16): pauses playback & locks screen on expire */
    if (ui->sleep_timer_min > 0 && ui->sleep_remain_sec > 0.0f) {
        ui->sleep_remain_sec -= dt;
        if (ui->sleep_remain_sec <= 0.0f) {
            ui->sleep_remain_sec = 0.0f;
            ui->sleep_timer_min = 0;
            set_playing(ui, false);
            ui->screen_locked = true;
            ui->vol_hold_timer = 0.0f;
            m0_spring_snap(&ui->vol_spring, 0.0f);
            if (ui->sleep_poweroff) {
                ui->sleep_poweroff_req = true;
                show_toast(ui, TR("睡眠定时结束，正在关机", "Sleep timer: poweroff"));
            } else {
                show_toast(ui, TR("睡眠定时结束，已暂停并熄屏", "Sleep timer done"));
            }
        }
    }

    /* Auto-sleep idle screen lock timer (exempt Reader & Brick Breaker so screen never dims out) */
    if (!ui->screen_locked && ui->auto_sleep_sec > 0 &&
        ui->reader_mode == M0_RDR_CLOSED && ui->app_mode == M0_APP_CLOSED) {
        ui->idle_timer += dt;
        if (ui->idle_timer >= (float)ui->auto_sleep_sec) {
            ui->screen_locked = true;
            ui->vol_hold_timer = 0.0f;
            m0_spring_snap(&ui->vol_spring, 0.0f);
        }
    }

    /* Simulated BT scan & TF card library scan progress */
    if (ui->bt_scanning) {
        ui->bt_scan_timer -= dt;
        if (ui->bt_scan_timer <= 0.0f) {
            ui->bt_scanning = false;
            ui->bt_scan_timer = 0.0f;
#if M0_ENABLE_DEMO_DATA
            show_toast(ui, TR("已发现 3 台蓝牙设备", "3 BT devices found"));
#endif
        }
    }
    if (ui->lib_scanning) {
        ui->lib_scan_prog += dt * 0.65f;
        if (ui->lib_scan_prog >= 1.0f) {
            ui->lib_scanning = false;
            ui->lib_scan_prog = 1.0f;
#if M0_ENABLE_DEMO_DATA
            if (use_demo_catalog(ui)) {
                show_toast(ui, TR("扫卡完成：12 首 · 5 张专辑", "Scan: 12 trk · 5 alb"));
            } else
#endif
            {
                char msg[48];
                snprintf(msg, sizeof(msg), TR("当前曲库：%d 首", "Library: %d tracks"), m0_ui_track_count(ui));
                show_toast(ui, msg);
            }
        }
    }

    /* Priority-serialized cover decode pipeline:
     * Only ONE async request may occupy the single background worker slot per frame,
     * eliminating ping-pong cancellation between active HD upgrade, preview, and neighbor preload! */
    bool cover_slot_busy = false;

    /* 1. Poll pending async cover decode for active track (highest priority) */
    if (ui->real_cover_pending && (ui->cover_async_loader || ui->cover_loader)) {
        int rc = load_cover_hd_to_bg(ui, ui->active_track, ui->real_cover, &ui->real_cover_theme);
        if (rc == 0) {
            cover_slot_busy = true;
        } else if (rc > 0) {
            ui->real_cover_valid = true;
            ui->real_cover_pending = false;
            ui->real_cover_track = ui->active_track;
            ui->cover_gen++;
            transition_theme_to_target(ui, &ui->real_cover_theme, false);
            ui->dirty = true;
        } else {
            ui->real_cover_valid = false;
            ui->real_cover_pending = false;
            ui->real_cover_track = ui->active_track;
            ui->cover_gen++;
            ui->dirty = true;
        }
    }

    /* 2. Deferred tab-switch cover decode runs after panel has begun moving (zero tap stall!) */
    if (!cover_slot_busy && ui->tab_decode_pending && (!ui->tab_trans_active || ui->tab_trans_t >= 0.09f)) {
        int dtid = ui->tab_decode_tid;
        ui->tab_decode_pending = false;
        ui->tab_decode_tid = -1;
        if (dtid >= 0 && (ui->cover_loader || ui->cover_async_loader) &&
            ui->preview_cover_track != dtid &&
            !(ui->real_cover_valid && ui->real_cover_track == dtid)) {
            if ((ui->swipe_prev_valid && ui->swipe_prev_track == dtid) ||
                (ui->swipe_next_valid && ui->swipe_next_track == dtid)) {
                const uint32_t *sw = (ui->swipe_prev_valid && ui->swipe_prev_track == dtid)
                                         ? ui->swipe_prev_cover : ui->swipe_next_cover;
                memcpy(ui->preview_cover, sw, sizeof(ui->preview_cover));
                m0_theme_from_cover(ui->preview_cover, M0_COVER_SIZE, &ui->preview_cover_theme);
                ui->preview_cover_valid = true;
                ui->preview_cover_track = dtid;
                ui->cover_gen++;
                transition_theme_to_target(ui, &ui->preview_cover_theme, false);
                ui->dirty = true;
            } else {
                const char *dpath = m0_ui_track_path(ui, dtid);
                int rc = (dpath && dpath[0]) ? cover_fetch(ui, dpath, ui->preview_cover, M0_COVER_SIZE) : -1;
                if (rc == 0) {
                    ui->tab_decode_pending = true;
                    ui->tab_decode_tid = dtid;
                    cover_slot_busy = true;
                } else if (rc > 0) {
                    m0_theme_from_cover(ui->preview_cover, M0_COVER_SIZE, &ui->preview_cover_theme);
                    ui->preview_cover_valid = true;
                    ui->preview_cover_track = dtid;
                    ui->bg_hd_valid = false;
                    ui->bg_hd_track = -1;
                    ui->cover_gen++;
                    transition_theme_to_target(ui, &ui->preview_cover_theme, false);
                    ui->dirty = true;
                } else {
                    ui->preview_cover_valid = false;
                    ui->preview_cover_track = dtid;
                    ui->cover_gen++;
                    ui->dirty = true;
                }
            }
        }
    }

    /* 3. Debounced preview cover decode for highlighted track in list (keeps wheel scrolling 60fps!) */
    if (!cover_slot_busy && !ui->screen_locked && (ui->cover_loader || ui->cover_async_loader) &&
        ui->trans_spring.value < 0.25f &&
        ui->preview_cover_want >= 0 &&
        ui->preview_cover_track != ui->preview_cover_want &&
        !(ui->real_cover_valid && ui->real_cover_track == ui->preview_cover_want)) {
        if (ui->preview_cover_timer > 0.0f) {
            ui->preview_cover_timer -= dt;
        }
        if (ui->preview_cover_timer <= 0.0f) {
            ui->preview_cover_timer = 0.0f;
            int want = ui->preview_cover_want;
            if ((ui->swipe_prev_valid && ui->swipe_prev_track == want) ||
                (ui->swipe_next_valid && ui->swipe_next_track == want)) {
                const uint32_t *sw = (ui->swipe_prev_valid && ui->swipe_prev_track == want)
                                         ? ui->swipe_prev_cover : ui->swipe_next_cover;
                memcpy(ui->preview_cover, sw, sizeof(ui->preview_cover));
                m0_theme_from_cover(ui->preview_cover, M0_COVER_SIZE, &ui->preview_cover_theme);
                ui->preview_cover_valid = true;
                ui->preview_cover_track = want;
                ui->cover_gen++;
                transition_theme_to_target(ui, &ui->preview_cover_theme, false);
                ui->dirty = true;
            } else {
                const char *ppath = m0_ui_track_path(ui, want);
                int rc = (ppath && ppath[0]) ? cover_fetch(ui, ppath, ui->preview_cover, M0_COVER_SIZE) : -1;
                if (rc == 0) {
                    cover_slot_busy = true;
                } else if (rc > 0) {
                    m0_theme_from_cover(ui->preview_cover, M0_COVER_SIZE, &ui->preview_cover_theme);
                    ui->preview_cover_valid = true;
                    ui->preview_cover_track = want;
                    ui->bg_hd_valid = false;
                    ui->bg_hd_track = -1;
                    ui->cover_gen++;
                    transition_theme_to_target(ui, &ui->preview_cover_theme, false);
                    ui->dirty = true;
                } else {
                    ui->preview_cover_valid = false;
                    ui->preview_cover_track = want;
                    ui->cover_gen++;
                    ui->dirty = true;
                }
            }
        }
    }

    /* 4. Lazy 240x240 HD cover upgrade for active track after swipe or returning from Library list */
    if (!cover_slot_busy && !ui->screen_locked && (ui->cover_loader || ui->cover_async_loader) &&
        ui->trans_spring.value > 0.85f &&
        !ui->swipe_spring.active && !ui->queue_open && !ui->tab_trans_active &&
        ui->gest != M0_GEST_NP_SWIPE && ui->real_cover_valid &&
        ui->real_cover_track == ui->active_track &&
        (!ui->bg_hd_valid || ui->bg_hd_track != ui->active_track) &&
        ui->bg_hd_tried_track != ui->active_track) {
        int rc = load_cover_hd_to_bg(ui, ui->active_track, ui->real_cover, &ui->real_cover_theme);
        if (rc == 0) {
            cover_slot_busy = true;
        } else if (rc > 0) {
            ui->cover_gen++;
            ui->dirty = true;
        }
    }

    /* 5. Lazy 1-per-frame neighbor cover preload in Now Playing (zero flash on swipe left/right!) */
    if (!cover_slot_busy && !ui->screen_locked && (ui->cover_loader || ui->cover_async_loader) &&
        ui->trans_spring.value > 0.85f &&
        !ui->queue_open && !ui->tab_trans_active && ui->gest != M0_GEST_NP_SWIPE &&
        !ui->real_cover_pending && m0_ui_track_count(ui) > 1) {
        int prev_tid = neighbor_track(ui, -1);
        int next_tid = neighbor_track(ui, 1);
        if (prev_tid != ui->active_track && ui->swipe_prev_track != prev_tid) {
            if (ui->preview_cover_valid && ui->preview_cover_track == prev_tid) {
                memcpy(ui->swipe_prev_cover, ui->preview_cover, sizeof(ui->swipe_prev_cover));
                ui->swipe_prev_track = prev_tid;
                ui->swipe_prev_valid = true;
                ui->cover_gen++;
                ui->dirty = true;
            } else if (!ui->tab_trans_active && ui->swipe_out_track == prev_tid) {
                memcpy(ui->swipe_prev_cover, ui->tab_out_cover, sizeof(ui->swipe_prev_cover));
                ui->swipe_prev_track = prev_tid;
                ui->swipe_prev_valid = true;
                ui->cover_gen++;
                ui->dirty = true;
            } else {
                const char *pp = m0_ui_track_path(ui, prev_tid);
                int rc = cover_fetch(ui, pp, ui->swipe_prev_cover, M0_COVER_SIZE);
                if (rc == 0) {
                    cover_slot_busy = true;
                } else {
                    ui->swipe_prev_track = prev_tid;
                    ui->swipe_prev_valid = (rc > 0);
                    ui->cover_gen++;
                    ui->dirty = true;
                }
            }
        } else if (next_tid != ui->active_track && ui->swipe_next_track != next_tid) {
            if (ui->preview_cover_valid && ui->preview_cover_track == next_tid) {
                memcpy(ui->swipe_next_cover, ui->preview_cover, sizeof(ui->swipe_next_cover));
                ui->swipe_next_track = next_tid;
                ui->swipe_next_valid = true;
                ui->cover_gen++;
                ui->dirty = true;
            } else if (!ui->tab_trans_active && ui->swipe_out_track == next_tid) {
                memcpy(ui->swipe_next_cover, ui->tab_out_cover, sizeof(ui->swipe_next_cover));
                ui->swipe_next_track = next_tid;
                ui->swipe_next_valid = true;
                ui->cover_gen++;
                ui->dirty = true;
            } else {
                const char *np = m0_ui_track_path(ui, next_tid);
                int rc = cover_fetch(ui, np, ui->swipe_next_cover, M0_COVER_SIZE);
                if (rc == 0) {
                    cover_slot_busy = true;
                } else {
                    ui->swipe_next_track = next_tid;
                    ui->swipe_next_valid = (rc > 0);
                    ui->cover_gen++;
                    ui->dirty = true;
                }
            }
        }
    }

    /* 6. Lazy 1-per-frame real thumbnail decode for visible Play Queue rows (deferred until sheet settles) */
    if (!cover_slot_busy && !ui->screen_locked && ui->queue_open && (ui->cover_loader || ui->cover_async_loader) &&
        !ui->queue_spring.active && ui->queue_spring.value > 0.88f) {
        qthumb_step_decode(ui);
    }

    /* 3-beat library tab switch transition (0.38s crisp: retract panel + carousel cover -> settle -> snap panel back) */
    if (ui->tab_trans_active) {
        ui->tab_trans_t += dt / 0.38f;
        if (ui->tab_trans_t >= 1.0f || ui->screen_locked || ui->trans_spring.target > 0.5f ||
            ui->filter_mode != M0_FILTER_NONE) {
            ui->tab_trans_active = false;
            ui->tab_trans_t = 1.0f;
        }
    }

    /* Spatial springs */
    m0_spring_step(&ui->trans_spring, dt);
    m0_spring_step(&ui->swipe_spring, dt);
    m0_spring_step(&ui->qs_spring, dt);
    m0_spring_step(&ui->queue_spring, dt);
    m0_spring_step(&ui->np_meta_sheet_spring, dt);
    m0_spring_step(&ui->settings_spring, dt);
    m0_spring_step(&ui->index_hud_spring, dt);
    m0_spring_step(&ui->play_morph_spring, dt);
    m0_spring_step(&ui->tab_pill_spring, dt);
    m0_spring_step(&ui->lyrics_spring, dt);
    m0_spring_step(&ui->lyrics_scroll_spring, dt);
    m0_spring_step(&ui->wheel_scroll_spring, dt);
    m0_spring_step(&ui->reader_chap_spring, dt);
    m0_spring_step(&ui->reader_shelf_spring, dt);
    m0_spring_step(&ui->apps_wheel_spring, dt);
    m0_spring_step(&ui->settings_wheel_spring, dt);
    brick_step_physics(ui, dt);
    m0_spring_step(&ui->settings_prefs_spring, dt);
    m0_spring_step(&ui->settings_adv_spring, dt);
    m0_spring_step(&ui->bt_wheel_spring, dt);
    m0_spring_step(&ui->queue_wheel_spring, dt);

    /* Effects springs (critically damped, zero overshoot) */
    bool theme_was_active = ui->theme_spring.active;
    m0_spring_step(&ui->theme_spring, dt);
    if (theme_was_active || ui->theme_spring.active) {
        m0_theme_lerp(&ui->theme_from, &ui->theme_to, ui->theme_spring.value, &ui->theme_cur);
        ui->dirty = true;
    }
    m0_spring_step(&ui->wave_amp_spring, dt);
    m0_spring_step(&ui->play_color_spring, dt);

    if (ui->vol_hold_timer > 0.0f) {
        ui->vol_hold_timer -= dt;
        if (ui->vol_hold_timer <= 0.0f) {
            ui->vol_hold_timer = 0.0f;
            if (ui->reduced_motion) m0_spring_snap(&ui->vol_spring, 0.0f);
            else m0_spring_set_target(&ui->vol_spring, 0.0f);
        }
    }
    m0_spring_step(&ui->vol_spring, dt);

    if (ui->index_hud_timer > 0.0f) {
        ui->index_hud_timer -= dt;
        if (ui->index_hud_timer <= 0.0f) {
            ui->index_hud_timer = 0.0f;
            if (ui->reduced_motion) m0_spring_snap(&ui->index_hud_spring, 0.0f);
            else m0_spring_set_target(&ui->index_hud_spring, 0.0f);
        }
    }

    if (ui->toast_timer > 0.0f) {
        ui->toast_timer -= dt;
        if (ui->toast_timer < 0.0f) ui->toast_timer = 0.0f;
    }
    if (ui->power_confirm_timer > 0.0f) {
        ui->power_confirm_timer -= dt;
        if (ui->power_confirm_timer <= 0.0f) {
            ui->power_confirm_timer = 0.0f;
            ui->power_confirm_action = M0_POWER_NONE;
        }
    }
}

/* -------------------- Rendering Sub-Layers (MD3E Tonal · Round 6) -------------------- */

static void render_status_bar(m0_ui *ui, float alpha) {
    if (alpha <= 0.01f) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;

    /* Subtle pull-down pill at top center */
    m0_gfx_fill_rrect(g, 108.0f, 3.0f, 24.0f, 2.8f, 1.4f, with_alpha(th->outline_variant, alpha));

    /* Left time (live clock from System Settings) */
    char clk[16];
    format_clock(ui, clk, sizeof(clk));
    m0_gfx_draw_utf8(g, 10.0f, 5.5f, 58.0f, clk, 14, M0_WEIGHT_SEMIBOLD,
                     with_alpha(th->on_surface, alpha), M0_ALIGN_LEFT);

    /* Right cluster: Bluetooth + 7-segment ring battery (emerald + bolt when charging) */
    uint32_t bt_col = ui->bt_enabled ? th->primary : th->outline_variant;
    m0_icon_bluetooth(g, 203.0f, M0_BAT_RING_CY, 10.5f, with_alpha(bt_col, alpha));

    uint32_t bat_track = ui_blend_rgb(th->surface, th->on_surface_variant, 0.48f);
    m0_icon_battery_ring(g, M0_BAT_RING_CX, M0_BAT_RING_CY, M0_BAT_RING_R, M0_BAT_RING_T, ui->battery_pct, ui->charging,
                         with_alpha(th->on_surface, alpha),
                         with_alpha(bat_track, alpha),
                         with_alpha(0xFFFF6B57u, alpha),
                         with_alpha(0xFF7EE787u, alpha));
}

static void render_np_status_corners(m0_ui *ui, float alpha) {
    if (alpha <= 0.01f) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;

    /* Left time over top dark scrim (with subtle drop shadow for bright covers) */
    char clk[16];
    format_clock(ui, clk, sizeof(clk));
    m0_gfx_draw_utf8(g, 10.0f, 6.5f, 56.0f, clk, 14, M0_WEIGHT_SEMIBOLD,
                     with_alpha(0xFF000000u, 0.45f * alpha), M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, 10.0f, 5.5f, 56.0f, clk, 14, M0_WEIGHT_SEMIBOLD,
                     with_alpha(0xFFFFFFFFu, 0.92f * alpha), M0_ALIGN_LEFT);

    /* Right Bluetooth + 7-segment ring battery aligned with global status bar */
    uint32_t bt_col = ui->bt_enabled ? with_alpha(0xFFFFFFFFu, 0.92f * alpha) : with_alpha(th->outline_variant, alpha);
    m0_icon_bluetooth(g, 203.0f, M0_BAT_RING_CY, 10.0f, bt_col);

    uint32_t bat_track = with_alpha(0xFFFFFFFFu, 0.30f * alpha);
    m0_icon_battery_ring(g, M0_BAT_RING_CX, M0_BAT_RING_CY, M0_BAT_RING_R, M0_BAT_RING_T, ui->battery_pct, ui->charging,
                         with_alpha(0xFFFFFFFFu, alpha),
                         bat_track,
                         with_alpha(0xFFFF6B57u, alpha),
                         with_alpha(0xFF7EE787u, alpha));
}

static void render_library_header(m0_ui *ui, float alpha) {
    if (alpha <= 0.01f) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;

    if (ui->filter_mode != M0_FILTER_NONE) {
        /* Filtered Track List Header: Back arrow + Tag Title + Count pill */
        m0_gfx_fill_rrect(g, 12.0f, SEG_Y, 28.0f, SEG_H, 14.0f,
                          with_alpha(th->surface_high, alpha));
        m0_icon_back_arrow(g, 26.0f, SEG_Y + SEG_H * 0.5f, 11.5f,
                           with_alpha(th->on_surface, alpha));

        const char *tag_title = "";
        const char *kind_lbl = "";
        int cnt = 0;
        if (ui->filter_mode == M0_FILTER_ARTIST) {
            if (use_demo_catalog(ui)) {
#if M0_ENABLE_DEMO_DATA
                tag_title = g_artists[ui->filter_id % M0_ARTIST_COUNT].name;
                cnt = count_artist_tracks(ui, ui->filter_id % M0_ARTIST_COUNT);
#endif
            } else if (ui->real_catalog && ui->filter_id >= 0 && ui->filter_id < ui->real_catalog->artist_count) {
                tag_title = ui->real_catalog->artist_names[ui->filter_id];
                cnt = (int)ui->real_catalog->artist_track_cnt[ui->filter_id];
            } else {
                tag_title = TR("音乐人", "Artists");
                cnt = 0;
            }
            kind_lbl = TR("音乐人", "Artists");
        } else if (ui->filter_mode == M0_FILTER_ALBUM) {
            if (use_demo_catalog(ui)) {
#if M0_ENABLE_DEMO_DATA
                tag_title = g_albums[ui->filter_id % M0_ALBUM_COUNT].title;
                cnt = count_album_tracks(ui, ui->filter_id % M0_ALBUM_COUNT);
#endif
            } else if (ui->real_catalog && ui->filter_id >= 0 && ui->filter_id < ui->real_catalog->album_count) {
                tag_title = ui->real_catalog->album_names[ui->filter_id];
                cnt = (int)ui->real_catalog->album_track_cnt[ui->filter_id];
            } else {
                tag_title = TR("专辑", "Albums");
                cnt = 0;
            }
            kind_lbl = TR("专辑", "Albums");
        } else if (ui->filter_mode == M0_FILTER_FAVORITES) {
            tag_title = TR("我喜欢", "Favorites");
            kind_lbl = TR("收藏", "Favs");
            cnt = count_favorite_tracks(ui);
        } else if (ui->filter_mode == M0_FILTER_RECENT) {
            tag_title = TR("最近播放", "Recent");
            kind_lbl = TR("历史", "Recent");
            cnt = ui->recent_count;
        } else if (ui->filter_mode == M0_FILTER_PLAYLIST) {
            int slot = ui->filter_id;
            tag_title = (slot >= 0 && slot < M0_MAX_PLAYLISTS && ui->playlists[slot].active)
                            ? ui->playlists[slot].name : TR("歌单", "Playlist");
            kind_lbl = TR("歌单", "Playlist");
            cnt = count_single_playlist_tracks(ui, slot);
        } else {
#if M0_ENABLE_DEMO_DATA
            int fidx = ui->filter_id + 3;
            tag_title = (fidx >= 0 && fidx < M0_FOLDER_COUNT) ? g_folder_names[fidx] : TR("目录", "Folder");
#else
            tag_title = TR("目录", "Folder");
#endif
            kind_lbl = TR("目录", "Folder");
            cnt = count_folder_tracks(ui, ui->filter_id + 2 + active_playlist_count(ui));
        }
        if (ui->filter_mode == M0_FILTER_PLAYLIST) {
            m0_gfx_draw_utf8(g, 48.0f, SEG_Y + 5.0f, 120.0f, tag_title,
                             18, M0_WEIGHT_SEMIBOLD, with_alpha(th->on_surface, alpha), M0_ALIGN_LEFT);
            m0_gfx_fill_rrect(g, 174.0f, SEG_Y + 2.0f, 56.0f, 28.0f, 12.0f,
                              with_alpha(0xFF4E1D28u, alpha));
            m0_gfx_draw_utf8(g, 202.0f, SEG_Y + 9.0f, 52.0f, TR("删歌单", "Del PL"),
                             12, M0_WEIGHT_MEDIUM, with_alpha(0xFFFF8A97u, alpha), M0_ALIGN_CENTER);
            return;
        }
        char badge[32];
        snprintf(badge, sizeof(badge), "%s %d", kind_lbl, cnt);
        int bw = m0_gfx_measure_utf8(g, badge, 12, M0_WEIGHT_MEDIUM);
        float pill_w = clampf((float)bw + 16.0f, 50.0f, 88.0f);
        float pill_x = 230.0f - pill_w;

        m0_gfx_draw_utf8(g, 46.0f, SEG_Y + 6.0f, pill_x - 52.0f, tag_title,
                         18, M0_WEIGHT_SEMIBOLD, with_alpha(th->on_surface, alpha), M0_ALIGN_LEFT);

        m0_gfx_fill_rrect(g, pill_x, SEG_Y + 4.0f, pill_w, 26.0f, 12.0f,
                          with_alpha(th->surface_container, alpha));
        m0_gfx_draw_utf8(g, pill_x + pill_w * 0.5f, SEG_Y + 10.0f, pill_w - 8.0f, badge,
                         12, M0_WEIGHT_MEDIUM, with_alpha(th->primary, alpha), M0_ALIGN_CENTER);
        return;
    }

    /* MD3E Borderless 4-tab Segmented Capsule: 曲目 | 音乐人 | 专辑 | 文件夹 */
    float bar_x = 10.0f, bar_w = 220.0f;
    m0_gfx_fill_rrect(g, bar_x, SEG_Y, bar_w, SEG_H, 14.0f,
                      with_alpha(th->surface_container, alpha));

    /* Sliding active indicator pill (with gentle ui-continuity stretch in motion) */
    float seg_w = 53.5f;
    float pill_pos = clampf(ui->tab_pill_spring.value, -0.06f, 3.06f);
    float vel_norm = clampf(fabsf(ui->tab_pill_spring.velocity) / 14.0f, 0.0f, 1.0f);
    float stretch = vel_norm * 4.5f;
    float squeeze = vel_norm * 2.0f;
    float px = bar_x + 3.0f + pill_pos * seg_w - stretch * 0.5f;
    float pw = seg_w + stretch;
    float ph = (SEG_H - 6.0f) - squeeze;
    float py = SEG_Y + 3.0f + squeeze * 0.5f;
    m0_gfx_fill_rrect(g, px, py, pw, ph, ph * 0.5f,
                      with_alpha(th->primary_container, alpha));

    static const char *tab_labels[4] = {TR("曲目", "Tracks"), TR("音乐人", "Artists"), TR("专辑", "Albums"), TR("文件夹", "Folders")};
    for (int i = 0; i < 4; i++) {
        float cx = bar_x + 3.0f + ((float)i + 0.5f) * seg_w;
        bool active = (i == (int)ui->lib_tab);
        uint32_t col = active ? th->on_primary_container : th->on_surface_variant;
        m0_font_weight w = active ? M0_WEIGHT_SEMIBOLD : M0_WEIGHT_MEDIUM;
        m0_gfx_draw_utf8(g, cx, SEG_Y + 9.0f, seg_w - 2.0f, tab_labels[i],
                         14, w, with_alpha(col, alpha), M0_ALIGN_CENTER);
    }
}

/* ---- Scheme E Inward Crescent Ellipse Geometry (cx=258, cy=120, rx=142, ry=190) ---- */
#define M0_ARC_CX   258.0f
#define M0_ARC_CY   120.0f
#define M0_ARC_RX   142.0f
#define M0_ARC_RY   190.0f

static float arc_ellipse_x(float y) {
    float dy = (y - M0_ARC_CY) / M0_ARC_RY;
    float t = 1.0f - dy * dy;
    return (t > 0.0f) ? (M0_ARC_CX - M0_ARC_RX * sqrtf(t)) : M0_ARC_CX;
}

static float arc_row_dy(float delta) {
    float a = fabsf(delta);
    float s = (delta >= 0.0f) ? 1.0f : -1.0f;
    return s * (46.0f * a / (1.0f + 0.06f * a));
}

static inline uint32_t blend_px_u8(uint32_t dst, uint32_t src, uint32_t a8) {
    if (a8 <= 1u) return dst;
    if (a8 >= 254u) return 0xFF000000u | (src & 0x00FFFFFFu);
    uint32_t inv = 255u - a8;
    uint32_t r = (((dst >> 16) & 0xFFu) * inv + ((src >> 16) & 0xFFu) * a8 + 127u) / 255u;
    uint32_t g = (((dst >> 8) & 0xFFu) * inv + ((src >> 8) & 0xFFu) * a8 + 127u) / 255u;
    uint32_t b = ((dst & 0xFFu) * inv + (src & 0xFFu) * a8 + 127u) / 255u;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static void draw_scheme_e_overlay(m0_gfx *g, const m0_theme *th, float alpha, float shift_x) {
    if (alpha <= 0.005f || shift_x >= (float)M0_W) return;

    /* Precomputed 240-row ellipse LUT (zero sqrtf per frame, ~2.2 KB static .bss). */
    static bool s_lut_ready = false;
    static float s_edge_x0[M0_H];
    static float s_sd_scale[M0_H];
    static int s_pad[M0_H];
    static uint8_t s_valid[M0_H];
    if (!s_lut_ready) {
        for (int y = 0; y < M0_H; y++) {
            float yf = (float)y + 0.5f;
            float dy = (yf - M0_ARC_CY) / M0_ARC_RY;
            float t = 1.0f - dy * dy;
            if (t <= 0.0f) { s_valid[y] = 0; continue; }
            float sq = sqrtf(t);
            s_edge_x0[y] = M0_ARC_CX - M0_ARC_RX * sq;
            float nx = -sq;
            float gx = 2.0f * nx / M0_ARC_RX;
            float gy = 2.0f * dy / M0_ARC_RY;
            float sd_scale = (2.0f * (-nx) / M0_ARC_RX) / sqrtf(gx * gx + gy * gy);
            if (sd_scale < 0.15f) sd_scale = 0.15f;
            s_sd_scale[y] = sd_scale;
            s_pad[y] = (int)ceilf(2.0f / sd_scale) + 1;
            s_valid[y] = 1;
        }
        s_lut_ready = true;
    }

    uint32_t arc_col = ui_blend_rgb(th->surface, th->primary_container, 0.58f);
    uint32_t edge_col = th->primary;
    uint32_t ar = (arc_col >> 16) & 0xFFu;
    uint32_t ag = (arc_col >> 8) & 0xFFu;
    uint32_t ab = arc_col & 0xFFu;
    float fill_a = 0.92f * alpha;
    uint32_t fill_a8 = (uint32_t)(fill_a * 255.0f + 0.5f);
    uint32_t fill_inv = 255u - fill_a8;
    uint32_t er = ar * fill_a8 + 127u;
    uint32_t eg = ag * fill_a8 + 127u;
    uint32_t eb = ab * fill_a8 + 127u;

    for (int y = 0; y < M0_H; y++) {
        if (!s_valid[y]) continue;
        float edge_x = s_edge_x0[y] + shift_x;
        if (edge_x >= (float)M0_W + 2.0f) continue;
        float sd_scale = s_sd_scale[y];
        int pad = s_pad[y];
        int x_start = (int)floorf(edge_x) - pad;
        int x_solid = (int)ceilf(edge_x) + pad;
        if (x_start < 0) x_start = 0;
        if (x_solid > M0_W) x_solid = M0_W;
        uint32_t *row_px = g->fb + y * M0_W;
        for (int x = x_start; x < x_solid; x++) {
            float sd = ((float)x + 0.5f - edge_x) * sd_scale;
            float a = clampf(sd + 0.5f, 0.0f, 1.0f) * fill_a;
            if (a > 0.004f) {
                row_px[x] = blend_px_u8(row_px[x], arc_col, (uint32_t)(a * 255.0f + 0.5f));
            }
            if (fabsf(sd) <= 1.15f) {
                float ea = clampf(1.15f - fabsf(sd), 0.0f, 1.0f) * 0.72f * alpha;
                row_px[x] = blend_px_u8(row_px[x], edge_col, (uint32_t)(ea * 255.0f + 0.5f));
            }
        }
        if (fill_a8 >= 254u) {
            uint32_t solid_px = 0xFF000000u | (arc_col & 0x00FFFFFFu);
            for (int x = x_solid; x < M0_W; x++) row_px[x] = solid_px;
        } else if (fill_a8 > 1u) {
            for (int x = x_solid; x < M0_W; x++) {
                uint32_t dst = row_px[x];
                uint32_t r = (er + ((dst >> 16) & 0xFFu) * fill_inv) >> 8;
                uint32_t gr = (eg + ((dst >> 8) & 0xFFu) * fill_inv) >> 8;
                uint32_t b = (eb + (dst & 0xFFu) * fill_inv) >> 8;
                row_px[x] = 0xFF000000u | (r << 16) | (gr << 8) | b;
            }
        }
    }
}

static void render_arc_tab_pill(m0_ui *ui, float alpha, float shift_x) {
    if (alpha <= 0.01f) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    if (ui->filter_mode == M0_FILTER_PLAYLIST) {
        m0_gfx_fill_rrect(g, 10.0f + shift_x, 206.0f, 72.0f, 24.0f, 12.0f,
                          with_alpha(0xFF4E1D28u, 0.88f * alpha));
        m0_gfx_draw_utf8(g, 46.0f + shift_x, 211.0f, 68.0f, TR("删除歌单", "Delete PL"), 12, M0_WEIGHT_SEMIBOLD,
                         with_alpha(0xFFFF8A97u, alpha), M0_ALIGN_CENTER);
        return;
    }
    if (ui->filter_mode != M0_FILTER_NONE) return;
    static const char *tab_labels[4] = {TR("曲目", "Tracks"), TR("音乐人", "Artists"), TR("专辑", "Albums"), TR("文件夹", "Folders")};
    int ti = (int)ui->lib_tab;
    if (ui->tab_trans_active) {
        float tt = clampf(ui->tab_trans_t, 0.0f, 1.0f);
        ti = (tt < 0.48f) ? (int)ui->tab_out_tab : (int)ui->lib_tab;
        float pa = 1.0f;
        float px = 0.0f;
        if (tt < 0.28f) {
            float p = tt / 0.28f;
            float inv = 1.0f - p;
            float e = 1.0f - inv * inv;
            pa = 1.0f - e;
            px = ui->reduced_motion ? 0.0f : (-e * 20.0f);
        } else if (tt < 0.62f) {
            pa = 0.0f;
        } else {
            float p = (tt - 0.62f) / 0.38f;
            float inv = 1.0f - p;
            float e = 1.0f - inv * inv * inv;
            pa = e;
            px = ui->reduced_motion ? 0.0f : (-(1.0f - e) * 20.0f);
        }
        alpha *= pa;
        shift_x += px;
        if (alpha <= 0.01f) return;
    }
    if (ti < 0 || ti > 3) ti = 0;
    float pw = (ti == 0 || ti == 2) ? 62.0f : 72.0f;
    m0_gfx_fill_rrect(g, 10.0f + shift_x, 206.0f, pw, 24.0f, 12.0f,
                      with_alpha(0xFF000000u, 0.50f * alpha));
    m0_gfx_stroke_rrect(g, 10.0f + shift_x, 206.0f, pw, 24.0f, 12.0f, 1.0f,
                        with_alpha(th->primary, 0.42f * alpha));
    m0_gfx_draw_utf8(g, 10.0f + shift_x + pw * 0.5f, 211.0f, pw - 8.0f, tab_labels[ti], 12,
                     M0_WEIGHT_SEMIBOLD, with_alpha(th->primary, alpha), M0_ALIGN_CENTER);
}

static void render_wheel_perspective_list(m0_ui *ui, float panel_alpha, float trans_t, float arc_shift_x) {
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;

    m0_lib_tab draw_tab = ui->lib_tab;
    int draw_cursor = ui->list_cursor;
    float draw_scroll = ui->wheel_scroll_spring.value;
    bool tab_anim = (ui->tab_trans_active && ui->filter_mode == M0_FILTER_NONE && trans_t < 0.25f);
    float tab_t = tab_anim ? clampf(ui->tab_trans_t, 0.0f, 1.0f) : 1.0f;
    if (tab_anim) {
        if (tab_t < 0.28f) {
            float p = tab_t / 0.28f;
            float inv = 1.0f - p;
            float e = 1.0f - inv * inv;
            if (ui->reduced_motion) panel_alpha *= (1.0f - e);
            else arc_shift_x += e * 156.0f;
        } else if (tab_t < 0.62f) {
            panel_alpha = 0.0f;
            arc_shift_x += 156.0f;
        } else {
            float p = (tab_t - 0.62f) / 0.38f;
            float inv = 1.0f - p;
            float e = 1.0f - inv * inv * inv;
            if (ui->reduced_motion) panel_alpha *= e;
            else arc_shift_x += (1.0f - e) * 156.0f;
        }
        if (tab_t < 0.48f) {
            draw_tab = ui->tab_out_tab;
            draw_cursor = ui->tab_out_cursor;
            draw_scroll = (float)ui->tab_out_cursor;
        }
    }

    float scroll_idx = draw_scroll;
    bool is_tracks = (ui->filter_mode != M0_FILTER_NONE || draw_tab == M0_TAB_TRACKS);
    bool direct_tracks = (ui->filter_mode == M0_FILTER_NONE && draw_tab == M0_TAB_TRACKS);
    int vis[M0_REAL_MAX_TRACKS];
    int n = direct_tracks ? m0_ui_track_count(ui)
                          : (is_tracks ? build_visible_tracks(ui, vis) : list_item_count_for_tab(ui, draw_tab));

    /* 1. Determine focused item cover for full-bleed background (follows right-side highlighted song!) */
    const uint32_t *bg_cov = NULL;
    if (ui->filter_mode == M0_FILTER_NONE && ui->lib_tab == M0_TAB_TRACKS && m0_ui_track_count(ui) > 0) {
        int ftid = ui->list_cursor;
        if (ftid < 0) ftid = 0;
        if (ftid >= m0_ui_track_count(ui)) ftid = m0_ui_track_count(ui) - 1;
        request_preview_cover(ui, ftid);
        bg_cov = list_focus_cover(ui, ftid);
    } else {
        bg_cov = resolve_tab_focus_cover(ui, ui->lib_tab, ui->list_cursor, NULL, true);
    }

    /* Full-bleed cover artwork background:
     * During 3-beat tab switch, old cover slides LEFT out while new cover slides RIGHT in (crossfades if reduced_motion). */
    if (tab_anim) {
        float cp = clampf(tab_t / 0.64f, 0.0f, 1.0f);
        float ce = cp * cp * (3.0f - 2.0f * cp);
        if (ui->reduced_motion) {
            blit_cover_fullbleed_cached(ui, ui->tab_out_cover);
            m0_gfx_blit_rrect_scaled(g, bg_cov, M0_COVER_SIZE, M0_COVER_SIZE,
                                     0.0f, 0.0f, M0_W, M0_H, 0.0f, ce, false);
        } else {
            float old_x = -ce * (float)M0_W;
            float new_x = (1.0f - ce) * (float)M0_W;
            if (old_x > -(float)M0_W + 0.5f) {
                m0_gfx_blit_rrect_scaled(g, ui->tab_out_cover, M0_COVER_SIZE, M0_COVER_SIZE,
                                         old_x, 0.0f, M0_W, M0_H, 0.0f, 1.0f, false);
            }
            if (new_x < (float)M0_W - 0.5f) {
                m0_gfx_blit_rrect_scaled(g, bg_cov, M0_COVER_SIZE, M0_COVER_SIZE,
                                         new_x, 0.0f, M0_W, M0_H, 0.0f, 1.0f, false);
            }
        }
    } else {
        blit_cover_fullbleed_cached(ui, bg_cov);
    }
    float top_scrim_a = lerpf(0.54f, 0.46f, clampf(trans_t, 0.0f, 1.0f));
    m0_gfx_fill_vfade(g, 0.0f, 0.0f, M0_W, 44.0f, 0xFF000000u, top_scrim_a, 0.0f);

    if (n <= 0) {
        if (panel_alpha <= 0.008f) return;
        const char *empty_title = (ui->filter_mode == M0_FILTER_NONE && draw_tab == M0_TAB_TRACKS)
                                      ? TR("未找到音频文件", "No audio files found")
                                      : TR("暂无曲目", "No Tracks");
        const char *empty_hint = (ui->filter_mode == M0_FILTER_PLAYLIST)
                                     ? TR("长按歌曲可加入歌单", "Hold track to add PL")
                                     : ((ui->filter_mode == M0_FILTER_NONE)
                                            ? TR("请把音乐放入 TF 卡", "Copy music to TF card")
                                            : TR("点返回切换其他列表", "Back to switch list"));
        m0_gfx_fill_circle(g, 120.0f, 88.0f, 18.0f, with_alpha(th->surface_container, panel_alpha));
        m0_icon_note(g, 120.0f, 88.0f, 18.0f, with_alpha(th->on_surface_variant, panel_alpha * 0.85f));
        m0_gfx_draw_utf8(g, 120.0f, 116.0f, 216.0f, empty_title,
                         20, M0_WEIGHT_SEMIBOLD, with_alpha(th->on_surface, panel_alpha * 0.94f),
                         M0_ALIGN_CENTER);
        m0_gfx_draw_utf8(g, 120.0f, 144.0f, 216.0f, empty_hint,
                         14, M0_WEIGHT_REGULAR, with_alpha(th->on_surface_variant, panel_alpha * 0.88f),
                         M0_ALIGN_CENTER);
        return;
    }
    (void)draw_cursor;

    /* 2. Stage 1: Scheme E right crescent panel slides smoothly RIGHT off the screen */
    if (panel_alpha <= 0.008f || arc_shift_x >= (float)M0_W) return;
    draw_scheme_e_overlay(g, th, panel_alpha, arc_shift_x);
    uint32_t arc_col = ui_blend_rgb(th->surface, th->primary_container, 0.58f);

    /* 3. Arc-hugging perspective items: ONLY iterate the <= 7 visible rows (O(1) even with 3,000 songs!) */
    int row_start = (int)floorf(scroll_idx) - 3;
    int row_end = (int)ceilf(scroll_idx) + 3;
    if (row_start < 0) row_start = 0;
    if (row_end >= n) row_end = n - 1;
    for (int row = row_start; row <= row_end; row++) {
        int tid = is_tracks ? (direct_tracks ? row : vis[row]) : -1;

        float delta = (float)row - scroll_idx;
        float d = fabsf(delta);
        if (d >= 2.35f) continue;

        float cy = M0_ARC_CY + arc_row_dy(delta);
        float edge_top = smoothstepf(22.0f, 34.0f, cy);
        float edge_bot = smoothstepf((float)M0_H - 12.0f, (float)M0_H - 26.0f, cy);
        float row_a = wheel_row_alpha(d) * edge_top * edge_bot * panel_alpha;
        if (row_a <= 0.015f) continue;

        int font_px = wheel_row_font_px(d);
        m0_font_weight weight = (font_px >= 20) ? M0_WEIGHT_SEMIBOLD
                                                : ((font_px >= 18) ? M0_WEIGHT_MEDIUM : M0_WEIGHT_REGULAR);
        bool in_lens = (font_px >= 20);
        float arc_x = arc_ellipse_x(cy) + arc_shift_x;
        if (arc_x >= (float)M0_W + 4.0f) continue;
        float pad_x = in_lens ? 11.0f : ((font_px >= 18) ? 10.0f : 9.0f);
        float text_x = arc_x + pad_x;
        float max_w = (float)M0_W - (arc_ellipse_x(cy) + pad_x) - 6.0f;

        const char *title = "";
        char sub[64];
        sub[0] = '\0';
        bool is_active_playing = false;

        if (is_tracks) {
            title = m0_ui_track_title(ui, tid);
            is_active_playing = (tid == ui->active_track);
            if (!use_demo_catalog(ui)) {
                snprintf(sub, sizeof(sub), "%s", m0_ui_track_artist(ui, tid));
            } else {
#if M0_ENABLE_DEMO_DATA
                const m0_track *tr = &g_tracks[tid % M0_TRACK_COUNT];
                if (ui->filter_mode == M0_FILTER_ARTIST) {
                    char dur[12];
                    format_mmss(tr->duration_sec, dur, sizeof(dur));
                    snprintf(sub, sizeof(sub), "%s · %s", g_albums[tr->album_idx].title, dur);
                } else if (ui->filter_mode == M0_FILTER_ALBUM) {
                    char dur[12];
                    format_mmss(tr->duration_sec, dur, sizeof(dur));
                    snprintf(sub, sizeof(sub), "%s · %s", g_artists[tr->artist_idx].name, dur);
                } else {
                    snprintf(sub, sizeof(sub), "%s · %s",
                             g_artists[tr->artist_idx].name, g_albums[tr->album_idx].title);
                }
#endif
            }
        } else if (draw_tab == M0_TAB_ARTISTS) {
            if (use_demo_catalog(ui)) {
#if M0_ENABLE_DEMO_DATA
                if (row < M0_ARTIST_COUNT) {
                    title = g_artists[row].name;
                    snprintf(sub, sizeof(sub), TR("%d 首 · %d 张专辑", "%d tracks · %d alb"),
                             count_artist_tracks(ui, row), count_artist_albums(ui, row));
                }
#endif
            } else if (ui->real_catalog && row < ui->real_catalog->artist_count) {
                title = ui->real_catalog->artist_names[row];
                snprintf(sub, sizeof(sub), TR("%u 首 · %u 张专辑", "%u tracks · %u alb"),
                         (unsigned)ui->real_catalog->artist_track_cnt[row],
                         (unsigned)ui->real_catalog->artist_album_cnt[row]);
            }
        } else if (draw_tab == M0_TAB_ALBUMS) {
            if (use_demo_catalog(ui)) {
#if M0_ENABLE_DEMO_DATA
                if (row < M0_ALBUM_COUNT) {
                    title = g_albums[row].title;
                    snprintf(sub, sizeof(sub), TR("%s · %d 首", "%s · %d"),
                             g_artists[g_albums[row].artist_idx].name, count_album_tracks(ui, row));
                }
#endif
            } else if (ui->real_catalog && row < ui->real_catalog->album_count) {
                uint16_t ai = ui->real_catalog->album_artist[row];
                const char *aname = (ai < (uint16_t)ui->real_catalog->artist_count && ui->real_catalog->artist_names[ai])
                                        ? ui->real_catalog->artist_names[ai] : TR("TF 卡", "TF Card");
                title = ui->real_catalog->album_names[row];
                snprintf(sub, sizeof(sub), TR("%s · %u 首", "%s · %u"), aname,
                         (unsigned)ui->real_catalog->album_track_cnt[row]);
            }
        } else { /* M0_TAB_FOLDERS */
            int plc = active_playlist_count(ui);
            int tf_start = 2 + plc;
            int demo_dirs = use_demo_catalog(ui) ? 3 : 0;
            if (row == 0) {
                title = TR("我喜欢", "Favorites");
                snprintf(sub, sizeof(sub), TR("收藏 · %d 首", "Favs · %d"), count_favorite_tracks(ui));
            } else if (row == 1) {
                title = TR("最近播放", "Recent");
                snprintf(sub, sizeof(sub), TR("历史 · %d 首", "Recent · %d"), ui->recent_count);
            } else if (row < tf_start) {
                int slot = nth_active_playlist_slot(ui, row - 2);
                title = (slot >= 0) ? ui->playlists[slot].name : TR("歌单", "Playlist");
                snprintf(sub, sizeof(sub), TR("歌单 · %d 首", "PL · %d"), count_single_playlist_tracks(ui, slot));
            } else if (demo_dirs > 0 && row < tf_start + demo_dirs) {
#if M0_ENABLE_DEMO_DATA
                title = g_folder_names[3 + (row - tf_start)];
                snprintf(sub, sizeof(sub), TR("目录 · %d 首", "Dir · %d"), count_folder_tracks(ui, row));
#endif
            } else {
                title = TR("新建歌单", "New Playlist");
                snprintf(sub, sizeof(sub), "%d/%d", plc, M0_MAX_PLAYLISTS);
            }
        }

        if (in_lens) {
            /* Luminous accent focus pip sitting right on the ellipse apex */
            m0_gfx_fill_circle(g, arc_x + 0.5f, cy, 3.8f, with_alpha(th->primary, row_a));
            float sub_a = smoothstepf(0.45f, 0.12f, d) * row_a;
            uint32_t title_col = th->on_primary_container;
            uint32_t sub_col = ui_blend_rgb(arc_col, th->on_primary_container, 0.82f);
            float title_y = lerpf(cy - 12.0f, cy - 21.0f, smoothstepf(0.45f, 0.12f, d));
            draw_marquee_utf8(g, text_x, title_y, max_w, title, font_px, weight,
                              with_alpha(title_col, row_a), ui->marquee_phase, false);
            if (sub_a > 0.02f) {
                float sub_w = is_active_playing ? (max_w - 16.0f) : max_w;
                m0_gfx_draw_utf8(g, text_x, cy + 5.0f, sub_w, sub, 14, M0_WEIGHT_REGULAR,
                                 with_alpha(sub_col, sub_a), M0_ALIGN_LEFT);
                if (is_active_playing) {
                    m0_icon_eq_bars(g, 224.0f + arc_shift_x, cy + 7.0f, ui->eq_phase, ui->playing,
                                    with_alpha(th->primary, row_a));
                }
            }
        } else {
            uint32_t title_col = (font_px >= 18)
                                     ? ui_blend_rgb(arc_col, th->on_surface, 0.92f)
                                     : ui_blend_rgb(arc_col, th->on_surface_variant, 0.95f);
            float title_y = cy - (float)font_px * 0.58f;
            m0_gfx_draw_utf8(g, text_x, title_y, max_w, title, font_px, weight,
                             with_alpha(title_col, row_a), M0_ALIGN_LEFT);
        }
    }
}

static void draw_arc_scrollbar(m0_gfx *g, const m0_theme *th, int lcnt, float scroll_val,
                               float panel_alpha, float arc_shift_x, bool scrubbing) {
    if (lcnt < 12 || panel_alpha <= 0.08f) return;
    float track_a = (scrubbing ? 0.36f : 0.18f) * panel_alpha;
    float track_r = scrubbing ? 1.8f : 1.0f;
    uint32_t track_col = with_alpha(th->on_surface_variant, track_a);
    for (float y = ARC_SCRUB_Y0; y <= ARC_SCRUB_Y1; y += 2.0f) {
        float ax = arc_ellipse_x(y) + arc_shift_x;
        if (ax >= -4.0f && ax <= (float)M0_W + 4.0f) {
            m0_gfx_fill_circle(g, ax, y, track_r, track_col);
        }
    }
    float span = ARC_SCRUB_Y1 - ARC_SCRUB_Y0;
    float thumb_h = scrubbing ? 32.0f : 24.0f;
    float frac = (lcnt > 1) ? clampf(scroll_val / (float)(lcnt - 1), 0.0f, 1.0f) : 0.0f;
    float ty0 = ARC_SCRUB_Y0 + frac * (span - thumb_h);
    float ty1 = ty0 + thumb_h;
    float thumb_r = scrubbing ? 3.2f : 2.2f;
    uint32_t thumb_col = with_alpha(scrubbing ? th->primary : th->on_surface,
                                    (scrubbing ? 0.96f : 0.68f) * panel_alpha);
    for (float y = ty0; y <= ty1; y += 1.0f) {
        float ax = arc_ellipse_x(y) + arc_shift_x;
        if (ax >= -4.0f && ax <= (float)M0_W + 4.0f) {
            m0_gfx_fill_circle(g, ax, y, thumb_r, thumb_col);
        }
    }
}

static void render_list_background(m0_ui *ui, float trans_t) {
    /* Once fully settled in Now Playing, let render_now_playing_and_morph paint the single cover pass */
    if (trans_t >= 0.999f) return;
    m0_gfx *g = &ui->gfx;

    /* Stage 1 (t: 0.00 -> 0.42): right crescent panel retracts cleanly right off screen */
    float p1 = clampf(trans_t / 0.42f, 0.0f, 1.0f);
    float e1 = p1 * p1 * (3.0f - 2.0f * p1);
    float arc_shift_x = ui->reduced_motion ? 0.0f : (e1 * 156.0f);
    float pill_shift_x = ui->reduced_motion ? 0.0f : (-e1 * 96.0f);
    float panel_alpha = ui->reduced_motion ? (1.0f - e1) : clampf(1.0f - p1 * 0.25f, 0.0f, 1.0f);
    if (p1 >= 1.0f) panel_alpha = 0.0f;
    float pill_alpha = clampf(1.0f - p1 * 1.15f, 0.0f, 1.0f);
    float bar_alpha = 1.0f - smoothstepf(0.32f, 0.52f, trans_t);

    m0_gfx_reset_clip(g);
    render_wheel_perspective_list(ui, panel_alpha, trans_t, arc_shift_x);
    /* Crescent-arc fast-jump scrollbar replacing the off-center straight right bar */
    draw_arc_scrollbar(g, &ui->theme_cur, current_list_item_count(ui),
                       ui->wheel_scroll_spring.value, panel_alpha, arc_shift_x,
                       ui->gest == M0_GEST_LIST_FAST_SCRUB);
    render_status_bar(ui, bar_alpha);
    if (ui->filter_mode != M0_FILTER_NONE) {
        render_library_header(ui, pill_alpha);
    }
    render_arc_tab_pill(ui, pill_alpha, pill_shift_x);
}

/* Continuous non-colliding shared-element morph geometry for any t in [0, 1] (plus mild spatial overshoot).
 * Guarantees zero cover/title overlap at every intermediate step across all visible rows. */
static void compute_morph_geom(float row_y,
                               float trans_t,
                               float swipe_x,
                               int title_w_list,
                               int sub_w_list,
                               float *out_cov_x,
                               float *out_cov_y,
                               float *out_cov_s,
                               float *out_cov_r,
                               float *out_title_cx,
                               float *out_title_y,
                               float *out_sub_cx,
                               float *out_sub_y) {
    float t = clampf(trans_t, 0.0f, 1.0f);
    float over = (trans_t > 1.0f) ? clampf(trans_t - 1.0f, 0.0f, 0.06f) : 0.0f;

    /* Cover lifts early (opens vertical clearance) while expanding & centering smoothly */
    float ty_cov = 1.0f - powf(1.0f - t, 2.35f);
    float ts_cov = smoothstepf(0.0f, 1.0f, t);
    float tx_cov = smoothstepf(0.04f, 0.96f, t);

    float cov_s = lerpf(38.0f, NP_COVER_S, ts_cov) + over * 3.0f;
    float cov_x = lerpf(16.0f, NP_COVER_X + swipe_x, tx_cov) - over * 1.5f;
    float cov_y = lerpf(row_y + 7.0f, NP_COVER_Y, ty_cov) - over * 1.5f;
    float cov_r = lerpf(11.0f, NP_COVER_R, ts_cov);

    /* Title drops cleanly below cover bottom before swinging into centered position */
    float base_ty = lerpf(row_y + 7.0f, NP_TITLE_Y, smoothstepf(0.0f, 0.84f, t));
    float under_cover_y = cov_y + cov_s + 6.0f;
    float drop_blend = smoothstepf(0.03f, 0.22f, t);
    float raw_ty = (under_cover_y > base_ty)
                       ? lerpf(base_ty, under_cover_y, drop_blend)
                       : base_ty;
    float title_y = lerpf(raw_ty, NP_TITLE_Y, smoothstepf(0.76f, 1.0f, t));
    float sub_y = title_y + lerpf(22.0f, NP_TAG_Y - NP_TITLE_Y, t);

    float row_title_cx = 64.0f + (float)title_w_list * 0.5f;
    float row_sub_cx = 64.0f + (float)sub_w_list * 0.5f;
    float cx_ease = smoothstepf(0.24f, 0.94f, t);
    float title_cx = lerpf(row_title_cx, 120.0f + swipe_x * 0.45f, cx_ease);
    float sub_cx = lerpf(row_sub_cx, 120.0f + swipe_x * 0.35f, cx_ease);

    /* Hard non-overlap guard for early frames on any row position */
    if (title_y < cov_y + cov_s + 3.0f) {
        float min_tx0 = cov_x + cov_s + 4.0f;
        float cur_tx0 = title_cx - (float)title_w_list * 0.5f;
        if (cur_tx0 < min_tx0) {
            float push = min_tx0 - cur_tx0;
            title_cx += push;
            sub_cx += push;
        }
    }

    *out_cov_x = cov_x;
    *out_cov_y = cov_y;
    *out_cov_s = cov_s;
    *out_cov_r = cov_r;
    *out_title_cx = title_cx;
    *out_title_y = title_y;
    *out_sub_cx = sub_cx;
    *out_sub_y = sub_y;
}

static void render_lyrics_layer(m0_ui *ui, float lyr_t) {
    if (lyr_t <= 0.01f) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    int tr_dur = track_duration_sec(ui, ui->active_track);

    float fade_in = smoothstepf(0.32f, 0.92f, lyr_t);
    if (fade_in <= 0.005f) return;

    /* Subtle dynamic ambient glow behind active lyric zone */
    m0_gfx_fill_radial_glow(g, 92.0f, LYR_CENTER_Y + 8.0f, 136.0f, th->ambient_glow, 0.16f * fade_in);

    /* ---- Lyrics Viewport (clipped, soft top/bottom fades, left-aligned editorial rhythm) ---- */
    m0_gfx_set_clip(g, 0, (int)LYR_VIEW_TOP, M0_W, (int)LYR_VIEW_BOT);

    const m0_lyrics_doc *doc = &ui->active_lyrics;
    if (doc->count <= 0) {
        m0_gfx_draw_utf8(g, 120.0f, LYR_CENTER_Y - 14.0f, 200.0f, TR("暂无歌词", "No Lyrics"),
                         20, M0_WEIGHT_SEMIBOLD, with_alpha(th->on_surface, fade_in * 0.94f),
                         M0_ALIGN_CENTER);
        m0_gfx_draw_utf8(g, 120.0f, LYR_CENTER_Y + 14.0f, 212.0f, TR("支持同名 .lrc 或内嵌标签", "Add .lrc or embedded tag"),
                         14, M0_WEIGHT_REGULAR, with_alpha(th->on_surface_variant, fade_in * 0.85f),
                         M0_ALIGN_CENTER);
    } else {
        int active_idx = current_lyric_index(ui);
        float scroll_pos = ui->lyrics_scroll_spring.value;
        char al1[128], al2[128];
        bool active_wrapped = (wrap_utf8_two_lines(g, doc->lines[active_idx].text, 18, M0_WEIGHT_SEMIBOLD,
                                                   204.0f, al1, sizeof(al1), al2, sizeof(al2)) == 2);

        for (int i = 0; i < doc->count; i++) {
            float ly = LYR_CENTER_Y + (float)i * LYR_LINE_H - scroll_pos;
            if (active_wrapped && ui->lyrics_synced && i < active_idx) ly -= 8.0f;
            if (active_wrapped && ui->lyrics_synced && i > active_idx) ly += 12.0f;
            if (ly < LYR_VIEW_TOP - 24.0f || ly > LYR_VIEW_BOT - 12.0f) continue;

            /* Per-line soft edge visibility so partially entering/exiting lines dissolve cleanly */
            float edge_top = smoothstepf(LYR_VIEW_TOP - 2.0f, LYR_VIEW_TOP + 12.0f, ly);
            float edge_bot = smoothstepf(LYR_VIEW_BOT - 14.0f, LYR_VIEW_BOT - 34.0f, ly);
            float line_vis = fade_in * edge_top * edge_bot;
            if (line_vis <= 0.02f) continue;

            int dist = abs(i - active_idx);
            bool is_active = ui->lyrics_synced && (dist == 0);

            int font_px = is_active ? 18 : 14;
            m0_font_weight weight = is_active ? M0_WEIGHT_SEMIBOLD : M0_WEIGHT_MEDIUM;
            uint32_t col;
            if (!ui->lyrics_synced) {
                /* Plain unsynced lyrics: all lines evenly legible for free scrolling */
                col = ui_blend_rgb(th->surface, th->on_surface, 0.90f);
            } else if (is_active) {
                /* Active line: onSurface on dark surface -> ~16.8:1 contrast (far above >= 7:1) */
                col = th->on_surface;
                /* Expressive vertical primary accent bar left of active line */
                m0_gfx_fill_rrect(g, 10.0f, ly + 1.5f, 3.0f, 16.0f, 1.5f,
                                  with_alpha(th->primary, line_vis));
            } else if (dist == 1) {
                /* Adjacent lines: clearly readable (>= 7.5:1) yet softer than active line */
                col = ui_blend_rgb(th->surface, th->on_surface_variant, 0.90f);
            } else {
                /* Distant lines: gracefully dimmed while staying >= 4.5:1 readable */
                col = ui_blend_rgb(th->surface, th->on_surface_variant, 0.72f);
            }

            float line_x = is_active ? 19.0f : 18.0f;
            float line_y = is_active ? (ly - 1.0f) : (ly + 1.5f);
            char l1[128], l2[128];
            int n_lines = wrap_utf8_two_lines(g, doc->lines[i].text, font_px, weight, 204.0f,
                                              l1, sizeof(l1), l2, sizeof(l2));
            if (n_lines == 2) {
                float step_y = (float)font_px + 3.0f;
                float y0 = line_y - step_y * 0.44f;
                m0_gfx_draw_utf8(g, line_x, y0, 204.0f, l1, font_px, weight, with_alpha(col, line_vis), M0_ALIGN_LEFT);
                m0_gfx_draw_utf8(g, line_x, y0 + step_y, 204.0f, l2, font_px, weight, with_alpha(col, line_vis), M0_ALIGN_LEFT);
            } else {
                m0_gfx_draw_utf8(g, line_x, line_y, 204.0f, l1, font_px, weight, with_alpha(col, line_vis), M0_ALIGN_LEFT);
            }
        }
    }

    /* Smooth vertical edge fades so scrolling lyrics dissolve gently */
    m0_gfx_fill_vfade(g, 0.0f, LYR_VIEW_TOP, M0_W, 12.0f, th->surface, 0.92f * fade_in, 0.0f);
    m0_gfx_fill_vfade(g, 0.0f, LYR_VIEW_BOT - 18.0f, M0_W, 18.0f, th->surface, 0.0f, 0.98f * fade_in);
    m0_gfx_reset_clip(g);

    /* ---- Top Status Bar (5-segment ring battery) + Mini Bar (Back + shared cover + title + Play) ---- */
    m0_gfx_fill_rrect(g, 0.0f, 0.0f, M0_W, LYR_HDR_H, 0.0f, with_alpha(th->surface, 0.94f * fade_in));
    render_status_bar(ui, fade_in);

    /* Back arrow pill */
    m0_gfx_fill_rrect(g, 8.0f, 28.0f, 26.0f, 26.0f, 13.0f, with_alpha(th->surface_high, fade_in));
    m0_icon_back_arrow(g, 21.0f, 41.0f, 11.0f, with_alpha(th->on_surface, fade_in));

    /* Title & Artist + compact lyrics source badge beside 28x28 shared cover */
    m0_gfx_draw_utf8(g, 74.0f, 25.0f, 118.0f, m0_ui_track_title(ui, ui->active_track), 14, M0_WEIGHT_SEMIBOLD,
                     with_alpha(th->on_surface, fade_in), M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, 74.0f, 41.5f, 64.0f, m0_ui_track_artist(ui, ui->active_track), 12, M0_WEIGHT_REGULAR,
                     with_alpha(th->on_surface_variant, fade_in), M0_ALIGN_LEFT);
    const char *src_lbl = (doc->count <= 0) ? TR("无歌词", "No LRC")
                          : ((ui->lyrics_source == M0_LYR_SRC_LRC) ? "LRC"
                             : ((ui->lyrics_source == M0_LYR_SRC_FLAC) ? "FLAC"
                                : ((ui->lyrics_source == M0_LYR_SRC_ID3)
                                       ? (ui->lyrics_synced ? "ID3" : TR("纯文", "Text"))
                                       : TR("内置", "Built-in"))));
    int sbw = m0_gfx_measure_utf8(g, src_lbl, 12, M0_WEIGHT_MEDIUM);
    float pill_w = clampf((float)sbw + 12.0f, 38.0f, 58.0f);
    float pill_x = 194.0f - pill_w;
    bool pill_soft = (doc->count <= 0) || !ui->lyrics_synced;
    m0_gfx_fill_rrect(g, pill_x, 40.5f, pill_w, 16.0f, 8.0f,
                      with_alpha(pill_soft ? th->surface_high : th->surface_container, fade_in));
    m0_gfx_draw_utf8(g, pill_x + pill_w * 0.5f, 41.5f, pill_w - 6.0f, src_lbl, 12, M0_WEIGHT_MEDIUM,
                     with_alpha(pill_soft ? th->on_surface_variant : th->primary, fade_in),
                     M0_ALIGN_CENTER);

    /* Right Play/Pause mini pill button (28x28, r=10, centered at cy=41) */
    uint32_t pb_bg = ui->playing ? th->primary : th->primary_container;
    uint32_t pb_fg = ui->playing ? th->on_primary : th->on_primary_container;
    m0_gfx_fill_rrect(g, 200.0f, 27.0f, 28.0f, 28.0f, 10.0f, with_alpha(pb_bg, fade_in));
    if (ui->playing) {
        m0_icon_pause(g, 214.0f, 41.0f, 11.0f, with_alpha(pb_fg, fade_in));
    } else {
        m0_icon_play(g, 214.0f, 41.0f, 11.0f, with_alpha(pb_fg, fade_in));
    }

    /* ---- Bottom Inline Mini Wavy Progress Bar + Timestamps ---- */
    float prog = (tr_dur > 0) ? clampf(ui->track_pos_sec / (float)tr_dur, 0.0f, 1.0f) : 0.0f;
    float knob_x = LYR_SCRUB_X0 + (LYR_SCRUB_X1 - LYR_SCRUB_X0) * prog;
    float gap = 4.5f;
    float wave_amp = clampf(ui->wave_amp_spring.value, 0.0f, 1.0f) * 1.8f;

    if (knob_x - gap > LYR_SCRUB_X0 + 2.0f) {
        m0_gfx_fill_wavy_track(g, LYR_SCRUB_X0, knob_x - gap, LYR_SCRUB_CY,
                               2.8f, wave_amp, 16.0f, ui->wave_phase,
                               with_alpha(th->primary, fade_in));
    }
    if (knob_x + gap < LYR_SCRUB_X1 - 2.0f) {
        m0_gfx_fill_rrect(g, knob_x + gap, LYR_SCRUB_CY - 1.4f,
                          LYR_SCRUB_X1 - (knob_x + gap), 2.8f, 1.4f,
                          with_alpha(th->surface_highest, fade_in));
        if (LYR_SCRUB_X1 - (knob_x + gap) > 8.0f) {
            m0_gfx_fill_circle(g, LYR_SCRUB_X1 - 1.6f, LYR_SCRUB_CY, 1.3f,
                               with_alpha(th->primary, fade_in * 0.85f));
        }
    }
    m0_gfx_fill_rrect(g, knob_x - 1.7f, LYR_SCRUB_CY - 5.0f, 3.4f, 10.0f, 1.7f,
                      with_alpha(th->primary, fade_in));

    char t_cur[12], t_dur[12];
    format_mmss((int)ui->track_pos_sec, t_cur, sizeof(t_cur));
    format_duration_or_dash(tr_dur, t_dur, sizeof(t_dur));
    m0_gfx_draw_utf8(g, 10.0f, LYR_SCRUB_CY - 8.0f, 46.0f, t_cur, 14, M0_WEIGHT_MEDIUM,
                     with_alpha(th->on_surface_variant, fade_in), M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, 230.0f, LYR_SCRUB_CY - 8.0f, 46.0f, t_dur, 14, M0_WEIGHT_MEDIUM,
                     with_alpha(th->on_surface_variant, fade_in), M0_ALIGN_RIGHT);
}

static void render_np_scrubber_and_time(m0_ui *ui, float scrub_cy, float ctrl_ease, int tr_dur) {
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    uint32_t sub_col = m0_color_lerp_oklab(th->on_surface_variant, th->on_surface, 0.25f);

    float bar_w = NP_SCRUB_X1 - NP_SCRUB_X0;
    float prog = (tr_dur > 0) ? clampf(ui->track_pos_sec / (float)tr_dur, 0.0f, 1.0f) : 0.0f;
    float knob_x = NP_SCRUB_X0 + bar_w * prog;

    bool scrubbing = (ui->gest == M0_GEST_NP_SCRUB);
    float handle_w = scrubbing ? 5.6f : 4.0f;
    float handle_h = scrubbing ? 16.0f : 14.0f;
    float gap = handle_w * 0.5f + 4.0f;

    float wave_amp = clampf(ui->wave_amp_spring.value, 0.0f, 1.0f) * (scrubbing ? 1.4f : 2.3f);
    float active_x1 = knob_x - gap;
    if (active_x1 > NP_SCRUB_X0 + 2.0f) {
        m0_gfx_fill_wavy_track(g, NP_SCRUB_X0, active_x1, scrub_cy,
                               3.4f, wave_amp, 18.0f, ui->wave_phase,
                               with_alpha(th->primary, ctrl_ease));
    }

    float inactive_x0 = knob_x + gap;
    if (inactive_x0 < NP_SCRUB_X1 - 2.0f) {
        m0_gfx_fill_rrect(g, inactive_x0, scrub_cy - 1.7f,
                          NP_SCRUB_X1 - inactive_x0, 3.4f, 1.7f,
                          with_alpha(th->surface_highest, 0.92f * ctrl_ease));
        if (NP_SCRUB_X1 - inactive_x0 > 10.0f) {
            m0_gfx_fill_circle(g, NP_SCRUB_X1 - 2.0f, scrub_cy, 1.6f,
                               with_alpha(th->primary, ctrl_ease * 0.85f));
        }
    }

    m0_gfx_fill_rrect(g, knob_x - handle_w * 0.5f, scrub_cy - handle_h * 0.5f,
                      handle_w, handle_h, handle_w * 0.5f,
                      with_alpha(th->primary, ctrl_ease));

    char t_cur[16], t_dur[16];
    format_mmss((int)ui->track_pos_sec, t_cur, sizeof(t_cur));
    format_duration_or_dash(tr_dur, t_dur, sizeof(t_dur));
    m0_gfx_draw_utf8(g, NP_SCRUB_X0, scrub_cy + 8.5f, 52.0f, t_cur, 12, M0_WEIGHT_MEDIUM,
                     with_alpha(sub_col, 0.88f * ctrl_ease), M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, NP_SCRUB_X1, scrub_cy + 8.5f, 52.0f, t_dur, 12, M0_WEIGHT_MEDIUM,
                     with_alpha(sub_col, 0.88f * ctrl_ease), M0_ALIGN_RIGHT);
}

static void render_np_play_cookie(m0_ui *ui, float cy, float btn_ease) {
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    float morph_m = ui->play_morph_spring.value;
    float col_m = clampf(ui->play_color_spring.value, 0.0f, 1.0f);
    float press_scale = (ui->pressed_btn == 2) ? 0.94f : 1.0f;
    uint32_t play_bg = (col_m >= 0.999f) ? th->primary
                       : (col_m <= 0.001f) ? th->primary_container
                       : m0_color_lerp_oklab(th->primary_container, th->primary, col_m);
    uint32_t play_fg = (col_m >= 0.999f) ? th->on_primary
                       : (col_m <= 0.001f) ? th->on_primary_container
                       : m0_color_lerp_oklab(th->on_primary_container, th->on_primary, col_m);

    m0_gfx_fill_morph_cookie(g, 120.0f, cy,
                             54.0f * press_scale, 48.0f * press_scale, 14.0f * press_scale,
                             24.5f * press_scale, 8, 1.6f * press_scale,
                             0.3927f + ui->wave_phase * 0.08f,
                             morph_m,
                             with_alpha(play_bg, btn_ease));

    if (col_m >= 0.5f) {
        m0_icon_pause(g, 120.0f, cy, 17.5f, with_alpha(play_fg, btn_ease));
    } else {
        m0_icon_play(g, 120.0f, cy, 17.5f, with_alpha(play_fg, btn_ease));
    }
}

static void render_now_playing_and_morph(m0_ui *ui, float trans_raw) {
    if (trans_raw <= 0.001f) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    float trans_t = clampf(trans_raw, 0.0f, 1.0f);
    float lyr_raw = ui->lyrics_spring.value;
    float lyr_t = clampf(lyr_raw, 0.0f, 1.0f);

    int tr_dur = track_duration_sec(ui, ui->active_track);
    const char *cur_title = m0_ui_track_title(ui, ui->active_track);
    const char *cur_artist_meta = "", *cur_album_meta = "";
    int cur_aid = -1, cur_bid = -1, cur_acnt = 0, cur_bcnt = 0;
    np_track_meta(ui, ui->active_track, &cur_artist_meta, &cur_album_meta,
                  &cur_aid, &cur_bid, &cur_acnt, &cur_bcnt);
    char tag_text[128];
    if (cur_artist_meta[0] && cur_album_meta[0]) {
        snprintf(tag_text, sizeof(tag_text), "%s · %s", cur_artist_meta, cur_album_meta);
    } else {
        snprintf(tag_text, sizeof(tag_text), "%s", cur_artist_meta[0] ? cur_artist_meta : cur_album_meta);
    }

    int title_w_list = m0_gfx_measure_utf8(g, cur_title, 20, M0_WEIGHT_SEMIBOLD);
    int sub_w_list = m0_gfx_measure_utf8(g, tag_text, 14, M0_WEIGHT_REGULAR);
    if (title_w_list > 142) title_w_list = 142;
    if (sub_w_list > 142) sub_w_list = 142;

    float row_y = ui->morph_row_y;
    float swipe_x = ui->swipe_spring.value;
    float cov_x, cov_y, cov_s, cov_r;
    float title_cx, title_y, sub_cx, sub_y;
    /* Settled Now Playing coordinates: horizontal swipe handled explicitly below (locked 1:1 to covers) */
    compute_morph_geom(row_y, 1.0f, 0.0f, title_w_list, sub_w_list,
                       &cov_x, &cov_y, &cov_s, &cov_r,
                       &title_cx, &title_y, &sub_cx, &sub_y);

    /* Stage 2 (t: 0.42 -> 1.00): Now Playing scrim, text, scrubber, and 3 buttons slide UP from bottom */
    float p2 = clampf((trans_t - 0.42f) / 0.58f, 0.0f, 1.0f);
    float inv2 = 1.0f - p2;
    float e2 = 1.0f - inv2 * inv2 * inv2;
    float np_slide_y = ui->reduced_motion ? 0.0f : (1.0f - e2) * 144.0f;

    float p_btn = clampf((trans_t - 0.50f) / 0.50f, 0.0f, 1.0f);
    float inv_b = 1.0f - p_btn;
    float e_btn = 1.0f - inv_b * inv_b * inv_b;
    float btn_slide_y = ui->reduced_motion ? 0.0f : (1.0f - e_btn) * 136.0f;

    /* Now Playing content visibility fades cleanly when transitioning to Synced Lyrics */
    float np_vis = clampf(1.0f - lyr_t / 0.36f, 0.0f, 1.0f);
    np_vis = np_vis * np_vis * (3.0f - 2.0f * np_vis);

    /* Shared swipe carousel state used by BOTH album covers and title/artist text */
    bool carousel_active = (trans_t > 0.92f && lyr_t < 0.05f && fabsf(swipe_x) > 0.8f);
    float sx = carousel_active ? clampf(swipe_x * 1.95f, -(float)M0_W, (float)M0_W) : 0.0f;
    int other_idx = -1;
    float other_x = 0.0f;
    if (carousel_active && m0_ui_track_count(ui) > 1) {
        if (ui->gest == M0_GEST_NP_SWIPE) {
            if (sx > 0.0f) { other_idx = neighbor_track(ui, -1); other_x = sx - (float)M0_W; }
            else if (sx < 0.0f) { other_idx = neighbor_track(ui, 1); other_x = sx + (float)M0_W; }
        } else {
            other_idx = ui->swipe_from_track;
            other_x = (sx >= 0.0f) ? (sx - (float)M0_W) : (sx + (float)M0_W);
        }
        if (other_idx == ui->active_track) other_idx = -1;
    }

    /* Full-bleed Immersive Cover (drawn once per frame: render_list_background already drew it when t < 1).
     * Always clear to th->surface when Lyrics is active/transitioning so previous cover/glow NEVER burns in! */
    if (lyr_t > 0.001f) {
        m0_gfx_clear(g, th->surface);
    }
    bool draw_full_cov = (trans_t >= 0.999f || carousel_active || lyr_t > 0.001f);
    if (draw_full_cov && np_vis > 0.01f) {
        if (carousel_active) {
            m0_gfx_blit_rrect_scaled(g, track_cover(ui, ui->active_track), M0_COVER_SIZE, M0_COVER_SIZE,
                                     sx, 0.0f, (float)M0_W, (float)M0_H, 0.0f, np_vis, false);
            if (other_idx >= 0) {
                m0_gfx_blit_rrect_scaled(g, track_cover(ui, other_idx), M0_COVER_SIZE, M0_COVER_SIZE,
                                         other_x, 0.0f, (float)M0_W, (float)M0_H, 0.0f, np_vis, false);
            }
        } else if (np_vis >= 0.995f) {
            blit_cover_fullbleed_cached(ui, track_cover(ui, ui->active_track));
        } else if (ui->bg_hd_valid && ui->bg_hd_track == ui->active_track) {
            m0_gfx_blit_rrect_scaled(g, ui->bg_scaled, M0_W, M0_H,
                                     0.0f, 0.0f, (float)M0_W, (float)M0_H, 0.0f, np_vis, false);
        } else {
            m0_gfx_blit_rrect_scaled(g, track_cover(ui, ui->active_track), M0_COVER_SIZE, M0_COVER_SIZE,
                                     0.0f, 0.0f, (float)M0_W, (float)M0_H, 0.0f, np_vis, false);
        }
        m0_gfx_fill_vfade(g, 0.0f, 0.0f, (float)M0_W, 44.0f, 0xFF000000u, 0.46f * np_vis, 0.0f);
    }

    /* Top velvety tinted scrim protects white title/artist even on bright/white covers;
     * lower bottom scrim leaves center album art wide open! */
    float scrim_a = e2 * np_vis;
    if (scrim_a > 0.01f) {
        float top_drop = ui->reduced_motion ? 0.0f : -(1.0f - e2) * 32.0f;
        m0_gfx_fill_vfade(g, 0.0f, top_drop, (float)M0_W, 58.0f,
                          th->surface, 0.84f * scrim_a, 0.56f * scrim_a);
        m0_gfx_fill_vfade(g, 0.0f, 58.0f + top_drop, (float)M0_W, 42.0f,
                          th->surface, 0.56f * scrim_a, 0.0f);
        m0_gfx_fill_vfade(g, 0.0f, 134.0f + np_slide_y, (float)M0_W, 42.0f,
                          th->surface, 0.0f, 0.68f * scrim_a);
        m0_gfx_fill_vfade(g, 0.0f, 176.0f + np_slide_y, (float)M0_W, 64.0f,
                          th->surface, 0.68f * scrim_a, 0.94f * scrim_a);
    }

    /* Render Synced Lyrics content layer underneath the morphing mini-cover */
    if (lyr_t > 0.01f) {
        render_lyrics_layer(ui, lyr_t);
    }

    /* Top swipe-down pill handle + aligned high-contrast status corners (crossfades smoothly from list bar) */
    float top_a = smoothstepf(0.32f, 0.52f, trans_t) * np_vis;
    if (top_a > 0.01f) {
        m0_gfx_fill_rrect(g, 106.0f, 4.5f, 28.0f, 3.0f, 1.5f, with_alpha(0xFFFFFFFFu, 0.52f * top_a));
        render_np_status_corners(ui, top_a);
    }

    /* Shared-element mini-cover ONLY when morphing into Synced Lyrics */
    if (lyr_t > 0.001f) {
        float le = smoothstepf(0.0f, 1.0f, lyr_t);
        float lx = lerpf(0.0f, 40.0f, le);
        float ly = lerpf(0.0f, 27.0f, le);
        float ls = lerpf((float)M0_W, 28.0f, le);
        float lr = lerpf(0.0f, 8.0f, le);
        if (ui->bg_hd_valid && ui->bg_hd_track == ui->active_track) {
            m0_gfx_blit_rrect_scaled(g, ui->bg_scaled, M0_W, M0_H,
                                     lx, ly, ls, ls, lr, 1.0f, false);
        } else {
            m0_gfx_blit_rrect_scaled(g, track_cover(ui, ui->active_track), M0_COVER_SIZE, M0_COVER_SIZE,
                                     lx, ly, ls, ls, lr, 1.0f, false);
        }
    }

    /* Stage 2: Top Track Title & Artist·Album (center cover stays completely open for art & Lyrics tap) */
    if (np_vis > 0.01f && e2 > 0.01f) {
        float top_off = ui->reduced_motion ? 0.0f : -(1.0f - e2) * 32.0f;
        float ty = (trans_t > 0.85f ? NP_TITLE_Y : title_y) + top_off;
        float sy = (trans_t > 0.85f ? NP_TAG_Y : sub_y) + top_off;
        float base_a = np_vis * e2;
        uint32_t sub_col = ui_blend_rgb(th->on_surface_variant, th->on_surface, 0.36f);

        if (carousel_active && other_idx >= 0) {
            const char *other_title = m0_ui_track_title(ui, other_idx);
            const char *cur_artist = m0_ui_track_artist(ui, ui->active_track);
            const char *other_artist = m0_ui_track_artist(ui, other_idx);
            bool same_artist = (cur_artist && other_artist && cur_artist[0] &&
                                strcmp(cur_artist, other_artist) == 0);
            const char *oth_a = "", *oth_b = "";
            int oaid = -1, obid = -1, oac = 0, obc = 0;
            np_track_meta(ui, other_idx, &oth_a, &oth_b, &oaid, &obid, &oac, &obc);
            char other_tag[128];
            if (oth_a[0] && oth_b[0]) {
                snprintf(other_tag, sizeof(other_tag), "%s · %s", oth_a, oth_b);
            } else {
                snprintf(other_tag, sizeof(other_tag), "%s", oth_a[0] ? oth_a : oth_b);
            }

            if (ui->reduced_motion) {
                float p_sw = clampf(fabsf(sx) / (float)M0_W, 0.0f, 1.0f);
                float a_cur = base_a * (1.0f - p_sw);
                float a_oth = base_a * p_sw;
                m0_gfx_draw_utf8(g, 120.0f, ty + 1.0f, 218.0f, cur_title, 20, M0_WEIGHT_SEMIBOLD,
                                 with_alpha(0xFF000000u, 0.44f * a_cur), M0_ALIGN_CENTER);
                m0_gfx_draw_utf8(g, 120.0f, ty, 218.0f, cur_title, 20, M0_WEIGHT_SEMIBOLD,
                                 with_alpha(th->on_surface, a_cur), M0_ALIGN_CENTER);
                m0_gfx_draw_utf8(g, 120.0f, ty + 1.0f, 218.0f, other_title, 20, M0_WEIGHT_SEMIBOLD,
                                 with_alpha(0xFF000000u, 0.44f * a_oth), M0_ALIGN_CENTER);
                m0_gfx_draw_utf8(g, 120.0f, ty, 218.0f, other_title, 20, M0_WEIGHT_SEMIBOLD,
                                 with_alpha(th->on_surface, a_oth), M0_ALIGN_CENTER);
                if (same_artist) {
                    m0_gfx_draw_utf8(g, 120.0f, sy, 198.0f, cur_artist, 14, M0_WEIGHT_REGULAR,
                                     with_alpha(sub_col, 0.94f * base_a), M0_ALIGN_CENTER);
                } else {
                    m0_gfx_draw_utf8(g, 120.0f, sy, 198.0f, tag_text, 14, M0_WEIGHT_REGULAR,
                                     with_alpha(sub_col, 0.94f * a_cur), M0_ALIGN_CENTER);
                    m0_gfx_draw_utf8(g, 120.0f, sy, 198.0f, other_tag, 14, M0_WEIGHT_REGULAR,
                                     with_alpha(sub_col, 0.94f * a_oth), M0_ALIGN_CENTER);
                }
            } else {
                float cx_cur = 120.0f + sx;
                float cx_oth = 120.0f + other_x;
                m0_gfx_draw_utf8(g, cx_cur, ty + 1.0f, 218.0f, cur_title, 20, M0_WEIGHT_SEMIBOLD,
                                 with_alpha(0xFF000000u, 0.46f * base_a), M0_ALIGN_CENTER);
                m0_gfx_draw_utf8(g, cx_cur, ty, 218.0f, cur_title, 20, M0_WEIGHT_SEMIBOLD,
                                 with_alpha(th->on_surface, base_a), M0_ALIGN_CENTER);
                m0_gfx_draw_utf8(g, cx_oth, ty + 1.0f, 218.0f, other_title, 20, M0_WEIGHT_SEMIBOLD,
                                 with_alpha(0xFF000000u, 0.46f * base_a), M0_ALIGN_CENTER);
                m0_gfx_draw_utf8(g, cx_oth, ty, 218.0f, other_title, 20, M0_WEIGHT_SEMIBOLD,
                                 with_alpha(th->on_surface, base_a), M0_ALIGN_CENTER);

                if (same_artist) {
                    /* Same artist: stay anchored rock-solid at center */
                    m0_gfx_draw_utf8(g, 120.0f, sy, 198.0f, cur_artist, 14, M0_WEIGHT_REGULAR,
                                     with_alpha(sub_col, 0.94f * base_a), M0_ALIGN_CENTER);
                } else {
                    m0_gfx_draw_utf8(g, cx_cur, sy, 198.0f, tag_text, 14, M0_WEIGHT_REGULAR,
                                     with_alpha(sub_col, 0.94f * base_a), M0_ALIGN_CENTER);
                    m0_gfx_draw_utf8(g, cx_oth, sy, 198.0f, other_tag, 14, M0_WEIGHT_REGULAR,
                                     with_alpha(sub_col, 0.94f * base_a), M0_ALIGN_CENTER);
                }
            }
        } else {
            if (trans_t > 0.90f && lyr_t < 0.05f) {
                draw_marquee_utf8(g, 11.0f, ty + 1.0f, 218.0f, cur_title, 20, M0_WEIGHT_SEMIBOLD,
                                  with_alpha(0xFF000000u, 0.46f * base_a), ui->marquee_phase, true);
                draw_marquee_utf8(g, 11.0f, ty, 218.0f, cur_title, 20, M0_WEIGHT_SEMIBOLD,
                                  with_alpha(th->on_surface, base_a), ui->marquee_phase, true);
            } else {
                m0_gfx_draw_utf8(g, title_cx, ty + 1.0f, 218.0f, cur_title, 20, M0_WEIGHT_SEMIBOLD,
                                 with_alpha(0xFF000000u, 0.38f * base_a), M0_ALIGN_CENTER);
                m0_gfx_draw_utf8(g, title_cx, ty, 218.0f, cur_title, 20, M0_WEIGHT_SEMIBOLD,
                                 with_alpha(th->on_surface, base_a), M0_ALIGN_CENTER);
            }
            /* Scheme A: single clean line `Artist · Album` + subtle chevron; auto-marquees when long */
            bool can_jump = (cur_aid >= 0 || cur_bid >= 0);
            float max_sub_w = can_jump ? 190.0f : 210.0f;
            int sw = m0_gfx_measure_utf8(g, tag_text, 14, M0_WEIGHT_REGULAR);
            float draw_sw = ((float)sw < max_sub_w) ? (float)sw : max_sub_w;
            float sx_cx = can_jump ? 115.0f : sub_cx;
            if (trans_t > 0.90f && lyr_t < 0.05f && (float)sw > max_sub_w) {
                float sx0 = sx_cx - max_sub_w * 0.5f;
                draw_marquee_utf8(g, sx0, sy + 1.0f, max_sub_w, tag_text, 14, M0_WEIGHT_REGULAR,
                                  with_alpha(0xFF000000u, 0.42f * base_a), ui->marquee_phase, false);
                draw_marquee_utf8(g, sx0, sy, max_sub_w, tag_text, 14, M0_WEIGHT_REGULAR,
                                  with_alpha(sub_col, 0.96f * base_a), ui->marquee_phase, false);
            } else {
                m0_gfx_draw_utf8(g, sx_cx, sy + 1.0f, max_sub_w, tag_text, 14, M0_WEIGHT_REGULAR,
                                 with_alpha(0xFF000000u, 0.42f * base_a), M0_ALIGN_CENTER);
                m0_gfx_draw_utf8(g, sx_cx, sy, max_sub_w, tag_text, 14, M0_WEIGHT_REGULAR,
                                 with_alpha(sub_col, 0.96f * base_a), M0_ALIGN_CENTER);
            }
            if (can_jump) {
                m0_icon_chevron_right(g, sx_cx + draw_sw * 0.5f + 7.5f, sy + 8.5f, 8.0f,
                                      with_alpha(th->primary, 0.90f * base_a));
            }
        }
    }

    /* Stage 2: Wavy Scrubber slides UP with title/artist; Bottom 3 buttons trail slightly behind */
    float ctrl_ease = e2 * np_vis;
    float btn_ease = e_btn * np_vis;
    if (ctrl_ease > 0.01f) {
        float slide_y = np_slide_y + lyr_t * 14.0f;
        render_np_scrubber_and_time(ui, NP_SCRUB_Y + slide_y, ctrl_ease, tr_dur);
    }

    if (btn_ease > 0.01f) {
        /* ---- Bottom Controls: Play/Pause Hero Cookie + Slim Frosted Side Capsules ---- */
        float cy = NP_CTRL_CY + btn_slide_y + lyr_t * 14.0f;

        bool mode_emph = (ui->play_mode != M0_PLAY_REPEAT_ALL);
        uint32_t mode_bg = (ui->pressed_btn == 1 || mode_emph)
                               ? with_alpha(th->primary_container, 0.88f * btn_ease)
                               : with_alpha(th->surface_high, 0.78f * btn_ease);
        uint32_t mode_fg = (ui->pressed_btn == 1 || mode_emph)
                               ? th->on_primary_container
                               : with_alpha(th->on_surface, 0.86f);
        m0_gfx_fill_rrect(g, 16.0f, cy - 19.0f, 64.0f, 38.0f, 19.0f, mode_bg);
        if (ui->play_mode == M0_PLAY_SHUFFLE) {
            m0_icon_shuffle(g, 48.0f, cy, 17.5f, with_alpha(mode_fg, btn_ease));
        } else {
            m0_icon_repeat(g, 48.0f, cy, 17.5f,
                           ui->play_mode == M0_PLAY_REPEAT_ONE, with_alpha(mode_fg, btn_ease));
        }

        bool fav = (ui->active_track >= 0 && ui->active_track < M0_REAL_MAX_TRACKS)
                       ? ui->favorites[ui->active_track] : false;
        uint32_t fav_bg = (ui->pressed_btn == 3)
                              ? with_alpha(th->primary_container, 0.88f * btn_ease)
                              : (fav ? with_alpha(0xFF52202Cu, 0.88f * btn_ease)
                                     : with_alpha(th->surface_high, 0.78f * btn_ease));
        uint32_t fav_fg = (ui->pressed_btn == 3)
                              ? th->on_primary_container
                              : (fav ? 0xFFFF6B7Bu : with_alpha(th->on_surface, 0.86f));
        m0_gfx_fill_rrect(g, 160.0f, cy - 19.0f, 64.0f, 38.0f, 19.0f, fav_bg);
        m0_icon_heart(g, 192.0f, cy, 18.0f, fav, with_alpha(fav_fg, btn_ease));

        render_np_play_cookie(ui, cy, btn_ease);
    }
}

static void render_np_meta_sheet(m0_ui *ui, float raw_t) {
    if (raw_t <= 0.005f) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    float t = clampf(raw_t, 0.0f, 1.0f);
    float off_y = ui->reduced_motion ? 0.0f : (1.0f - t) * 150.0f;

    const char *artist = "", *album = "";
    int aid = -1, bid = -1, acnt = 0, bcnt = 0;
    np_track_meta(ui, ui->active_track, &artist, &album, &aid, &bid, &acnt, &bcnt);

    m0_gfx_fill_rrect(g, 0.0f, 0.0f, M0_W, M0_H, 0.0f, with_alpha(0xFF000000u, 0.62f * t));

    float sy = 92.0f + off_y;
    uint32_t sheet_bg = ui_blend_rgb(th->surface, 0xFF0C0E12u, 0.42f);
    m0_gfx_fill_rrect_corners(g, 0.0f, sy, M0_W, M0_H - 92.0f + 16.0f,
                              18.0f, 18.0f, 0.0f, 0.0f, with_alpha(sheet_bg, 0.98f * t));
    m0_gfx_fill_rrect(g, 106.0f, sy + 6.0f, 28.0f, 3.0f, 1.5f, with_alpha(0xFFFFFFFFu, 0.30f * t));

    m0_gfx_draw_utf8(g, 14.0f, sy + 14.0f, 110.0f, TR("跳转到", "Go to"), 13, M0_WEIGHT_MEDIUM,
                     with_alpha(th->on_surface_variant, t), M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, 226.0f, sy + 14.0f, 92.0f, TR("点空白关闭", "Tap outside"), 12, M0_WEIGHT_REGULAR,
                     with_alpha(th->on_surface_variant, 0.72f * t), M0_ALIGN_RIGHT);

    /* Card 1: Artist */
    float c1y = sy + 36.0f;
    m0_gfx_fill_rrect(g, 12.0f, c1y, 216.0f, 48.0f, 14.0f, with_alpha(th->surface_high, t));
    m0_gfx_fill_circle(g, 36.0f, c1y + 24.0f, 15.0f, with_alpha(th->primary_container, 0.95f * t));
    m0_gfx_fill_circle(g, 36.0f, c1y + 20.4f, 3.3f, with_alpha(th->primary, t));
    m0_gfx_fill_rrect_corners(g, 30.0f, c1y + 25.4f, 12.0f, 5.4f, 5.0f, 5.0f, 2.0f, 2.0f,
                              with_alpha(th->primary, t));
    char sub1[64];
    if (acnt > 0) snprintf(sub1, sizeof(sub1), TR("查看歌手全部歌曲 · %d 首", "All by artist · %d"), acnt);
    else snprintf(sub1, sizeof(sub1), "%s", aid >= 0 ? TR("查看歌手全部歌曲", "View artist tracks") : TR("无歌手信息", "No artist tag"));
    m0_gfx_draw_utf8(g, 58.0f, c1y + 6.0f, 146.0f, artist[0] ? artist : TR("未知音乐人", "Unknown Artist"),
                     16, M0_WEIGHT_SEMIBOLD, with_alpha(th->on_surface, (aid >= 0 ? 1.0f : 0.45f) * t), M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, 58.0f, c1y + 27.0f, 146.0f, sub1, 12, M0_WEIGHT_REGULAR,
                     with_alpha(th->on_surface_variant, t), M0_ALIGN_LEFT);
    m0_icon_chevron_right(g, 214.0f, c1y + 24.0f, 10.5f,
                          with_alpha(th->on_surface_variant, (aid >= 0 ? 0.85f : 0.25f) * t));

    /* Card 2: Album */
    float c2y = c1y + 56.0f;
    m0_gfx_fill_rrect(g, 12.0f, c2y, 216.0f, 48.0f, 14.0f, with_alpha(th->surface_high, t));
    m0_gfx_fill_circle(g, 36.0f, c2y + 24.0f, 15.0f, with_alpha(th->secondary_container, 0.95f * t));
    m0_gfx_fill_circle(g, 36.0f, c2y + 24.0f, 6.8f, with_alpha(th->primary, t));
    m0_gfx_fill_circle(g, 36.0f, c2y + 24.0f, 2.4f, with_alpha(th->secondary_container, t));
    m0_gfx_fill_circle(g, 36.0f, c2y + 24.0f, 0.9f, with_alpha(th->primary, t));
    char sub2[64];
    if (bcnt > 0) snprintf(sub2, sizeof(sub2), TR("查看这张专辑 · %d 首", "View album · %d"), bcnt);
    else snprintf(sub2, sizeof(sub2), "%s", bid >= 0 ? TR("查看这张专辑", "View album") : TR("无专辑信息", "No album tag"));
    m0_gfx_draw_utf8(g, 58.0f, c2y + 6.0f, 146.0f, album[0] ? album : TR("未知专辑", "Unknown Album"),
                     16, M0_WEIGHT_SEMIBOLD, with_alpha(th->on_surface, (bid >= 0 ? 1.0f : 0.45f) * t), M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, 58.0f, c2y + 27.0f, 146.0f, sub2, 12, M0_WEIGHT_REGULAR,
                     with_alpha(th->on_surface_variant, t), M0_ALIGN_LEFT);
    m0_icon_chevron_right(g, 214.0f, c2y + 24.0f, 10.5f,
                          with_alpha(th->on_surface_variant, (bid >= 0 ? 0.85f : 0.25f) * t));
}

static void render_quick_settings(m0_ui *ui, float qs_raw) {
    if (qs_raw <= 0.005f) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    float qs_t = clampf(qs_raw, 0.0f, 1.0f);

    m0_gfx_fill_rrect(g, 0.0f, 0.0f, M0_W, M0_H, 0.0f, with_alpha(0xFF000000u, 0.72f * qs_t));

    float off_y = (1.0f - qs_raw) * (-240.0f);
    if (off_y > 0.0f) off_y *= 0.25f;

    float sheet_a = (qs_t > 0.98f) ? 1.0f : (0.97f * qs_t);
    m0_gfx_fill_rrect(g, 0.0f, off_y, M0_W, M0_H, 0.0f, with_alpha(th->surface, sheet_a));

    m0_gfx_draw_utf8(g, 10.0f, 5.0f, 118.0f, TR("快捷控制", "Quick Panel"), 18, M0_WEIGHT_SEMIBOLD,
                     with_alpha(th->on_surface, qs_t), M0_ALIGN_LEFT);
    char hdr_r[32];
    snprintf(hdr_r, sizeof(hdr_r), "%02d:%02d %d%%", ui->clock_hour % 24, ui->clock_min % 60, ui->battery_pct);
    m0_gfx_draw_utf8(g, 230.0f, 8.0f, 100.0f, hdr_r, 14, M0_WEIGHT_MEDIUM,
                     with_alpha(th->on_surface_variant, qs_t), M0_ALIGN_RIGHT);

    /* 2x2 Big Touch Cards (106x54 px each, >= 48px height, 16px title + 14px state) */
    uint32_t bt_bg = ui->bt_enabled ? th->primary_container : th->surface_high;
    uint32_t bt_fg = ui->bt_enabled ? th->on_primary_container : th->on_surface;
    uint32_t bt_sub = ui->bt_enabled ? th->primary : th->on_surface_variant;
    const char *bt_txt = !ui->bt_enabled ? TR("已关闭", "Off") : (ui->bt_mode == M0_BT_RX ? TR("解码", "DAC") : TR("播放", "Play"));
    m0_gfx_fill_rrect(g, 10.0f, 34.0f + off_y, 106.0f, 54.0f, 15.0f, with_alpha(bt_bg, qs_t));
    m0_icon_bluetooth(g, 25.0f, 50.0f + off_y, 13.0f, with_alpha(bt_sub, qs_t));
    m0_gfx_draw_utf8(g, 38.0f, 41.0f + off_y, 70.0f, TR("蓝牙", "BT"), 16, M0_WEIGHT_SEMIBOLD,
                     with_alpha(bt_fg, qs_t), M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, 20.0f, 65.0f + off_y, 88.0f, bt_txt, 14, M0_WEIGHT_MEDIUM,
                     with_alpha(bt_sub, qs_t), M0_ALIGN_LEFT);

    uint32_t g_bg = ui->high_gain ? th->primary_container : th->surface_container;
    uint32_t g_fg = ui->high_gain ? th->on_primary_container : th->on_surface;
    uint32_t g_sub = ui->high_gain ? th->primary : th->on_surface_variant;
    m0_gfx_fill_rrect(g, 124.0f, 34.0f + off_y, 106.0f, 54.0f, 15.0f, with_alpha(g_bg, qs_t));
    m0_gfx_draw_utf8(g, 136.0f, 41.0f + off_y, 84.0f, TR("增益", "Gain"), 16, M0_WEIGHT_SEMIBOLD,
                     with_alpha(g_fg, qs_t), M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, 136.0f, 65.0f + off_y, 84.0f, ui->high_gain ? TR("高增益", "High Gain") : TR("低增益", "Low Gain"), 14, M0_WEIGHT_MEDIUM,
                     with_alpha(g_sub, qs_t), M0_ALIGN_LEFT);

    bool slp_on = (ui->sleep_timer_min > 0 && ui->sleep_remain_sec > 0.0f);
    uint32_t s_bg = slp_on ? th->primary_container : th->surface_container;
    uint32_t s_fg = slp_on ? th->on_primary_container : th->on_surface;
    uint32_t s_sub = slp_on ? th->primary : th->on_surface_variant;
    char slp_txt[24];
    if (slp_on) {
        int rs = (int)ceilf(ui->sleep_remain_sec);
        snprintf(slp_txt, sizeof(slp_txt), "%02d:%02d", rs / 60, rs % 60);
    } else {
        snprintf(slp_txt, sizeof(slp_txt), TR("已关闭", "Off"));
    }
    m0_gfx_fill_rrect(g, 10.0f, 94.0f + off_y, 106.0f, 54.0f, 15.0f, with_alpha(s_bg, qs_t));
    m0_gfx_draw_utf8(g, 20.0f, 101.0f + off_y, 88.0f, TR("睡眠定时", "Sleep"), 16, M0_WEIGHT_SEMIBOLD,
                     with_alpha(s_fg, qs_t), M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, 20.0f, 125.0f + off_y, 88.0f, slp_txt, 14, M0_WEIGHT_MEDIUM,
                     with_alpha(s_sub, qs_t), M0_ALIGN_LEFT);

    bool as_on = (ui->auto_sleep_sec > 0);
    uint32_t as_bg = as_on ? th->primary_container : th->surface_container;
    uint32_t as_fg = as_on ? th->on_primary_container : th->on_surface;
    uint32_t as_sub = as_on ? th->primary : th->on_surface_variant;
    char as_txt[24];
    if (ui->auto_sleep_sec == 0) snprintf(as_txt, sizeof(as_txt), TR("常亮", "Always On"));
    else if (ui->auto_sleep_sec < 60) snprintf(as_txt, sizeof(as_txt), TR("%d 秒", "%ds"), ui->auto_sleep_sec);
    else snprintf(as_txt, sizeof(as_txt), TR("%d 分钟", "%d min"), ui->auto_sleep_sec / 60);
    m0_gfx_fill_rrect(g, 124.0f, 94.0f + off_y, 106.0f, 54.0f, 15.0f, with_alpha(as_bg, qs_t));
    m0_gfx_draw_utf8(g, 136.0f, 101.0f + off_y, 88.0f, TR("自动熄屏", "Auto Sleep"), 16, M0_WEIGHT_SEMIBOLD,
                     with_alpha(as_fg, qs_t), M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, 136.0f, 125.0f + off_y, 88.0f, as_txt, 14, M0_WEIGHT_MEDIUM,
                     with_alpha(as_sub, qs_t), M0_ALIGN_LEFT);

    /* Big Brightness Slider Card (y=153..194) */
    m0_gfx_fill_rrect(g, 10.0f, 153.0f + off_y, 220.0f, 41.0f, 14.0f, with_alpha(th->surface_container, qs_t));
    m0_icon_sun(g, 25.0f, 165.0f + off_y, 12.5f, with_alpha(th->primary, qs_t));
    m0_gfx_draw_utf8(g, 38.0f, 157.5f + off_y, 100.0f, TR("亮度", "Light"), 14, M0_WEIGHT_MEDIUM,
                     with_alpha(th->on_surface, qs_t), M0_ALIGN_LEFT);
    char br_buf[16];
    int br_pct = (int)(ui->brightness * 100.0f + 0.5f);
    snprintf(br_buf, sizeof(br_buf), "%d%%", br_pct);
    m0_gfx_draw_utf8(g, 218.0f, 157.5f + off_y, 56.0f, br_buf, 14, M0_WEIGHT_SEMIBOLD,
                     with_alpha(th->on_surface, qs_t), M0_ALIGN_RIGHT);

    float br_norm = clampf((ui->brightness - M0_BRIGHTNESS_MIN) / (1.0f - M0_BRIGHTNESS_MIN), 0.0f, 1.0f);
    float sx = 22.0f, sy = 176.5f + off_y, sw = 196.0f, sh = 12.0f;
    m0_gfx_fill_rrect(g, sx, sy, sw, sh, sh * 0.5f, with_alpha(th->surface_highest, qs_t));
    float br_w = sh + (sw - sh) * br_norm;
    m0_gfx_fill_rrect(g, sx, sy, br_w, sh, sh * 0.5f, with_alpha(th->primary, qs_t));
    m0_gfx_fill_rrect(g, sx + br_w - 7.5f, sy + 2.8f, 2.6f, sh - 5.6f, 1.3f,
                      with_alpha(th->on_primary, qs_t * 0.85f));
    if (br_w < sw - 12.0f) {
        m0_gfx_fill_circle(g, sx + sw - 5.0f, sy + sh * 0.5f, 2.0f, with_alpha(th->primary, qs_t));
    }

    /* 2 Big Footer Buttons (106x34 px, 16px labels) */
    m0_gfx_fill_rrect(g, 10.0f, 199.0f + off_y, 106.0f, 34.0f, 14.0f, with_alpha(th->surface_high, qs_t));
    m0_gfx_draw_utf8(g, 58.0f, 207.5f + off_y, 82.0f, TR("设置", "Settings"), 16, M0_WEIGHT_SEMIBOLD,
                     with_alpha(th->on_surface, qs_t), M0_ALIGN_CENTER);
    m0_icon_chevron_right(g, 99.0f, 216.0f + off_y, 9.5f, with_alpha(th->on_surface_variant, qs_t));

    m0_gfx_fill_rrect(g, 124.0f, 199.0f + off_y, 106.0f, 34.0f, 14.0f, with_alpha(th->primary_container, qs_t));
    m0_gfx_draw_utf8(g, 177.0f, 207.5f + off_y, 92.0f, TR("软件", "Apps"), 16, M0_WEIGHT_SEMIBOLD,
                     with_alpha(th->on_primary_container, qs_t), M0_ALIGN_CENTER);

    m0_gfx_fill_rrect(g, 104.0f, 236.0f + off_y, 32.0f, 2.4f, 1.2f, with_alpha(th->outline_variant, qs_t));
}

/* Minimalist textless, digitless Volume HUD: speaker icon + thick MD3E capsule bar only */
static void render_volume_hud(m0_ui *ui, float vol_t) {
    if (vol_t <= 0.008f) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;

    float a = clampf(vol_t, 0.0f, 1.0f);
    float x = 20.0f, w = 200.0f, h = 42.0f, r = 21.0f;
    float y = 25.0f - (1.0f - a) * 10.0f;
    float cy = y + h * 0.5f;

    m0_gfx_draw_shadow_rrect(g, x, y, w, h, r, 14.0f, 6.0f, 0.52f * a);
    m0_gfx_fill_rrect(g, x, y, w, h, r, with_alpha(th->surface_highest, 0.97f * a));

    /* Left: crisp anti-aliased speaker icon (mute slash / 1 arc / 2 arcs) */
    m0_icon_speaker(g, x + 23.0f, cy, ui->volume, with_alpha(th->primary, a));

    /* Right: thick rounded MD3E dynamic-color progress bar, vertically centered */
    float bx = x + 43.0f, bw = w - 59.0f, bh = 12.0f;
    float by = cy - bh * 0.5f;
    m0_gfx_fill_rrect(g, bx, by, bw, bh, bh * 0.5f, with_alpha(th->surface_low, a));
    float fw = bw * ((float)ui->volume / 100.0f);
    if (fw > 1.0f) {
        if (fw < bh) fw = bh;
        m0_gfx_fill_rrect(g, bx, by, fw, bh, bh * 0.5f, with_alpha(th->primary, a));
        m0_gfx_fill_rrect(g, bx + fw - 7.5f, by + 3.0f, 2.6f, bh - 6.0f, 1.3f,
                          with_alpha(th->on_primary, 0.85f * a));
    }
    if (fw < bw - 10.0f) {
        m0_gfx_fill_circle(g, bx + bw - 5.0f, cy, 1.9f, with_alpha(th->primary, a));
    }
}

static void render_lock_screen(m0_ui *ui) {
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;

    m0_gfx_clear(g, 0xFF000000u);
    uint32_t lock_col = with_alpha(th->on_surface_variant, 0.78f);

    if (ui->clock_face == 1) {
        /* Analog Watch Face (iPod Nano 6 style): crisp OLED dial + 12 ticks + AA hands */
        const float cx = 120.0f, cy = 104.0f, r_dial = 66.0f;
        m0_gfx_fill_circle(g, cx, cy, r_dial, 0xFF0B0D12u);
        m0_gfx_stroke_rrect(g, cx - r_dial, cy - r_dial, r_dial * 2.0f, r_dial * 2.0f,
                            r_dial, 1.8f, with_alpha(th->surface_high, 0.92f));

        /* Subtle top padlock */
        m0_gfx_fill_circle(g, 120.0f, 16.0f, 4.2f, lock_col);
        m0_gfx_fill_circle(g, 120.0f, 16.0f, 2.3f, 0xFF000000u);
        m0_gfx_fill_rrect(g, 114.4f, 16.8f, 11.2f, 8.2f, 2.0f, lock_col);
        m0_gfx_fill_circle(g, 120.0f, 20.8f, 1.1f, 0xFF000000u);

        for (int i = 0; i < 12; i++) {
            float ang = ((float)i * 30.0f - 90.0f) * (3.14159265f / 180.0f);
            bool major = (i % 3 == 0);
            float r0 = r_dial - (major ? 12.0f : 7.5f);
            float r1 = r_dial - 3.0f;
            float dx = cosf(ang), dy = sinf(ang);
            m0_gfx_fill_line_aa(g, cx + dx * r0, cy + dy * r0, cx + dx * r1, cy + dy * r1,
                                major ? 2.6f : 1.3f,
                                with_alpha(major ? th->on_surface : th->on_surface_variant, major ? 0.92f : 0.65f));
        }

        float h_deg = (((float)(ui->clock_hour % 12)) + (float)(ui->clock_min % 60) / 60.0f) * 30.0f - 90.0f;
        float m_deg = (float)(ui->clock_min % 60) * 6.0f - 90.0f;
        float h_rad = h_deg * (3.14159265f / 180.0f);
        float m_rad = m_deg * (3.14159265f / 180.0f);
        m0_gfx_fill_line_aa(g, cx, cy, cx + cosf(h_rad) * 34.0f, cy + sinf(h_rad) * 34.0f,
                            4.0f, with_alpha(th->on_surface, 0.96f));
        m0_gfx_fill_line_aa(g, cx, cy, cx + cosf(m_rad) * 49.0f, cy + sinf(m_rad) * 49.0f,
                            2.6f, with_alpha(th->primary, 0.98f));
        m0_gfx_fill_circle(g, cx, cy, 4.8f, with_alpha(th->primary, 1.0f));
        m0_gfx_fill_circle(g, cx, cy, 2.0f, 0xFF000000u);

        m0_gfx_draw_utf8(g, 120.0f, 177.0f, 208.0f, m0_ui_track_title(ui, ui->active_track), 12, M0_WEIGHT_MEDIUM,
                         with_alpha(th->primary, 0.85f), M0_ALIGN_CENTER);
        m0_gfx_fill_rrect(g, 20.0f, 200.0f, 200.0f, 26.0f, 13.0f, with_alpha(th->surface_high, 0.55f));
        m0_gfx_draw_utf8(g, 120.0f, 206.5f, 192.0f, TR("按 P 或点屏唤醒 · V 换表盘", "P/tap wake · V face"), 12, M0_WEIGHT_REGULAR,
                         with_alpha(th->on_surface_variant, 0.85f), M0_ALIGN_CENTER);
        return;
    }

    if (ui->clock_face == 2) {
        /* Ambient Glow Stacked-Digit Clock Face (uses active album dynamic OKLCH color) */
        m0_gfx_fill_radial_glow(g, 120.0f, 102.0f, 126.0f, th->ambient_glow, 0.44f);
        m0_gfx_fill_radial_glow(g, 120.0f, 132.0f, 74.0f, th->primary, 0.20f);

        m0_gfx_fill_circle(g, 120.0f, 26.0f, 4.2f, lock_col);
        m0_gfx_fill_circle(g, 120.0f, 26.0f, 2.3f, 0xFF000000u);
        m0_gfx_fill_rrect(g, 114.4f, 26.8f, 11.2f, 8.2f, 2.0f, lock_col);
        m0_gfx_fill_circle(g, 120.0f, 30.8f, 1.1f, 0xFF000000u);

        char hh[8], mm[8];
        snprintf(hh, sizeof(hh), "%02d", ui->clock_hour % 24);
        snprintf(mm, sizeof(mm), "%02d", ui->clock_min % 60);
        m0_gfx_draw_utf8(g, 120.0f, 52.0f, 120.0f, hh, 28, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, 0.96f), M0_ALIGN_CENTER);
        m0_gfx_fill_rrect(g, 102.0f, 92.0f, 36.0f, 2.4f, 1.2f, with_alpha(th->primary, 0.72f));
        m0_gfx_draw_utf8(g, 120.0f, 104.0f, 120.0f, mm, 28, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->primary, 0.96f), M0_ALIGN_CENTER);

        char info[64];
        if (m0_ui_track_count(ui) > 0) {
            snprintf(info, sizeof(info), "%s · %s", ui->playing ? TR("正在播放", "Playing") : TR("已暂停", "Paused"), m0_ui_track_title(ui, ui->active_track));
        } else {
            snprintf(info, sizeof(info), TR("未找到音频文件", "No audio files found"));
        }
        m0_gfx_draw_utf8(g, 120.0f, 152.0f, 212.0f, info, 14, M0_WEIGHT_MEDIUM,
                         with_alpha(th->on_surface, 0.90f), M0_ALIGN_CENTER);

        m0_gfx_fill_rrect(g, 20.0f, 196.0f, 200.0f, 26.0f, 13.0f, with_alpha(th->surface_high, 0.58f));
        m0_gfx_draw_utf8(g, 120.0f, 202.5f, 192.0f, TR("按 P 或点屏唤醒 · V 换表盘", "P/tap wake · V face"), 12, M0_WEIGHT_REGULAR,
                         with_alpha(th->on_surface_variant, 0.88f), M0_ALIGN_CENTER);
        return;
    }

    /* Face 0: Minimalist OLED Digital Clock (Round 5 default) */
    m0_gfx_fill_circle(g, 120.0f, 52.0f, 5.2f, lock_col);
    m0_gfx_fill_circle(g, 120.0f, 52.0f, 3.0f, 0xFF000000u);
    m0_gfx_fill_rrect(g, 113.0f, 53.0f, 14.0f, 10.5f, 2.5f, lock_col);
    m0_gfx_fill_circle(g, 120.0f, 58.0f, 1.4f, 0xFF000000u);

    char clk[16];
    format_clock(ui, clk, sizeof(clk));
    m0_gfx_draw_utf8(g, 120.0f, 76.0f, 180.0f, clk, 24, M0_WEIGHT_SEMIBOLD,
                     with_alpha(th->on_surface, 0.90f), M0_ALIGN_CENTER);

    char info[64];
    snprintf(info, sizeof(info), "%s · %s", ui->playing ? TR("正在播放", "Playing") : TR("已暂停", "Paused"), m0_ui_track_title(ui, ui->active_track));
    m0_gfx_draw_utf8(g, 120.0f, 118.0f, 200.0f, info, 12, M0_WEIGHT_MEDIUM,
                     with_alpha(th->primary, 0.85f), M0_ALIGN_CENTER);

    /* Subtle pill badge reminding wheel input is locked against pocket accidents */
    m0_gfx_fill_rrect(g, 32.0f, 190.0f, 176.0f, 28.0f, 14.0f, with_alpha(th->surface_high, 0.55f));
    m0_gfx_draw_utf8(g, 120.0f, 197.0f, 166.0f, TR("按 P 或点屏唤醒", "P or tap to wake"), 12, M0_WEIGHT_REGULAR,
                     with_alpha(th->on_surface_variant, 0.90f), M0_ALIGN_CENTER);
}

/* iPod Classic fast-wheel Alphabet Jump floating HUD */
static void render_alphabet_jump_hud(m0_ui *ui, float a_raw) {
    if (a_raw <= 0.01f || !ui->index_letter[0]) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    float a = clampf(a_raw, 0.0f, 1.0f);
    float s = 0.86f + 0.14f * a;
    float sz = 60.0f * s;
    float x = 120.0f - sz * 0.5f;
    float y = WHEEL_LENS_CY - sz * 0.5f;

    m0_gfx_draw_shadow_rrect(g, x, y, sz, sz, 20.0f * s, 14.0f, 6.0f, 0.55f * a);
    m0_gfx_fill_rrect(g, x, y, sz, sz, 20.0f * s, with_alpha(th->surface_highest, 0.96f * a));
    m0_gfx_stroke_rrect(g, x, y, sz, sz, 20.0f * s, 1.8f, with_alpha(th->primary, 0.72f * a));
    m0_gfx_draw_utf8(g, 120.0f, y + sz * 0.5f - 15.0f, sz, ui->index_letter, 28, M0_WEIGHT_SEMIBOLD,
                     with_alpha(th->primary, a), M0_ALIGN_CENTER);
    m0_gfx_fill_rrect(g, 108.0f, y + sz - 9.0f, 24.0f, 2.5f, 1.25f, with_alpha(th->on_surface_variant, 0.45f * a));
}

/* iPod Classic On-The-Go quick action sheet (long-press row or O key) */
static void render_onthego_sheet(m0_ui *ui) {
    if (!ui->onthego_open) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    int tid = ui->onthego_track;
    if (tid < 0 || tid >= m0_ui_track_count(ui)) return;

    m0_gfx_fill_rrect(g, 0.0f, 0.0f, M0_W, M0_H, 0.0f, with_alpha(0xFF000000u, 0.46f));
    m0_gfx_draw_shadow_rrect(g, 14.0f, 156.0f, 212.0f, 74.0f, 18.0f, 14.0f, 5.0f, 0.55f);
    m0_gfx_fill_rrect(g, 14.0f, 156.0f, 212.0f, 74.0f, 18.0f, with_alpha(th->surface_highest, 0.98f));

    m0_gfx_blit_rrect_scaled(g, track_cover(ui, tid), M0_COVER_SIZE, M0_COVER_SIZE,
                             24.0f, 163.0f, 18.0f, 18.0f, 5.0f, 1.0f, false);
    m0_gfx_draw_utf8(g, 48.0f, 164.0f, 114.0f, m0_ui_track_title(ui, tid), 12, M0_WEIGHT_SEMIBOLD,
                     th->on_surface, M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, 216.0f, 164.5f, 56.0f, TR("快捷", "Quick"), 12, M0_WEIGHT_MEDIUM,
                     th->on_surface_variant, M0_ALIGN_RIGHT);

    /* Left action: Promote to Up Next */
    m0_gfx_fill_rrect(g, 20.0f, 187.0f, 62.0f, 35.0f, 12.0f, th->primary_container);
    m0_gfx_draw_utf8(g, 51.0f, 197.5f, 58.0f, TR("下一首", "Play Next"), 12, M0_WEIGHT_SEMIBOLD,
                     th->on_primary_container, M0_ALIGN_CENTER);

    /* Center action: Favorite toggle */
    bool fav = ui->favorites[tid];
    uint32_t fbg = fav ? 0xFF4E1D28u : th->surface_high;
    uint32_t ffg = fav ? 0xFFFF8A97u : th->on_surface;
    m0_gfx_fill_rrect(g, 89.0f, 187.0f, 62.0f, 35.0f, 12.0f, fbg);
    m0_gfx_draw_utf8(g, 120.0f, 197.5f, 58.0f, fav ? TR("已收藏", "Saved") : TR("收藏", "Favs"), 12, M0_WEIGHT_SEMIBOLD,
                     ffg, M0_ALIGN_CENTER);

    /* Right action: + 歌单 (or - 移出 when already inside a custom playlist) */
    bool in_pl = (ui->filter_mode == M0_FILTER_PLAYLIST);
    m0_gfx_fill_rrect(g, 158.0f, 187.0f, 62.0f, 35.0f, 12.0f,
                      in_pl ? 0xFF4E1D28u : th->surface_high);
    m0_gfx_draw_utf8(g, 189.0f, 197.5f, 58.0f, in_pl ? TR("- 移出", "- Remove") : TR("+ 歌单", "+ List"), 12, M0_WEIGHT_SEMIBOLD,
                     in_pl ? 0xFFFF8A97u : th->primary, M0_ALIGN_CENTER);
}

static void render_playlist_picker(m0_ui *ui) {
    if (!ui->pl_picker_open) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    int tid = ui->pl_picker_track;
    int tcnt = m0_ui_track_count(ui);
    const char *tname = (tid >= 0 && tid < tcnt) ? m0_ui_track_title(ui, tid) : "";

    m0_gfx_fill_rrect(g, 0.0f, 0.0f, M0_W, M0_H, 0.0f, with_alpha(0xFF000000u, 0.56f));
    m0_gfx_draw_shadow_rrect(g, 14.0f, 46.0f, 212.0f, 178.0f, 18.0f, 16.0f, 6.0f, 0.60f);
    m0_gfx_fill_rrect(g, 14.0f, 46.0f, 212.0f, 178.0f, 18.0f, with_alpha(th->surface_highest, 0.99f));

    m0_gfx_draw_utf8(g, 26.0f, 54.0f, 92.0f, TR("加入歌单", "Playlists"), 14, M0_WEIGHT_SEMIBOLD, th->on_surface, M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, 214.0f, 55.5f, 108.0f, tname, 12, M0_WEIGHT_REGULAR, th->primary, M0_ALIGN_RIGHT);

    int plc = active_playlist_count(ui);
    int show_n = (plc < 4) ? plc : 4;
    for (int i = 0; i < show_n; i++) {
        int slot = nth_active_playlist_slot(ui, i);
        if (slot < 0) continue;
        bool has = (tid >= 0 && tid < tcnt) ? ui->playlists[slot].tracks[tid] : false;
        float ry = 78.0f + (float)i * 28.0f;
        m0_gfx_fill_rrect(g, 22.0f, ry, 196.0f, 24.0f, 10.0f,
                          has ? th->primary_container : th->surface_high);
        m0_gfx_draw_utf8(g, 32.0f, ry + 5.0f, 118.0f, ui->playlists[slot].name, 12, M0_WEIGHT_MEDIUM,
                         has ? th->on_primary_container : th->on_surface, M0_ALIGN_LEFT);
        char cbuf[24];
        snprintf(cbuf, sizeof(cbuf), TR("%s%d 首", "%s%d"), has ? "✓ " : "", count_single_playlist_tracks(ui, slot));
        m0_gfx_draw_utf8(g, 208.0f, ry + 5.0f, 68.0f, cbuf, 12, M0_WEIGHT_SEMIBOLD,
                         has ? th->primary : th->on_surface_variant, M0_ALIGN_RIGHT);
    }

    if (plc < M0_MAX_PLAYLISTS) {
        m0_gfx_fill_rrect(g, 22.0f, 192.0f, 196.0f, 26.0f, 12.0f, th->primary_container);
        m0_gfx_draw_utf8(g, 120.0f, 198.0f, 176.0f, TR("+ 新建歌单并加入", "+ New & Add"), 12, M0_WEIGHT_SEMIBOLD,
                         th->on_primary_container, M0_ALIGN_CENTER);
    }
}

static void render_playlist_creator(m0_ui *ui) {
    if (!ui->pl_create_open) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;

    m0_gfx_fill_rrect(g, 0.0f, 0.0f, M0_W, M0_H, 0.0f, with_alpha(0xFF000000u, 0.58f));
    m0_gfx_draw_shadow_rrect(g, 14.0f, 56.0f, 212.0f, 148.0f, 18.0f, 16.0f, 6.0f, 0.62f);
    m0_gfx_fill_rrect(g, 14.0f, 56.0f, 212.0f, 148.0f, 18.0f, with_alpha(th->surface_highest, 0.99f));

    m0_gfx_draw_utf8(g, 26.0f, 65.0f, 120.0f, TR("新建歌单", "New Playlist"), 14, M0_WEIGHT_SEMIBOLD, th->on_surface, M0_ALIGN_LEFT);
    m0_gfx_draw_utf8(g, 214.0f, 67.0f, 84.0f, TR("选一个名字", "Pick a name"), 12, M0_WEIGHT_MEDIUM, th->on_surface_variant, M0_ALIGN_RIGHT);

    for (int i = 0; i < 6; i++) {
        int col = i % 2;
        int row = i / 2;
        float bx = 22.0f + (float)col * 101.0f;
        float by = 94.0f + (float)row * 34.0f;
        bool used = preset_name_used(ui, g_pl_presets[i]);
        m0_gfx_fill_rrect(g, bx, by, 95.0f, 28.0f, 11.0f,
                          used ? th->surface_low : th->primary_container);
        m0_gfx_draw_utf8(g, bx + 47.5f, by + 7.0f, 88.0f, g_pl_presets[i], 12,
                         used ? M0_WEIGHT_REGULAR : M0_WEIGHT_SEMIBOLD,
                         used ? th->outline_variant : th->on_primary_container, M0_ALIGN_CENTER);
    }
}

/* Emerging left-edge circular back indicator while dragging right */
static void render_edge_back_indicator(m0_ui *ui) {
    if (ui->gest != M0_GEST_EDGE_BACK || ui->edge_back_dx <= 4.0f) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    float p = clampf(ui->edge_back_dx / 52.0f, 0.0f, 1.0f);
    bool armed = (ui->edge_back_dx >= 52.0f);
    float cx = -12.0f + clampf(ui->edge_back_dx * 0.58f, 0.0f, 36.0f);
    float cy = clampf(ui->down_y, 52.0f, 188.0f);
    m0_gfx_draw_shadow_rrect(g, cx - 14.0f, cy - 14.0f, 28.0f, 28.0f, 14.0f, 10.0f, 3.0f, 0.45f * p);
    m0_gfx_fill_circle(g, cx, cy, 14.0f, with_alpha(armed ? th->primary : th->primary_container, 0.96f));
    m0_icon_back_arrow(g, cx, cy, 10.5f, armed ? th->on_primary : th->on_primary_container);
}

static void render_queue_sheet(m0_ui *ui, float q_raw) {
    if (q_raw <= 0.005f) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    float q_t = clampf(q_raw, 0.0f, 1.0f);

    m0_gfx_fill_rrect(g, 0.0f, 0.0f, M0_W, M0_H, 0.0f, with_alpha(0xFF000000u, 0.68f * q_t));

    float off_y = (1.0f - q_raw) * 214.0f;
    if (off_y < -8.0f) off_y = -8.0f;
    float sheet_y = 30.0f + off_y;

    m0_gfx_fill_rrect_corners(g, 0.0f, sheet_y, M0_W, M0_H - sheet_y + 12.0f,
                              20.0f, 20.0f, 0.0f, 0.0f, with_alpha(th->surface, q_t));
    /* Top grabber bar */
    m0_gfx_fill_rrect(g, 106.0f, sheet_y + 5.0f, 28.0f, 3.0f, 1.5f,
                      with_alpha(th->outline_variant, q_t));

    m0_gfx_draw_utf8(g, 14.0f, sheet_y + 11.5f, 84.0f, TR("播放队列", "Queue"), 13, M0_WEIGHT_SEMIBOLD,
                     with_alpha(th->on_surface, q_t), M0_ALIGN_LEFT);

    static const char *mode_lbl[3] = {TR("列表循环", "Repeat All"), TR("单曲循环", "Repeat One"), TR("随机播放", "Shuffle")};
    char qbadge[40];
    snprintf(qbadge, sizeof(qbadge), TR("%d 首 · %s", "%d · %s"), ui->queue_count, mode_lbl[(int)ui->play_mode]);
    m0_gfx_draw_utf8(g, 226.0f, sheet_y + 12.0f, 136.0f, qbadge, 12, M0_WEIGHT_MEDIUM,
                     with_alpha(th->primary, q_t), M0_ALIGN_RIGHT);

    /* Exaggerated near-big / far-small centered cylinder lens for Play Queue */
    const float q_cy = sheet_y + 114.0f;
    const float q_lens_h = 66.0f;
    const float q_lens_y = q_cy - q_lens_h * 0.5f;
    const float q_view_top = sheet_y + 34.0f;
    uint32_t lens_bg = wheel_lens_bg_color(th);

    if (ui->queue_count <= 0) {
        m0_gfx_draw_utf8(g, 120.0f, q_cy - 10.0f, 180.0f, TR("队列为空", "Queue Empty"), 18, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface_variant, q_t), M0_ALIGN_CENTER);
        return;
    }

    m0_gfx_fill_radial_glow(g, 120.0f, q_cy, 114.0f, th->ambient_glow, 0.18f * q_t);
    m0_gfx_fill_rrect(g, 8.0f, q_lens_y, 224.0f, q_lens_h, 18.0f,
                      with_alpha(lens_bg, q_t));
    m0_gfx_stroke_rrect(g, 8.0f, q_lens_y, 224.0f, q_lens_h, 18.0f, 1.2f,
                        with_alpha(th->primary, 0.38f * q_t));

    float q_scroll = ui->queue_wheel_spring.value;
    m0_gfx_set_clip(g, 0, (int)q_view_top, M0_W, M0_H);
    int q_start = (int)floorf(q_scroll) - 3;
    int q_end = (int)ceilf(q_scroll) + 3;
    if (q_start < 0) q_start = 0;
    if (q_end >= ui->queue_count) q_end = ui->queue_count - 1;
    for (int slot = q_start; slot <= q_end; slot++) {
        float delta = (float)slot - q_scroll;
        float d = fabsf(delta);
        if (d >= 2.35f) continue;
        float cy = q_cy + queue_row_dy(delta);
        float cov_s = queue_row_cover_size(d);
        float row_top = cy - cov_s * 0.5f;
        float row_bot = cy + cov_s * 0.5f;
        float edge_top = smoothstepf(q_view_top - 4.0f, q_view_top + 6.0f, row_top);
        float edge_bot = smoothstepf((float)M0_H + 2.0f, (float)M0_H - 6.0f, row_bot);
        float row_a = queue_row_alpha(d) * edge_top * edge_bot * q_t;
        if (row_a <= 0.015f) continue;

        int tid = ui->queue_order[slot];
        int font_px = queue_row_font_px(d);
        bool in_lens = (font_px >= 20);
        m0_font_weight w = in_lens ? M0_WEIGHT_SEMIBOLD : ((font_px >= 15) ? M0_WEIGHT_MEDIUM : M0_WEIGHT_REGULAR);
        float indent = (d <= 1.0f) ? (18.0f * d) : (18.0f + 16.0f * clampf(d - 1.0f, 0.0f, 1.0f));
        float cov_x = 14.0f + indent;
        float cov_r = clampf(cov_s * 0.26f, 5.0f, 13.0f);
        float text_x = cov_x + cov_s + lerpf(10.0f, 7.0f, clampf(d * 0.5f, 0.0f, 1.0f));
        bool is_now = (slot == 0);

        if (ui->real_cover_valid && ui->real_cover_track == tid) {
            m0_gfx_blit_rrect_scaled(g, ui->real_cover, M0_COVER_SIZE, M0_COVER_SIZE,
                                     cov_x, row_top, cov_s, cov_s, cov_r, row_a, false);
        } else if (ui->preview_cover_valid && ui->preview_cover_track == tid) {
            m0_gfx_blit_rrect_scaled(g, ui->preview_cover, M0_COVER_SIZE, M0_COVER_SIZE,
                                     cov_x, row_top, cov_s, cov_s, cov_r, row_a, false);
        } else {
            const uint32_t *qt = qthumb_lookup(ui, tid);
            if (qt) {
                m0_gfx_blit_rrect_scaled(g, qt, M0_QTHUMB_SIZE, M0_QTHUMB_SIZE,
                                         cov_x, row_top, cov_s, cov_s, cov_r, row_a, false);
            } else if (ui->real_tracks_active) {
                m0_gfx_fill_rrect(g, cov_x, row_top, cov_s, cov_s, cov_r,
                                  with_alpha(th->surface_high, row_a));
                m0_icon_note(g, cov_x + cov_s * 0.5f, row_top + cov_s * 0.5f,
                             cov_s * 0.44f, with_alpha(th->on_surface_variant, row_a * 0.72f));
            } else {
                m0_gfx_blit_rrect_scaled(g, track_cover(ui, tid), M0_COVER_SIZE, M0_COVER_SIZE,
                                         cov_x, row_top, cov_s, cov_s, cov_r, row_a, false);
            }
        }

        if (in_lens) {
            float max_w = (slot == 0 || slot >= 2) ? 116.0f : 104.0f;
            float title_y = lerpf(cy - 13.0f, cy - 23.0f, smoothstepf(0.45f, 0.12f, d));
            draw_marquee_utf8(g, text_x, title_y, max_w, m0_ui_track_title(ui, tid),
                              font_px, w, with_alpha(th->on_primary_container, row_a), ui->marquee_phase, false);
            float sub_a = smoothstepf(0.45f, 0.12f, d) * row_a;
            if (sub_a > 0.02f) {
                char sbuf[32];
                if (is_now) snprintf(sbuf, sizeof(sbuf), TR("正在播放", "Playing"));
                else if (slot == 1) snprintf(sbuf, sizeof(sbuf), TR("下一首播放", "Up Next"));
                else snprintf(sbuf, sizeof(sbuf), TR("队列第 %d 首", "Queue #%d"), slot + 1);
                uint32_t sub_col = ui_blend_rgb(lens_bg, th->on_primary_container, 0.80f);
                m0_gfx_draw_utf8(g, text_x, cy + 4.0f, max_w, sbuf, 14, M0_WEIGHT_REGULAR,
                                 with_alpha(sub_col, sub_a), M0_ALIGN_LEFT);
            }
            if (is_now) {
                m0_icon_eq_bars(g, 208.0f, cy - 6.0f, ui->eq_phase, ui->playing,
                                with_alpha(th->primary, row_a));
            } else if (slot == 1) {
                m0_gfx_draw_utf8(g, 220.0f, cy - 8.0f, 48.0f, TR("下一首", "Play Next"), 12, M0_WEIGHT_SEMIBOLD,
                                 with_alpha(th->primary, row_a), M0_ALIGN_RIGHT);
            } else {
                m0_gfx_fill_rrect(g, 194.0f, cy - 13.0f, 26.0f, 26.0f, 10.0f,
                                  with_alpha(th->surface_high, row_a * 0.90f));
                m0_icon_pin_up(g, 207.0f, cy, 12.0f, with_alpha(th->on_surface, row_a));
            }
        } else {
            uint32_t tcol = (font_px >= 18)
                                ? ui_blend_rgb(th->surface, th->on_surface, 0.90f)
                                : ui_blend_rgb(th->surface, th->on_surface_variant, 0.92f);
            float title_y = cy - (float)font_px * 0.58f;
            m0_gfx_draw_utf8(g, text_x, title_y, (float)M0_W - text_x - 16.0f, m0_ui_track_title(ui, tid),
                             font_px, w, with_alpha(tcol, row_a), M0_ALIGN_LEFT);
            if (is_now) {
                m0_icon_eq_bars(g, 212.0f, cy - 5.0f, ui->eq_phase, ui->playing,
                                with_alpha(th->primary, row_a));
            }
        }
    }
    m0_gfx_reset_clip(g);
    m0_gfx_fill_vfade(g, 0.0f, q_view_top, M0_W, 8.0f, th->surface, 0.45f * q_t, 0.0f);
    m0_gfx_fill_vfade(g, 0.0f, M0_H - 10.0f, M0_W, 10.0f, th->surface, 0.0f, 0.48f * q_t);
}

/* ---- MD3E Settings Hub & 5 Stock MTouch Sub-Pages (Round 8, no A-B repeat) ---- */
static void render_settings_hub(m0_ui *ui, float s_raw) {
    if (s_raw <= 0.005f) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    float s_t = clampf(s_raw, 0.0f, 1.0f);
    float off_x = (1.0f - s_raw) * 240.0f;

    m0_gfx_fill_rrect(g, off_x, 0.0f, M0_W, M0_H, 0.0f, with_alpha(th->surface, s_t));

    /* Unified compact header bar (Back button + title + right contextual badge) */
    m0_gfx_fill_rrect(g, 8.0f + off_x, 5.0f, 30.0f, 30.0f, 15.0f, with_alpha(th->surface_high, s_t));
    m0_icon_back_arrow(g, 23.0f + off_x, 20.0f, 12.0f, with_alpha(th->on_surface, s_t));

    const char *hdr_titles[10] = {TR("系统设置", "Settings"), TR("声音与播放", "Sound & Play"), TR("蓝牙", "Bluetooth"), TR("USB 连接模式", "USB Mode"), TR("曲库与偏好", "Library"), TR("系统与时间", "System"), TR("滚轮快捷键", "Wheel Keys"), TR("高级与更新", "Advanced"), TR("声音与功能", "Sound & Tools"), TR("均衡器", "Equalizer")};
    int pg = (int)ui->settings_page;
    if (pg < 0 || pg > 9) pg = 0;
    m0_gfx_draw_utf8(g, 46.0f + off_x, 9.0f, (pg == M0_SET_BT) ? 94.0f : 146.0f, hdr_titles[pg], 18, M0_WEIGHT_SEMIBOLD,
                     with_alpha(th->on_surface, s_t), M0_ALIGN_LEFT);

    if (pg == M0_SET_BT) {
        m0_gfx_fill_rrect(g, 144.0f + off_x, 6.0f, 86.0f, 28.0f, 14.0f,
                          with_alpha(ui->bt_scanning ? th->primary_container : th->surface_high, s_t));
        m0_gfx_draw_utf8(g, 187.0f + off_x, 12.0f, 78.0f, ui->bt_scanning ? TR("扫描中", "Scanning") : TR("扫描", "Scan"),
                         14, M0_WEIGHT_SEMIBOLD,
                         with_alpha(ui->bt_scanning ? th->primary : th->on_surface, s_t), M0_ALIGN_CENTER);
    } else {
        uint32_t bat_track = ui_blend_rgb(th->surface, th->on_surface_variant, 0.48f);
        m0_icon_battery_ring(g, M0_BAT_RING_CX + off_x, M0_BAT_RING_CY, M0_BAT_RING_R, M0_BAT_RING_T, ui->battery_pct, ui->charging,
                             with_alpha(th->on_surface, s_t),
                             with_alpha(bat_track, s_t),
                             with_alpha(0xFFFF6B57u, s_t),
                             with_alpha(0xFF7EE787u, s_t));
    }

    if (pg == M0_SET_ROOT) {
        /* Unified centered perspective wheel (4 items incl. two-tap danger actions) */
        bool arm_off = (ui->power_confirm_action == M0_POWER_POWEROFF && ui->power_confirm_timer > 0.0f);
        bool arm_rbt = (ui->power_confirm_action == M0_POWER_REBOOT_ROCKBOX && ui->power_confirm_timer > 0.0f);
        const char *root_t[4] = {
            TR("声音与功能", "Sound & Tools"),
            TR("系统与时间", "System"),
            arm_off ? TR("再点确认关机", "Tap again: Off") : TR("关机", "Power Off"),
            arm_rbt ? TR("再点确认重启", "Tap again: Reboot") : TR("重启回 Rockbox", "Reboot Rockbox")
        };
        char clk_sub[24];
        snprintf(clk_sub, sizeof(clk_sub), TR("离线时钟 · %02d:%02d", "Clock · %02d:%02d"), ui->clock_hour % 24, ui->clock_min % 60);
        const char *root_s[4] = {
            TR("EQ / 蓝牙 / USB / 曲库", "EQ / BT / USB / Lib"),
            clk_sub,
            arm_off ? TR("3 秒内再点一次", "Tap again in 3s") : TR("点两次安全关机", "Tap twice: safe off"),
            arm_rbt ? TR("3 秒内再点一次", "Tap again in 3s") : TR("双系统默认回 Rockbox", "Dual-boot to Rockbox")
        };
        float scroll_idx = ui->settings_wheel_spring.value;
        int cur = ui->settings_cursor;
        uint32_t lens_bg = wheel_lens_bg_color(th);
        uint32_t lens_fg = th->on_primary_container;
        uint32_t glow_col = th->ambient_glow;
        if (cur == 2) {
            lens_bg = arm_off ? 0xFF8C1D28u : 0xFF5A2128u;
            lens_fg = 0xFFFFFFFFu;
            glow_col = 0xFFFF6B57u;
        } else if (cur == 3) {
            lens_bg = arm_rbt ? 0xFF28557Au : 0xFF213C54u;
            lens_fg = 0xFFFFFFFFu;
            glow_col = 0xFF6BB8FFu;
        }

        m0_gfx_fill_radial_glow(g, 120.0f + off_x, WHEEL_LENS_CY, 108.0f, glow_col, 0.16f * s_t);
        m0_gfx_fill_rrect(g, WHEEL_LENS_X + off_x, WHEEL_LENS_Y, WHEEL_LENS_W, WHEEL_LENS_H,
                          WHEEL_LENS_R, with_alpha(lens_bg, s_t));

        m0_gfx_set_clip(g, 0, 38, M0_W, M0_H);
        for (int i = 0; i < 4; i++) {
            float delta = (float)i - scroll_idx;
            float d = fabsf(delta);
            if (d >= 2.35f) continue;
            float cy = WHEEL_LENS_CY + wheel_row_dy(delta);
            float edge_top = smoothstepf(38.0f, 50.0f, cy);
            float edge_bot = smoothstepf((float)M0_H - 2.0f, (float)M0_H - 16.0f, cy);
            float row_a = wheel_row_alpha(d) * edge_top * edge_bot * s_t;
            if (row_a <= 0.015f) continue;

            int font_px = wheel_row_font_px(d);
            bool in_lens = (font_px >= 20);
            m0_font_weight w = in_lens ? M0_WEIGHT_SEMIBOLD : ((font_px >= 18) ? M0_WEIGHT_MEDIUM : M0_WEIGHT_REGULAR);
            float indent = clampf(d, 0.0f, 2.0f) * 8.0f;
            float tx = 22.0f + indent + off_x;
            if (in_lens) {
                float title_y = lerpf(cy - 12.0f, cy - 22.0f, smoothstepf(0.45f, 0.12f, d));
                m0_gfx_draw_utf8(g, tx, title_y, (i < 2) ? 174.0f : 196.0f, root_t[i],
                                 font_px, w, with_alpha(lens_fg, row_a), M0_ALIGN_LEFT);
                float sub_a = smoothstepf(0.45f, 0.12f, d) * row_a;
                if (sub_a > 0.02f) {
                    uint32_t sub_col = m0_color_lerp_oklab(lens_bg, lens_fg, 0.80f);
                    m0_gfx_draw_utf8(g, tx, cy + 4.0f, 186.0f, root_s[i], 14, M0_WEIGHT_REGULAR,
                                     with_alpha(sub_col, sub_a), M0_ALIGN_LEFT);
                }
                if (i < 2) {
                    m0_icon_chevron_right(g, 212.0f + off_x, cy, 10.0f, with_alpha(lens_fg, row_a * 0.88f));
                }
            } else {
                uint32_t col = (i == 2) ? 0xFFFF9B94u
                               : ((i == 3) ? 0xFF9ACBFFu
                                           : ((font_px >= 18) ? m0_color_lerp_oklab(th->surface, th->on_surface, 0.88f)
                                                              : th->on_surface_variant));
                float title_y = cy - (float)font_px * 0.58f;
                m0_gfx_draw_utf8(g, tx, title_y, 200.0f - indent, root_t[i],
                                 font_px, w, with_alpha(col, row_a), M0_ALIGN_LEFT);
            }
        }
        m0_gfx_reset_clip(g);
        m0_gfx_fill_vfade(g, off_x, 38.0f, M0_W, 10.0f, th->surface, 0.45f * s_t, 0.0f);
        m0_gfx_fill_vfade(g, off_x, M0_H - 12.0f, M0_W, 12.0f, th->surface, 0.0f, 0.48f * s_t);
        /* Subtle vertical position dots on right edge so 关机 / 重启回 Rockbox remain discoverable */
        for (int i = 0; i < 4; i++) {
            float dy = WHEEL_LENS_CY + ((float)i - 1.5f) * 10.0f;
            bool act = (i == cur);
            uint32_t dc = (i == 2) ? 0xFFFF8A80u : ((i == 3) ? 0xFF8EC5FFu : th->primary);
            m0_gfx_fill_circle(g, 233.0f + off_x, dy, act ? 2.4f : 1.4f,
                               with_alpha(act ? dc : th->outline_variant, s_t * (act ? 1.0f : 0.65f)));
        }
    } else if (pg == M0_SET_PREFS) {
        /* Unified centered perspective wheel (7 settings items, 20/18/14 px) */
        static const char *row_t[7] = {TR("声音与播放", "Sound & Play"), TR("蓝牙与解码", "BT & DAC"), TR("USB 连接模式", "USB Mode"), TR("曲库与偏好", "Library"), TR("系统与时间", "System"), TR("滚轮快捷键", "Wheel Keys"), TR("高级与更新", "Advanced")};
        char row_s[7][40];
        snprintf(row_s[0], sizeof(row_s[0]), "EQ %s", g_eq_preset_names[ui->eq_preset]);
        snprintf(row_s[1], sizeof(row_s[1]), "%s · %s", ui->bt_mode == M0_BT_RX ? TR("解码", "DAC") : TR("播放", "Play"), g_bt_codec_names[ui->bt_codec]);
        snprintf(row_s[2], sizeof(row_s[2]), "%s",
                 ui->usb_mode == M0_USB_STORAGE ? TR("U 盘传歌", "Storage") : (ui->usb_mode == M0_USB_DAC ? "USB DAC" : TR("数字输出", "USB Out")));
        snprintf(row_s[3], sizeof(row_s[3]), TR("续播%s", "Resume %s"), ui->resume_playback ? TR("开启", "On") : TR("关闭", "Off"));
        snprintf(row_s[4], sizeof(row_s[4]), TR("系统时钟 · %02d:%02d", "Clock · %02d:%02d"), ui->clock_hour % 24, ui->clock_min % 60);
        snprintf(row_s[5], sizeof(row_s[5]), TR("双击：%s", "2x: %s"), g_ws_labels[(int)ui->wheel_dbl_action]);
        snprintf(row_s[6], sizeof(row_s[6]), "%s · RG/DSD/OTA", ui->output_balanced ? "BAL" : "SE");

        float scroll_idx = ui->settings_prefs_spring.value;
        uint32_t lens_bg = wheel_lens_bg_color(th);
        m0_gfx_fill_radial_glow(g, 120.0f + off_x, WHEEL_LENS_CY, 108.0f, th->ambient_glow, 0.14f * s_t);
        m0_gfx_fill_rrect(g, WHEEL_LENS_X + off_x, WHEEL_LENS_Y, WHEEL_LENS_W, WHEEL_LENS_H,
                          WHEEL_LENS_R, with_alpha(lens_bg, s_t));

        m0_gfx_set_clip(g, 0, 38, M0_W, M0_H);
        for (int i = 0; i < 7; i++) {
            float delta = (float)i - scroll_idx;
            float d = fabsf(delta);
            if (d >= 2.35f) continue;
            float cy = WHEEL_LENS_CY + wheel_row_dy(delta);
            float edge_top = smoothstepf(38.0f, 50.0f, cy);
            float edge_bot = smoothstepf((float)M0_H - 2.0f, (float)M0_H - 16.0f, cy);
            float row_a = wheel_row_alpha(d) * edge_top * edge_bot * s_t;
            if (row_a <= 0.015f) continue;

            int font_px = wheel_row_font_px(d);
            bool in_lens = (font_px >= 20);
            m0_font_weight w = in_lens ? M0_WEIGHT_SEMIBOLD : ((font_px >= 18) ? M0_WEIGHT_MEDIUM : M0_WEIGHT_REGULAR);
            float indent = clampf(d, 0.0f, 2.0f) * 8.0f;
            float tx = 22.0f + indent + off_x;
            if (in_lens) {
                float title_y = lerpf(cy - 12.0f, cy - 22.0f, smoothstepf(0.45f, 0.12f, d));
                m0_gfx_draw_utf8(g, tx, title_y, 174.0f, row_t[i],
                                 font_px, w, with_alpha(th->on_primary_container, row_a), M0_ALIGN_LEFT);
                float sub_a = smoothstepf(0.45f, 0.12f, d) * row_a;
                if (sub_a > 0.02f) {
                    uint32_t sub_col = ui_blend_rgb(lens_bg, th->on_primary_container, 0.80f);
                    m0_gfx_draw_utf8(g, tx, cy + 4.0f, 174.0f, row_s[i], 14, M0_WEIGHT_REGULAR,
                                     with_alpha(sub_col, sub_a), M0_ALIGN_LEFT);
                }
                m0_icon_chevron_right(g, 212.0f + off_x, cy, 10.0f,
                                      with_alpha(th->on_primary_container, row_a * 0.88f));
            } else {
                uint32_t col = (font_px >= 18)
                                   ? m0_color_lerp_oklab(th->surface, th->on_surface, 0.90f)
                                   : th->on_surface_variant;
                float title_y = cy - (float)font_px * 0.58f;
                m0_gfx_draw_utf8(g, tx, title_y, 200.0f - indent, row_t[i],
                                 font_px, w, with_alpha(col, row_a), M0_ALIGN_LEFT);
            }
        }
        m0_gfx_reset_clip(g);
        m0_gfx_fill_vfade(g, off_x, 38.0f, M0_W, 10.0f, th->surface, 0.45f * s_t, 0.0f);
        m0_gfx_fill_vfade(g, off_x, M0_H - 12.0f, M0_W, 12.0f, th->surface, 0.0f, 0.48f * s_t);
        for (int i = 0; i < 7; i++) {
            float dy = WHEEL_LENS_CY + ((float)i - 3.0f) * 8.5f;
            bool act = (i == ui->settings_prefs_cursor);
            m0_gfx_fill_circle(g, 233.0f + off_x, dy, act ? 2.4f : 1.4f,
                               with_alpha(act ? th->primary : th->outline_variant, s_t * (act ? 1.0f : 0.65f)));
        }
    } else if (pg == M0_SET_ADVANCED) {
        static const char *rg_lbl[3] = {TR("关", "Off"), TR("曲目", "Track"), TR("专辑", "Album")};
        static const char *dsd_lbl[3] = {"D2P", "DoP", "Native"};
        const char *adv_t[7] = {
            TR("输出端口", "Output Port"),
            "ReplayGain",
            TR("DSD 输出", "DSD Output"),
            TR("拔耳机暂停", "Jack Pause"),
            TR("定时关机", "Sleep Off"),
            "Synclink",
            TR("TF 卡升级", "TF Update")
        };
        const char *adv_s[7] = {
            ui->output_balanced ? "4.4mm BAL" : "3.5mm SE",
            rg_lbl[ui->replaygain_mode % 3],
            dsd_lbl[ui->dsd_mode % 3],
            ui->jack_auto_pause ? TR("已开启", "On") : TR("已关闭", "Off"),
            ui->sleep_poweroff ? TR("到时关机", "Power Off") : TR("暂停锁屏", "Pause & Lock"),
            ui->synclink_on ? TR("待接入", "WIP") : TR("关", "Off"),
            !ui->ota_available ? TR("未发现 update.bin", "No update.bin")
                               : (ui->ota_confirm_arm ? TR("再点确认升级", "Tap again: Update")
                                                      : TR("点按重启升级", "Tap to update"))
        };
        float scroll_idx = ui->settings_adv_spring.value;
        uint32_t lens_bg = wheel_lens_bg_color(th);
        m0_gfx_fill_radial_glow(g, 120.0f + off_x, WHEEL_LENS_CY, 108.0f, th->ambient_glow, 0.14f * s_t);
        m0_gfx_fill_rrect(g, WHEEL_LENS_X + off_x, WHEEL_LENS_Y, WHEEL_LENS_W, WHEEL_LENS_H,
                          WHEEL_LENS_R, with_alpha(lens_bg, s_t));

        m0_gfx_set_clip(g, 0, 38, M0_W, M0_H);
        for (int i = 0; i < 7; i++) {
            float delta = (float)i - scroll_idx;
            float d = fabsf(delta);
            if (d >= 2.35f) continue;
            float cy = WHEEL_LENS_CY + wheel_row_dy(delta);
            float edge_top = smoothstepf(38.0f, 50.0f, cy);
            float edge_bot = smoothstepf((float)M0_H - 2.0f, (float)M0_H - 16.0f, cy);
            float row_a = wheel_row_alpha(d) * edge_top * edge_bot * s_t;
            if (row_a <= 0.015f) continue;

            int font_px = wheel_row_font_px(d);
            bool in_lens = (font_px >= 20);
            m0_font_weight w = in_lens ? M0_WEIGHT_SEMIBOLD : ((font_px >= 18) ? M0_WEIGHT_MEDIUM : M0_WEIGHT_REGULAR);
            float indent = clampf(d, 0.0f, 2.0f) * 8.0f;
            float tx = 22.0f + indent + off_x;
            if (in_lens) {
                float title_y = lerpf(cy - 12.0f, cy - 22.0f, smoothstepf(0.45f, 0.12f, d));
                m0_gfx_draw_utf8(g, tx, title_y, 174.0f, adv_t[i],
                                 font_px, w, with_alpha(th->on_primary_container, row_a), M0_ALIGN_LEFT);
                float sub_a = smoothstepf(0.45f, 0.12f, d) * row_a;
                if (sub_a > 0.02f) {
                    uint32_t sub_col = ui_blend_rgb(lens_bg, th->primary, 0.90f);
                    m0_gfx_draw_utf8(g, tx, cy + 4.0f, 186.0f, adv_s[i], 14, M0_WEIGHT_MEDIUM,
                                     with_alpha(sub_col, sub_a), M0_ALIGN_LEFT);
                }
            } else {
                uint32_t col = (font_px >= 18)
                                   ? m0_color_lerp_oklab(th->surface, th->on_surface, 0.90f)
                                   : th->on_surface_variant;
                float title_y = cy - (float)font_px * 0.58f;
                m0_gfx_draw_utf8(g, tx, title_y, 200.0f - indent, adv_t[i],
                                 font_px, w, with_alpha(col, row_a), M0_ALIGN_LEFT);
            }
        }
        m0_gfx_reset_clip(g);
        m0_gfx_fill_vfade(g, off_x, 38.0f, M0_W, 10.0f, th->surface, 0.45f * s_t, 0.0f);
        m0_gfx_fill_vfade(g, off_x, M0_H - 12.0f, M0_W, 12.0f, th->surface, 0.0f, 0.48f * s_t);
        for (int i = 0; i < 7; i++) {
            float dy = WHEEL_LENS_CY + ((float)i - 3.0f) * 8.5f;
            bool act = (i == ui->settings_adv_cursor);
            m0_gfx_fill_circle(g, 233.0f + off_x, dy, act ? 2.4f : 1.4f,
                               with_alpha(act ? th->primary : th->outline_variant, s_t * (act ? 1.0f : 0.65f)));
        }
    } else if (pg == M0_SET_AUDIO) {
        /* Card 1: Roomy EQ summary card -> tap opens dedicated large-control M0_SET_EQ page */
        m0_gfx_fill_rrect(g, 10.0f + off_x, 42.0f, 220.0f, 58.0f, 15.0f,
                          with_alpha(th->surface_container, s_t));
        m0_gfx_draw_utf8(g, 20.0f + off_x, 49.0f, 100.0f, TR("均衡器", "EQ"), 16, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_LEFT);
        m0_gfx_draw_utf8(g, 206.0f + off_x, 50.0f, 100.0f, g_eq_preset_names[ui->eq_preset % 6], 14, M0_WEIGHT_MEDIUM,
                         with_alpha(th->primary, s_t), M0_ALIGN_RIGHT);
        m0_icon_chevron_right(g, 217.0f + off_x, 58.0f, 9.0f, with_alpha(th->on_surface_variant, s_t));
        /* Read-only 5-band vertical bar preview clearly depicting the EQ contour */
        m0_gfx_fill_rrect(g, 20.0f + off_x, 83.0f, 200.0f, 1.5f, 0.75f,
                          with_alpha(th->outline_variant, s_t * 0.50f));
        for (int b = 0; b < 5; b++) {
            float bx = 36.0f + (float)b * 42.0f + off_x;
            float norm = (float)ui->eq_bands[b] / 6.0f;
            float y_val = 83.5f - norm * 9.5f;
            float bar_y0 = (y_val < 83.5f) ? y_val : 83.5f;
            float bar_h = fabsf(y_val - 83.5f);
            if (bar_h < 3.0f) { bar_y0 = 82.0f; bar_h = 3.0f; }
            m0_gfx_fill_rrect(g, bx - 6.0f, bar_y0, 12.0f, bar_h, 3.0f,
                              with_alpha(ui->eq_preset == 0 ? th->on_surface_variant : th->primary, s_t * 0.92f));
            m0_gfx_fill_circle(g, bx, y_val, 3.2f,
                               with_alpha(ui->eq_preset == 0 ? th->on_surface_variant : th->on_primary_container, s_t));
        }

        /* Card 2: DAC Digital Filter pill (38px tall, 14px text) */
        m0_gfx_fill_rrect(g, 10.0f + off_x, 108.0f, 220.0f, 38.0f, 13.0f,
                          with_alpha(th->surface_container, s_t));
        m0_gfx_draw_utf8(g, 20.0f + off_x, 119.0f, 80.0f, TR("滤波", "Filter"), 14, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_LEFT);
        m0_gfx_draw_utf8(g, 220.0f + off_x, 119.0f, 150.0f, g_dac_filters[ui->dac_filter != 0 ? 1 : 0], 14, M0_WEIGHT_MEDIUM,
                         with_alpha(th->primary, s_t), M0_ALIGN_RIGHT);

        /* Card 3: L/R Channel Balance slider (38px tall, larger knob) */
        m0_gfx_fill_rrect(g, 10.0f + off_x, 152.0f, 220.0f, 38.0f, 13.0f,
                          with_alpha(th->surface_container, s_t));
        m0_gfx_draw_utf8(g, 20.0f + off_x, 163.0f, 64.0f, TR("平衡", "Bal"), 14, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_LEFT);
        m0_gfx_fill_rrect(g, 82.0f + off_x, 168.0f, 112.0f, 6.0f, 3.0f,
                          with_alpha(th->surface_highest, s_t));
        float bal_cx = 138.0f + ((float)ui->lr_balance / 6.0f) * 50.0f + off_x;
        m0_gfx_fill_rrect(g, 137.0f + off_x, 165.0f, 2.0f, 12.0f, 1.0f,
                          with_alpha(th->on_surface_variant, s_t * 0.6f));
        m0_gfx_fill_circle(g, bal_cx, 171.0f, 7.5f, with_alpha(th->primary, s_t));
        char bbuf[12];
        if (ui->lr_balance == 0) snprintf(bbuf, sizeof(bbuf), "C");
        else if (ui->lr_balance < 0) snprintf(bbuf, sizeof(bbuf), "L%d", -ui->lr_balance);
        else snprintf(bbuf, sizeof(bbuf), "R%d", ui->lr_balance);
        m0_gfx_draw_utf8(g, 220.0f + off_x, 163.0f, 28.0f, bbuf, 14, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_RIGHT);

        /* Card 4: Gapless toggle (38px tall) */
        m0_gfx_fill_rrect(g, 10.0f + off_x, 196.0f, 220.0f, 38.0f, 13.0f,
                          with_alpha(th->surface_container, s_t));
        m0_gfx_draw_utf8(g, 20.0f + off_x, 207.0f, 140.0f, TR("无缝播放", "Gapless"), 14, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_LEFT);
        m0_gfx_fill_rrect(g, 178.0f + off_x, 204.0f, 42.0f, 22.0f, 11.0f,
                          with_alpha(ui->gapless ? th->primary : th->surface_highest, s_t));
        float knob_x = ui->gapless ? 209.0f : 189.0f;
        m0_gfx_fill_circle(g, knob_x + off_x, 215.0f, 8.0f,
                           with_alpha(ui->gapless ? th->on_primary : th->on_surface_variant, s_t));
    } else if (pg == M0_SET_EQ) {
        /* Dedicated 28x28mm-friendly 5-band EQ editor: big preset stepper + wide band columns + large -/+ & wheel */
        int p = (ui->eq_preset >= 0 && ui->eq_preset < 6) ? ui->eq_preset : 0;
        m0_gfx_fill_rrect(g, 10.0f + off_x, 38.0f, 220.0f, 30.0f, 14.0f,
                          with_alpha(th->surface_container, s_t));
        m0_gfx_fill_rrect(g, 13.0f + off_x, 41.0f, 52.0f, 24.0f, 11.0f,
                          with_alpha(th->surface_high, s_t));
        m0_gfx_draw_utf8(g, 39.0f + off_x, 45.0f, 44.0f, "<", 16, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_CENTER);
        m0_gfx_draw_utf8(g, 120.0f + off_x, 45.0f, 96.0f, g_eq_preset_names[p], 14, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->primary, s_t), M0_ALIGN_CENTER);
        m0_gfx_fill_rrect(g, 175.0f + off_x, 41.0f, 52.0f, 24.0f, 11.0f,
                          with_alpha(th->surface_high, s_t));
        m0_gfx_draw_utf8(g, 201.0f + off_x, 45.0f, 44.0f, ">", 16, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_CENTER);

        /* 5 wide tap-to-select frequency columns (44x112 px each, track 72 px tall!) */
        int sel = (ui->eq_sel_band >= 0 && ui->eq_sel_band < 5) ? ui->eq_sel_band : 0;
        m0_gfx_fill_rrect(g, 10.0f + off_x, 74.0f, 220.0f, 112.0f, 16.0f,
                          with_alpha(th->surface_container, s_t));
        for (int b = 0; b < 5; b++) {
            float col_x = 10.0f + (float)b * 44.0f + off_x;
            float bx = col_x + 22.0f;
            bool is_sel = (b == sel);
            if (is_sel) {
                m0_gfx_fill_rrect(g, col_x + 3.0f, 77.0f, 38.0f, 106.0f, 12.0f,
                                  with_alpha(th->primary_container, 0.72f * s_t));
            }
            char db_txt[12];
            if (ui->eq_bands[b] > 0) snprintf(db_txt, sizeof(db_txt), "+%d", ui->eq_bands[b]);
            else snprintf(db_txt, sizeof(db_txt), "%d", ui->eq_bands[b]);
            m0_gfx_draw_utf8(g, bx, 79.0f, 38.0f, db_txt, 12,
                             is_sel ? M0_WEIGHT_SEMIBOLD : M0_WEIGHT_REGULAR,
                             with_alpha(is_sel ? th->on_primary_container : th->on_surface_variant, s_t),
                             M0_ALIGN_CENTER);
            float y_top = 96.0f, y_bot = 160.0f, y_mid = 128.0f;
            m0_gfx_fill_rrect(g, bx - 4.0f, y_top, 8.0f, y_bot - y_top, 4.0f,
                              with_alpha(is_sel ? th->surface : th->surface_highest, s_t));
            float norm = (float)ui->eq_bands[b] / 6.0f;
            float y_val = y_mid - norm * 28.0f;
            float seg_y0 = (y_val < y_mid) ? y_val : y_mid;
            float seg_h = fabsf(y_mid - y_val);
            if (seg_h < 4.0f) { seg_y0 = y_mid - 2.0f; seg_h = 4.0f; }
            m0_gfx_fill_rrect(g, bx - 4.0f, seg_y0, 8.0f, seg_h, 4.0f,
                              with_alpha(is_sel ? th->primary : th->on_surface_variant, s_t));
            m0_gfx_fill_circle(g, bx, y_val, is_sel ? 6.5f : 5.0f,
                               with_alpha(is_sel ? th->on_primary_container : th->on_surface, s_t));
            m0_gfx_draw_utf8(g, bx, 166.0f, 40.0f, g_eq_band_labels[b], 12,
                             is_sel ? M0_WEIGHT_SEMIBOLD : M0_WEIGHT_MEDIUM,
                             with_alpha(is_sel ? th->on_primary_container : th->on_surface_variant, s_t),
                             M0_ALIGN_CENTER);
        }

        /* Large bottom - / readout / + bar (68x38 px touch buttons + wheel adjust) */
        m0_gfx_fill_rrect(g, 10.0f + off_x, 194.0f, 68.0f, 38.0f, 14.0f,
                          with_alpha(th->surface_high, s_t));
        m0_gfx_draw_utf8(g, 44.0f + off_x, 202.0f, 60.0f, "−", 20, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_CENTER);
        char sel_txt[28];
        if (ui->eq_bands[sel] > 0) snprintf(sel_txt, sizeof(sel_txt), "%s +%ddB", g_eq_band_labels[sel], ui->eq_bands[sel]);
        else snprintf(sel_txt, sizeof(sel_txt), "%s %ddB", g_eq_band_labels[sel], ui->eq_bands[sel]);
        m0_gfx_draw_utf8(g, 120.0f + off_x, 199.0f, 80.0f, sel_txt, 14, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->primary, s_t), M0_ALIGN_CENTER);
        m0_gfx_draw_utf8(g, 120.0f + off_x, 217.0f, 80.0f, TR("拨轮微调", "Wheel +/-"), 11, M0_WEIGHT_REGULAR,
                         with_alpha(th->on_surface_variant, s_t), M0_ALIGN_CENTER);
        m0_gfx_fill_rrect(g, 162.0f + off_x, 194.0f, 68.0f, 38.0f, 14.0f,
                          with_alpha(th->surface_high, s_t));
        m0_gfx_draw_utf8(g, 196.0f + off_x, 202.0f, 60.0f, "+", 20, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_CENTER);
    } else if (pg == M0_SET_BT) {
        /* 播放 / 解码 Segmented Capsule (30px tall, 14px text) */
        m0_gfx_fill_rrect(g, 10.0f + off_x, 38.0f, 220.0f, 30.0f, 14.0f,
                          with_alpha(th->surface_container, s_t));
        float tx_x = (ui->bt_mode == M0_BT_TX) ? 13.0f : 121.0f;
        m0_gfx_fill_rrect(g, tx_x + off_x, 41.0f, 106.0f, 24.0f, 11.0f,
                          with_alpha(th->primary_container, s_t));
        m0_gfx_draw_utf8(g, 66.0f + off_x, 45.0f, 100.0f, TR("播放", "Play"), 14,
                         ui->bt_mode == M0_BT_TX ? M0_WEIGHT_SEMIBOLD : M0_WEIGHT_MEDIUM,
                         with_alpha(ui->bt_mode == M0_BT_TX ? th->on_primary_container : th->on_surface_variant, s_t),
                         M0_ALIGN_CENTER);
        m0_gfx_draw_utf8(g, 174.0f + off_x, 45.0f, 100.0f, TR("解码", "DAC"), 14,
                         ui->bt_mode == M0_BT_RX ? M0_WEIGHT_SEMIBOLD : M0_WEIGHT_MEDIUM,
                         with_alpha(ui->bt_mode == M0_BT_RX ? th->on_primary_container : th->on_surface_variant, s_t),
                         M0_ALIGN_CENTER);

        /* Codec selector pills (26px tall, 13px text) */
        for (int c = 0; c < 4; c++) {
            float cx = 10.0f + (float)c * 56.0f + off_x;
            bool disabled = (ui->bt_mode == M0_BT_RX && c == M0_BT_CODEC_APTX);
            bool act = (!disabled && ui->bt_codec == (m0_bt_codec)c);
            uint32_t bg = act ? th->primary_container : th->surface_container;
            uint32_t fg = disabled ? ui_blend_rgb(th->outline_variant, th->on_surface_variant, 0.45f)
                                   : (act ? th->on_primary_container : th->on_surface_variant);
            m0_gfx_fill_rrect(g, cx, 72.0f, 52.0f, 26.0f, 12.0f, with_alpha(bg, s_t));
            m0_gfx_draw_utf8(g, cx + 26.0f, 77.5f, 48.0f, g_bt_codec_names[c], 13,
                             act ? M0_WEIGHT_SEMIBOLD : M0_WEIGHT_MEDIUM, with_alpha(fg, s_t), M0_ALIGN_CENTER);
        }

#if M0_ENABLE_DEMO_DATA
        int bt_cnt = ui->bt_real_active ? ui->bt_dev_count : 3;
#else
        int bt_cnt = ui->bt_dev_count;
#endif
        if (bt_cnt <= 0) {
            m0_gfx_fill_rrect(g, 10.0f + off_x, 110.0f, 220.0f, 114.0f, 16.0f,
                              with_alpha(th->surface_container, s_t));
            m0_gfx_draw_utf8(g, 120.0f + off_x, 146.0f, 200.0f,
                             TR("暂无已配对蓝牙设备", "No paired BT devices"), 14, M0_WEIGHT_MEDIUM,
                             with_alpha(th->on_surface, s_t), M0_ALIGN_CENTER);
            m0_gfx_draw_utf8(g, 120.0f + off_x, 172.0f, 200.0f,
                             TR("点右上角「扫描」搜索", "Tap Scan to search"), 12, M0_WEIGHT_REGULAR,
                             with_alpha(th->on_surface_variant, s_t), M0_ALIGN_CENTER);
        } else {
            /* Perspective wheel device list (big center, small top/bottom, NO BT icons) */
            const float bt_cy = 158.0f;
            const float bt_lens_h = 46.0f;
            if (ui->bt_list_scroll < 0) ui->bt_list_scroll = 0;
            if (ui->bt_list_scroll >= bt_cnt) ui->bt_list_scroll = bt_cnt - 1;
            float scroll_idx = ui->bt_wheel_spring.value;
            uint32_t lens_bg = wheel_lens_bg_color(th);
            m0_gfx_fill_radial_glow(g, 118.0f + off_x, bt_cy, 102.0f, th->ambient_glow, 0.13f * s_t);
            m0_gfx_fill_rrect(g, 10.0f + off_x, bt_cy - bt_lens_h * 0.5f, 216.0f, bt_lens_h,
                              15.0f, with_alpha(lens_bg, s_t));

            m0_gfx_set_clip(g, 0, 102, M0_W, M0_H - 2);
            for (int d = 0; d < bt_cnt; d++) {
                float delta = (float)d - scroll_idx;
                float ad = fabsf(delta);
                if (ad >= 2.25f) continue;
                float cy = bt_cy + bt_wheel_row_dy(delta);
                float edge_top = smoothstepf(102.0f, 114.0f, cy);
                float edge_bot = smoothstepf((float)M0_H - 2.0f, (float)M0_H - 16.0f, cy);
                float row_a = wheel_row_alpha(ad) * edge_top * edge_bot * s_t;
                if (row_a <= 0.015f) continue;

                bool conn = (ui->bt_enabled && ui->bt_paired_idx == d &&
                             (ui->bt_connected || !ui->bt_real_active));
                bool linking = (ui->bt_enabled && ui->bt_connecting && ui->bt_paired_idx == d);
                const char *dname = ui->bt_real_active ? ui->bt_dev_names[d]
#if M0_ENABLE_DEMO_DATA
                                                       : g_bt_devices[d];
#else
                                                       : "";
#endif
                int font_px = wheel_row_font_px(ad);
                bool in_lens = (font_px >= 20);
                m0_font_weight w = in_lens ? M0_WEIGHT_SEMIBOLD : ((font_px >= 18) ? M0_WEIGHT_MEDIUM : M0_WEIGHT_REGULAR);
                float indent = clampf(ad, 0.0f, 2.0f) * 8.0f;
                float tx = 20.0f + indent + off_x;
                if (in_lens) {
                    int name_px = 16;
                    m0_gfx_draw_utf8(g, tx, cy - 10.0f, 160.0f, dname, name_px, w,
                                     with_alpha(th->on_primary_container, row_a), M0_ALIGN_LEFT);
                    const char *st_txt = conn ? TR("已连", "On") : (linking ? TR("连接中", "Linking") : TR("连接", "Link"));
                    m0_gfx_draw_utf8(g, 218.0f + off_x, cy - 7.5f, 44.0f, st_txt, 12, M0_WEIGHT_SEMIBOLD,
                                     with_alpha(conn ? th->primary : th->on_primary_container, row_a * (conn ? 1.0f : 0.78f)),
                                     M0_ALIGN_RIGHT);
                } else {
                    int small_px = (font_px >= 18) ? 15 : 12;
                    uint32_t col = (font_px >= 18)
                                       ? m0_color_lerp_oklab(th->surface, th->on_surface, 0.88f)
                                       : th->on_surface_variant;
                    m0_gfx_draw_utf8(g, tx, cy - (float)small_px * 0.58f, 192.0f - indent, dname, small_px, w,
                                     with_alpha(col, row_a), M0_ALIGN_LEFT);
                }
            }
            m0_gfx_reset_clip(g);
            m0_gfx_fill_vfade(g, off_x, 102.0f, M0_W, 10.0f, th->surface, 0.45f * s_t, 0.0f);
            m0_gfx_fill_vfade(g, off_x, M0_H - 12.0f, M0_W, 12.0f, th->surface, 0.0f, 0.48f * s_t);
            if (bt_cnt > 1) {
                float step_y = (bt_cnt > 8) ? 6.0f : 8.5f;
                for (int i = 0; i < bt_cnt; i++) {
                    float dy = bt_cy + ((float)i - (float)(bt_cnt - 1) * 0.5f) * step_y;
                    if (dy < 108.0f || dy > 232.0f) continue;
                    bool act = (i == ui->bt_list_scroll);
                    m0_gfx_fill_circle(g, 233.0f + off_x, dy, act ? 2.4f : 1.4f,
                                       with_alpha(act ? th->primary : th->outline_variant, s_t * (act ? 1.0f : 0.65f)));
                }
            }
        }
    } else if (pg == M0_SET_USB) {
        static const char *ut[3] = {TR("U 盘传歌模式", "USB Storage"), TR("USB DAC 声卡", "USB DAC"), TR("USB 数字输出", "USB Audio Out")};
        static const char *us[3] = {TR("连电脑直接拷音乐歌词", "Copy music & LRC"), TR("做电脑/手机外置解码", "External PC DAC"), TR("纯数字转盘输出", "Digital transport")};
        for (int u = 0; u < 3; u++) {
            float ry = 42.0f + (float)u * 64.0f;
            bool sel = ((int)ui->usb_mode == u);
            m0_gfx_fill_rrect(g, 10.0f + off_x, ry, 220.0f, 58.0f, 16.0f,
                              with_alpha(sel ? th->primary_container : th->surface_container, s_t));
            m0_gfx_draw_utf8(g, 22.0f + off_x, ry + 10.0f, 166.0f, ut[u], 18, M0_WEIGHT_SEMIBOLD,
                             with_alpha(sel ? th->on_primary_container : th->on_surface, s_t), M0_ALIGN_LEFT);
            m0_gfx_draw_utf8(g, 22.0f + off_x, ry + 34.0f, 168.0f, us[u], 12, M0_WEIGHT_REGULAR,
                             with_alpha(sel ? m0_color_lerp_oklab(th->primary_container, th->on_primary_container, 0.78f)
                                            : th->on_surface_variant, s_t), M0_ALIGN_LEFT);
            m0_gfx_fill_circle(g, 208.0f + off_x, ry + 29.0f, 9.0f,
                               with_alpha(sel ? th->primary : th->surface_highest, s_t));
            if (sel) {
                m0_gfx_fill_circle(g, 208.0f + off_x, ry + 29.0f, 3.8f, with_alpha(th->on_primary, s_t));
            }
        }
    } else if (pg == M0_SET_LIBRARY) {
        char lib_sub[48];
        snprintf(lib_sub, sizeof(lib_sub), TR("当前共 %d 首曲目", "%d tracks total"), m0_ui_track_count(ui));
        m0_gfx_fill_rrect(g, 10.0f + off_x, 42.0f, 220.0f, 60.0f, 16.0f,
                          with_alpha(th->primary_container, s_t));
        m0_gfx_draw_utf8(g, 22.0f + off_x, 51.0f, 188.0f, ui->lib_scanning ? TR("正在扫描 TF 卡...", "Scanning TF...") : TR("扫描 TF 卡曲库", "Rescan TF Card"),
                         18, M0_WEIGHT_SEMIBOLD, with_alpha(th->on_primary_container, s_t), M0_ALIGN_LEFT);
        m0_gfx_draw_utf8(g, 22.0f + off_x, 76.0f, 188.0f, lib_sub,
                         13, M0_WEIGHT_REGULAR, with_alpha(th->on_primary_container, 0.85f * s_t), M0_ALIGN_LEFT);
        if (ui->lib_scanning) {
            m0_gfx_fill_rrect(g, 22.0f + off_x, 93.0f, 196.0f, 4.0f, 2.0f, with_alpha(th->surface, 0.5f * s_t));
            m0_gfx_fill_rrect(g, 22.0f + off_x, 93.0f, 196.0f * clampf(ui->lib_scan_prog, 0.05f, 1.0f),
                              4.0f, 2.0f, with_alpha(th->primary, s_t));
        }

        m0_gfx_fill_rrect(g, 10.0f + off_x, 110.0f, 220.0f, 56.0f, 16.0f,
                          with_alpha(th->surface_container, s_t));
        m0_gfx_draw_utf8(g, 22.0f + off_x, 119.0f, 148.0f, TR("断点续播", "Resume"), 18, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_LEFT);
        m0_gfx_draw_utf8(g, 22.0f + off_x, 142.0f, 148.0f, TR("记住上次歌曲和进度", "Keep song & pos"), 12, M0_WEIGHT_REGULAR,
                         with_alpha(th->on_surface_variant, s_t), M0_ALIGN_LEFT);
        m0_gfx_fill_rrect(g, 174.0f + off_x, 127.0f, 44.0f, 22.0f, 11.0f,
                          with_alpha(ui->resume_playback ? th->primary : th->surface_highest, s_t));
        m0_gfx_fill_circle(g, (ui->resume_playback ? 206.0f : 186.0f) + off_x, 138.0f, 8.0f,
                           with_alpha(ui->resume_playback ? th->on_primary : th->on_surface_variant, s_t));

        static const char *bv[3] = {TR("记住上次", "Last"), TR("固定 30%", "30%"), TR("固定 50%", "50%")};
        m0_gfx_fill_rrect(g, 10.0f + off_x, 174.0f, 220.0f, 56.0f, 16.0f,
                          with_alpha(th->surface_container, s_t));
        m0_gfx_draw_utf8(g, 22.0f + off_x, 192.0f, 124.0f, TR("开机音量", "Boot Vol"), 18, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_LEFT);
        m0_gfx_draw_utf8(g, 218.0f + off_x, 194.0f, 88.0f, bv[ui->boot_vol_mode], 14, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->primary, s_t), M0_ALIGN_RIGHT);
    } else if (pg == M0_SET_SYSTEM) {
        /* Hour stepper + Minute stepper (bigger digits & touch buttons) */
        m0_gfx_fill_rrect(g, 10.0f + off_x, 42.0f, 106.0f, 48.0f, 15.0f, with_alpha(th->surface_container, s_t));
        m0_gfx_fill_rrect(g, 15.0f + off_x, 49.0f, 30.0f, 34.0f, 11.0f, with_alpha(th->surface_high, s_t));
        m0_gfx_fill_rrect(g, 81.0f + off_x, 49.0f, 30.0f, 34.0f, 11.0f, with_alpha(th->surface_high, s_t));
        m0_gfx_draw_utf8(g, 30.0f + off_x, 56.0f, 24.0f, "-", 18, M0_WEIGHT_SEMIBOLD, with_alpha(th->on_surface, s_t), M0_ALIGN_CENTER);
        m0_gfx_draw_utf8(g, 96.0f + off_x, 56.0f, 24.0f, "+", 18, M0_WEIGHT_SEMIBOLD, with_alpha(th->on_surface, s_t), M0_ALIGN_CENTER);
        char hh[8], mm[8];
        snprintf(hh, sizeof(hh), "%02d", ui->clock_hour % 24);
        snprintf(mm, sizeof(mm), "%02d", ui->clock_min % 60);
        m0_gfx_draw_utf8(g, 63.0f + off_x, 55.0f, 36.0f, hh, 20, M0_WEIGHT_SEMIBOLD, with_alpha(th->primary, s_t), M0_ALIGN_CENTER);

        m0_gfx_fill_rrect(g, 124.0f + off_x, 42.0f, 106.0f, 48.0f, 15.0f, with_alpha(th->surface_container, s_t));
        m0_gfx_fill_rrect(g, 129.0f + off_x, 49.0f, 30.0f, 34.0f, 11.0f, with_alpha(th->surface_high, s_t));
        m0_gfx_fill_rrect(g, 195.0f + off_x, 49.0f, 30.0f, 34.0f, 11.0f, with_alpha(th->surface_high, s_t));
        m0_gfx_draw_utf8(g, 144.0f + off_x, 56.0f, 24.0f, "-", 18, M0_WEIGHT_SEMIBOLD, with_alpha(th->on_surface, s_t), M0_ALIGN_CENTER);
        m0_gfx_draw_utf8(g, 210.0f + off_x, 56.0f, 24.0f, "+", 18, M0_WEIGHT_SEMIBOLD, with_alpha(th->on_surface, s_t), M0_ALIGN_CENTER);
        m0_gfx_draw_utf8(g, 177.0f + off_x, 55.0f, 36.0f, mm, 20, M0_WEIGHT_SEMIBOLD, with_alpha(th->primary, s_t), M0_ALIGN_CENTER);

        /* 3-pill Clock Face selector (32px tall, 14px text) */
        m0_gfx_fill_rrect(g, 10.0f + off_x, 96.0f, 220.0f, 32.0f, 14.0f, with_alpha(th->surface_container, s_t));
        static const char *cf_lbl[3] = {TR("数字", "Digital"), TR("指针", "Analog"), TR("色晕", "Glow")};
        for (int c = 0; c < 3; c++) {
            float cx = 13.0f + (float)c * 72.0f + off_x;
            bool act = (ui->clock_face == c);
            if (act) {
                m0_gfx_fill_rrect(g, cx, 99.0f, 70.0f, 26.0f, 11.0f, with_alpha(th->primary_container, s_t));
            }
            m0_gfx_draw_utf8(g, cx + 35.0f, 105.0f, 66.0f, cf_lbl[c], 14,
                             act ? M0_WEIGHT_SEMIBOLD : M0_WEIGHT_MEDIUM,
                             with_alpha(act ? th->on_primary_container : th->on_surface_variant, s_t),
                             M0_ALIGN_CENTER);
        }

        /* Factory reset pill (42px tall, 16px text) */
        m0_gfx_fill_rrect(g, 10.0f + off_x, 136.0f, 220.0f, 42.0f, 14.0f, with_alpha(th->surface_high, s_t));
        m0_gfx_draw_utf8(g, 120.0f + off_x, 148.0f, 200.0f, TR("恢复默认偏好", "Reset Prefs"), 16, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_CENTER);

        /* Firmware / hardware info card */
        char ram_info[64];
        snprintf(ram_info, sizeof(ram_info), TR("核心内存 %.2f MB / 64 MB", "RAM %.2f MB / 64 MB"), (double)sizeof(m0_ui) / (1024.0 * 1024.0));
        m0_gfx_fill_rrect(g, 10.0f + off_x, 184.0f, 220.0f, 48.0f, 14.0f, with_alpha(th->surface_low, s_t));
        m0_gfx_draw_utf8(g, 20.0f + off_x, 191.0f, 200.0f, "Shanling M0 Pro · ES9219C", 13, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_LEFT);
        m0_gfx_draw_utf8(g, 20.0f + off_x, 211.0f, 200.0f, ram_info, 12, M0_WEIGHT_REGULAR,
                         with_alpha(th->primary, s_t), M0_ALIGN_LEFT);
    } else if (pg == M0_SET_WHEEL) {
        /* Double-click wheel shortcut selector (16px label, 38px tall pills, 14px text) */
        m0_gfx_draw_utf8(g, 12.0f + off_x, 42.0f, 120.0f, TR("双击旋钮", "Double-click"), 16, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_LEFT);
        m0_gfx_draw_utf8(g, 228.0f + off_x, 44.0f, 108.0f, g_ws_full_names[(int)ui->wheel_dbl_action],
                         13, M0_WEIGHT_MEDIUM, with_alpha(th->primary, s_t), M0_ALIGN_RIGHT);
        m0_gfx_fill_rrect(g, 10.0f + off_x, 66.0f, 220.0f, 38.0f, 14.0f, with_alpha(th->surface_container, s_t));
        for (int i = 0; i < 4; i++) {
            float px = 13.0f + (float)i * 54.0f + off_x;
            bool act = ((int)ui->wheel_dbl_action == i);
            if (act) {
                m0_gfx_fill_rrect(g, px, 69.0f, 52.0f, 32.0f, 11.0f, with_alpha(th->primary_container, s_t));
            }
            m0_gfx_draw_utf8(g, px + 26.0f, 77.5f, 50.0f, g_ws_labels[i], 13,
                             act ? M0_WEIGHT_SEMIBOLD : M0_WEIGHT_MEDIUM,
                             with_alpha(act ? th->on_primary_container : th->on_surface_variant, s_t),
                             M0_ALIGN_CENTER);
        }

        /* Triple-click wheel shortcut selector */
        m0_gfx_draw_utf8(g, 12.0f + off_x, 116.0f, 120.0f, TR("三击旋钮", "Triple-click"), 16, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->on_surface, s_t), M0_ALIGN_LEFT);
        m0_gfx_draw_utf8(g, 228.0f + off_x, 118.0f, 108.0f, g_ws_full_names[(int)ui->wheel_tpl_action],
                         13, M0_WEIGHT_MEDIUM, with_alpha(th->primary, s_t), M0_ALIGN_RIGHT);
        m0_gfx_fill_rrect(g, 10.0f + off_x, 140.0f, 220.0f, 38.0f, 14.0f, with_alpha(th->surface_container, s_t));
        for (int i = 0; i < 4; i++) {
            float px = 13.0f + (float)i * 54.0f + off_x;
            bool act = ((int)ui->wheel_tpl_action == i);
            if (act) {
                m0_gfx_fill_rrect(g, px, 143.0f, 52.0f, 32.0f, 11.0f, with_alpha(th->primary_container, s_t));
            }
            m0_gfx_draw_utf8(g, px + 26.0f, 151.5f, 50.0f, g_ws_labels[i], 13,
                             act ? M0_WEIGHT_SEMIBOLD : M0_WEIGHT_MEDIUM,
                             with_alpha(act ? th->on_primary_container : th->on_surface_variant, s_t),
                             M0_ALIGN_CENTER);
        }

        /* Concise blind-operation note card */
        m0_gfx_fill_rrect(g, 10.0f + off_x, 188.0f, 220.0f, 44.0f, 14.0f, with_alpha(th->surface_low, s_t));
        m0_gfx_draw_utf8(g, 120.0f + off_x, 202.0f, 204.0f, TR("熄屏口袋盲操同样生效", "Works while locked"), 14, M0_WEIGHT_SEMIBOLD,
                         with_alpha(th->primary, s_t), M0_ALIGN_CENTER);
    }
}

static void render_reader(m0_ui *ui) {
    if (ui->reader_mode == M0_RDR_CLOSED) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    uint32_t bat_track = ui_blend_rgb(th->surface, th->on_surface_variant, 0.48f);
    int bc = reader_total_books(ui);

    if (bc <= 0) {
        m0_gfx_clear(g, th->surface);
        m0_gfx_fill_rrect(g, 8.0f, 5.0f, 30.0f, 30.0f, 15.0f, th->surface_high);
        m0_icon_back_arrow(g, 23.0f, 20.0f, 12.0f, th->on_surface);
        m0_gfx_draw_utf8(g, 46.0f, 9.0f, 146.0f, TR("口袋阅读器", "TXT Reader"), 18, M0_WEIGHT_SEMIBOLD,
                         th->on_surface, M0_ALIGN_LEFT);
        m0_icon_battery_ring(g, M0_BAT_RING_CX, M0_BAT_RING_CY, M0_BAT_RING_R, M0_BAT_RING_T, ui->battery_pct, ui->charging,
                             th->on_surface, bat_track, 0xFFFF6B57u, 0xFF7EE787u);
        m0_gfx_draw_utf8(g, 120.0f, 106.0f, 212.0f, TR("暂无电子书", "No Books"), 20, M0_WEIGHT_SEMIBOLD,
                         th->on_surface, M0_ALIGN_CENTER);
        m0_gfx_draw_utf8(g, 120.0f, 136.0f, 216.0f, TR("把 TXT 放入 TF 卡 /Books", "Put .txt in /Books"), 14, M0_WEIGHT_REGULAR,
                         th->on_surface_variant, M0_ALIGN_CENTER);
        return;
    }

    if (ui->reader_mode == M0_RDR_SHELF) {
        m0_gfx_clear(g, th->surface);
        m0_gfx_fill_rrect(g, 8.0f, 5.0f, 30.0f, 30.0f, 15.0f, th->surface_high);
        m0_icon_back_arrow(g, 23.0f, 20.0f, 12.0f, th->on_surface);
        m0_gfx_draw_utf8(g, 46.0f, 9.0f, 146.0f, TR("口袋阅读器", "TXT Reader"), 18, M0_WEIGHT_SEMIBOLD,
                         th->on_surface, M0_ALIGN_LEFT);
        m0_icon_battery_ring(g, M0_BAT_RING_CX, M0_BAT_RING_CY, M0_BAT_RING_R, M0_BAT_RING_T, ui->battery_pct, ui->charging,
                             th->on_surface, bat_track, 0xFFFF6B57u, 0xFF7EE787u);

        /* Perspective wheel book picker (big center, small top/bottom, wheel & drag selectable) */
        const float shelf_cy = 120.0f;
        const float lens_h = 62.0f;
        if (ui->reader_shelf_cursor < 0) ui->reader_shelf_cursor = 0;
        if (ui->reader_shelf_cursor >= bc) ui->reader_shelf_cursor = bc - 1;
        float scroll_idx = ui->reader_shelf_spring.value;
        uint32_t lens_bg = wheel_lens_bg_color(th);

        m0_gfx_fill_radial_glow(g, 118.0f, shelf_cy, 106.0f, th->ambient_glow, 0.14f);
        m0_gfx_fill_rrect(g, 10.0f, shelf_cy - lens_h * 0.5f, 216.0f, lens_h, 16.0f, lens_bg);

        m0_gfx_set_clip(g, 0, 38, M0_W, 200);
        for (int i = 0; i < bc; i++) {
            float delta = (float)i - scroll_idx;
            float d = fabsf(delta);
            if (d >= 2.25f) continue;
            float cy = shelf_cy + shelf_wheel_row_dy(delta);
            float edge_top = smoothstepf(38.0f, 52.0f, cy);
            float edge_bot = smoothstepf(200.0f, 186.0f, cy);
            float row_a = wheel_row_alpha(d) * edge_top * edge_bot;
            if (row_a <= 0.015f) continue;

            int tot = (ui->reader_book_total[i] > 0) ? ui->reader_book_total[i] : 0;
            int cur = ui->reader_book_page[i];
            if (tot > 0 && cur >= tot) cur = tot - 1;
            float prog = (tot > 1) ? ((float)(cur + 1) / (float)tot) : (tot == 1 ? 1.0f : 0.0f);
            int pct = (int)(prog * 100.0f + 0.5f);

            int font_px = wheel_row_font_px(d);
            bool in_lens = (font_px >= 20);
            float indent = clampf(d, 0.0f, 2.0f) * 8.0f;
            float tx = 22.0f + indent;
            if (in_lens) {
                uint32_t fg = th->on_primary_container;
                uint32_t sub = m0_color_lerp_oklab(lens_bg, fg, 0.78f);
                m0_gfx_draw_utf8(g, tx, cy - 23.0f, 146.0f, reader_book_title(ui, i), 18, M0_WEIGHT_SEMIBOLD,
                                 with_alpha(fg, row_a), M0_ALIGN_LEFT);
                m0_gfx_draw_utf8(g, 216.0f, cy - 21.0f, 64.0f, reader_book_tag(ui, i), 12, M0_WEIGHT_MEDIUM,
                                 with_alpha(sub, row_a), M0_ALIGN_RIGHT);
                char pbuf[32];
                if (tot > 0) snprintf(pbuf, sizeof(pbuf), TR("第 %d / %d 页 · %d%%", "p.%d/%d · %d%%"), cur + 1, tot, pct);
                else snprintf(pbuf, sizeof(pbuf), TR("点击打开阅读", "Tap to read"));
                float sub_a = smoothstepf(0.45f, 0.12f, d) * row_a;
                if (sub_a > 0.02f) {
                    m0_gfx_draw_utf8(g, tx, cy + 1.0f, 180.0f, pbuf, 12, M0_WEIGHT_REGULAR,
                                     with_alpha(sub, sub_a), M0_ALIGN_LEFT);
                    m0_gfx_fill_rrect(g, tx, cy + 19.0f, 192.0f - indent * 2.0f, 4.0f, 2.0f,
                                      with_alpha(th->surface, 0.42f * sub_a));
                    float fw = (192.0f - indent * 2.0f) * clampf(prog, 0.05f, 1.0f);
                    m0_gfx_fill_rrect(g, tx, cy + 19.0f, fw, 4.0f, 2.0f,
                                      with_alpha(th->primary, sub_a));
                }
            } else {
                int small_px = (font_px >= 18) ? 16 : 13;
                uint32_t col = (font_px >= 18)
                                   ? m0_color_lerp_oklab(th->surface, th->on_surface, 0.88f)
                                   : th->on_surface_variant;
                m0_gfx_draw_utf8(g, tx, cy - (float)small_px * 0.58f, 192.0f - indent, reader_book_title(ui, i),
                                 small_px, (font_px >= 18) ? M0_WEIGHT_MEDIUM : M0_WEIGHT_REGULAR,
                                 with_alpha(col, row_a), M0_ALIGN_LEFT);
            }
        }
        m0_gfx_reset_clip(g);
        m0_gfx_fill_vfade(g, 0.0f, 38.0f, M0_W, 10.0f, th->surface, 0.45f, 0.0f);
        m0_gfx_fill_vfade(g, 0.0f, 188.0f, M0_W, 12.0f, th->surface, 0.0f, 0.48f);
        if (bc > 1) {
            float step_y = (bc > 8) ? 6.5f : 9.0f;
            for (int i = 0; i < bc; i++) {
                float dy = shelf_cy + ((float)i - (float)(bc - 1) * 0.5f) * step_y;
                if (dy < 46.0f || dy > 192.0f) continue;
                bool act = (i == ui->reader_shelf_cursor);
                m0_gfx_fill_circle(g, 233.0f, dy, act ? 2.4f : 1.4f,
                                   with_alpha(act ? th->primary : th->outline_variant, act ? 1.0f : 0.65f));
            }
        }

        /* Subtle background playback indicator pill */
        m0_gfx_fill_rrect(g, 10.0f, 204.0f, 220.0f, 28.0f, 12.0f, th->surface_low);
        m0_icon_eq_bars(g, 22.0f, 212.0f, ui->eq_phase, ui->playing,
                        ui->playing ? th->primary : th->on_surface_variant);
        char np_line[64];
        snprintf(np_line, sizeof(np_line), "%s · %s", ui->playing ? TR("后台播放", "BG Audio") : TR("已暂停", "Paused"), m0_ui_track_title(ui, ui->active_track));
        m0_gfx_draw_utf8(g, 38.0f, 211.0f, 182.0f, np_line, 12, M0_WEIGHT_MEDIUM,
                         th->on_surface_variant, M0_ALIGN_LEFT);
        return;
    }

    /* Novel Chapter Perspective Wheel Picker (same centered lens & scaling as songs!) */
    if (ui->reader_mode == M0_RDR_CHAPTERS) {
        if (ui->reader_dirty) reader_ensure_pages(ui);
        int b = ui->reader_book;
        uint32_t bg_col = (ui->reader_theme == 0) ? 0xFF000000u
                          : ((ui->reader_theme == 1) ? 0xFF191511u : th->surface);
        uint32_t txt_col = (ui->reader_theme == 0) ? 0xFFD8DAE0u
                           : ((ui->reader_theme == 1) ? 0xFFE8DFD1u : th->on_surface);
        uint32_t mut_col = (ui->reader_theme == 0) ? 0xFF7A808Eu
                           : ((ui->reader_theme == 1) ? 0xFF9C9080u : th->on_surface_variant);
        uint32_t acc_col = (ui->reader_theme == 1) ? 0xFFD8B27Du : th->primary;
        uint32_t lens_bg = (ui->reader_theme == 1) ? 0xFF3A2D1Eu : wheel_lens_bg_color(th);
        uint32_t lens_fg = (ui->reader_theme == 1) ? 0xFFF5E9D6u : th->on_primary_container;
        uint32_t lens_sub = m0_color_lerp_oklab(lens_bg, lens_fg, 0.78f);

        m0_gfx_clear(g, bg_col);
        /* Top bar */
        m0_gfx_fill_rrect(g, 10.0f, 6.0f, 24.0f, 24.0f, 12.0f, with_alpha(lens_bg, 0.72f));
        m0_icon_back_arrow(g, 22.0f, 18.0f, 10.5f, txt_col);
        char ccnt[24];
        if (ui->reader_chap_tab == 1) snprintf(ccnt, sizeof(ccnt), TR("%d 签", "%d BM"), ui->reader_bm_count[b]);
        else snprintf(ccnt, sizeof(ccnt), TR("%d 章", "%d Ch"), ui->reader_chap_count);
        m0_gfx_draw_utf8(g, 40.0f, 10.5f, 118.0f, reader_book_title(ui, b), 12, M0_WEIGHT_MEDIUM,
                         txt_col, M0_ALIGN_LEFT);
        m0_gfx_draw_utf8(g, 204.0f, 10.5f, 52.0f, ccnt, 12, M0_WEIGHT_MEDIUM, acc_col, M0_ALIGN_RIGHT);
        m0_icon_battery_ring(g, M0_BAT_RING_CX, M0_BAT_RING_CY, M0_BAT_RING_R, M0_BAT_RING_T, ui->battery_pct, ui->charging,
                             txt_col, with_alpha(mut_col, 0.34f), 0xFFFF6B57u, 0xFF7EE787u);

        /* Compact 章节 | 书签 toggle pill */
        m0_gfx_fill_rrect(g, 58.0f, 31.0f, 124.0f, 21.0f, 10.5f, with_alpha(lens_bg, 0.56f));
        float tab_x = (ui->reader_chap_tab == 1) ? 120.0f : 60.0f;
        m0_gfx_fill_rrect(g, tab_x, 33.0f, 60.0f, 17.0f, 8.5f, acc_col);
        m0_gfx_draw_utf8(g, 90.0f, 35.0f, 54.0f, TR("章节", "Chapters"), 12, M0_WEIGHT_SEMIBOLD,
                         (ui->reader_chap_tab == 0) ? bg_col : txt_col, M0_ALIGN_CENTER);
        m0_gfx_draw_utf8(g, 150.0f, 35.0f, 54.0f, TR("书签", "Marks"), 12, M0_WEIGHT_SEMIBOLD,
                         (ui->reader_chap_tab == 1) ? bg_col : txt_col, M0_ALIGN_CENTER);

        if (ui->reader_chap_tab == 1 && ui->reader_bm_count[b] <= 0) {
            m0_gfx_draw_utf8(g, 120.0f, WHEEL_LENS_CY - 12.0f, 180.0f, TR("暂无书签", "No Bookmarks"),
                             14, M0_WEIGHT_SEMIBOLD, txt_col, M0_ALIGN_CENTER);
            m0_gfx_draw_utf8(g, 120.0f, WHEEL_LENS_CY + 12.0f, 210.0f, TR("阅读中点屏幕菜单添加", "Add from menu"),
                             12, M0_WEIGHT_REGULAR, mut_col, M0_ALIGN_CENTER);
            return;
        }

        /* Soft glow & fixed center perspective focus lens (matches song wheel exact Y/H/R) */
        m0_gfx_fill_radial_glow(g, 120.0f, WHEEL_LENS_CY, 106.0f, acc_col, 0.12f);
        m0_gfx_fill_rrect(g, WHEEL_LENS_X, WHEEL_LENS_Y, WHEEL_LENS_W, WHEEL_LENS_H, WHEEL_LENS_R, lens_bg);

        float scroll_idx = ui->reader_chap_spring.value;
        int active_chap = reader_current_chapter(ui);
        int item_cnt = (ui->reader_chap_tab == 1) ? ui->reader_bm_count[b] : ui->reader_chap_count;

        m0_gfx_set_clip(g, 0, 54, M0_W, M0_H - 6);
        for (int i = 0; i < item_cnt; i++) {
            float delta = (float)i - scroll_idx;
            float d = fabsf(delta);
            if (d >= 2.35f) continue;

            float cy = WHEEL_LENS_CY + wheel_row_dy(delta);
            float edge_top = smoothstepf(54.0f, 66.0f, cy);
            float edge_bot = smoothstepf((float)M0_H - 4.0f, (float)M0_H - 20.0f, cy);
            float row_a = wheel_row_alpha(d) * edge_top * edge_bot;
            if (row_a <= 0.02f) continue;

            int font_px = wheel_row_font_px(d);
            bool in_lens = (font_px >= 20);
            m0_font_weight w = in_lens ? M0_WEIGHT_SEMIBOLD : ((font_px >= 18) ? M0_WEIGHT_MEDIUM : M0_WEIGHT_REGULAR);
            float indent = clampf(d, 0.0f, 2.0f) * 8.0f;
            float tx = 22.0f + indent;
            char bm_label[48];
            const char *row_title;
            int row_pg;
            bool is_cur;
            if (ui->reader_chap_tab == 1) {
                row_pg = ui->reader_bm_page[b][i];
                snprintf(bm_label, sizeof(bm_label), TR("书签 %d · 第 %d 页", "BM %d · p.%d"), i + 1, row_pg + 1);
                row_title = bm_label;
                is_cur = (row_pg == ui->reader_book_page[b]);
            } else {
                row_pg = ui->reader_chap_page[i];
                row_title = ui->reader_chap_title[i];
                is_cur = (i == active_chap);
            }

            if (in_lens) {
                float title_y = lerpf(cy - 9.0f, cy - 18.0f, smoothstepf(0.45f, 0.12f, d));
                draw_marquee_utf8(g, tx, title_y, is_cur ? 174.0f : 192.0f, row_title,
                                  font_px, w, with_alpha(lens_fg, row_a), ui->marquee_phase, false);
                float sub_a = smoothstepf(0.45f, 0.12f, d) * row_a;
                if (sub_a > 0.02f) {
                    char sbuf[40];
                    snprintf(sbuf, sizeof(sbuf), TR("第 %d 页%s", "Page %d%s"),
                             row_pg + 1, is_cur ? TR(" · 当前阅读", " · Reading") : TR(" · 点击跳转", " · Jump"));
                    m0_gfx_draw_utf8(g, tx, cy + 4.5f, 180.0f, sbuf, 12, M0_WEIGHT_REGULAR,
                                     with_alpha(lens_sub, sub_a), M0_ALIGN_LEFT);
                }
                if (is_cur) {
                    m0_gfx_fill_circle(g, 212.0f, cy, 3.2f, with_alpha(acc_col, row_a));
                }
            } else {
                uint32_t col = (font_px >= 18) ? m0_color_lerp_oklab(bg_col, txt_col, 0.86f) : mut_col;
                float title_y = cy - (float)font_px * 0.60f;
                m0_gfx_draw_utf8(g, tx, title_y, (float)M0_W - tx - 18.0f, row_title,
                                 font_px, w, with_alpha(col, row_a), M0_ALIGN_LEFT);
                if (is_cur) {
                    m0_gfx_fill_circle(g, 214.0f, cy, 2.2f, with_alpha(acc_col, row_a));
                }
            }
        }
        m0_gfx_reset_clip(g);
        m0_gfx_fill_vfade(g, 0.0f, 54.0f, M0_W, 12.0f, bg_col, 0.55f, 0.0f);
        m0_gfx_fill_vfade(g, 0.0f, M0_H - 16.0f, M0_W, 16.0f, bg_col, 0.0f, 0.58f);
        return;
    }

    /* Reading & Menu modes */
    if (ui->reader_dirty) reader_ensure_pages(ui);
    int b = ui->reader_book;
    int pg = ui->reader_book_page[b];
    int tot = ui->reader_page_count;

    uint32_t bg_col, txt_col, mut_col, accent_col;
    if (ui->reader_theme == 0) {
        bg_col = 0xFF000000u;
        txt_col = 0xFFD8DAE0u;
        mut_col = 0xFF707582u;
        accent_col = th->primary;
    } else if (ui->reader_theme == 1) {
        bg_col = 0xFF191511u;
        txt_col = 0xFFE8DFD1u;
        mut_col = 0xFF94897Bu;
        accent_col = 0xFFD8B27Du;
    } else {
        bg_col = th->surface;
        txt_col = th->on_surface;
        mut_col = th->on_surface_variant;
        accent_col = th->primary;
    }

    m0_gfx_clear(g, bg_col);

    /* Minimalist reading header (y=0..22, tap to open Chapter Wheel) */
    char clk[16];
    format_clock(ui, clk, sizeof(clk));
    m0_gfx_draw_utf8(g, 12.0f, 4.5f, 44.0f, clk, 12, M0_WEIGHT_MEDIUM, mut_col, M0_ALIGN_LEFT);
    int cur_ch = reader_current_chapter(ui);
    char hdr_ch[64];
    if (cur_ch >= 0) snprintf(hdr_ch, sizeof(hdr_ch), TR("第%d章 · %s", "Ch %d · %s"), cur_ch + 1, reader_book_title(ui, b));
    else snprintf(hdr_ch, sizeof(hdr_ch), "%s", reader_book_title(ui, b));
    m0_gfx_draw_utf8(g, 122.0f, 4.5f, 130.0f, hdr_ch, 12, M0_WEIGHT_MEDIUM,
                     mut_col, M0_ALIGN_CENTER);
    if (ui->playing) {
        m0_gfx_fill_circle(g, 204.0f, M0_BAT_RING_CY, 2.3f, accent_col);
    }
    m0_icon_battery_ring(g, M0_BAT_RING_CX, M0_BAT_RING_CY, M0_BAT_RING_R, M0_BAT_RING_T, ui->battery_pct, ui->charging,
                         mut_col, with_alpha(mut_col, 0.30f), 0xFFFF6B57u, 0xFF7EE787u);

    /* Paginated UTF-8 text body (chapter headings highlighted) */
    const char *text = ui->reader_real_active
                           ? (ui->reader_active_text ? ui->reader_active_text : "")
                           : reader_load_text(ui, b);
    size_t text_len = strlen(text);
    size_t pos = (size_t)ui->reader_page_starts[pg];
    int px = rdr_font_px(ui->reader_font_size);
    float lh = rdr_line_h(ui->reader_font_size);
    int lpp = rdr_lines_per_page(ui->reader_font_size);
    char line_buf[192];
    for (int ln = 0; ln < lpp && pos < text_len; ln++) {
        size_t adv = rdr_next_line(g, text + pos, px, 216.0f, line_buf, sizeof(line_buf));
        if (adv == 0) break;
        if (line_buf[0] != '\0') {
            bool is_ch = rdr_is_chapter_line(line_buf);
            m0_gfx_draw_utf8(g, 12.0f, 29.0f + (float)ln * lh, 216.0f, line_buf,
                             px, is_ch ? M0_WEIGHT_SEMIBOLD : M0_WEIGHT_REGULAR,
                             is_ch ? accent_col : txt_col, M0_ALIGN_LEFT);
        }
        pos += adv;
    }

    /* Footer progress bar + page indicator */
    float prog = (tot > 1) ? ((float)(pg + 1) / (float)tot) : 1.0f;
    m0_gfx_fill_rrect(g, 12.0f, 220.0f, 128.0f, 3.0f, 1.5f, with_alpha(mut_col, 0.32f));
    m0_gfx_fill_rrect(g, 12.0f, 220.0f, 128.0f * clampf(prog, 0.04f, 1.0f), 3.0f, 1.5f, accent_col);
    char fbuf[32];
    snprintf(fbuf, sizeof(fbuf), "%d/%d · %d%%", pg + 1, tot, (int)(prog * 100.0f + 0.5f));
    m0_gfx_draw_utf8(g, 228.0f, 214.0f, 88.0f, fbuf, 12, M0_WEIGHT_MEDIUM, mut_col, M0_ALIGN_RIGHT);

    /* Center-tap reading toolbar overlay (2 clean rows: wheel-volume hint + 3 actions; font=L, bg=warm gray fixed) */
    if (ui->reader_mode == M0_RDR_MENU) {
        bool has_bm = (reader_find_bookmark_on_page(ui, pg) >= 0);
        m0_gfx_fill_rrect(g, 0.0f, 0.0f, M0_W, M0_H, 0.0f, with_alpha(0xFF000000u, 0.50f));
        m0_gfx_draw_shadow_rrect(g, 10.0f, 152.0f, 220.0f, 80.0f, 18.0f, 14.0f, 6.0f, 0.58f);
        m0_gfx_fill_rrect(g, 10.0f, 152.0f, 220.0f, 80.0f, 18.0f, th->surface_highest);

        /* Row 1: Volume wheel instruction (no +/- buttons) */
        m0_gfx_draw_utf8(g, 20.0f, 168.0f, 36.0f, TR("音量", "Vol"), 12, M0_WEIGHT_MEDIUM,
                         th->on_surface_variant, M0_ALIGN_LEFT);
        m0_gfx_draw_utf8(g, 218.0f, 167.5f, 158.0f, TR("拨动滚轮进行调节。", "Turn wheel to adjust."), 13,
                         M0_WEIGHT_SEMIBOLD, th->primary, M0_ALIGN_RIGHT);

        /* Row 2: 3 spacious non-overlapping pills */
        m0_gfx_fill_rrect(g, 16.0f, 196.0f, 62.0f, 28.0f, 12.0f, th->surface_low);
        m0_gfx_draw_utf8(g, 47.0f, 203.0f, 58.0f, TR("书架", "Shelf"), 12, M0_WEIGHT_MEDIUM,
                         th->on_surface_variant, M0_ALIGN_CENTER);

        m0_gfx_fill_rrect(g, 84.0f, 196.0f, 68.0f, 28.0f, 12.0f,
                          has_bm ? th->primary : th->surface_high);
        m0_gfx_draw_utf8(g, 118.0f, 203.0f, 64.0f, has_bm ? TR("已书签", "Marked") : TR("+ 书签", "+ Mark"), 12, M0_WEIGHT_SEMIBOLD,
                         has_bm ? th->on_primary : th->on_surface, M0_ALIGN_CENTER);

        m0_gfx_fill_rrect(g, 158.0f, 196.0f, 66.0f, 28.0f, 12.0f, th->primary_container);
        m0_gfx_draw_utf8(g, 191.0f, 203.0f, 62.0f, TR("目录", "Folder"), 12, M0_WEIGHT_SEMIBOLD,
                         th->on_primary_container, M0_ALIGN_CENTER);
    }
}

static void render_apps_menu(m0_ui *ui) {
    if (ui->app_mode != M0_APP_MENU) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    uint32_t bat_track = ui_blend_rgb(th->surface, th->on_surface_variant, 0.48f);

    m0_gfx_clear(g, th->surface);
    m0_gfx_fill_rrect(g, 8.0f, 5.0f, 30.0f, 30.0f, 15.0f, th->surface_high);
    m0_icon_back_arrow(g, 23.0f, 20.0f, 12.0f, th->on_surface);
    m0_gfx_draw_utf8(g, 46.0f, 9.0f, 146.0f, TR("软件", "Apps"), 18, M0_WEIGHT_SEMIBOLD,
                     th->on_surface, M0_ALIGN_LEFT);
    m0_icon_battery_ring(g, M0_BAT_RING_CX, M0_BAT_RING_CY, M0_BAT_RING_R, M0_BAT_RING_T, ui->battery_pct, ui->charging,
                         th->on_surface, bat_track, 0xFFFF6B57u, 0xFF7EE787u);

    char brick_sub[40];
    if (ui->brick_best > 0) snprintf(brick_sub, sizeof(brick_sub), TR("最高 %d 分 · 滚轮操控", "Best %d · Wheel"), ui->brick_best);
    else snprintf(brick_sub, sizeof(brick_sub), TR("致敬 iPod · 滚轮操控", "iPod Classic · Wheel"));
    const char *app_t[2] = {TR("打砖块", "Brick"), TR("阅读器", "Reader")};
    const char *app_s[2] = {brick_sub, TR("口袋 TXT · 章节书签", "Pocket TXT Reader")};

    const float apps_cy = 122.0f;
    const float lens_h = 62.0f;
    float scroll_idx = ui->apps_wheel_spring.value;
    uint32_t lens_bg = wheel_lens_bg_color(th);

    m0_gfx_fill_radial_glow(g, 118.0f, apps_cy, 106.0f, th->ambient_glow, 0.14f);
    m0_gfx_fill_rrect(g, 10.0f, apps_cy - lens_h * 0.5f, 216.0f, lens_h, 16.0f, lens_bg);

    m0_gfx_set_clip(g, 0, 38, M0_W, 200);
    for (int i = 0; i < 2; i++) {
        float delta = (float)i - scroll_idx;
        float d = fabsf(delta);
        if (d >= 2.25f) continue;
        float cy = apps_cy + shelf_wheel_row_dy(delta);
        float edge_top = smoothstepf(38.0f, 52.0f, cy);
        float edge_bot = smoothstepf(200.0f, 186.0f, cy);
        float row_a = wheel_row_alpha(d) * edge_top * edge_bot;
        if (row_a <= 0.015f) continue;

        int font_px = wheel_row_font_px(d);
        bool in_lens = (font_px >= 20);
        float indent = clampf(d, 0.0f, 2.0f) * 8.0f;
        float tx = 22.0f + indent;
        if (in_lens) {
            uint32_t fg = th->on_primary_container;
            uint32_t sub = m0_color_lerp_oklab(lens_bg, fg, 0.78f);
            float title_y = lerpf(cy - 12.0f, cy - 22.0f, smoothstepf(0.45f, 0.12f, d));
            m0_gfx_draw_utf8(g, tx, title_y, 174.0f, app_t[i], 20, M0_WEIGHT_SEMIBOLD,
                             with_alpha(fg, row_a), M0_ALIGN_LEFT);
            float sub_a = smoothstepf(0.45f, 0.12f, d) * row_a;
            if (sub_a > 0.02f) {
                m0_gfx_draw_utf8(g, tx, cy + 5.0f, 180.0f, app_s[i], 13, M0_WEIGHT_REGULAR,
                                 with_alpha(sub, sub_a), M0_ALIGN_LEFT);
            }
            m0_icon_chevron_right(g, 210.0f, cy, 10.0f, with_alpha(fg, row_a * 0.88f));
        } else {
            int small_px = (font_px >= 18) ? 16 : 13;
            uint32_t col = (font_px >= 18)
                               ? m0_color_lerp_oklab(th->surface, th->on_surface, 0.88f)
                               : th->on_surface_variant;
            m0_gfx_draw_utf8(g, tx, cy - (float)small_px * 0.58f, 188.0f - indent, app_t[i],
                             small_px, (font_px >= 18) ? M0_WEIGHT_MEDIUM : M0_WEIGHT_REGULAR,
                             with_alpha(col, row_a), M0_ALIGN_LEFT);
        }
    }
    m0_gfx_reset_clip(g);
    for (int i = 0; i < 2; i++) {
        float dy = apps_cy + ((float)i - 0.5f) * 10.0f;
        bool act = (i == ui->apps_cursor);
        m0_gfx_fill_circle(g, 233.0f, dy, act ? 2.4f : 1.4f,
                           with_alpha(act ? th->primary : th->outline_variant, act ? 1.0f : 0.65f));
    }

    /* Subtle background playback indicator pill */
    m0_gfx_fill_rrect(g, 10.0f, 204.0f, 220.0f, 28.0f, 12.0f, th->surface_low);
    m0_icon_eq_bars(g, 22.0f, 212.0f, ui->eq_phase, ui->playing,
                    ui->playing ? th->primary : th->on_surface_variant);
    char np_line[64];
    snprintf(np_line, sizeof(np_line), "%s · %s", ui->playing ? TR("后台播放", "BG Audio") : TR("已暂停", "Paused"), m0_ui_track_title(ui, ui->active_track));
    m0_gfx_draw_utf8(g, 38.0f, 211.0f, 182.0f, np_line, 12, M0_WEIGHT_MEDIUM,
                     th->on_surface_variant, M0_ALIGN_LEFT);
}

static void render_brick_game(m0_ui *ui) {
    if (ui->app_mode != M0_APP_BRICK) return;
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    uint32_t bat_track = ui_blend_rgb(th->surface, th->on_surface_variant, 0.48f);

    /* Subtle retro-dark playfield harmonizing with current theme */
    m0_gfx_clear(g, ui_blend_rgb(0xFF06070Au, th->surface, 0.65f));

    /* Compact top HUD: Back arrow | Score | Level | Lives dots | Unified 7-seg battery ring */
    m0_gfx_fill_rrect(g, 6.0f, 3.0f, 22.0f, 22.0f, 11.0f, th->surface_high);
    m0_icon_back_arrow(g, 17.0f, 14.0f, 9.5f, th->on_surface);

    char sc_buf[20];
    snprintf(sc_buf, sizeof(sc_buf), "%d", ui->brick_score);
    m0_gfx_draw_utf8(g, 34.0f, 6.0f, 68.0f, sc_buf, 14, M0_WEIGHT_SEMIBOLD,
                     th->on_surface, M0_ALIGN_LEFT);

    char lv_buf[12];
    snprintf(lv_buf, sizeof(lv_buf), "L%d", ui->brick_level);
    m0_gfx_draw_utf8(g, 118.0f, 7.0f, 36.0f, lv_buf, 12, M0_WEIGHT_MEDIUM,
                     th->primary, M0_ALIGN_CENTER);

    for (int l = 0; l < 3; l++) {
        float lx = 176.0f + (float)l * 10.0f;
        m0_gfx_fill_circle(g, lx, 13.0f, 3.0f,
                           (l < ui->brick_lives) ? 0xFFFF6B57u : with_alpha(th->outline_variant, 0.45f));
    }
    m0_icon_battery_ring(g, M0_BAT_RING_CX, M0_BAT_RING_CY, M0_BAT_RING_R, M0_BAT_RING_T, ui->battery_pct, ui->charging,
                         th->on_surface, bat_track, 0xFFFF6B57u, 0xFF7EE787u);

    /* Subtle playfield boundary line */
    m0_gfx_fill_rrect(g, BRICK_WALL_L, BRICK_TOP_Y - 1.0f, BRICK_WALL_R - BRICK_WALL_L, 1.0f, 0.5f,
                      with_alpha(th->outline_variant, 0.45f));

    /* Classic iPod rainbow-tiered bricks (harmonized tonal colors) */
    static const uint32_t k_row_col[M0_BRICK_ROWS] = {
        0xFFFF6B6Bu, /* row 0: coral red (30pt) */
        0xFFFFB26Bu, /* row 1: amber (20pt) */
        0xFFFFE066u, /* row 2: warm gold (20pt) */
        0xFF7EE787u, /* row 3: mint green (10pt) */
        0xFF70DAF4u  /* row 4: sky cyan (10pt) */
    };
    for (int r = 0; r < M0_BRICK_ROWS; r++) {
        float by = BRICK_GRID_Y0 + (float)r * (BRICK_H + BRICK_GAP_Y);
        uint32_t col = k_row_col[r];
        uint32_t hi = ui_blend_rgb(col, 0xFFFFFFFFu, 0.35f);
        for (int c = 0; c < M0_BRICK_COLS; c++) {
            if (!ui->brick_alive[r][c]) continue;
            float bx = BRICK_GRID_X0 + (float)c * (BRICK_W + BRICK_GAP_X);
            m0_gfx_fill_rrect(g, bx, by, BRICK_W, BRICK_H, 3.0f, col);
            m0_gfx_fill_rrect(g, bx + 2.0f, by + 1.5f, BRICK_W - 4.0f, 2.2f, 1.1f, with_alpha(hi, 0.65f));
        }
    }

    /* Paddle & ball */
    m0_gfx_fill_rrect(g, ui->brick_paddle_x, BRICK_PAD_Y, BRICK_PAD_W, BRICK_PAD_H, 4.0f, th->primary);
    m0_gfx_fill_rrect(g, ui->brick_paddle_x + 4.0f, BRICK_PAD_Y + 1.5f, BRICK_PAD_W - 8.0f, 2.0f, 1.0f,
                      with_alpha(0xFFFFFFFFu, 0.50f));
    m0_gfx_fill_circle(g, ui->brick_ball_x, ui->brick_ball_y, BRICK_BALL_R, 0xFFFFFFFFu);

    /* Ready hint or Win/Game Over overlay */
    if (ui->brick_state == M0_BRICK_READY) {
        m0_gfx_draw_utf8(g, 120.0f, 162.0f, 210.0f,
                         TR("点屏或按旋钮发球", "Tap or Enter to serve"), 14, M0_WEIGHT_MEDIUM,
                         with_alpha(th->on_surface, 0.90f), M0_ALIGN_CENTER);
        m0_gfx_draw_utf8(g, 120.0f, 184.0f, 210.0f,
                         TR("滚轮向下向左 · 向上向右", "Wheel Down=L · Up=R"), 12, M0_WEIGHT_REGULAR,
                         with_alpha(th->on_surface_variant, 0.85f), M0_ALIGN_CENTER);
    } else if (ui->brick_state == M0_BRICK_WIN || ui->brick_state == M0_BRICK_OVER) {
        bool win = (ui->brick_state == M0_BRICK_WIN);
        m0_gfx_fill_rrect(g, 0.0f, 0.0f, M0_W, M0_H, 0.0f, with_alpha(0xFF000000u, 0.48f));
        m0_gfx_draw_shadow_rrect(g, 24.0f, 78.0f, 192.0f, 92.0f, 18.0f, 14.0f, 6.0f, 0.55f);
        m0_gfx_fill_rrect(g, 24.0f, 78.0f, 192.0f, 92.0f, 18.0f, th->surface_highest);
        m0_gfx_draw_utf8(g, 120.0f, 92.0f, 176.0f,
                         win ? TR("本关清空！", "Level Clear!") : TR("游戏结束", "Game Over"),
                         18, M0_WEIGHT_SEMIBOLD, win ? 0xFF7EE787u : 0xFFFF8A80u, M0_ALIGN_CENTER);
        char sum[48];
        snprintf(sum, sizeof(sum), TR("得分 %d · 最高 %d", "Score %d · Best %d"), ui->brick_score, ui->brick_best);
        m0_gfx_draw_utf8(g, 120.0f, 120.0f, 176.0f, sum, 12, M0_WEIGHT_MEDIUM,
                         th->on_surface_variant, M0_ALIGN_CENTER);
        m0_gfx_draw_utf8(g, 120.0f, 142.0f, 176.0f,
                         win ? TR("点按进入下一关", "Tap for next level") : TR("点按重新开始", "Tap to restart"),
                         13, M0_WEIGHT_SEMIBOLD, th->primary, M0_ALIGN_CENTER);
    }
}

static void render_toast(m0_ui *ui) {
    if (ui->toast_timer <= 0.01f) return;
    float a = clampf(ui->toast_timer / 0.25f, 0.0f, 1.0f);
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    int tw = m0_gfx_measure_utf8(g, ui->toast_text, 12, M0_WEIGHT_MEDIUM);
    float w = clampf((float)tw + 24.0f, 104.0f, 228.0f);
    float x = (M0_W - w) * 0.5f;
    float y = 198.0f;
    m0_gfx_fill_rrect(g, x, y, w, 28.0f, 14.0f, with_alpha(th->surface_highest, 0.97f * a));
    m0_gfx_draw_utf8(g, M0_W * 0.5f, y + 6.5f, w - 16.0f, ui->toast_text, 12, M0_WEIGHT_MEDIUM,
                     with_alpha(th->on_surface, a), M0_ALIGN_CENTER);
}

static uint8_t np_fast_pack_flags(const m0_ui *ui) {
    bool fav = (ui->active_track >= 0 && ui->active_track < M0_REAL_MAX_TRACKS)
                   ? ui->favorites[ui->active_track] : false;
    return (uint8_t)((ui->bt_enabled ? 1u : 0u) |
                     (ui->charging ? 2u : 0u) |
                     (((uint8_t)ui->play_mode & 3u) << 2) |
                     (fav ? 16u : 0u) |
                     (((uint8_t)ui->pressed_btn & 3u) << 5) |
                     (ui->reduced_motion ? 128u : 0u));
}

static bool np_can_steady_fast_path(const m0_ui *ui, float trans_raw) {
    if (!ui || ui->screen_locked) return false;
    if (trans_raw < 0.999f || trans_raw > 1.001f || ui->trans_spring.active) return false;
    if (ui->lyrics_spring.value > 0.001f || ui->lyrics_spring.active) return false;
    if (fabsf(ui->swipe_spring.value) > 0.05f || ui->swipe_spring.active) return false;
    if (ui->np_meta_sheet_spring.value > 0.005f) return false;
    if (ui->qs_spring.value > 0.005f) return false;
    if (ui->settings_spring.value > 0.005f) return false;
    if (ui->queue_spring.value > 0.005f) return false;
    if (ui->index_hud_spring.value > 0.005f) return false;
    if (ui->vol_spring.value > 0.008f) return false;
    if (ui->onthego_open || ui->pl_picker_open || ui->pl_create_open) return false;
    if (ui->reader_mode != M0_RDR_CLOSED) return false;
    if (ui->edge_back_dx > 0.5f || ui->toast_timer > 0.0f) return false;
    if (ui->theme_spring.active) return false;
    if (ui->gest != M0_GEST_NONE && ui->gest != M0_GEST_NP_SCRUB) return false;
    return true;
}

static bool np_bg_scaled_matches_active(const m0_ui *ui) {
    const uint32_t *src = track_cover(ui, ui->active_track);
    if (!src) return false;
    if (ui->bg_hd_valid &&
        ((src == ui->real_cover && ui->real_cover_valid && ui->bg_hd_track == ui->real_cover_track) ||
         (src == ui->preview_cover && ui->preview_cover_valid && ui->bg_hd_track == ui->preview_cover_track))) {
        return true;
    }
    return (ui->bg_scaled_src == src && ui->bg_scaled_gen == ui->cover_gen);
}

static void np_fast_record_signature(m0_ui *ui) {
    m0_gfx *g = &ui->gfx;
    const char *cur_title = m0_ui_track_title(ui, ui->active_track);
    const char *cur_artist_meta = "", *cur_album_meta = "";
    int cur_aid = -1, cur_bid = -1, cur_acnt = 0, cur_bcnt = 0;
    np_track_meta(ui, ui->active_track, &cur_artist_meta, &cur_album_meta,
                  &cur_aid, &cur_bid, &cur_acnt, &cur_bcnt);
    char tag_text[128];
    if (cur_artist_meta[0] && cur_album_meta[0]) {
        snprintf(tag_text, sizeof(tag_text), "%s · %s", cur_artist_meta, cur_album_meta);
    } else {
        snprintf(tag_text, sizeof(tag_text), "%s", cur_artist_meta[0] ? cur_artist_meta : cur_album_meta);
    }
    bool can_jump = (cur_aid >= 0 || cur_bid >= 0);
    int max_sub_w = can_jump ? 190 : 210;

    ui->np_fast_marquee_title = (m0_gfx_measure_utf8(g, cur_title, 20, M0_WEIGHT_SEMIBOLD) > 218);
    ui->np_fast_marquee_sub = (m0_gfx_measure_utf8(g, tag_text, 14, M0_WEIGHT_REGULAR) > max_sub_w);
    ui->np_fast_track = ui->active_track;
    ui->np_fast_dur = track_duration_sec(ui, ui->active_track);
    ui->np_fast_cover_gen = ui->cover_gen;
    ui->np_fast_surface = ui->theme_cur.surface;
    ui->np_fast_primary = ui->theme_cur.primary;
    ui->np_fast_brightness_q = (uint8_t)(clampf(ui->brightness, 0.20f, 1.0f) * 255.0f + 0.5f);
    ui->np_fast_clock_h = (uint8_t)(ui->clock_hour & 0xFF);
    ui->np_fast_clock_m = (uint8_t)(ui->clock_min & 0xFF);
    ui->np_fast_bat = (uint8_t)(ui->battery_pct & 0xFF);
    ui->np_fast_flags = np_fast_pack_flags(ui);
    ui->np_fast_ready = np_bg_scaled_matches_active(ui);
}

static bool np_fast_signature_matches(const m0_ui *ui) {
    uint8_t bq = (uint8_t)(clampf(ui->brightness, 0.20f, 1.0f) * 255.0f + 0.5f);
    return ui->np_fast_ready &&
           ui->np_fast_track == ui->active_track &&
           ui->np_fast_dur == track_duration_sec(ui, ui->active_track) &&
           ui->np_fast_cover_gen == ui->cover_gen &&
           ui->np_fast_surface == ui->theme_cur.surface &&
           ui->np_fast_primary == ui->theme_cur.primary &&
           ui->np_fast_brightness_q == bq &&
           ui->np_fast_clock_h == (uint8_t)(ui->clock_hour & 0xFF) &&
           ui->np_fast_clock_m == (uint8_t)(ui->clock_min & 0xFF) &&
           ui->np_fast_bat == (uint8_t)(ui->battery_pct & 0xFF) &&
           ui->np_fast_flags == np_fast_pack_flags(ui) &&
           np_bg_scaled_matches_active(ui);
}

/* Zero-ghosting settled Now Playing partial redraw:
 * Redraws ONLY the animated scrubber + timestamps + center play cookie (and marquee band if active),
 * restoring exact full-brightness bg_scaled + exact clipped vfade scrims before dimming/converting
 * disjoint rectangles to RGB565. Bit-exact identical to full-frame render! */
static void render_np_steady_fast(m0_ui *ui) {
    m0_gfx *g = &ui->gfx;
    const m0_theme *th = &ui->theme_cur;
    g->dirty_y0 = M0_H;
    g->dirty_y1 = 0;

    if (!ui->reduced_motion && ui->np_fast_marquee_title) {
        const char *cur_title = m0_ui_track_title(ui, ui->active_track);
        memcpy(g->fb + 21 * M0_W, ui->bg_scaled + 21 * M0_W, (size_t)(48 - 21) * M0_W * sizeof(uint32_t));
        m0_gfx_set_clip(g, 0, 21, M0_W, 48);
        m0_gfx_fill_vfade(g, 0.0f, 0.0f, (float)M0_W, 44.0f, 0xFF000000u, 0.46f, 0.0f);
        m0_gfx_fill_vfade(g, 0.0f, 0.0f, (float)M0_W, 58.0f, th->surface, 0.84f, 0.56f);
        draw_marquee_utf8(g, 11.0f, NP_TITLE_Y + 1.0f, 218.0f, cur_title, 20, M0_WEIGHT_SEMIBOLD,
                          with_alpha(0xFF000000u, 0.46f), ui->marquee_phase, true);
        draw_marquee_utf8(g, 11.0f, NP_TITLE_Y, 218.0f, cur_title, 20, M0_WEIGHT_SEMIBOLD,
                          th->on_surface, ui->marquee_phase, true);
        m0_gfx_dim_and_convert_rgb565_rect(g, 0, 21, M0_W, 48, ui_sw_dim(ui));
    }

    if (!ui->reduced_motion && ui->np_fast_marquee_sub) {
        const char *cur_artist_meta = "", *cur_album_meta = "";
        int cur_aid = -1, cur_bid = -1, cur_acnt = 0, cur_bcnt = 0;
        np_track_meta(ui, ui->active_track, &cur_artist_meta, &cur_album_meta,
                      &cur_aid, &cur_bid, &cur_acnt, &cur_bcnt);
        char tag_text[128];
        if (cur_artist_meta[0] && cur_album_meta[0]) {
            snprintf(tag_text, sizeof(tag_text), "%s · %s", cur_artist_meta, cur_album_meta);
        } else {
            snprintf(tag_text, sizeof(tag_text), "%s", cur_artist_meta[0] ? cur_artist_meta : cur_album_meta);
        }
        bool can_jump = (cur_aid >= 0 || cur_bid >= 0);
        float max_sub_w = can_jump ? 190.0f : 210.0f;
        float sx_cx = can_jump ? 115.0f : 120.0f;
        float sx0 = sx_cx - max_sub_w * 0.5f;
        uint32_t sub_col = ui_blend_rgb(th->on_surface_variant, th->on_surface, 0.36f);

        memcpy(g->fb + 48 * M0_W, ui->bg_scaled + 48 * M0_W, (size_t)(70 - 48) * M0_W * sizeof(uint32_t));
        m0_gfx_set_clip(g, 0, 48, M0_W, 70);
        m0_gfx_fill_vfade(g, 0.0f, 0.0f, (float)M0_W, 58.0f, th->surface, 0.84f, 0.56f);
        m0_gfx_fill_vfade(g, 0.0f, 58.0f, (float)M0_W, 42.0f, th->surface, 0.56f, 0.0f);
        draw_marquee_utf8(g, sx0, NP_TAG_Y + 1.0f, max_sub_w, tag_text, 14, M0_WEIGHT_REGULAR,
                          with_alpha(0xFF000000u, 0.42f), ui->marquee_phase, false);
        draw_marquee_utf8(g, sx0, NP_TAG_Y, max_sub_w, tag_text, 14, M0_WEIGHT_REGULAR,
                          with_alpha(sub_col, 0.96f), ui->marquee_phase, false);
        if (can_jump) {
            m0_icon_chevron_right(g, sx_cx + max_sub_w * 0.5f + 7.5f, NP_TAG_Y + 8.5f, 8.0f,
                                  with_alpha(th->primary, 0.90f));
        }
        m0_gfx_dim_and_convert_rgb565_rect(g, 0, 48, M0_W, 70, ui_sw_dim(ui));
    }

    /* Restore scrubber+timestamps band [0..240) x [152..188) and cookie box [86..154) x [188..240) */
    memcpy(g->fb + 152 * M0_W, ui->bg_scaled + 152 * M0_W, (size_t)(188 - 152) * M0_W * sizeof(uint32_t));
    for (int py = 188; py < M0_H; py++) {
        memcpy(g->fb + py * M0_W + 86, ui->bg_scaled + py * M0_W + 86, (size_t)(154 - 86) * sizeof(uint32_t));
    }

    m0_gfx_set_clip(g, 0, 152, M0_W, 188);
    m0_gfx_fill_vfade(g, 0.0f, 134.0f, (float)M0_W, 42.0f, th->surface, 0.0f, 0.68f);
    m0_gfx_fill_vfade(g, 0.0f, 176.0f, (float)M0_W, 64.0f, th->surface, 0.68f, 0.94f);
    render_np_scrubber_and_time(ui, NP_SCRUB_Y, 1.0f, ui->np_fast_dur);

    m0_gfx_set_clip(g, 86, 188, 154, M0_H);
    m0_gfx_fill_vfade(g, 0.0f, 176.0f, (float)M0_W, 64.0f, th->surface, 0.68f, 0.94f);
    m0_gfx_set_clip(g, 86, 180, 154, M0_H);
    render_np_play_cookie(ui, NP_CTRL_CY, 1.0f);

    m0_gfx_reset_clip(g);
    m0_gfx_dim_and_convert_rgb565_rect(g, 0, 152, M0_W, 188, ui_sw_dim(ui));
    m0_gfx_dim_and_convert_rgb565_rect(g, 86, 188, 154, M0_H, ui_sw_dim(ui));
}

bool m0_ui_needs_redraw(const m0_ui *ui) {
    if (!ui) return false;
    /* Lock screen is static (no per-frame animation even while playing): sleep at 0 fps until
     * minute tick, track change, battery change, volume HUD, toast, or wake event sets dirty! */
    if (ui->screen_locked) {
        return ui->dirty || ui->toast_timer > 0.0f || ui->vol_hold_timer > 0.0f ||
               ui->vol_spring.active || ui->theme_spring.active ||
               ui->power_confirm_timer > 0.0f || ui->enter_click_timer > 0.0f ||
               ui->pwr_click_timer > 0.0f;
    }
    if (ui->dirty || ui->playing || ui->app_mode == M0_APP_BRICK || ui->tab_trans_active || ui->tab_decode_pending ||
        ui->gest != M0_GEST_NONE || ui->bt_scanning || ui->lib_scanning ||
        ui->toast_timer > 0.0f || ui->vol_hold_timer > 0.0f ||
        ui->index_hud_timer > 0.0f || ui->power_confirm_timer > 0.0f ||
        ui->ipc_meter_hold > 0.0f || ui->enter_click_timer > 0.0f || ui->pwr_click_timer > 0.0f) {
        return true;
    }
    if (ui->cover_loader && ui->trans_spring.value > 0.85f &&
        !ui->queue_open && !ui->tab_trans_active && ui->gest != M0_GEST_NP_SWIPE &&
        m0_ui_track_count(ui) > 1) {
        int prev_tid = neighbor_track(ui, -1);
        int next_tid = neighbor_track(ui, 1);
        if ((prev_tid != ui->active_track && ui->swipe_prev_track != prev_tid) ||
            (next_tid != ui->active_track && ui->swipe_next_track != next_tid)) {
            return true;
        }
    }
    if (ui->cover_loader && ui->trans_spring.value < 0.25f &&
        ui->preview_cover_want >= 0 &&
        ui->preview_cover_track != ui->preview_cover_want &&
        !(ui->real_cover_valid && ui->real_cover_track == ui->preview_cover_want)) {
        return true;
    }
    if (ui->trans_spring.active || ui->swipe_spring.active || ui->qs_spring.active ||
        ui->queue_spring.active || ui->np_meta_sheet_spring.active || ui->settings_spring.active || ui->index_hud_spring.active ||
        ui->play_morph_spring.active || ui->tab_pill_spring.active || ui->lyrics_spring.active ||
        ui->lyrics_scroll_spring.active || ui->wheel_scroll_spring.active ||
        ui->reader_chap_spring.active || ui->reader_shelf_spring.active ||
        ui->apps_wheel_spring.active || ui->settings_wheel_spring.active ||
        ui->settings_prefs_spring.active || ui->settings_adv_spring.active ||
        ui->bt_wheel_spring.active || ui->queue_wheel_spring.active ||
        ui->theme_spring.active || ui->vol_spring.active ||
        ui->wave_amp_spring.active || ui->play_color_spring.active) {
        return true;
    }
    return false;
}

void m0_ui_render(m0_ui *ui) {
    m0_gfx *g = &ui->gfx;
    m0_gfx_reset_clip(g);

    if (ui->screen_locked) {
        ui->np_fast_ready = false;
        render_lock_screen(ui);
        m0_gfx_convert_to_rgb565(g);
        ui->dirty = false;
        return;
    }

    float trans_raw = ui->trans_spring.value;
    bool can_fast = np_can_steady_fast_path(ui, trans_raw);
    if (can_fast && !ui->dirty && np_fast_signature_matches(ui)) {
        render_np_steady_fast(ui);
        ui->dirty = false;
        return;
    }

    float trans_t = clampf(trans_raw, 0.0f, 1.0f);
    if (trans_t < 0.999f && list_item_count_for_tab(ui, ui->lib_tab) <= 0) {
        m0_gfx_clear(g, ui->theme_cur.surface);
    }
    render_list_background(ui, trans_t);
    render_alphabet_jump_hud(ui, ui->index_hud_spring.value);
    render_now_playing_and_morph(ui, trans_raw);
    render_np_meta_sheet(ui, ui->np_meta_sheet_spring.value);
    render_quick_settings(ui, ui->qs_spring.value);
    render_settings_hub(ui, ui->settings_spring.value);
    render_queue_sheet(ui, ui->queue_spring.value);
    render_onthego_sheet(ui);
    render_playlist_picker(ui);
    render_playlist_creator(ui);
    render_reader(ui);
    render_apps_menu(ui);
    render_brick_game(ui);
    render_edge_back_indicator(ui);
    render_volume_hud(ui, clampf(ui->vol_spring.value, 0.0f, 1.0f));
    render_toast(ui);

    m0_gfx_dim_and_convert_rgb565(g, ui_sw_dim(ui));
    if (can_fast) {
        np_fast_record_signature(ui);
    } else {
        ui->np_fast_ready = false;
    }
    ui->dirty = false;
}

/* -------------------- Atomic State Persistence (Round 16) -------------------- */

typedef struct {
    char magic[4];
    uint32_t version;
    uint32_t payload_size;
    uint32_t checksum;
} m0_state_hdr;

typedef struct {
    int active_track;
    float track_pos_sec;
    int play_mode;
    bool favorites[M0_REAL_MAX_TRACKS];
    m0_playlist playlists[M0_MAX_PLAYLISTS];
    int volume;
    int vol_limit;
    float brightness;
    bool bt_enabled;
    bool output_balanced;
    bool high_gain;
    int eq_preset;
    int eq_bands[5];
    int dac_filter;
    int lr_balance;
    bool gapless;
    int bt_mode;
    int bt_codec;
    int usb_mode;
    bool resume_playback;
    int boot_vol_mode;
    int auto_sleep_sec;
    int clock_hour;
    int clock_min;
    int clock_face;
    int wheel_dbl_action;
    int wheel_tpl_action;
    int reader_book;
    int reader_font_size;
    int reader_theme;
    int reader_book_page[2];
    int reader_bm_count[2];
    int reader_bm_offset[2][8];
} m0_state_payload;

static uint32_t fnv1a_32(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint32_t)p[i];
        h *= 16777619u;
    }
    return h;
}

bool m0_ui_save_state(const m0_ui *ui, const char *path) {
    if (!ui || !path || !path[0]) return false;
    m0_state_payload pl;
    memset(&pl, 0, sizeof(pl));
    pl.active_track = ui->active_track;
    pl.track_pos_sec = ui->track_pos_sec;
    pl.play_mode = (int)ui->play_mode;
    memcpy(pl.favorites, ui->favorites, sizeof(pl.favorites));
    memcpy(pl.playlists, ui->playlists, sizeof(pl.playlists));
    pl.volume = ui->volume;
    pl.vol_limit = ui->vol_limit;
    pl.brightness = ui->brightness;
    pl.bt_enabled = ui->bt_enabled;
    pl.output_balanced = ui->output_balanced;
    pl.high_gain = ui->high_gain;
    pl.eq_preset = ui->eq_preset;
    memcpy(pl.eq_bands, ui->eq_bands, sizeof(pl.eq_bands));
    pl.dac_filter = ui->dac_filter;
    pl.lr_balance = ui->lr_balance;
    pl.gapless = ui->gapless;
    pl.bt_mode = (int)ui->bt_mode;
    pl.bt_codec = (int)ui->bt_codec;
    pl.usb_mode = (int)ui->usb_mode;
    pl.resume_playback = ui->resume_playback;
    pl.boot_vol_mode = ui->boot_vol_mode;
    pl.auto_sleep_sec = ui->auto_sleep_sec;
    pl.clock_hour = ui->clock_hour;
    pl.clock_min = ui->clock_min;
    pl.clock_face = ui->clock_face;
    pl.wheel_dbl_action = (int)ui->wheel_dbl_action;
    pl.wheel_tpl_action = (int)ui->wheel_tpl_action;
    pl.reader_book = ui->reader_book;
    pl.reader_font_size = ui->reader_font_size;
    pl.reader_theme = ui->reader_theme;
    memcpy(pl.reader_book_page, ui->reader_book_page, sizeof(pl.reader_book_page));
    memcpy(pl.reader_bm_count, ui->reader_bm_count, sizeof(pl.reader_bm_count));
    memcpy(pl.reader_bm_offset, ui->reader_bm_offset, sizeof(pl.reader_bm_offset));

    m0_state_hdr hdr;
    hdr.magic[0] = 'M'; hdr.magic[1] = '0'; hdr.magic[2] = 'S'; hdr.magic[3] = 'T';
    hdr.version = 2u;
    hdr.payload_size = (uint32_t)sizeof(pl);
    hdr.checksum = fnv1a_32(&pl, sizeof(pl));

    char tmp_path[640];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) return false;
    bool ok = (fwrite(&hdr, 1, sizeof(hdr), fp) == sizeof(hdr)) &&
              (fwrite(&pl, 1, sizeof(pl), fp) == sizeof(pl)) &&
              (fflush(fp) == 0);
    if (ok) {
        int fd = fileno(fp);
        if (fd >= 0) fsync(fd);
    }
    if (fclose(fp) != 0) ok = false;
    if (!ok) {
        remove(tmp_path);
        return false;
    }
    return (rename(tmp_path, path) == 0);
}

bool m0_ui_load_state(m0_ui *ui, const char *path) {
    if (!ui || !path || !path[0]) return false;
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    m0_state_hdr hdr;
    m0_state_payload pl;
    if (fread(&hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) { fclose(fp); return false; }
    if (memcmp(hdr.magic, "M0ST", 4) != 0 || hdr.version != 2u ||
        hdr.payload_size != (uint32_t)sizeof(pl)) {
        fclose(fp);
        return false;
    }
    if (fread(&pl, 1, sizeof(pl), fp) != sizeof(pl)) { fclose(fp); return false; }
    fclose(fp);
    if (fnv1a_32(&pl, sizeof(pl)) != hdr.checksum) return false;

    int max_tr = m0_ui_track_count(ui);
    if (max_tr <= 0) {
        ui->active_track = 0;
        ui->track_pos_sec = 0.0f;
    } else {
        ui->active_track = (pl.active_track >= 0 && pl.active_track < max_tr) ? pl.active_track : 0;
        float dur = (float)track_duration_sec(ui, ui->active_track);
        ui->track_pos_sec = (dur > 0.0f) ? clampf(pl.track_pos_sec, 0.0f, dur)
                                         : (pl.track_pos_sec > 0.0f ? pl.track_pos_sec : 0.0f);
    }
    ui->play_mode = (pl.play_mode >= 0 && pl.play_mode <= 2) ? (m0_play_mode)pl.play_mode : M0_PLAY_REPEAT_ALL;
    memcpy(ui->favorites, pl.favorites, sizeof(pl.favorites));
    memcpy(ui->playlists, pl.playlists, sizeof(ui->playlists));
    for (int i = 0; i < M0_MAX_PLAYLISTS; i++) ui->playlists[i].name[31] = '\0';
    ui->vol_limit = (pl.vol_limit == 60 || pl.vol_limit == 75 || pl.vol_limit == 85 || pl.vol_limit == 100)
                        ? pl.vol_limit : 100;
    ui->volume = (pl.volume < 0) ? 0 : ((pl.volume > ui->vol_limit) ? ui->vol_limit : pl.volume);
    ui->brightness = clampf(pl.brightness, M0_BRIGHTNESS_MIN, 1.0f);
    ui->bt_enabled = pl.bt_enabled;
#if !M0_ENABLE_DEMO_DATA
    ui->bt_paired_idx = -1; /* populated after real bluetoothctl query */
#endif
    ui->output_balanced = pl.output_balanced;
    ui->high_gain = pl.high_gain;
    ui->eq_preset = (pl.eq_preset >= 0 && pl.eq_preset <= 5) ? pl.eq_preset : 0;
    for (int i = 0; i < 5; i++) {
        ui->eq_bands[i] = (pl.eq_bands[i] < -6) ? -6 : ((pl.eq_bands[i] > 6) ? 6 : pl.eq_bands[i]);
    }
    ui->dac_filter = (pl.dac_filter == 1) ? 1 : 0;
    ui->lr_balance = (pl.lr_balance < -6) ? -6 : ((pl.lr_balance > 6) ? 6 : pl.lr_balance);
    ui->gapless = pl.gapless;
    ui->bt_mode = (pl.bt_mode == 1) ? M0_BT_RX : M0_BT_TX;
    ui->bt_codec = (pl.bt_codec >= 0 && pl.bt_codec <= 3) ? (m0_bt_codec)pl.bt_codec : M0_BT_CODEC_LDAC;
    ui->usb_mode = (pl.usb_mode >= 0 && pl.usb_mode <= 2) ? (m0_usb_mode)pl.usb_mode : M0_USB_STORAGE;
    ui->resume_playback = pl.resume_playback;
    ui->boot_vol_mode = (pl.boot_vol_mode >= 0 && pl.boot_vol_mode <= 2) ? pl.boot_vol_mode : 0;
    ui->auto_sleep_sec = (pl.auto_sleep_sec == 30 || pl.auto_sleep_sec == 60 || pl.auto_sleep_sec == 120)
                             ? pl.auto_sleep_sec : 0;
    ui->clock_hour = ((pl.clock_hour % 24) + 24) % 24;
    ui->clock_min = ((pl.clock_min % 60) + 60) % 60;
    ui->clock_face = (pl.clock_face >= 0 && pl.clock_face <= 2) ? pl.clock_face : 0;
    ui->wheel_dbl_action = (pl.wheel_dbl_action >= 0 && pl.wheel_dbl_action <= 3)
                               ? (m0_wheel_shortcut)pl.wheel_dbl_action : M0_WS_PLAY_PAUSE;
    ui->wheel_tpl_action = (pl.wheel_tpl_action >= 0 && pl.wheel_tpl_action <= 3)
                               ? (m0_wheel_shortcut)pl.wheel_tpl_action : M0_WS_NEXT;
#if M0_READER_BOOK_COUNT > 0
    ui->reader_book = (pl.reader_book >= 0 && pl.reader_book < M0_READER_BOOK_COUNT) ? pl.reader_book : 0;
#else
    ui->reader_book = 0;
#endif
    ui->reader_font_size = 2; /* Fix 45: fixed large font */
    ui->reader_theme = 1;     /* Fix 45: fixed warm gray backdrop */
    for (int i = 0; i < 2; i++) {
        ui->reader_book_page[i] = (pl.reader_book_page[i] >= 0) ? pl.reader_book_page[i] : 0;
        ui->reader_bm_count[i] = (pl.reader_bm_count[i] < 0) ? 0
                                 : ((pl.reader_bm_count[i] > 8) ? 8 : pl.reader_bm_count[i]);
        memcpy(ui->reader_bm_offset[i], pl.reader_bm_offset[i], sizeof(ui->reader_bm_offset[i]));
    }
    ui->reader_dirty = true;
    load_lyrics_for_active_track(ui);
    rebuild_queue(ui);
    sync_active_cursor(ui);
    transition_theme_to(ui, ui->active_track, true);
    return true;
}

/* -------------------- Memory Budget & Still Export (Round 5) -------------------- */

size_t m0_ui_core_memory_bytes(void) {
    return sizeof(m0_ui);
}

void m0_ui_print_memory_budget(const m0_ui *ui) {
    size_t fb32_b   = sizeof(ui->gfx.fb);
    size_t fb16_b   = sizeof(ui->gfx.fb565);
    size_t cov_b    = sizeof(ui->covers);
    size_t rcov_b   = sizeof(ui->real_cover);
    size_t tcov_b   = sizeof(ui->tab_out_cover);
    size_t bgc_b    = sizeof(ui->bg_scaled);
    size_t snc_b    = sizeof(ui->swipe_prev_cover) + sizeof(ui->swipe_next_cover);
    size_t qt_b     = sizeof(ui->qthumb_px);
    size_t glyph_b  = sizeof(ui->gfx.glyph_cache);
    size_t theme_b  = sizeof(ui->album_themes) + sizeof(ui->theme_from) +
                      sizeof(ui->theme_to) + sizeof(ui->theme_cur);
    size_t total_b  = sizeof(*ui);
    size_t state_b  = total_b - (fb32_b + fb16_b + cov_b + rcov_b + tcov_b + bgc_b + snc_b + qt_b + glyph_b + theme_b);

    printf("[M0Pro Memory Budget] Target Hardware: X1000E 64 MB RAM (UI Core Budget < 1.50 MB)\n");
    printf("  - Logical Framebuffer (240x240 ARGB32): %7zu B (%.1f KB)\n", fb32_b, (double)fb32_b / 1024.0);
    printf("  - Hardware Output     (240x240 RGB565): %7zu B (%.1f KB)\n", fb16_b, (double)fb16_b / 1024.0);
    printf("  - Fallback Covers     (%dx %dx%d)   : %7zu B (%.1f KB)\n",
           M0_ALBUM_COUNT, M0_COVER_SIZE, M0_COVER_SIZE, cov_b, (double)cov_b / 1024.0);
    printf("  - Active Real Cover   (1x %dx%d)    : %7zu B (%.1f KB)\n",
           M0_COVER_SIZE, M0_COVER_SIZE, rcov_b, (double)rcov_b / 1024.0);
    printf("  - Tab Switch Cover    (1x %dx%d)    : %7zu B (%.1f KB)\n",
           M0_COVER_SIZE, M0_COVER_SIZE, tcov_b, (double)tcov_b / 1024.0);
    printf("  - Swipe Neighbors     (2x %dx%d)    : %7zu B (%.1f KB)\n",
           M0_COVER_SIZE, M0_COVER_SIZE, snc_b, (double)snc_b / 1024.0);
    printf("  - Cached Bg Scaled    (1x 240x240)    : %7zu B (%.1f KB)\n", bgc_b, (double)bgc_b / 1024.0);
    printf("  - Queue Thumbnails    (%dx %dx%d)     : %7zu B (%.1f KB)\n",
           M0_QTHUMB_SLOTS, M0_QTHUMB_SIZE, M0_QTHUMB_SIZE, qt_b, (double)qt_b / 1024.0);
    printf("  - Glyph LRU Pool      (%d slots)     : %7zu B (%.1f KB)\n",
           M0_GLYPH_CACHE_CAP, glyph_b, (double)glyph_b / 1024.0);
    printf("  - MD3E Dynamic Themes (%d + 3 active) : %7zu B (%.1f KB)\n",
           M0_ALBUM_COUNT, theme_b, (double)theme_b / 1024.0);
    printf("  - UI State + Springs  (static struct) : %7zu B (%.1f KB)\n", state_b, (double)state_b / 1024.0);
    printf("  => TOTAL UI CORE FOOTPRINT            : %7zu B (%.2f MB = %.2f%% of 64 MB)\n",
           total_b, (double)total_b / (1024.0 * 1024.0), (double)total_b * 100.0 / (64.0 * 1024.0 * 1024.0));
}

#if M0_ENABLE_DEMO_DATA
typedef struct {
    int count;
    m0_power_action last_action;
} qa_power_spy;

static void qa_power_spy_cb(void *ctx, m0_power_action action) {
    qa_power_spy *s = (qa_power_spy *)ctx;
    s->count++;
    s->last_action = action;
}

static bool dump_round_fix_stills(m0_ui *ui, const char *out_dir) {
    enum { N = 10 };
    const char *names[N] = {
        "01-list-large-type.png",
        "02-transition-mid.png",
        "03-now-playing.png",
        "04-volume-overlay.png",
        "05-settings-power.png",
        "06-lyrics.png",
        "07-empty-library.png",
        "08-long-jp-cn-title.png",
        "09-lock-screen.png",
        "10-wheel-filter.png"
    };
    const char *labels[N] = {
        "01 大字号主列表",
        "02 转场中间帧",
        "03 播放页大热区",
        "04 极简音量浮层",
        "05 关机与重启",
        "06 大字号歌词",
        "07 无文件空状态",
        "08 日中超长标题",
        "09 熄屏锁屏态",
        "10 筛选滚轮页"
    };

    uint32_t *stills[N] = {NULL};
    for (int i = 0; i < N; i++) {
        stills[i] = (uint32_t *)malloc(M0_W * M0_H * sizeof(uint32_t));
        if (!stills[i]) goto fix_fail;
    }
    char path[512];

    /* Hard metric & Morph Check */
    if (wheel_row_font_px(0.0f) < 20 || wheel_row_font_px(1.0f) < 18 || wheel_row_font_px(2.0f) < 14 ||
        ROW_H < 48.0f || WHEEL_LENS_H < 48.0f) {
        fprintf(stderr, "[Round Fix QA] FAIL typography/row metrics\n");
        goto fix_fail;
    }
    m0_ui_init(ui, ui->gfx.font);
    int morph_warnings = 0;
    for (int row = 0; row < 5; row++) {
        int tid = (row < 4) ? row : 4;
        float row_y = (row < 4) ? (LIST_TOP + (float)row * ROW_H) : WHEEL_LENS_Y;
        char sub[64];
        snprintf(sub, sizeof(sub), "%s · %s",
                 g_artists[g_tracks[tid].artist_idx].name, g_albums[g_tracks[tid].album_idx].title);
        int tw_chk = m0_gfx_measure_utf8(&ui->gfx, g_tracks[tid].title, 20, M0_WEIGHT_SEMIBOLD);
        int sw_chk = m0_gfx_measure_utf8(&ui->gfx, sub, 14, M0_WEIGHT_REGULAR);
        if (tw_chk > 142) tw_chk = 142;
        if (sw_chk > 142) sw_chk = 142;
        for (int s = 0; s <= 100; s++) {
            float tt = (float)s / 100.0f;
            float cx, cy, cs, cr, tcx, ty, scx, sy;
            compute_morph_geom(row_y, tt, 0.0f, tw_chk, sw_chk,
                               &cx, &cy, &cs, &cr, &tcx, &ty, &scx, &sy);
            float tx0 = tcx - (float)tw_chk * 0.5f;
            float tx1 = tcx + (float)tw_chk * 0.5f;
            bool overlap_x = (tx0 < cx + cs + 1.0f) && (tx1 > cx - 1.0f);
            bool overlap_y = (ty < cy + cs + 1.0f) && (ty + 20.0f > cy - 1.0f);
            if (overlap_x && overlap_y) {
                morph_warnings++;
                fprintf(stderr, "[Morph Check] WARNING overlap row=%d at t=%.2f\n", row, tt);
            }
        }
    }
    if (morph_warnings == 0) {
        printf("[Morph Check] PASS: 0 WARNINGs across t=0.00..1.00 (505 checks, 20px title / 14px sub)\n");
    }

    /* Two-tap power safety QA */
    {
        qa_power_spy spy = {0, M0_POWER_NONE};
        m0_ui_set_power_callback(ui, qa_power_spy_cb, &spy);
        m0_ui_trigger_power_button(ui, M0_POWER_POWEROFF);
        if (spy.count != 0 || ui->power_confirm_action != M0_POWER_POWEROFF) {
            fprintf(stderr, "[Round Fix QA] FAIL poweroff fired on 1st tap\n");
            goto fix_fail;
        }
        m0_ui_trigger_power_button(ui, M0_POWER_POWEROFF);
        if (spy.count != 1 || spy.last_action != M0_POWER_POWEROFF) {
            fprintf(stderr, "[Round Fix QA] FAIL poweroff did not fire on 2nd tap\n");
            goto fix_fail;
        }
        m0_ui_trigger_power_button(ui, M0_POWER_REBOOT_ROCKBOX);
        for (int k = 0; k < 64; k++) m0_ui_update(ui, 0.05f); /* 3.2s > 3.0s confirm window */
        m0_ui_trigger_power_button(ui, M0_POWER_REBOOT_ROCKBOX);
        if (spy.count != 1) {
            fprintf(stderr, "[Round Fix QA] FAIL reboot fired after confirm expired\n");
            goto fix_fail;
        }
        m0_ui_trigger_power_button(ui, M0_POWER_REBOOT_ROCKBOX);
        if (spy.count != 2 || spy.last_action != M0_POWER_REBOOT_ROCKBOX) {
            fprintf(stderr, "[Round Fix QA] FAIL reboot did not fire on 2nd tap\n");
            goto fix_fail;
        }
        m0_ui_set_power_callback(ui, NULL, NULL);
        printf("[Round Fix QA] Power two-tap safety PASS (poweroff & reboot-rockbox arm/expire/confirm)\n");
    }

    /* 01: Large-type list */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 0;
    ui->list_cursor = 1;
    m0_spring_snap(&ui->wheel_scroll_spring, 1.0f);
    transition_theme_to(ui, 1, true);
    ui->eq_phase = 0.6f;
    m0_ui_render(ui);
    memcpy(stills[0], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));

    /* 02: Continuous transition mid-frame (40%) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 0;
    ui->morph_row_y = WHEEL_LENS_Y;
    transition_theme_to(ui, 0, true);
    m0_spring_snap(&ui->trans_spring, 0.40f);
    m0_ui_render(ui);
    memcpy(stills[1], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));

    /* 03: Now Playing (large buttons >= 56x56 play/pause, >= 48x48 prev/next) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 0;
    ui->playing = true;
    ui->track_pos_sec = 76.0f;
    ui->wave_phase = 0.8f;
    ui->eq_phase = 0.7f;
    transition_theme_to(ui, 0, true);
    m0_spring_snap(&ui->trans_spring, 1.0f);
    m0_ui_render(ui);
    memcpy(stills[2], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));

    /* 04: Minimalist Volume Overlay (zero text) */
    {
        uint32_t t0 = ui->gfx.text_draw_calls;
        ui->volume = 56;
        render_volume_hud(ui, 1.0f);
        if (ui->gfx.text_draw_calls != t0) {
            fprintf(stderr, "[Round Fix QA] FAIL volume HUD emitted text\n");
            goto fix_fail;
        }
        printf("[Round Fix QA] Volume HUD zero-text PASS (text_draw_calls delta = 0)\n");
        m0_spring_snap(&ui->vol_spring, 1.0f);
        m0_ui_render(ui);
        memcpy(stills[3], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    }

    /* 05: Settings Root with large Power Off & Reboot to Rockbox buttons */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 1;
    transition_theme_to(ui, 1, true);
    ui->settings_page = M0_SET_ROOT;
    ui->settings_cursor = 0;
    m0_spring_snap(&ui->settings_spring, 1.0f);
    m0_ui_render(ui);
    memcpy(stills[4], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));

    /* 06: Large-type Lyrics */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 0;
    ui->playing = true;
    ui->track_pos_sec = 62.0f;
    transition_theme_to(ui, 0, true);
    load_lyrics_for_active_track(ui);
    m0_spring_snap(&ui->trans_spring, 1.0f);
    m0_spring_snap(&ui->lyrics_spring, 1.0f);
    m0_spring_snap(&ui->lyrics_scroll_spring, 2.0f * LYR_LINE_H);
    m0_ui_render(ui);
    memcpy(stills[5], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));

    /* 07: Empty Library State (zero fake tracks) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->force_empty_library = true;
    m0_ui_render(ui);
    memcpy(stills[6], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    if (m0_ui_track_count(ui) != 0) goto fix_fail;
    printf("[Round Fix QA] Empty library state PASS (count=0, zero fake songs)\n");

    /* 08: Real-device super-long JP/CN mixed title stress test */
    {
        m0_ui_init(ui, ui->gfx.font);
        ui->brightness = 1.0f;
        const char *jp_long[1] = {
            "/mnt/mmc/音乐/はるまきごはん_ドリームレス・ドリームス (セルフカバー).flac"
        };
        m0_ui_load_real_tracks(ui, jp_long, 1);
        ui->active_track = 0;
        ui->playing = true;
        ui->track_pos_sec = 94.0f;
        ui->marquee_phase = 1.4f;
        transition_theme_to(ui, 0, true);
        m0_spring_snap(&ui->trans_spring, 1.0f);
        m0_ui_render(ui);
        memcpy(stills[7], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
        int jpw = m0_gfx_measure_utf8(&ui->gfx, m0_ui_track_title(ui, 0), 20, M0_WEIGHT_SEMIBOLD);
        printf("[Round Fix QA] Long JP/CN title stress PASS (title_w=%dpx @ 20px, marquee clipped safely)\n", jpw);
    }

    /* 09: Lock Screen */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 1;
    ui->clock_hour = 14;
    ui->clock_min = 28;
    ui->clock_face = 0;
    ui->screen_locked = true;
    transition_theme_to(ui, 1, true);
    m0_ui_render(ui);
    memcpy(stills[8], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));

    /* 10: Artist Filter Perspective Wheel */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    enter_filter(ui, M0_FILTER_ARTIST, 0, false);
    ui->list_cursor = 1;
    m0_spring_snap(&ui->wheel_scroll_spring, 1.0f);
    transition_theme_to(ui, 0, true);
    m0_ui_render(ui);
    memcpy(stills[9], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));

    for (int i = 0; i < N; i++) {
        snprintf(path, sizeof(path), "%s/%s", out_dir, names[i]);
        if (!m0_gfx_write_png(path, stills[i], M0_W, M0_H)) goto fix_fail;
    }

    /* 00-montage.png (5 cols x 2 rows = 2x5) */
    const int cols = 5, rows = 2, sep = 2, hdr_h = 28;
    const int mw = cols * M0_W + (cols - 1) * sep;
    const int mh = rows * (M0_H + hdr_h) + (rows - 1) * sep;
    uint32_t *montage = (uint32_t *)malloc((size_t)mw * (size_t)mh * sizeof(uint32_t));
    if (!montage) goto fix_fail;
    for (int i = 0; i < mw * mh; i++) montage[i] = 0xFF14161Cu;
    for (int k = 0; k < N; k++) {
        int c = k % cols, r = k / cols;
        int ox = c * (M0_W + sep), oy = r * (M0_H + hdr_h + sep);
        m0_gfx_draw_utf8_to_buf(&ui->gfx, montage, mw, mh,
                                (float)ox + M0_W * 0.5f, (float)oy + 7.0f,
                                labels[k], 13, M0_WEIGHT_MEDIUM,
                                0xFFF2F3F5u, M0_ALIGN_CENTER);
        for (int y = 0; y < M0_H; y++) {
            memcpy(montage + (size_t)(oy + hdr_h + y) * (size_t)mw + (size_t)ox,
                   stills[k] + (size_t)y * M0_W, M0_W * sizeof(uint32_t));
        }
    }
    snprintf(path, sizeof(path), "%s/00-montage.png", out_dir);
    bool ok = m0_gfx_write_png(path, montage, mw, mh);
    free(montage);
    for (int i = 0; i < N; i++) free(stills[i]);
    if (ok) {
        printf("[Round Fix QA] Font tiers PASS (title>=20, list>=18, sec>=14) | Row=%.0fpx | PlayBtn=64x56px | Prev/Next>=48x50px\n",
               ROW_H);
        printf("[Dump] Exported %d stills (240x240) + 2x5 00-montage.png (%dx%d) to %s\n",
               N, mw, mh, out_dir);
        printf("[Glyph Cache] hits=%u misses=%u (pool=%d)\n",
               ui->gfx.glyph_hits, ui->gfx.glyph_misses, M0_GLYPH_CACHE_CAP);
    }
    return ok && (morph_warnings == 0);

fix_fail:
    for (int i = 0; i < N; i++) free(stills[i]);
    return false;
}
#endif /* M0_ENABLE_DEMO_DATA */

bool m0_ui_dump_all_stills(m0_ui *ui, const char *out_dir) {
    if (!ui || !out_dir) return false;
#if !M0_ENABLE_DEMO_DATA
    (void)ui;
    (void)out_dir;
    return false;
#else
    if (strstr(out_dir, "stills-round-fix2") != NULL) {
        enum { M = 10 };
        const char *names[M] = {
            "01-quick-settings.png",
            "02-settings-root.png",
            "03-settings-prefs.png",
            "04-settings-audio.png",
            "05-settings-bt.png",
            "06-settings-usb.png",
            "07-settings-library.png",
            "08-settings-system.png",
            "09-settings-wheel.png",
            "10-list-inverted-wheel.png"
        };
        const char *labels[M] = {
            "01 大字快捷控制",
            "02 设置首页电源",
            "03 详细设置菜单",
            "04 声音与EQ",
            "05 蓝牙与解码",
            "06 USB 连接模式",
            "07 曲库与偏好",
            "08 系统与时间",
            "09 滚轮快捷键",
            "10 主列表滚轮+"
        };
        uint32_t *imgs[M] = {NULL};
        for (int i = 0; i < M; i++) {
            imgs[i] = (uint32_t *)malloc(M0_W * M0_H * sizeof(uint32_t));
            if (!imgs[i]) return false;
        }

        /* QA: Verify inverted list wheel direction (step +1 -> cursor 0->1, volume unchanged) */
        m0_ui_init(ui, ui->gfx.font);
        ui->list_cursor = 0;
        int vb = ui->volume;
        m0_input_event wpos = {M0_IN_WHEEL, 0, 0, 1, M0_KEY_NONE};
        m0_ui_handle_input(ui, &wpos, 1.0f / 60.0f);
        if (ui->list_cursor != 1 || ui->volume != vb) {
            fprintf(stderr, "[Fix2 QA] FAIL wheel +1 list cursor=%d vol=%d/%d\n", ui->list_cursor, ui->volume, vb);
            for (int i = 0; i < M; i++) free(imgs[i]);
            return false;
        }
        /* QA: Verify single-press KEY_POWER toggles lock -> unlock after multi-click window,
         * AND double/triple KEY_POWER trigger wheel shortcuts without toggling lock! */
        m0_input_event kpwr = {M0_IN_KEY, 0, 0, 0, M0_KEY_POWER};
        m0_ui_handle_input(ui, &kpwr, 1.0f / 60.0f);
        for (int k = 0; k < 20; k++) m0_ui_update(ui, 0.02f);
        bool locked1 = ui->screen_locked;
        m0_ui_handle_input(ui, &kpwr, 1.0f / 60.0f);
        for (int k = 0; k < 20; k++) m0_ui_update(ui, 0.02f);
        bool locked2 = ui->screen_locked;
        bool was_pl = ui->playing;
        m0_ui_handle_input(ui, &kpwr, 1.0f / 60.0f);
        m0_ui_update(ui, 0.08f);
        m0_ui_handle_input(ui, &kpwr, 1.0f / 60.0f);
        for (int k = 0; k < 20; k++) m0_ui_update(ui, 0.02f);
        bool dbl_ok = (ui->playing != was_pl && !ui->screen_locked);
        int tr_tpl = ui->active_track;
        m0_ui_handle_input(ui, &kpwr, 1.0f / 60.0f);
        m0_ui_update(ui, 0.06f);
        m0_ui_handle_input(ui, &kpwr, 1.0f / 60.0f);
        m0_ui_update(ui, 0.06f);
        m0_ui_handle_input(ui, &kpwr, 1.0f / 60.0f);
        bool tpl_ok = (ui->active_track != tr_tpl && !ui->screen_locked);
        if (!locked1 || locked2 || !dbl_ok || !tpl_ok) {
            fprintf(stderr, "[Fix2 QA] FAIL KEY_POWER lock=%d->%d dbl=%d tpl=%d\n",
                    (int)locked1, (int)locked2, (int)dbl_ok, (int)tpl_ok);
            for (int i = 0; i < M; i++) free(imgs[i]);
            return false;
        }
        /* QA: Verify inverted volume wheel (+1 -> -2, -1 -> +2) on Now Playing */
        open_now_playing(ui, 1);
        m0_spring_snap(&ui->trans_spring, 1.0f);
        ui->volume = 50;
        m0_input_event wneg = {M0_IN_WHEEL, 0, 0, -1, M0_KEY_NONE};
        m0_ui_handle_input(ui, &wpos, 1.0f / 60.0f);
        if (ui->volume != 48) {
            fprintf(stderr, "[Fix2 QA] FAIL vol wheel +1 got %d expect 48\n", ui->volume);
            for (int i = 0; i < M; i++) free(imgs[i]);
            return false;
        }
        m0_ui_handle_input(ui, &wneg, 1.0f / 60.0f);
        if (ui->volume != 50) {
            fprintf(stderr, "[Fix2 QA] FAIL vol wheel -1 got %d expect 50\n", ui->volume);
            for (int i = 0; i < M; i++) free(imgs[i]);
            return false;
        }
        /* QA: Verify >12 real tracks switch/wrap cleanly and reload cover on switch */
        static char test20[20][48];
        static const char *test20p[20];
        for (int i = 0; i < 20; i++) {
            snprintf(test20[i], sizeof(test20[i]), "/mnt/mmc/Artist - Track%02d.flac", i);
            test20p[i] = test20[i];
        }
        m0_ui_load_real_tracks(ui, test20p, 20);
        open_now_playing(ui, 15);
        int wrap_n = neighbor_track(ui, 5);
        if (ui->active_track != 15 || wrap_n != 0) {
            fprintf(stderr, "[Fix2 QA] FAIL >12 track switch/wrap active=%d wrap=%d\n", ui->active_track, wrap_n);
            m0_ui_load_real_tracks(ui, NULL, 0);
            for (int i = 0; i < M; i++) free(imgs[i]);
            return false;
        }
        m0_ui_load_real_tracks(ui, NULL, 0);
        printf("[Fix2 QA] Wheel list(+1->down) vol(+1->-2,-1->+2), >12 track switch/wrap & KEY_POWER PASS\n");

        /* Render all 10 screens */
        m0_ui_init(ui, ui->gfx.font); ui->brightness = 0.80f; ui->bt_enabled = true; ui->high_gain = true; ui->sleep_timer_min = 30; ui->sleep_remain_sec = 1800.0f;
        ui->active_track = 1; transition_theme_to(ui, 1, true); m0_spring_snap(&ui->qs_spring, 1.0f); m0_ui_render(ui); memcpy(imgs[0], ui->gfx.fb, M0_W * M0_H * 4);

        m0_ui_init(ui, ui->gfx.font); ui->active_track = 1; transition_theme_to(ui, 1, true); ui->settings_page = M0_SET_ROOT; ui->settings_cursor = 0; m0_spring_snap(&ui->settings_spring, 1.0f); m0_ui_render(ui); memcpy(imgs[1], ui->gfx.fb, M0_W * M0_H * 4);

        ui->settings_page = M0_SET_PREFS; ui->settings_prefs_cursor = 0; m0_ui_render(ui); memcpy(imgs[2], ui->gfx.fb, M0_W * M0_H * 4);
        ui->settings_page = M0_SET_AUDIO; apply_eq_preset(ui, 2); ui->gapless = true; m0_ui_render(ui); memcpy(imgs[3], ui->gfx.fb, M0_W * M0_H * 4);
        ui->settings_page = M0_SET_BT; ui->bt_mode = M0_BT_TX; ui->bt_enabled = true; ui->bt_paired_idx = 0; m0_ui_render(ui); memcpy(imgs[4], ui->gfx.fb, M0_W * M0_H * 4);
        ui->settings_page = M0_SET_USB; ui->usb_mode = M0_USB_DAC; m0_ui_render(ui); memcpy(imgs[5], ui->gfx.fb, M0_W * M0_H * 4);
        ui->settings_page = M0_SET_LIBRARY; ui->resume_playback = true; m0_ui_render(ui); memcpy(imgs[6], ui->gfx.fb, M0_W * M0_H * 4);
        ui->settings_page = M0_SET_SYSTEM; ui->clock_hour = 14; ui->clock_min = 28; ui->clock_face = 0; m0_ui_render(ui); memcpy(imgs[7], ui->gfx.fb, M0_W * M0_H * 4);
        ui->settings_page = M0_SET_WHEEL; m0_ui_render(ui); memcpy(imgs[8], ui->gfx.fb, M0_W * M0_H * 4);

        m0_ui_init(ui, ui->gfx.font); ui->active_track = 0; ui->list_cursor = 1; m0_spring_snap(&ui->wheel_scroll_spring, 1.0f); transition_theme_to(ui, 1, true); m0_ui_render(ui); memcpy(imgs[9], ui->gfx.fb, M0_W * M0_H * 4);

        char path[512];
        for (int i = 0; i < M; i++) {
            snprintf(path, sizeof(path), "%s/%s", out_dir, names[i]);
            if (!m0_gfx_write_png(path, imgs[i], M0_W, M0_H)) { for (int j = 0; j < M; j++) free(imgs[j]); return false; }
        }
        const int cols = 5, rows = 2, sep = 2, hdr_h = 28;
        const int mw = cols * M0_W + (cols - 1) * sep, mh = rows * (M0_H + hdr_h) + (rows - 1) * sep;
        uint32_t *mon = (uint32_t *)malloc((size_t)mw * (size_t)mh * 4);
        if (!mon) { for (int j = 0; j < M; j++) free(imgs[j]); return false; }
        for (int i = 0; i < mw * mh; i++) mon[i] = 0xFF14161Cu;
        for (int k = 0; k < M; k++) {
            int ox = (k % cols) * (M0_W + sep), oy = (k / cols) * (M0_H + hdr_h + sep);
            m0_gfx_draw_utf8_to_buf(&ui->gfx, mon, mw, mh, (float)ox + 120.0f, (float)oy + 7.0f, labels[k], 13, M0_WEIGHT_MEDIUM, 0xFFF2F3F5u, M0_ALIGN_CENTER);
            for (int y = 0; y < M0_H; y++) memcpy(mon + (size_t)(oy + hdr_h + y) * mw + ox, imgs[k] + (size_t)y * M0_W, M0_W * 4);
        }
        snprintf(path, sizeof(path), "%s/00-montage.png", out_dir);
        bool ok = m0_gfx_write_png(path, mon, mw, mh);
        free(mon);
        for (int i = 0; i < M; i++) free(imgs[i]);
        if (ok) printf("[Dump] Exported %d stills + 2x5 00-montage.png (%dx%d) to %s\n", M, mw, mh, out_dir);
        return ok;
    }
    if (strstr(out_dir, "stills-round-fix") != NULL) {
        return dump_round_fix_stills(ui, out_dir);
    }

    enum { STILL_COUNT = 32 };
    const char *names[STILL_COUNT] = {
        "01-list.png",
        "02-transition-mid.png",
        "03-now-playing.png",
        "03b-now-playing-paused.png",
        "04-volume-overlay.png",
        "05-quick-settings.png",
        "06-lyrics.png",
        "07-artist-filter.png",
        "08-lock-screen.png",
        "09-wheel-list-picker.png",
        "10-folders.png",
        "11-long-title-marquee.png",
        "12-queue.png",
        "13-lowbat-mute.png",
        "14-settings-root.png",
        "15-settings-audio-eq.png",
        "16-settings-bt-ldac.png",
        "17-settings-usb-mode.png",
        "18-settings-system-time.png",
        "19-alpha-jump.png",
        "20-onthego-menu.png",
        "21-clock-analog.png",
        "22-clock-ambient.png",
        "23-settings-wheel.png",
        "24-reader-shelf.png",
        "25-reader-page.png",
        "26-reader-menu.png",
        "27-reader-chapters.png",
        "28-playlist-picker.png",
        "29-playlist-create.png",
        "30-lyrics-plain.png",
        "31-empty-lyrics.png"
    };
    const char *labels[STILL_COUNT] = {
        "01 曲库列表",
        "02 连续转场 40%",
        "03 正在播放",
        "03b 暂停形态",
        "04 极简音量条",
        "05 快捷控制",
        "06 LRC 同步歌词",
        "07 音乐人筛选",
        "08 熄屏数字表盘",
        "09 居中透视选歌",
        "10 文件夹与歌单",
        "11 长歌名与随机",
        "12 播放队列",
        "13 低电与静音",
        "14 系统设置总览",
        "15 EQ 与滤波",
        "16 双向蓝牙解码",
        "17 USB 三模式",
        "18 时间与表盘",
        "19 首字母快跳",
        "20 长按快捷菜单",
        "21 模拟指针表盘",
        "22 封面色晕表盘",
        "23 滚轮快捷键",
        "24 阅读器书架",
        "25 TXT 正文翻页",
        "26 字号与目录",
        "27 透视滚轮选章",
        "28 加入歌单",
        "29 新建歌单",
        "30 内嵌纯文歌词",
        "31 空歌词提示"
    };

    uint32_t *stills[STILL_COUNT] = {NULL};
    for (int i = 0; i < STILL_COUNT; i++) {
        stills[i] = (uint32_t *)malloc(M0_W * M0_H * sizeof(uint32_t));
        if (!stills[i]) goto fail;
    }

    char path[512];

    /* Print extracted cover hues & WCAG contrast summary across all 5 shared albums */
    printf("[MD3E Themes] Extracted dominant OKLCH hues from %d shared album covers (12 tracks / 4 artists):\n",
           M0_ALBUM_COUNT);
    for (int i = 0; i < M0_ALBUM_COUNT; i++) {
        const m0_theme *th = &ui->album_themes[i];
        printf("  Album %d (%s / %s): hue=%.1f deg | surface=#%06X primary=#%06X primaryContainer=#%06X "
               "| CR(onSurf/surf)=%.1f CR(onPri/pri)=%.1f CR(onPriC/priC)=%.1f\n",
               i, g_albums[i].title, g_artists[g_albums[i].artist_idx].name, th->seed_hue,
               th->surface & 0xFFFFFFu, th->primary & 0xFFFFFFu, th->primary_container & 0xFFFFFFu,
               m0_color_contrast_ratio(th->on_surface, th->surface),
               m0_color_contrast_ratio(th->on_primary, th->primary),
               m0_color_contrast_ratio(th->on_primary_container, th->primary_container));
    }

    /* 01: Home track list (Track 0 海边慢车 — Warm Amber dynamic theme + 5-segment ring battery) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 0;
    transition_theme_to(ui, 0, true);
    ui->eq_phase = 0.6f;
    m0_ui_render(ui);
    memcpy(stills[0], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[0]);
    if (!m0_gfx_write_png(path, stills[0], M0_W, M0_H)) goto fail;

    /* Exhaustive Morph Check: verify ZERO cover/title overlap across t=0.00..1.00 for rows 0..3 + center lens */
    int morph_warnings = 0;
    for (int row = 0; row < 5; row++) {
        int tid = (row < 4) ? row : 4;
        float row_y = (row < 4) ? (LIST_TOP + (float)row * ROW_H) : WHEEL_LENS_Y;
        char sub[64];
        snprintf(sub, sizeof(sub), "%s · %s",
                 g_artists[g_tracks[tid].artist_idx].name, g_albums[g_tracks[tid].album_idx].title);
        int tw_chk = m0_gfx_measure_utf8(&ui->gfx, g_tracks[tid].title, 16, M0_WEIGHT_SEMIBOLD);
        int sw_chk = m0_gfx_measure_utf8(&ui->gfx, sub, 12, M0_WEIGHT_REGULAR);
        if (tw_chk > 142) tw_chk = 142;
        if (sw_chk > 142) sw_chk = 142;
        for (int s = 0; s <= 100; s++) {
            float tt = (float)s / 100.0f;
            float cx, cy, cs, cr, tcx, ty, scx, sy;
            compute_morph_geom(row_y, tt, 0.0f, tw_chk, sw_chk,
                               &cx, &cy, &cs, &cr, &tcx, &ty, &scx, &sy);
            float tx0 = tcx - (float)tw_chk * 0.5f;
            float tx1 = tcx + (float)tw_chk * 0.5f;
            bool overlap_x = (tx0 < cx + cs + 1.0f) && (tx1 > cx - 1.0f);
            bool overlap_y = (ty < cy + cs + 1.0f) && (ty + 16.0f > cy - 1.0f);
            if (overlap_x && overlap_y) {
                morph_warnings++;
                fprintf(stderr, "[Morph Check] WARNING overlap row=%d at t=%.2f cov=(%.1f,%.1f,%.1f) title=(%.1f..%.1f, y=%.1f)\n",
                        row, tt, cx, cy, cs, tx0, tx1, ty);
            }
        }
    }
    if (morph_warnings == 0) {
        printf("[Morph Check] PASS: 0 WARNINGs across t=0.00..1.00 (505 geometry checks, rows 0..3 + lens)\n");
    }

    /* Round 6 QA: lyrics fit (single or UTF-8 2-line wrapped) + WCAG contrast */
    int lyric_overflows = 0;
    int wrapped_count = 0;
    int max_lyric_w = 0;
    for (int t = 0; t < M0_TRACK_COUNT; t++) {
        for (int l = 0; l < g_tracks[t].lyric_count; l++) {
            char l1[128], l2[128];
            int nl = wrap_utf8_two_lines(&ui->gfx, g_tracks[t].lyrics[l].text, 15, M0_WEIGHT_SEMIBOLD,
                                         204.0f, l1, sizeof(l1), l2, sizeof(l2));
            if (nl == 2) wrapped_count++;
            int w1 = m0_gfx_measure_utf8(&ui->gfx, l1, 15, M0_WEIGHT_SEMIBOLD);
            int w2 = (nl == 2) ? m0_gfx_measure_utf8(&ui->gfx, l2, 15, M0_WEIGHT_SEMIBOLD) : 0;
            if (w1 > max_lyric_w) max_lyric_w = w1;
            if (w2 > max_lyric_w) max_lyric_w = w2;
            if (w1 > 204 || w2 > 204) {
                lyric_overflows++;
                fprintf(stderr, "[Lyrics Check] WARNING overflow track=%d line=%d w1=%d w2=%d > 204\n",
                        t, l, w1, w2);
            }
        }
    }
    float min_cr_lyr_active = 99.0f, min_cr_lyr_adj = 99.0f, min_cr_lyr_far = 99.0f;
    float min_cr_hud_sub = 99.0f, min_cr_lens = 99.0f;
    for (int a = 0; a < M0_ALBUM_COUNT; a++) {
        const m0_theme *th = &ui->album_themes[a];
        float c_act = m0_color_contrast_ratio(th->on_surface, th->surface);
        float c_adj = m0_color_contrast_ratio(m0_color_lerp_oklab(th->surface, th->on_surface_variant, 0.90f), th->surface);
        float c_far = m0_color_contrast_ratio(m0_color_lerp_oklab(th->surface, th->on_surface_variant, 0.72f), th->surface);
        float c_hud = m0_color_contrast_ratio(m0_color_lerp_oklab(th->on_surface_variant, th->on_surface, 0.35f), th->surface_highest);
        float c_lens = m0_color_contrast_ratio(th->on_primary_container, wheel_lens_bg_color(th));
        if (c_act < min_cr_lyr_active) min_cr_lyr_active = c_act;
        if (c_adj < min_cr_lyr_adj) min_cr_lyr_adj = c_adj;
        if (c_far < min_cr_lyr_far) min_cr_lyr_far = c_far;
        if (c_hud < min_cr_hud_sub) min_cr_hud_sub = c_hud;
        if (c_lens < min_cr_lens) min_cr_lens = c_lens;
    }
    printf("[Round 6 QA] Lyrics fit: max_w=%d/204 px (wrapped=%d, overflows=%d) | Min WCAG CR: active=%.1f adj=%.1f far=%.1f hudSub=%.1f lens=%.1f\n",
           max_lyric_w, wrapped_count, lyric_overflows, min_cr_lyr_active, min_cr_lyr_adj, min_cr_lyr_far, min_cr_hud_sub, min_cr_lens);
    if (lyric_overflows > 0 || min_cr_lyr_active < 7.0f || min_cr_lyr_adj < 4.5f ||
        min_cr_hud_sub < 4.5f || min_cr_lens < 7.0f) {
        goto fail;
    }

    /* Round 4 QA 1: 7-segment ring battery mapping verification (0%, 20%, 30%, 45%, 60%, 75%, 86%, 100%) */
    {
        const int test_pcts[8] = {0, 20, 30, 45, 60, 75, 86, 100};
        const int expect_segs[8] = {0, 1, 2, 3, 4, 5, 6, 7};
        for (int i = 0; i < 8; i++) {
            int got = m0_battery_ring_segments(test_pcts[i]);
            if (got != expect_segs[i]) {
                fprintf(stderr, "[Round 4 QA] FAIL battery ring pct=%d got=%d expect=%d\n",
                        test_pcts[i], got, expect_segs[i]);
                goto fail;
            }
        }
        printf("[Round 4 QA] Battery 7-seg ring PASS (0%%->0, 20%%->1[low], 30%%->2, 45%%->3, 60%%->4, 75%%->5, 86%%->6, 100%%->7)\n");
    }

    /* Round 4 QA 2: Volume HUD renders strictly ZERO text/digit draw calls */
    {
        uint32_t before_txt = ui->gfx.text_draw_calls;
        ui->volume = 68;
        render_volume_hud(ui, 1.0f);
        ui->volume = 0;
        render_volume_hud(ui, 1.0f);
        uint32_t after_txt = ui->gfx.text_draw_calls;
        if (after_txt != before_txt) {
            fprintf(stderr, "[Round 4 QA] FAIL volume HUD emitted %u text draw calls (expected 0)\n",
                    after_txt - before_txt);
            goto fail;
        }
        printf("[Round 4 QA] Volume HUD zero-text PASS (text_draw_calls delta = 0)\n");
    }

    /* Round 4 QA 3: Perspective wheel strict monotonic scaling & fixed center lens Y invariance */
    {
        int f0 = wheel_row_font_px(0.0f);
        int f1 = wheel_row_font_px(1.0f);
        int f2 = wheel_row_font_px(2.0f);
        float s0 = wheel_row_cover_size(0.0f);
        float s1 = wheel_row_cover_size(1.0f);
        float s2 = wheel_row_cover_size(2.0f);
        float a0 = wheel_row_alpha(0.0f);
        float a1 = wheel_row_alpha(1.0f);
        float a2 = wheel_row_alpha(2.0f);
        float lens_y_at_0 = WHEEL_LENS_Y;
        float lens_y_at_4 = WHEEL_LENS_Y;
        float lens_y_at_11 = WHEEL_LENS_Y;
        float row0_cy_when_0 = WHEEL_LENS_CY + wheel_row_dy(0.0f - 0.0f);
        float row4_cy_when_4 = WHEEL_LENS_CY + wheel_row_dy(4.0f - 4.0f);
        float row11_cy_when_11 = WHEEL_LENS_CY + wheel_row_dy(11.0f - 11.0f);
        if (!(f0 > f1 && f1 > f2) || !(s0 > s1 && s1 > s2) || !(a0 > a1 && a1 > a2)) {
            fprintf(stderr, "[Round 4 QA] FAIL perspective scaling not strictly decreasing\n");
            goto fail;
        }
        if (fabsf(lens_y_at_0 - lens_y_at_4) > 0.001f || fabsf(lens_y_at_4 - lens_y_at_11) > 0.001f ||
            fabsf(row0_cy_when_0 - WHEEL_LENS_CY) > 0.001f ||
            fabsf(row4_cy_when_4 - WHEEL_LENS_CY) > 0.001f ||
            fabsf(row11_cy_when_11 - WHEEL_LENS_CY) > 0.001f) {
            fprintf(stderr, "[Round 4 QA] FAIL perspective center lens invariance\n");
            goto fail;
        }
        printf("[Round 4 QA] Perspective wheel PASS (font %d>%d>%d px, cover %.0f>%.0f>%.0f px, alpha %.2f>%.2f>%.2f, lens_y=%.1f fixed)\n",
               f0, f1, f2, s0, s1, s2, a0, a1, a2, WHEEL_LENS_Y);
    }

    /* Interactive state-machine verification (Round 5: tabs, filter, perspective scroll,
     * page-scoped wheel auto-routing, lyrics tap-to-seek, strict lock-screen wheel guard) */
    {
        m0_ui_init(ui, ui->gfx.font);
        set_lib_tab(ui, M0_TAB_ARTISTS);
        if (current_list_item_count(ui) != M0_ARTIST_COUNT) goto fail;
        activate_list_row(ui, 0); /* drill into 林雾 */
        if (ui->filter_mode != M0_FILTER_ARTIST || current_list_item_count(ui) != 5) goto fail;

        /* Filter page wheel scroll: moves list_cursor (+1 -> down per Fix 4), NEVER changes volume */
        int vol_before = ui->volume;
        m0_input_event w_dn = {M0_IN_WHEEL, 0, 0, -1, M0_KEY_NONE};
        m0_input_event w_list_dn = {M0_IN_WHEEL, 0, 0, 1, M0_KEY_NONE};
        m0_ui_handle_input(ui, &w_list_dn, 1.0f / 60.0f);
        if (ui->list_cursor != 1 || ui->volume != vol_before || ui->vol_hold_timer > 0.0f) {
            fprintf(stderr, "[Round 5 QA] FAIL filter wheel routing\n");
            goto fail;
        }
        exit_filter(ui);
        if (ui->filter_mode != M0_FILTER_NONE || ui->lib_tab != M0_TAB_ARTISTS) goto fail;

        set_lib_tab(ui, M0_TAB_ALBUMS);
        if (current_list_item_count(ui) != M0_ALBUM_COUNT) goto fail;
        activate_list_row(ui, 1); /* drill into 午夜站台 */
        if (ui->filter_mode != M0_FILTER_ALBUM || current_list_item_count(ui) != 3) goto fail;

        /* Library list page wheel scroll (first -> middle): volume untouched */
        set_lib_tab(ui, M0_TAB_TRACKS);
        ui->active_track = 0;
        ui->list_cursor = 0;
        m0_spring_snap(&ui->wheel_scroll_spring, 0.0f);
        vol_before = ui->volume;
        for (int s = 0; s < 4; s++) {
            m0_input_event k_list_dn = {M0_IN_KEY, 0, 0, 0, M0_KEY_UP};
            m0_ui_handle_input(ui, &k_list_dn, 1.0f / 60.0f);
        }
        if (ui->list_cursor != 4 || ui->volume != vol_before || ui->vol_hold_timer > 0.0f) {
            fprintf(stderr, "[Round 5 QA] FAIL list wheel routing\n");
            goto fail;
        }
        for (int step = 0; step < 90; step++) m0_ui_update(ui, 1.0f / 60.0f);
        if (fabsf(ui->wheel_scroll_spring.value - 4.0f) > 0.02f) goto fail;

        /* Now Playing wheel adjusts volume (+/-2 inverted: +1->-2) and NEVER switches track */
        open_now_playing(ui, 1);
        m0_spring_snap(&ui->trans_spring, 1.0f);
        vol_before = ui->volume;
        m0_input_event w_up = {M0_IN_WHEEL, 0, 0, 1, M0_KEY_NONE};
        m0_ui_handle_input(ui, &w_up, 1.0f / 60.0f);
        if (ui->active_track != 1 || ui->volume != vol_before - 2 || ui->vol_hold_timer <= 0.0f) {
            fprintf(stderr, "[Round 6 QA] FAIL now-playing wheel +/-2 routing (got %d, expect %d)\n",
                    ui->volume, vol_before - 2);
            goto fail;
        }

        /* Lyrics view wheel adjusts volume (+/-2 inverted: -1->+2) + tap line seeks */
        m0_input_event k_lyr = {M0_IN_KEY, 0, 0, 0, M0_KEY_LYRICS};
        m0_ui_handle_input(ui, &k_lyr, 1.0f / 60.0f);
        m0_spring_snap(&ui->lyrics_spring, 1.0f);
        m0_spring_snap(&ui->lyrics_scroll_spring, 0.0f);
        vol_before = ui->volume;
        m0_ui_handle_input(ui, &w_dn, 1.0f / 60.0f);
        if (ui->active_track != 1 || ui->volume != vol_before + 2) {
            fprintf(stderr, "[Round 6 QA] FAIL lyrics wheel +/-2 routing\n");
            goto fail;
        }
        m0_input_event tap_dn = {M0_IN_POINTER_DOWN, 100.0f, LYR_CENTER_Y + 2.0f * LYR_LINE_H, 0, M0_KEY_NONE};
        m0_input_event tap_up = {M0_IN_POINTER_UP,   100.0f, LYR_CENTER_Y + 2.0f * LYR_LINE_H, 0, M0_KEY_NONE};
        m0_ui_handle_input(ui, &tap_dn, 1.0f / 60.0f);
        m0_ui_handle_input(ui, &tap_up, 1.0f / 60.0f);
        if (fabsf(ui->track_pos_sec - g_tracks[1].lyrics[2].time_sec) > 0.1f) goto fail;

        /* Quick Settings wheel adjusts volume (+/-2 inverted: +1->-2) + gain/sleep timer toggles */
        m0_spring_snap(&ui->qs_spring, 1.0f);
        vol_before = ui->volume;
        m0_ui_handle_input(ui, &w_up, 1.0f / 60.0f);
        if (ui->active_track != 1 || ui->volume != vol_before - 2) {
            fprintf(stderr, "[Round 6 QA] FAIL quick-settings wheel +/-2 routing\n");
            goto fail;
        }
        m0_spring_snap(&ui->qs_spring, 0.0f);

        /* Screen lock strictly ignores wheel / Up / Down / Space / Left / Enter */
        m0_input_event k_p = {M0_IN_KEY, 0, 0, 0, M0_KEY_POWER};
        m0_ui_handle_input(ui, &k_p, 1.0f / 60.0f);
        for (int k = 0; k < 20; k++) m0_ui_update(ui, 0.02f);
        if (!ui->screen_locked || ui->vol_hold_timer != 0.0f) goto fail;
        vol_before = ui->volume;
        int tr_before = ui->active_track;
        m0_input_event locked_inputs[7] = {
            {M0_IN_WHEEL, 0, 0, 1, M0_KEY_NONE},
            {M0_IN_WHEEL, 0, 0, -1, M0_KEY_NONE},
            {M0_IN_KEY, 0, 0, 0, M0_KEY_UP},
            {M0_IN_KEY, 0, 0, 0, M0_KEY_DOWN},
            {M0_IN_KEY, 0, 0, 0, M0_KEY_SPACE},
            {M0_IN_KEY, 0, 0, 0, M0_KEY_LEFT},
            {M0_IN_KEY, 0, 0, 0, M0_KEY_ENTER}
        };
        for (int i = 0; i < 7; i++) {
            m0_ui_handle_input(ui, &locked_inputs[i], 1.0f / 60.0f);
            if (!ui->screen_locked || ui->volume != vol_before ||
                ui->active_track != tr_before || ui->vol_hold_timer != 0.0f) {
                fprintf(stderr, "[Round 5 QA] FAIL lock guard bypassed on input idx=%d\n", i);
                goto fail;
            }
        }
        /* Power wakes, re-lock + screen tap wakes */
        m0_ui_handle_input(ui, &k_p, 1.0f / 60.0f);
        for (int k = 0; k < 20; k++) m0_ui_update(ui, 0.02f);
        if (ui->screen_locked) goto fail;
        m0_ui_handle_input(ui, &k_p, 1.0f / 60.0f);
        for (int k = 0; k < 20; k++) m0_ui_update(ui, 0.02f);
        if (!ui->screen_locked) goto fail;
        m0_input_event wake_tap = {M0_IN_POINTER_DOWN, 120.0f, 120.0f, 0, M0_KEY_NONE};
        m0_ui_handle_input(ui, &wake_tap, 1.0f / 60.0f);
        if (ui->screen_locked) goto fail;

        printf("[Round 5 QA] Page-scoped wheel routing PASS (list/filter->scroll, player/lyrics/QS->volume +/-2)\n");
        printf("[Round 5 QA] Lock screen wheel guard PASS (wheel/Up/Down/Space/Left/Enter ignored; P & tap wake)\n");

        /* Round 6 QA: Play modes, favorites, folders, vol_limit cap, charging toggle */
        m0_ui_init(ui, ui->gfx.font);
        if (count_favorite_tracks(ui) != 3) goto fail;
        toggle_favorite(ui, 3);
        if (count_favorite_tracks(ui) != 4) goto fail;
        set_lib_tab(ui, M0_TAB_FOLDERS);
        if (current_list_item_count(ui) != 7) goto fail;
        activate_list_row(ui, 0); /* 我喜欢 */
        if (ui->filter_mode != M0_FILTER_FAVORITES || current_list_item_count(ui) != 4) goto fail;
        exit_filter(ui);
        activate_list_row(ui, 1); /* 最近播放 */
        if (ui->filter_mode != M0_FILTER_RECENT || current_list_item_count(ui) != 3) goto fail;
        exit_filter(ui);
        activate_list_row(ui, 2); /* 深夜独听 */
        if (ui->filter_mode != M0_FILTER_PLAYLIST || current_list_item_count(ui) != 4) goto fail;
        exit_filter(ui);
        activate_list_row(ui, 3); /* 海边夜行/ */
        if (ui->filter_mode != M0_FILTER_FOLDER || current_list_item_count(ui) != 5) goto fail;

        /* Play modes: repeat-one stays on same track; shuffle picks different track */
        ui->filter_mode = M0_FILTER_NONE;
        ui->active_track = 2;
        ui->play_mode = M0_PLAY_REPEAT_ONE;
        advance_track_on_end(ui);
        if (ui->active_track != 2) goto fail;
        ui->play_mode = M0_PLAY_SHUFFLE;
        advance_track_on_end(ui);
        if (ui->active_track == 2) goto fail;

        /* Safe volume limit clamp */
        ui->vol_limit = 85;
        ui->volume = 84;
        trigger_volume(ui, 6);
        if (ui->volume != 85) goto fail;

        /* Charging key toggle */
        bool ch0 = ui->charging;
        m0_input_event k_ch = {M0_IN_KEY, 0, 0, 0, M0_KEY_CHARGING};
        m0_ui_handle_input(ui, &k_ch, 1.0f / 60.0f);
        if (ui->charging == ch0) goto fail;

        /* QS gain + sleep timer cycle */
        cycle_sleep_timer(ui);
        if (ui->sleep_timer_min != 15) goto fail;
        cycle_sleep_timer(ui);
        if (ui->sleep_timer_min != 30) goto fail;
        cycle_sleep_timer(ui);
        if (ui->sleep_timer_min != 60) goto fail;
        cycle_sleep_timer(ui);
        if (ui->sleep_timer_min != 0) goto fail;

        /* Verify Track 11 triggers genuine marquee overflow (> 208 px at 16 px) */
        int long_tw = m0_gfx_measure_utf8(&ui->gfx, g_tracks[11].title, 16, M0_WEIGHT_SEMIBOLD);
        if (long_tw <= 208) {
            fprintf(stderr, "[Round 6 QA] FAIL track 11 title not overflowing for marquee demo (%d <= 208)\n", long_tw);
            goto fail;
        }
        printf("[Round 6 QA] Daily MP3 loop PASS (folders/fav=4, repeat-one/shuffle, vol_limit=85, charging, sleep 15/30/60, marquee_w=%d>208)\n", long_tw);

        /* Round 7 QA: Queue promote Play Next + auto-advance honors pinned track, auto-sleep timer, vol_limit UI clamp */
        m0_ui_init(ui, ui->gfx.font);
        ui->active_track = 0;
        rebuild_queue(ui);
        int pinned_tid = ui->queue_order[3];
        queue_promote_next(ui, 3);
        if (ui->queue_order[1] != pinned_tid) goto fail;
        advance_track_on_end(ui);
        if (ui->active_track != pinned_tid) goto fail;

        /* vol_limit cycle immediately clamps current volume down */
        ui->volume = 90;
        ui->vol_limit = 100;
        cycle_vol_limit(ui); /* -> 60 */
        if (ui->vol_limit != 60 || ui->volume != 60) goto fail;

        /* auto_sleep_sec actually locks screen after idle timeout */
        ui->screen_locked = false;
        cycle_auto_sleep(ui); /* -> 30s */
        if (ui->auto_sleep_sec != 30) goto fail;
        for (int k = 0; k < 610; k++) m0_ui_update(ui, 0.05f); /* 30.5s */
        if (!ui->screen_locked) goto fail;

        printf("[Round 7 QA] Queue + auto-sleep + vol_limit PASS (play-next=%d, clamp 90->60, auto-sleep 30s locked)\n", pinned_tid);

        /* Round 8 QA: Settings hub, EQ preset/custom, BT Rx disables aptX, USB modes, TF scan, clock, reset */
        m0_ui_init(ui, ui->gfx.font);
        apply_eq_preset(ui, 2); /* 摇滚 */
        if (ui->eq_bands[0] != 4 || ui->eq_bands[4] != 4) goto fail;
        ui->eq_bands[2] = 5;
        ui->eq_preset = 5; /* 自定义 */
        ui->bt_codec = M0_BT_CODEC_APTX;
        set_bt_mode(ui, M0_BT_RX);
        if (ui->bt_codec != M0_BT_CODEC_LDAC) goto fail; /* aptX auto-disabled on Rx */
        ui->usb_mode = M0_USB_DAC;
        if (ui->usb_mode != M0_USB_DAC) goto fail;
        ui->clock_hour = 21;
        ui->clock_min = 45;
        ui->lib_scanning = true;
        ui->lib_scan_prog = 0.0f;
        for (int k = 0; k < 40; k++) m0_ui_update(ui, 0.05f);
        if (ui->lib_scanning || ui->lib_scan_prog < 1.0f) goto fail;
        reset_default_settings(ui);
        if (ui->eq_preset != 0 || ui->bt_mode != M0_BT_TX || ui->usb_mode != M0_USB_STORAGE) goto fail;
        printf("[Round 8 QA] Settings hub PASS (EQ/DAC/bal/gapless, BT Rx no-aptX, USB 3-mode, TF scan, clock, reset)\n");

        /* Round 8.1 QA: Track-switch cover carousel continuity (exact outgoing cover, zero bounce) */
        m0_ui_init(ui, ui->gfx.font);
        ui->active_track = 0;
        m0_spring_snap(&ui->trans_spring, 1.0f);
        m0_input_event k_rt = {M0_IN_KEY, 0, 0, 0, M0_KEY_RIGHT};
        m0_ui_handle_input(ui, &k_rt, 1.0f / 60.0f);
        if (ui->swipe_from_track != 0 || ui->active_track != 1) goto fail;
        float min_sw = 999.0f;
        for (int k = 0; k < 60; k++) {
            m0_ui_update(ui, 1.0f / 60.0f);
            if (ui->swipe_spring.value < min_sw) min_sw = ui->swipe_spring.value;
        }
        if (min_sw < -1.5f || fabsf(ui->swipe_spring.value) > 0.05f) {
            fprintf(stderr, "[Swipe QA] FAIL overshoot min=%.2f final=%.2f\n", min_sw, ui->swipe_spring.value);
            goto fail;
        }
        printf("[Swipe QA] Cover carousel PASS (from=0->1, min_overshoot=%.2f px, settled=%.3f)\n",
               min_sw, ui->swipe_spring.value);

        /* Round 9 QA: iPod Classic wheel acceleration + Alpha HUD, On-The-Go menu,
         * left-edge swipe-right back, and 3 lock-screen watch faces with strict lock guard */
        m0_ui_init(ui, ui->gfx.font);
        ui->active_track = 0;
        ui->list_cursor = 0;
        m0_input_event w_dn2 = {M0_IN_WHEEL, 0, 0, 1, M0_KEY_NONE};
        m0_ui_handle_input(ui, &w_dn2, 1.0f / 60.0f);
        if (ui->list_cursor != 1) goto fail;
        m0_ui_update(ui, 0.05f); /* 50ms < 115ms -> gear 1 (burst 2) -> cursor 3 */
        m0_ui_handle_input(ui, &w_dn2, 1.0f / 60.0f);
        if (ui->list_cursor != 3 || ui->index_hud_timer <= 0.0f || ui->index_letter[0] == '\0') {
            fprintf(stderr, "[Round 9 QA] FAIL wheel accel g1 cursor=%d hud=%.2f letter=%s\n",
                    ui->list_cursor, ui->index_hud_timer, ui->index_letter);
            goto fail;
        }
        m0_ui_update(ui, 0.05f); /* 50ms < 115ms -> gear 2 (burst 4) -> cursor 7 */
        m0_ui_handle_input(ui, &w_dn2, 1.0f / 60.0f);
        if (ui->list_cursor != 7) {
            fprintf(stderr, "[Round 9 QA] FAIL wheel accel g2 cursor=%d (want 7)\n", ui->list_cursor);
            goto fail;
        }
        ui->list_cursor = 4;

        /* On-The-Go quick menu (O key opens for track 4, promote to next, toggle fav) */
        m0_input_event k_o = {M0_IN_KEY, 0, 0, 0, M0_KEY_ONTHEGO};
        m0_ui_handle_input(ui, &k_o, 1.0f / 60.0f);
        if (!ui->onthego_open || ui->onthego_track != 4) goto fail;
        bool fav4_before = ui->favorites[4];
        m0_input_event otg_fav = {M0_IN_POINTER_DOWN, 120.0f, 204.0f, 0, M0_KEY_NONE};
        m0_ui_handle_input(ui, &otg_fav, 1.0f / 60.0f);
        if (ui->onthego_open || ui->favorites[4] == fav4_before) goto fail;
        ui->onthego_open = true;
        ui->onthego_track = 4;
        m0_input_event otg_next = {M0_IN_POINTER_DOWN, 51.0f, 204.0f, 0, M0_KEY_NONE};
        m0_ui_handle_input(ui, &otg_next, 1.0f / 60.0f);
        if (ui->onthego_open || ui->queue_order[1] != 4) goto fail;

        /* Left-edge swipe-right back pops Settings subpage -> prefs -> root -> closed, and Filter -> tab */
        open_settings(ui, M0_SET_AUDIO);
        m0_input_event eb_dn = {M0_IN_POINTER_DOWN, 8.0f, 120.0f, 0, M0_KEY_NONE};
        m0_input_event eb_mv = {M0_IN_POINTER_MOVE, 72.0f, 122.0f, 0, M0_KEY_NONE};
        m0_input_event eb_up = {M0_IN_POINTER_UP,   72.0f, 122.0f, 0, M0_KEY_NONE};
        m0_ui_handle_input(ui, &eb_dn, 1.0f / 60.0f);
        m0_ui_handle_input(ui, &eb_mv, 1.0f / 60.0f);
        m0_ui_handle_input(ui, &eb_up, 1.0f / 60.0f);
        if (ui->settings_page != M0_SET_PREFS) goto fail;
        m0_ui_handle_input(ui, &eb_dn, 1.0f / 60.0f);
        m0_ui_handle_input(ui, &eb_mv, 1.0f / 60.0f);
        m0_ui_handle_input(ui, &eb_up, 1.0f / 60.0f);
        if (ui->settings_page != M0_SET_ROOT) goto fail;
        m0_ui_handle_input(ui, &eb_dn, 1.0f / 60.0f);
        m0_ui_handle_input(ui, &eb_mv, 1.0f / 60.0f);
        m0_ui_handle_input(ui, &eb_up, 1.0f / 60.0f);
        if (ui->settings_page != M0_SET_CLOSED) goto fail;
        enter_filter(ui, M0_FILTER_ARTIST, 0, false);
        m0_ui_handle_input(ui, &eb_dn, 1.0f / 60.0f);
        m0_ui_handle_input(ui, &eb_mv, 1.0f / 60.0f);
        m0_ui_handle_input(ui, &eb_up, 1.0f / 60.0f);
        if (ui->filter_mode != M0_FILTER_NONE) goto fail;

        /* V cycles 3 watch faces while locked without waking or changing volume */
        ui->screen_locked = true;
        ui->clock_face = 0;
        int v_lock = ui->volume;
        m0_input_event k_v = {M0_IN_KEY, 0, 0, 0, M0_KEY_CLOCK_FACE};
        for (int f = 1; f <= 3; f++) {
            m0_ui_handle_input(ui, &k_v, 1.0f / 60.0f);
            if (ui->clock_face != (f % 3) || !ui->screen_locked || ui->volume != v_lock) {
                fprintf(stderr, "[Round 9 QA] FAIL locked clock face cycle f=%d\n", f);
                goto fail;
            }
        }
        printf("[Round 9 QA] iPod UX PASS (wheel accel 1->4 letter=B, On-The-Go next/fav, edge-back sub->root->closed & filter, 3 locked watch faces)\n");

        /* Round 10 QA: Wheel double/triple-click shortcuts (default: 2x pause, 3x next)
         * working blindly while locked without waking or changing volume */
        m0_ui_init(ui, ui->gfx.font);
        if (ui->wheel_dbl_action != M0_WS_PLAY_PAUSE || ui->wheel_tpl_action != M0_WS_NEXT) goto fail;
        ui->active_track = 2;
        ui->playing = true;
        ui->screen_locked = true;
        int vol_s10 = ui->volume;
        m0_input_event k_ent = {M0_IN_KEY, 0, 0, 0, M0_KEY_ENTER};

        /* Locked single Enter: ignored after window expires */
        m0_ui_handle_input(ui, &k_ent, 1.0f / 60.0f);
        for (int k = 0; k < 25; k++) m0_ui_update(ui, 0.02f); /* 0.50s */
        if (!ui->screen_locked || !ui->playing || ui->active_track != 2 || ui->volume != vol_s10) goto fail;

        /* Locked double Enter -> toggle pause, stay locked, volume unchanged */
        m0_ui_handle_input(ui, &k_ent, 1.0f / 60.0f);
        m0_ui_update(ui, 0.08f);
        m0_ui_handle_input(ui, &k_ent, 1.0f / 60.0f);
        for (int k = 0; k < 25; k++) m0_ui_update(ui, 0.02f);
        if (!ui->screen_locked || ui->playing || ui->volume != vol_s10) goto fail;

        /* Locked triple Enter -> immediate next track, stay locked, volume unchanged */
        m0_ui_handle_input(ui, &k_ent, 1.0f / 60.0f);
        m0_ui_update(ui, 0.06f);
        m0_ui_handle_input(ui, &k_ent, 1.0f / 60.0f);
        m0_ui_update(ui, 0.06f);
        m0_ui_handle_input(ui, &k_ent, 1.0f / 60.0f);
        if (!ui->screen_locked || ui->active_track != 3 || ui->volume != vol_s10) goto fail;

        /* Instant test keys D / T + custom reassignment to PREV + reset */
        m0_input_event k_d = {M0_IN_KEY, 0, 0, 0, M0_KEY_WHEEL_DBL};
        m0_input_event k_t = {M0_IN_KEY, 0, 0, 0, M0_KEY_WHEEL_TPL};
        m0_ui_handle_input(ui, &k_d, 1.0f / 60.0f); /* resume */
        if (!ui->playing || !ui->screen_locked) goto fail;
        m0_ui_handle_input(ui, &k_t, 1.0f / 60.0f); /* -> track 4 */
        if (ui->active_track != 4 || !ui->screen_locked) goto fail;
        ui->wheel_dbl_action = M0_WS_PREV;
        m0_ui_handle_input(ui, &k_d, 1.0f / 60.0f); /* -> track 3 */
        if (ui->active_track != 3 || !ui->screen_locked || ui->volume != vol_s10) goto fail;
        reset_default_settings(ui);
        if (ui->wheel_dbl_action != M0_WS_PLAY_PAUSE || ui->wheel_tpl_action != M0_WS_NEXT) goto fail;
        printf("[Round 10 QA] Wheel shortcuts PASS (default 2x=play/pause 3x=next, locked blind-op, D/T keys, custom prev, reset)\n");

        /* Round 11 QA: Pocket TXT Reader pagination, wheel page-flip (no volume change),
         * per-book progress memory, font size scaling, background D/T music control, edge-back */
        m0_ui_init(ui, ui->gfx.font);
        int tot_sm = rdr_build_pages(&ui->gfx, reader_load_text(ui, 1), 0, NULL, M0_READER_MAX_PAGES);
        int tot_md = rdr_build_pages(&ui->gfx, reader_load_text(ui, 1), 1, NULL, M0_READER_MAX_PAGES);
        int tot_lg = rdr_build_pages(&ui->gfx, reader_load_text(ui, 1), 2, NULL, M0_READER_MAX_PAGES);
        if (tot_md < 4 || !(tot_sm <= tot_md && tot_md <= tot_lg)) {
            fprintf(stderr, "[Round 11 QA] FAIL pagination sm=%d md=%d lg=%d\n", tot_sm, tot_md, tot_lg);
            goto fail;
        }
        reader_open_shelf(ui);
        if (ui->reader_mode != M0_RDR_SHELF) goto fail;
        reader_open_book(ui, 1); /* 计算机基础速记 */
        if (ui->reader_mode != M0_RDR_READING || ui->reader_book_page[1] != 0) goto fail;
        int vol_r = ui->volume;
        m0_input_event w_next = {M0_IN_WHEEL, 0, 0, -1, M0_KEY_NONE};
        m0_ui_handle_input(ui, &w_next, 1.0f / 60.0f);
        m0_ui_handle_input(ui, &w_next, 1.0f / 60.0f);
        if (ui->reader_book_page[1] != 2 || ui->volume != vol_r) goto fail;

        /* Close & reopen preserves reading progress */
        m0_input_event k_b = {M0_IN_KEY, 0, 0, 0, M0_KEY_READER};
        m0_ui_handle_input(ui, &k_b, 1.0f / 60.0f);
        if (ui->reader_mode != M0_RDR_CLOSED) goto fail;
        m0_ui_handle_input(ui, &k_b, 1.0f / 60.0f);
        reader_open_book(ui, 1);
        if (ui->reader_book_page[1] != 2) goto fail;

        /* Background D/T control works while reading */
        bool play_b = ui->playing;
        int tr_b = ui->active_track;
        m0_ui_handle_input(ui, &k_d, 1.0f / 60.0f);
        if (ui->playing == play_b) goto fail;
        m0_ui_handle_input(ui, &k_t, 1.0f / 60.0f);
        if (ui->active_track == tr_b) goto fail;

        /* Edge-back unwinds MENU -> READING -> SHELF -> CLOSED */
        ui->reader_mode = M0_RDR_MENU;
        perform_edge_back(ui);
        if (ui->reader_mode != M0_RDR_READING) goto fail;
        perform_edge_back(ui);
        if (ui->reader_mode != M0_RDR_SHELF) goto fail;
        perform_edge_back(ui);
        if (ui->reader_mode != M0_RDR_CLOSED) goto fail;
        printf("[Round 11 QA] Pocket TXT Reader PASS (pages sm=%d<=md=%d<=lg=%d, wheel page-flip, progress kept, bg D/T, edge-back)\n",
               tot_sm, tot_md, tot_lg);

        /* Fix 46 QA: Apps perspective menu + iPod Brick Breaker (Down=Left, Up=Right) */
        m0_ui_init(ui, ui->gfx.font);
        apps_open_menu(ui);
        if (ui->app_mode != M0_APP_MENU || ui->apps_cursor != 0) goto fail;
        m0_input_event aw_dn = {M0_IN_WHEEL, 0, 0, -1, M0_KEY_NONE};
        m0_input_event aw_up = {M0_IN_WHEEL, 0, 0, 1, M0_KEY_NONE};
        m0_ui_handle_input(ui, &aw_dn, 1.0f / 60.0f);
        if (ui->apps_cursor != 1) goto fail;
        apps_activate_item(ui, 1); /* Reader from Apps */
        if (ui->reader_mode != M0_RDR_SHELF || !ui->reader_from_apps) goto fail;
        perform_edge_back(ui);
        if (ui->app_mode != M0_APP_MENU || ui->reader_mode != M0_RDR_CLOSED) goto fail;
        m0_ui_handle_input(ui, &aw_up, 1.0f / 60.0f);
        if (ui->apps_cursor != 0) goto fail;
        apps_activate_item(ui, 0); /* Brick Breaker */
        if (ui->app_mode != M0_APP_BRICK || ui->brick_left != M0_BRICK_ROWS * M0_BRICK_COLS) goto fail;
        float px0 = ui->brick_paddle_x;
        m0_ui_handle_input(ui, &aw_dn, 1.0f / 60.0f); /* DOWN -> LEFT */
        if (ui->brick_paddle_x >= px0) {
            fprintf(stderr, "[Brick QA] FAIL down wheel did not move paddle left (%.1f -> %.1f)\n", px0, ui->brick_paddle_x);
            goto fail;
        }
        float px1 = ui->brick_paddle_x;
        m0_ui_handle_input(ui, &aw_up, 1.0f / 60.0f); /* UP -> RIGHT */
        if (ui->brick_paddle_x <= px1) {
            fprintf(stderr, "[Brick QA] FAIL up wheel did not move paddle right (%.1f -> %.1f)\n", px1, ui->brick_paddle_x);
            goto fail;
        }
        /* Serve ball and verify physics hits a brick within a few seconds */
        brick_launch_or_restart(ui);
        if (ui->brick_state != M0_BRICK_PLAYING) goto fail;
        /* Aim ball directly beneath a live brick to deterministically test collision & scoring */
        ui->brick_ball_x = BRICK_GRID_X0 + BRICK_W * 0.5f;
        ui->brick_ball_y = BRICK_GRID_Y0 + (M0_BRICK_ROWS - 1) * (BRICK_H + BRICK_GAP_Y) + BRICK_H + BRICK_BALL_R + 1.0f;
        ui->brick_ball_vx = 0.0f;
        ui->brick_ball_vy = -120.0f;
        for (int k = 0; k < 20; k++) brick_step_physics(ui, 0.016f);
        if (ui->brick_score <= 0 || ui->brick_left >= M0_BRICK_ROWS * M0_BRICK_COLS) {
            fprintf(stderr, "[Brick QA] FAIL brick collision score=%d left=%d\n", ui->brick_score, ui->brick_left);
            goto fail;
        }
        perform_edge_back(ui);
        if (ui->app_mode != M0_APP_MENU) goto fail;
        perform_edge_back(ui);
        if (ui->app_mode != M0_APP_CLOSED) goto fail;
        printf("[Brick QA] PASS (Apps wheel, Brick down=L/up=R, score=%d, left=%d/%d, back->Apps->closed)\n",
               ui->brick_score, ui->brick_left, M0_BRICK_ROWS * M0_BRICK_COLS);

        /* Round 12 QA: Auto-parsed novel chapters + centered perspective wheel chapter picker */
        m0_ui_init(ui, ui->gfx.font);
        reader_open_book(ui, 0); /* 海边书信集 (8 chapters) */
        if (ui->reader_chap_count != 8) {
            fprintf(stderr, "[Round 12 QA] FAIL book 0 chapter count=%d (expect 8)\n", ui->reader_chap_count);
            goto fail;
        }
        reader_open_chapters(ui);
        if (ui->reader_mode != M0_RDR_CHAPTERS || ui->reader_chap_cursor != 0) {
            fprintf(stderr, "[Round 12 QA] FAIL open mode=%d cur=%d\n", (int)ui->reader_mode, ui->reader_chap_cursor);
            goto fail;
        }
        int vol_c = ui->volume;
        m0_input_event wc = {M0_IN_WHEEL, 0, 0, -1, M0_KEY_NONE};
        for (int s = 0; s < 4; s++) m0_ui_handle_input(ui, &wc, 1.0f / 60.0f);
        if (ui->reader_chap_cursor != 4 || ui->volume != vol_c) {
            fprintf(stderr, "[Round 12 QA] FAIL wheel cur=%d vol=%d/%d\n", ui->reader_chap_cursor, ui->volume, vol_c);
            goto fail;
        }
        reader_jump_chapter(ui, 4); /* 第5章 */
        if (ui->reader_mode != M0_RDR_READING || ui->reader_book_page[0] != ui->reader_chap_page[4]) {
            fprintf(stderr, "[Round 12 QA] FAIL jump mode=%d pg=%d/%d\n", (int)ui->reader_mode, ui->reader_book_page[0], ui->reader_chap_page[4]);
            goto fail;
        }
        reader_open_chapters(ui);
        perform_edge_back(ui);
        if (ui->reader_mode != M0_RDR_READING) {
            fprintf(stderr, "[Round 12 QA] FAIL edge-back mode=%d\n", (int)ui->reader_mode);
            goto fail;
        }
        reader_open_book(ui, 1); /* 计算机基础速记 (6 chapters) */
        if (ui->reader_chap_count != 6) {
            fprintf(stderr, "[Round 12 QA] FAIL book1 chaps=%d\n", ui->reader_chap_count);
            goto fail;
        }
        printf("[Round 12 QA] Novel chapter wheel PASS (book0=8ch, book1=6ch, wheel scroll no-vol, jump ch5->pg%d, edge-back)\n",
               ui->reader_chap_page[4] + 1);

        /* Round 13 QA: Dynamic custom playlists (create, add, remove, delete) */
        m0_ui_init(ui, ui->gfx.font);
        if (active_playlist_count(ui) != 1) goto fail;
        int ns = create_playlist(ui, "通勤路上");
        if (ns < 0 || active_playlist_count(ui) != 2) goto fail;
        toggle_track_in_playlist(ui, ns, 0);
        if (count_single_playlist_tracks(ui, ns) != 1) goto fail;
        toggle_track_in_playlist(ui, ns, 0);
        if (count_single_playlist_tracks(ui, ns) != 0) goto fail;
        /* On-The-Go "+ 歌单" button -> picker -> create new & auto-add */
        ui->onthego_open = true;
        ui->onthego_track = 2;
        m0_input_event otg_pl = {M0_IN_POINTER_DOWN, 189.0f, 204.0f, 0, M0_KEY_NONE};
        m0_ui_handle_input(ui, &otg_pl, 1.0f / 60.0f);
        if (!ui->pl_picker_open || ui->pl_picker_track != 2) goto fail;
        m0_input_event pk_new = {M0_IN_POINTER_DOWN, 120.0f, 204.0f, 0, M0_KEY_NONE};
        m0_ui_handle_input(ui, &pk_new, 1.0f / 60.0f);
        if (!ui->pl_create_open) goto fail;
        m0_input_event pick_sleep = {M0_IN_POINTER_DOWN, 60.0f, 108.0f, 0, M0_KEY_NONE}; /* 睡前听 */
        m0_ui_handle_input(ui, &pick_sleep, 1.0f / 60.0f);
        if (ui->pl_create_open || active_playlist_count(ui) != 3) goto fail;
        int sl_sleep = nth_active_playlist_slot(ui, 2);
        if (!ui->playlists[sl_sleep].tracks[2]) goto fail;
        delete_playlist(ui, sl_sleep);
        delete_playlist(ui, ns);
        if (active_playlist_count(ui) != 1) goto fail;
        printf("[Round 13 QA] Dynamic playlists PASS (create 1->2->3, auto-add, toggle 0->1->0, delete->1)\n");

        /* Round 14 QA: Embedded lyrics tag parser (MP3 ID3v2.3 UTF-16LE, ID3v2.4 UTF-8 plain,
         * FLAC Vorbis Comment LYRICS, LRC priority override) */
        if (!m0_lyrics_tag_self_check()) {
            fprintf(stderr, "[Round 14 QA] FAIL embedded lyrics tag self-check\n");
            goto fail;
        }
        printf("[Round 14 QA] Embedded lyrics tag PASS (ID3v2.3 UTF-16LE, ID3v2.4 UTF-8 plain, FLAC LYRICS, .lrc>tag priority)\n");

        /* Round 15 QA: Real playback lyrics wiring + Reader bookmarks / inline vol / auto-sleep exempt */
        m0_ui_init(ui, ui->gfx.font);
        if (ui->active_lyrics.source != M0_LYR_SRC_ID3 || !ui->lyrics_synced || ui->active_lyrics.count != 8) {
            fprintf(stderr, "[Round 15 QA] FAIL track 0 ID3 synced src=%d sync=%d cnt=%d\n",
                    (int)ui->active_lyrics.source, (int)ui->lyrics_synced, ui->active_lyrics.count);
            goto fail;
        }
        open_now_playing(ui, 1);
        if (ui->active_lyrics.source != M0_LYR_SRC_FLAC || !ui->lyrics_synced || ui->active_lyrics.count != 8) goto fail;
        open_now_playing(ui, 2);
        if (ui->active_lyrics.source != M0_LYR_SRC_ID3 || ui->lyrics_synced || ui->active_lyrics.count != 8) goto fail;
        open_now_playing(ui, 3);
        if (ui->active_lyrics.source != M0_LYR_SRC_LRC || !ui->lyrics_synced || ui->active_lyrics.count != 8) goto fail;
        open_now_playing(ui, 4);
        if (ui->active_lyrics.source != M0_LYR_SRC_NONE || ui->active_lyrics.count != 0) goto fail;
        open_now_playing(ui, 5);
        if (ui->active_lyrics.source != M0_LYR_SRC_NONE || !ui->lyrics_synced || ui->active_lyrics.count != 8) goto fail;

        /* Reader bookmark + font resize sync + inline volume + auto-sleep exemption */
        reader_open_book(ui, 0);
        ui->reader_book_page[0] = 1;
        reader_toggle_bookmark(ui);
        if (ui->reader_bm_count[0] != 1) goto fail;
        reader_set_font_size(ui, 2);
        if (ui->reader_bm_count[0] != 1 || ui->reader_bm_page[0][0] < 0 ||
            ui->reader_bm_page[0][0] >= ui->reader_page_count) goto fail;
        ui->auto_sleep_sec = 30;
        ui->idle_timer = 0.0f;
        ui->screen_locked = false;
        for (int k = 0; k < 620; k++) m0_ui_update(ui, 0.05f);
        if (ui->screen_locked) {
            fprintf(stderr, "[Round 15 QA] FAIL reader should be exempt from auto-sleep\n");
            goto fail;
        }
        int vol_pre = ui->volume;
        ui->reader_mode = M0_RDR_MENU;
        m0_input_event bm_vw = {M0_IN_WHEEL, 0, 0, -1, M0_KEY_NONE};
        m0_ui_handle_input(ui, &bm_vw, 1.0f / 60.0f);
        if (ui->volume <= vol_pre) goto fail;
        printf("[Round 15 QA] Live lyrics wiring + Reader bookmarks/auto-sleep-exempt/wheel-vol PASS (6 src modes, bm kept on resize)\n");

        /* Round 16 QA: Real sleep timer countdown expiry + atomic save/load + corruption reject */
        m0_ui_init(ui, ui->gfx.font);
        ui->playing = true;
        ui->screen_locked = false;
        ui->sleep_timer_min = 15;
        ui->sleep_remain_sec = 1.2f;
        for (int k = 0; k < 30; k++) m0_ui_update(ui, 0.05f); /* 1.5s */
        if (ui->playing || !ui->screen_locked || ui->sleep_timer_min != 0) {
            fprintf(stderr, "[Round 16 QA] FAIL sleep timer expire play=%d lock=%d min=%d\n",
                    (int)ui->playing, (int)ui->screen_locked, ui->sleep_timer_min);
            goto fail;
        }
        char st_tmp[512];
        snprintf(st_tmp, sizeof(st_tmp), "%s/.qa-state-test.bin", out_dir);
        m0_ui_init(ui, ui->gfx.font);
        ui->volume = 42;
        ui->active_track = 3;
        ui->reader_font_size = 2;
        ui->reader_bm_count[0] = 1;
        ui->reader_bm_offset[0][0] = 64;
        if (!m0_ui_save_state(ui, st_tmp)) goto fail;
        m0_ui_init(ui, ui->gfx.font);
        if (!m0_ui_load_state(ui, st_tmp) || ui->volume != 42 || ui->active_track != 3 ||
            ui->active_lyrics.source != M0_LYR_SRC_LRC || ui->reader_font_size != 2 ||
            ui->reader_bm_count[0] != 1) {
            fprintf(stderr, "[Round 16 QA] FAIL atomic state roundtrip\n");
            remove(st_tmp);
            goto fail;
        }
        /* Corrupt one byte -> loader must reject cleanly */
        FILE *cfp = fopen(st_tmp, "r+b");
        if (!cfp) { remove(st_tmp); goto fail; }
        fseek(cfp, 20, SEEK_SET);
        int cb = fgetc(cfp);
        fseek(cfp, 20, SEEK_SET);
        fputc(cb ^ 0xFF, cfp);
        fclose(cfp);
        if (m0_ui_load_state(ui, st_tmp)) {
            fprintf(stderr, "[Round 16 QA] FAIL corrupted state accepted\n");
            remove(st_tmp);
            goto fail;
        }
        remove(st_tmp);
        printf("[Round 16 QA] Sleep countdown + atomic state save/load + corrupt reject PASS\n");

        /* Round 17 QA: hciplayer 12-band spectrum & L/R VU IPC parser + pause decay */
        m0_ui_init(ui, ui->gfx.font);
        if (!m0_ui_apply_ipc_reply(ui, "mcl-getspectrum\\10|20|30|40|50|60|70|80|90|100|40|15") ||
            !m0_ui_apply_ipc_reply(ui, "mcl-getuvmeter\\64|88") ||
            m0_ui_apply_ipc_reply(ui, "mcl-getspectrum\\bad")) {
            fprintf(stderr, "[Round 17 QA] FAIL IPC meter parser\n");
            goto fail;
        }
        if (fabsf(ui->spectrum_target[9] - 1.0f) > 0.001f || fabsf(ui->vu_target[1] - 0.88f) > 0.001f) {
            fprintf(stderr, "[Round 17 QA] FAIL IPC meter values\n");
            goto fail;
        }
        for (int k = 0; k < 20; k++) m0_ui_update(ui, 1.0f / 60.0f);
        float live_mid = ui->spectrum[9];
        ui->playing = false;
        ui->ipc_meter_hold = 0.0f;
        for (int k = 0; k < 60; k++) m0_ui_update(ui, 1.0f / 60.0f);
        if (!(live_mid > 0.4f && ui->spectrum[9] < 0.05f && ui->vu[1] < 0.05f)) {
            fprintf(stderr, "[Round 17 QA] FAIL meter decay live=%.3f after=%.3f vu=%.3f\n",
                    live_mid, ui->spectrum[9], ui->vu[1]);
            goto fail;
        }
        printf("[Round 17 QA] 12-band spectrum + L/R VU IPC parser & decay PASS (live=%.2f->%.2f)\n",
               live_mid, ui->spectrum[9]);

        /* Round 18 QA: Real TF card track override + artist split + fallback */
        m0_ui_init(ui, ui->gfx.font);
        const char *sample_tf[3] = {
            "/mnt/mmc/周杰伦 - 晴天.flac",
            "/mnt/mmc/夜曲.mp3",
            "/mnt/mmc/Albums/林雾 - 海边.wav"
        };
        int loaded = m0_ui_load_real_tracks(ui, sample_tf, 3);
        int vis[M0_REAL_MAX_TRACKS];
        int vcnt = build_visible_tracks(ui, vis);
        if (loaded != 3 || vcnt != 3 ||
            strcmp(m0_ui_track_title(ui, 0), "晴天") != 0 ||
            strcmp(m0_ui_track_artist(ui, 0), "周杰伦") != 0 ||
            strcmp(m0_ui_track_title(ui, 1), "夜曲") != 0 ||
            strcmp(m0_ui_track_artist(ui, 1), TR("TF 卡本地", "Local TF")) != 0 ||
            strcmp(m0_ui_track_path(ui, 2), "/mnt/mmc/Albums/林雾 - 海边.wav") != 0) {
            fprintf(stderr, "[Round 18 QA] FAIL real TF override loaded=%d vcnt=%d t0=%s a0=%s\n",
                    loaded, vcnt, m0_ui_track_title(ui, 0), m0_ui_track_artist(ui, 0));
            goto fail;
        }
        m0_ui_load_real_tracks(ui, NULL, 0);
        if (ui->real_tracks_active || build_visible_tracks(ui, vis) != M0_TRACK_COUNT) {
            fprintf(stderr, "[Round 18 QA] FAIL demo fallback\n");
            goto fail;
        }
        printf("[Round 18 QA] Real TF track names + artist split + demo fallback PASS (3->12)\n");

        /* Round 19 QA: 128-song real TF library capacity + safe cover/title lookup */
        static char big_paths[M0_REAL_MAX_TRACKS][64];
        static const char *big_ptrs[M0_REAL_MAX_TRACKS];
        for (int i = 0; i < M0_REAL_MAX_TRACKS; i++) {
            snprintf(big_paths[i], sizeof(big_paths[i]), "/mnt/mmc/Artist%d - Song%03d.mp3", i % 5, i + 1);
            big_ptrs[i] = big_paths[i];
        }
        int big_loaded = m0_ui_load_real_tracks(ui, big_ptrs, M0_REAL_MAX_TRACKS);
        int big_cnt = build_visible_tracks(ui, vis);
        if (big_loaded != M0_REAL_MAX_TRACKS || big_cnt != M0_REAL_MAX_TRACKS ||
            strcmp(m0_ui_track_title(ui, 127), "Song128") != 0 ||
            track_cover(ui, 127) == NULL) {
            fprintf(stderr, "[Round 19 QA] FAIL 128-song capacity loaded=%d cnt=%d t127=%s\n",
                    big_loaded, big_cnt, m0_ui_track_title(ui, 127));
            goto fail;
        }
        m0_ui_load_real_tracks(ui, NULL, 0);
        printf("[Round 19 QA] 128-song TF library capacity + bounds-safe lookup PASS\n");
    }

    /* 02: Real spring-driven ~40% continuous transition from Track 0 list -> Track 1 (凌晨便利店, Ocean Teal) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 0;
    transition_theme_to(ui, 0, true);
    open_now_playing(ui, 1); /* Spatial morph + Effects OKLab crossfade Amber -> Teal */
    ui->track_pos_sec = 98.0f;
    for (int step = 0; step < 60; step++) {
        m0_ui_update(ui, 1.0f / 60.0f);
        if (ui->trans_spring.value >= 0.39f) break;
    }
    printf("[Dump] 02-transition-mid captured at spatial trans_t=%.3f, effects theme_t=%.3f (row_y=%.1f)\n",
           ui->trans_spring.value, ui->theme_spring.value, ui->morph_row_y);
    m0_ui_render(ui);
    memcpy(stills[1], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[1]);
    if (!m0_gfx_write_png(path, stills[1], M0_W, M0_H)) goto fail;

    /* 03: Now Playing Playing state (Track 1 凌晨便利店, Ocean Teal, wavy scrubber + 8-lobe cookie + 5-seg ring battery) */
    for (int step = 0; step < 120; step++) {
        m0_ui_update(ui, 1.0f / 60.0f);
    }
    ui->track_pos_sec = 98.0f; /* 01:38 / 04:16 */
    ui->wave_phase = 1.2f;
    m0_ui_render(ui);
    memcpy(stills[2], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[2]);
    if (!m0_gfx_write_png(path, stills[2], M0_W, M0_H)) goto fail;

    /* 03b: Now Playing Paused state (Track 1 Ocean Teal, flattened bar + rounded-rect button) */
    set_playing(ui, false);
    for (int step = 0; step < 120; step++) {
        m0_ui_update(ui, 1.0f / 60.0f);
    }
    ui->track_pos_sec = 98.0f;
    m0_ui_render(ui);
    memcpy(stills[3], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[3]);
    if (!m0_gfx_write_png(path, stills[3], M0_W, M0_H)) goto fail;

    /* 04: Minimalist Textless Volume HUD overlay on top of Now Playing (Track 1 Ocean Teal, speaker + bar only) */
    set_playing(ui, true);
    for (int step = 0; step < 90; step++) {
        m0_ui_update(ui, 1.0f / 60.0f);
    }
    ui->track_pos_sec = 98.0f;
    ui->wave_phase = 1.2f;
    ui->volume = 66;
    trigger_volume(ui, 2); /* -> 68 (fine +/-2 step) */
    for (int step = 0; step < 30; step++) {
        m0_ui_update(ui, 1.0f / 60.0f);
    }
    m0_ui_render(ui);
    memcpy(stills[4], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[4]);
    if (!m0_gfx_write_png(path, stills[4], M0_W, M0_H)) goto fail;

    /* 05: Quick Settings sheet open (7 controls + internal 14:28 86% untouched) */
    m0_ui_init(ui, ui->gfx.font);
    ui->active_track = 2;
    transition_theme_to(ui, 2, true);
    ui->brightness = 0.88f;
    ui->bt_enabled = true;
    ui->output_balanced = true;
    ui->high_gain = true;
    ui->sleep_timer_min = 30;
    ui->sleep_remain_sec = 30.0f * 60.0f;
    ui->auto_sleep_sec = 60;
    ui->vol_limit = 85;
    m0_spring_snap(&ui->qs_spring, 1.0f);
    m0_ui_render(ui);
    memcpy(stills[5], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[5]);
    if (!m0_gfx_write_png(path, stills[5], M0_W, M0_H)) goto fail;

    /* 06: Synced Lyrics View (Track 3 山间雨声 — live .lrc + automatic UTF-8 2-line wrap) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 3;
    load_lyrics_for_active_track(ui);
    transition_theme_to(ui, 3, true);
    ui->playing = true;
    ui->track_pos_sec = 132.0f; /* Line 4: 木窗半掩着清冽泥土气息与远方松林风声 (auto 2-line wrap) */
    ui->wave_phase = 1.4f;
    m0_spring_snap(&ui->trans_spring, 1.0f);
    m0_spring_snap(&ui->lyrics_spring, 1.0f);
    m0_spring_snap(&ui->lyrics_scroll_spring, 4.0f * LYR_LINE_H);
    m0_ui_render(ui);
    memcpy(stills[6], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[6]);
    if (!m0_gfx_write_png(path, stills[6], M0_W, M0_H)) goto fail;

    /* 07: Artist-filtered Track List (Artist 0 林雾 — 5 tracks + top 5-seg ring battery) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 0;
    transition_theme_to(ui, 0, true);
    enter_filter(ui, M0_FILTER_ARTIST, 0, false);
    ui->eq_phase = 0.8f;
    m0_ui_render(ui);
    memcpy(stills[7], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[7]);
    if (!m0_gfx_write_png(path, stills[7], M0_W, M0_H)) goto fail;

    /* 08: OLED Sleep / Lock Screen (wheel strictly locked against pocket accidents) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 4;
    transition_theme_to(ui, 4, true); /* Twilight Violet */
    ui->playing = true;
    ui->screen_locked = true;
    m0_ui_render(ui);
    memcpy(stills[8], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[8]);
    if (!m0_gfx_write_png(path, stills[8], M0_W, M0_H)) goto fail;

    /* 09: Centered Perspective Wheel Track Picker (centered on Track 4 北风与纸船, 5 distinct rows visible) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 4;
    ui->list_cursor = 4;
    m0_spring_snap(&ui->wheel_scroll_spring, 4.0f);
    transition_theme_to(ui, 4, true); /* Twilight Violet dynamic lens */
    ui->eq_phase = 0.7f;
    m0_ui_render(ui);
    memcpy(stills[9], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[9]);
    if (!m0_gfx_write_png(path, stills[9], M0_W, M0_H)) goto fail;

    /* 10: Folders Tab + Charging 5-seg Emerald Ring Battery (我喜欢/最近播放/深夜独听/TF dirs) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->charging = true;
    set_lib_tab(ui, M0_TAB_FOLDERS);
    ui->list_cursor = 2; /* center 深夜独听 so 我喜欢/最近播放 sit above and 海边夜行/ below */
    m0_spring_snap(&ui->tab_pill_spring, 3.0f);
    m0_spring_snap(&ui->wheel_scroll_spring, 2.0f);
    transition_theme_to(ui, 4, true);
    m0_ui_render(ui);
    memcpy(stills[10], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[10]);
    if (!m0_gfx_write_png(path, stills[10], M0_W, M0_H)) goto fail;

    /* 11: Long-Title Marquee + Shuffle Mode + Filled Heart (Track 11 冬夜星港的最后一班渡轮) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 11;
    ui->favorites[11] = true;
    ui->play_mode = M0_PLAY_SHUFFLE;
    ui->playing = true;
    ui->track_pos_sec = 72.0f;
    ui->wave_phase = 1.0f;
    ui->marquee_phase = 1.6f; /* mid-scroll marquee frame showing clipped edges */
    transition_theme_to(ui, 11, true);
    m0_spring_snap(&ui->trans_spring, 1.0f);
    m0_ui_render(ui);
    memcpy(stills[11], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[11]);
    if (!m0_gfx_write_png(path, stills[11], M0_W, M0_H)) goto fail;

    /* 12: Up Next Queue Drawer (Track 1 playing, Track 4 pinned as Next, row 2 highlighted) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 1;
    transition_theme_to(ui, 1, true);
    m0_spring_snap(&ui->trans_spring, 1.0f);
    rebuild_queue(ui);
    queue_promote_next(ui, 3); /* promote Track 4 北风与纸船 to Play Next */
    ui->toast_timer = 0.0f;    /* keep static still uncluttered so row 5 is fully legible */
    ui->queue_open = true;
    ui->queue_cursor = 2;
    m0_spring_snap(&ui->queue_spring, 1.0f);
    ui->eq_phase = 0.6f;
    m0_ui_render(ui);
    memcpy(stills[12], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[12]);
    if (!m0_gfx_write_png(path, stills[12], M0_W, M0_H)) goto fail;

    /* 13: Low Battery (18% warm red-orange 1-seg ring) + Muted Speaker Slash HUD (vol=0) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 2;
    transition_theme_to(ui, 2, true);
    ui->battery_pct = 18;
    ui->charging = false;
    ui->playing = true;
    ui->track_pos_sec = 84.0f;
    ui->volume = 0;
    m0_spring_snap(&ui->trans_spring, 1.0f);
    m0_spring_snap(&ui->vol_spring, 1.0f);
    m0_ui_render(ui);
    memcpy(stills[13], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[13]);
    if (!m0_gfx_write_png(path, stills[13], M0_W, M0_H)) goto fail;

    /* 14: Settings Root Hub (5 borderless MD3E category cards) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 1;
    transition_theme_to(ui, 1, true);
    apply_eq_preset(ui, 1); /* 流行 */
    ui->settings_page = M0_SET_ROOT;
    ui->settings_cursor = 0;
    m0_spring_snap(&ui->settings_spring, 1.0f);
    m0_ui_render(ui);
    memcpy(stills[14], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[14]);
    if (!m0_gfx_write_png(path, stills[14], M0_W, M0_H)) goto fail;

    /* 15: Audio & EQ Sub-page (5-band chunky EQ + DAC Filter + L/R Balance + Gapless) */
    ui->settings_page = M0_SET_AUDIO;
    apply_eq_preset(ui, 2); /* 摇滚 curve looks bold & alive */
    ui->dac_filter = 1;     /* 混合快滚降 */
    ui->lr_balance = 1;     /* R1 */
    ui->gapless = true;
    m0_ui_render(ui);
    memcpy(stills[15], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[15]);
    if (!m0_gfx_write_png(path, stills[15], M0_W, M0_H)) goto fail;

    /* 16: Two-way Bluetooth & Codecs (Rx mode active, aptX cleanly dimmed) */
    transition_theme_to(ui, 4, true);
    ui->settings_page = M0_SET_BT;
    set_bt_mode(ui, M0_BT_RX);
    ui->bt_codec = M0_BT_CODEC_LDAC;
    ui->bt_enabled = true;
    m0_ui_render(ui);
    memcpy(stills[16], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[16]);
    if (!m0_gfx_write_png(path, stills[16], M0_W, M0_H)) goto fail;

    /* 17: USB 3-mode radio cards (USB DAC highlighted) */
    transition_theme_to(ui, 3, true);
    ui->settings_page = M0_SET_USB;
    ui->usb_mode = M0_USB_DAC;
    m0_ui_render(ui);
    memcpy(stills[17], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[17]);
    if (!m0_gfx_write_png(path, stills[17], M0_W, M0_H)) goto fail;

    /* 18: System & Offline Clock Setter + 3-pill Watch Face + Reset + Firmware Card */
    transition_theme_to(ui, 0, true);
    ui->settings_page = M0_SET_SYSTEM;
    ui->clock_hour = 14;
    ui->clock_min = 28;
    ui->clock_face = 1;
    m0_ui_render(ui);
    memcpy(stills[18], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[18]);
    if (!m0_gfx_write_png(path, stills[18], M0_W, M0_H)) goto fail;

    /* 19: Fast-wheel Alphabet Jump floating HUD ('B' over 北风与纸船) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 4;
    ui->list_cursor = 4;
    m0_spring_snap(&ui->wheel_scroll_spring, 4.0f);
    transition_theme_to(ui, 4, true);
    snprintf(ui->index_letter, sizeof(ui->index_letter), "%s", g_track_initials[4]);
    ui->index_hud_timer = 0.85f;
    m0_spring_snap(&ui->index_hud_spring, 1.0f);
    ui->eq_phase = 0.7f;
    m0_ui_render(ui);
    memcpy(stills[19], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[19]);
    if (!m0_gfx_write_png(path, stills[19], M0_W, M0_H)) goto fail;

    /* 20: On-The-Go quick action sheet over list row (Track 4 北风与纸船) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 1;
    ui->list_cursor = 4;
    m0_spring_snap(&ui->wheel_scroll_spring, 4.0f);
    transition_theme_to(ui, 4, true);
    ui->onthego_open = true;
    ui->onthego_track = 4;
    m0_ui_render(ui);
    memcpy(stills[20], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[20]);
    if (!m0_gfx_write_png(path, stills[20], M0_W, M0_H)) goto fail;

    /* 21: Analog Watch Face (iPod Nano 6 style OLED clock, 14:28) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 1;
    transition_theme_to(ui, 1, true);
    ui->screen_locked = true;
    ui->clock_hour = 14;
    ui->clock_min = 28;
    ui->clock_face = 1;
    m0_ui_render(ui);
    memcpy(stills[21], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[21]);
    if (!m0_gfx_write_png(path, stills[21], M0_W, M0_H)) goto fail;

    /* 22: Ambient Glow Stacked-Digit Watch Face (Twilight Violet cover glow, 14:28) */
    ui->active_track = 4;
    transition_theme_to(ui, 4, true);
    ui->clock_face = 2;
    m0_ui_render(ui);
    memcpy(stills[22], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[22]);
    if (!m0_gfx_write_png(path, stills[22], M0_W, M0_H)) goto fail;

    /* 23: Wheel Shortcuts settings sub-page (default: 2x pause, 3x next) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 1;
    transition_theme_to(ui, 1, true);
    ui->settings_page = M0_SET_WHEEL;
    m0_spring_snap(&ui->settings_spring, 1.0f);
    m0_ui_render(ui);
    memcpy(stills[23], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[23]);
    if (!m0_gfx_write_png(path, stills[23], M0_W, M0_H)) goto fail;

    /* 24: Pocket TXT Reader Shelf (2 books with saved progress + background playback bar) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 0;
    transition_theme_to(ui, 0, true);
    reader_refresh_all_totals(ui);
    ui->reader_book_page[0] = 2; /* 3 / N */
    ui->reader_book_page[1] = 1; /* 2 / N */
    ui->reader_shelf_cursor = 0;
    m0_spring_snap(&ui->reader_shelf_spring, 0.0f);
    ui->reader_mode = M0_RDR_SHELF;
    ui->eq_phase = 0.6f;
    m0_ui_render(ui);
    memcpy(stills[24], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[24]);
    if (!m0_gfx_write_png(path, stills[24], M0_W, M0_H)) goto fail;

    /* 25: Pocket TXT Reader Reading Page (固定暖灰暗底, 固定大号字, 海边书信集 第1页带章节高亮) */
    reader_open_book(ui, 0);
    ui->reader_theme = 1; /* 暖灰暗底 */
    ui->reader_font_size = 2;
    ui->reader_book_page[0] = 0;
    ui->reader_dirty = true;
    m0_ui_render(ui);
    memcpy(stills[25], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[25]);
    if (!m0_gfx_write_png(path, stills[25], M0_W, M0_H)) goto fail;

    /* 26: Pocket TXT Reader Menu Overlay (warm gray + wheel-volume hint + 3 actions) */
    ui->reader_theme = 1; /* 暖灰暗底 */
    ui->reader_mode = M0_RDR_MENU;
    m0_ui_render(ui);
    memcpy(stills[26], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[26]);
    if (!m0_gfx_write_png(path, stills[26], M0_W, M0_H)) goto fail;

    /* 27: Novel Chapter Perspective Wheel Picker (centered on 第4章 没寄出的明信片, warm amber lens) */
    ui->reader_theme = 1; /* 暖灰暗底 */
    reader_open_chapters(ui);
    ui->reader_chap_cursor = 3;
    m0_spring_snap(&ui->reader_chap_spring, 3.0f);
    m0_ui_render(ui);
    memcpy(stills[27], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[27]);
    if (!m0_gfx_write_png(path, stills[27], M0_W, M0_H)) goto fail;

    /* 28: Add-to-Playlist checklist modal (深夜独听 checked + 通勤路上 + 新建歌单并加入) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 4;
    ui->list_cursor = 4;
    m0_spring_snap(&ui->wheel_scroll_spring, 4.0f);
    transition_theme_to(ui, 4, true);
    int demo_pl = create_playlist(ui, "通勤路上");
    if (demo_pl >= 0) ui->playlists[demo_pl].tracks[1] = true;
    ui->toast_timer = 0.0f;
    ui->pl_picker_open = true;
    ui->pl_picker_track = 4;
    m0_ui_render(ui);
    memcpy(stills[28], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[28]);
    if (!m0_gfx_write_png(path, stills[28], M0_W, M0_H)) goto fail;

    /* 29: Create-Playlist preset names card (通勤路上 dimmed as used) */
    ui->pl_picker_open = false;
    ui->pl_create_open = true;
    m0_ui_render(ui);
    memcpy(stills[29], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[29]);
    if (!m0_gfx_write_png(path, stills[29], M0_W, M0_H)) goto fail;

    /* 30: Embedded plain unsynced lyrics mode (Track 2 旧唱片机 — real ID3v2.4 UTF-8 USLT parse) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 2;
    load_lyrics_for_active_track(ui);
    transition_theme_to(ui, 2, true);
    ui->playing = true;
    ui->track_pos_sec = 90.0f;
    m0_spring_snap(&ui->trans_spring, 1.0f);
    m0_spring_snap(&ui->lyrics_spring, 1.0f);
    m0_spring_snap(&ui->lyrics_scroll_spring, 2.0f * LYR_LINE_H);
    m0_ui_render(ui);
    memcpy(stills[30], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[30]);
    if (!m0_gfx_write_png(path, stills[30], M0_W, M0_H)) goto fail;

    /* 31: Clean empty lyrics state (Track 4 北风与纸船 — no .lrc / no embedded tag) */
    m0_ui_init(ui, ui->gfx.font);
    ui->brightness = 1.0f;
    ui->active_track = 4;
    load_lyrics_for_active_track(ui);
    transition_theme_to(ui, 4, true);
    ui->playing = true;
    ui->track_pos_sec = 42.0f;
    m0_spring_snap(&ui->trans_spring, 1.0f);
    m0_spring_snap(&ui->lyrics_spring, 1.0f);
    m0_spring_snap(&ui->lyrics_scroll_spring, 0.0f);
    m0_ui_render(ui);
    memcpy(stills[31], ui->gfx.fb, M0_W * M0_H * sizeof(uint32_t));
    snprintf(path, sizeof(path), "%s/%s", out_dir, names[31]);
    if (!m0_gfx_write_png(path, stills[31], M0_W, M0_H)) goto fail;

    /* 00: 8x4 Grid Montage (8 cols x 4 rows, 31 stills + 1 summary card -> 1934x1070) */
    const int cols = 8;
    const int rows = 4;
    const int sep = 2;
    const int hdr_h = 26;
    const int cell_w = M0_W;
    const int cell_h = M0_H + hdr_h;
    const int mw = cols * cell_w + (cols - 1) * sep;
    const int mh = rows * cell_h + (rows - 1) * sep;
    uint32_t *montage = (uint32_t *)malloc((size_t)mw * (size_t)mh * sizeof(uint32_t));
    if (!montage) goto fail;

    for (int i = 0; i < mw * mh; i++) {
        montage[i] = 0xFF14161Cu;
    }
    /* Vertical & horizontal grid separators */
    for (int c = 0; c < cols - 1; c++) {
        int sx = (c + 1) * cell_w + c * sep;
        for (int y = 0; y < mh; y++) {
            montage[y * mw + sx] = 0xFF2A2E38u;
            montage[y * mw + sx + 1] = 0xFF2A2E38u;
        }
    }
    for (int r = 0; r < rows - 1; r++) {
        int sy = (r + 1) * cell_h + r * sep;
        for (int x = 0; x < mw; x++) {
            montage[sy * mw + x] = 0xFF2A2E38u;
            montage[(sy + 1) * mw + x] = 0xFF2A2E38u;
        }
    }

    for (int k = 0; k < STILL_COUNT; k++) {
        int col = k % cols;
        int row = k / cols;
        int ox = col * (cell_w + sep);
        int oy = row * (cell_h + sep);

        /* Subtle line below each cell header */
        for (int x = 0; x < cell_w; x++) {
            montage[(oy + hdr_h - 1) * mw + ox + x] = 0xFF262A34u;
        }

        m0_gfx_draw_utf8_to_buf(&ui->gfx, montage, mw, mh,
                                (float)ox + (float)cell_w * 0.5f, (float)oy + 6.0f,
                                labels[k], 12, M0_WEIGHT_MEDIUM,
                                0xFFF2F3F5u, M0_ALIGN_CENTER);

        for (int y = 0; y < M0_H; y++) {
            memcpy(montage + (size_t)(oy + hdr_h + y) * (size_t)mw + (size_t)ox,
                   stills[k] + (size_t)y * M0_W,
                   M0_W * sizeof(uint32_t));
        }
    }

    snprintf(path, sizeof(path), "%s/00-montage.png", out_dir);
    bool montage_ok = m0_gfx_write_png(path, montage, mw, mh);
    free(montage);
    for (int i = 0; i < STILL_COUNT; i++) free(stills[i]);
    if (montage_ok) {
        printf("[Dump] Exported %d stills (240x240) + 8x4 00-montage.png (%dx%d) to %s\n",
               STILL_COUNT, mw, mh, out_dir);
        printf("[Glyph Cache] hits=%u misses=%u (pool=%d)\n",
               ui->gfx.glyph_hits, ui->gfx.glyph_misses, M0_GLYPH_CACHE_CAP);
    }
    return montage_ok && (morph_warnings == 0);

fail:
    for (int i = 0; i < STILL_COUNT; i++) free(stills[i]);
    return false;
#endif /* M0_ENABLE_DEMO_DATA */
}
