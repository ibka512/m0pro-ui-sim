#ifndef M0_LYRICS_TAG_H
#define M0_LYRICS_TAG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define M0_LYR_DOC_MAX_LINES 64
#define M0_LYR_LINE_TEXT_MAX 128

/* Optional platform hook for GBK/GB18030 -> UTF-8 decoding (e.g. iconv on Linux/Mac). */
typedef bool (*m0_gbk_decode_fn)(const uint8_t *src, size_t src_len, char *dst, size_t dst_cap);
void m0_lyrics_set_gbk_decoder(m0_gbk_decode_fn fn);

typedef enum {
    M0_LYR_SRC_NONE = 0,
    M0_LYR_SRC_LRC  = 1, /* External .lrc file */
    M0_LYR_SRC_ID3  = 2, /* Embedded MP3 ID3v2 USLT */
    M0_LYR_SRC_FLAC = 3  /* Embedded FLAC Vorbis Comment LYRICS */
} m0_lyrics_source;

typedef struct {
    float time_sec;
    char text[M0_LYR_LINE_TEXT_MAX];
} m0_parsed_lyric_line;

typedef struct {
    m0_lyrics_source source;
    bool synced; /* true = has [mm:ss] timestamps, false = plain text browse */
    int count;
    m0_parsed_lyric_line lines[M0_LYR_DOC_MAX_LINES];
} m0_lyrics_doc;

/* Parse raw LRC or plain UTF-8 lyrics text into doc (zero heap). */
void m0_lyrics_parse_text(const char *utf8_text,
                          m0_lyrics_source source,
                          m0_lyrics_doc *out);

/* Extract raw UTF-8 lyrics text from MP3 (ID3v2.3/2.4 USLT) or FLAC (VORBIS_COMMENT LYRICS).
 * Returns true if found and writes source type into *out_src. Zero heap allocation. */
bool m0_lyrics_extract_from_audio_buf(const uint8_t *buf,
                                      size_t len,
                                      char *out_utf8,
                                      size_t out_cap,
                                      m0_lyrics_source *out_src);

/* Priority resolver: external .lrc > embedded audio tag > empty (M0_LYR_SRC_NONE). */
void m0_lyrics_resolve_priority(const char *external_lrc,
                                const uint8_t *audio_buf,
                                size_t audio_len,
                                m0_lyrics_doc *out);

/* Embedded album artwork span (FLAC METADATA_BLOCK_PICTURE / MP3 ID3v2 APIC). */
typedef enum {
    M0_PIC_NONE = 0,
    M0_PIC_JPEG = 1,
    M0_PIC_PNG  = 2
} m0_pic_format;

typedef struct {
    m0_pic_format format;
    uint32_t picture_type; /* 3 = Front Cover */
    uint64_t file_offset;  /* byte offset of encoded JPEG/PNG payload */
    uint32_t data_len;     /* byte length of encoded payload */
} m0_pic_span;

/* Locate embedded cover art inside a memory buffer or file on disk (streaming, zero heap).
 * Prefers picture_type==3 (Front Cover), falling back to the first valid JPEG/PNG. */
bool m0_tag_find_picture_in_buf(const uint8_t *buf, size_t len, m0_pic_span *out);
bool m0_tag_find_picture_in_file(const char *path, m0_pic_span *out);

/* Load real lyrics from disk: sidecar <stem>.lrc > embedded FLAC/MP3 tag > empty. */
bool m0_lyrics_load_from_file(const char *audio_path, m0_lyrics_doc *out);

/* Read TITLE / ARTIST / ALBUM from FLAC VORBIS_COMMENT or MP3 ID3v2.3/2.4 (streams past cover art). */
bool m0_tag_read_meta(const char *audio_path,
                      char *title, size_t tcap,
                      char *artist, size_t acap,
                      char *album, size_t alcap);

/* Fast zero-heap real audio duration reader (seconds): FLAC STREAMINFO, WAV fmt/data, MP3 Xing/VBRI/CBR. */
int m0_tag_read_duration_sec(const char *audio_path);

/* Case-insensitive alphabetical comparator for song titles, artists, and albums.
 * Order (Option 1): A-Z mixed with CJK Pinyin initials -> Japanese Kana Gojuon (あ..わ) -> digits 0-9 -> symbols/other. */
int m0_sort_alpha_cmp(const char *a, const char *b);

/* Compact fast-scroll index label: "A".."Z" (English & CJK Pinyin), "あ".."わ" (Kana), "0".."9", "#". */
const char *m0_alpha_index_label(const char *s);

/* Zero-heap CUE sheet parser for whole-image FLAC/APE splitting (up to 32 tracks). */
#define M0_CUE_MAX_TRACKS 32
typedef struct {
    int track_num;
    float start_sec;
    float end_sec; /* 0 = through end of file */
    char title[64];
    char performer[48];
} m0_cue_track;

typedef struct {
    char file[96];
    char album[64];
    char performer[48];
    int count;
    m0_cue_track tracks[M0_CUE_MAX_TRACKS];
} m0_cue_sheet;

int m0_cue_parse_text(const char *utf8_cue, m0_cue_sheet *out);

/* Built-in binary self-check (ID3v2, FLAC LYRICS, FLAC/MP3 embedded cover spans). */
bool m0_lyrics_tag_self_check(void);

#endif
