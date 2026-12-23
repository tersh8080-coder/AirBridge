#ifndef AB_COMMON_H
#define AB_COMMON_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AB_MAX_DEVICES 32
#define AB_DISCOVERY_PORT 47820
#define AB_HTTP_PORT_DEFAULT 47821
#define AB_RDP_PORT_DEFAULT 47825

#define AB_RDP_MAGIC 0x41425250u /* "ABRP" */
#define AB_RDP_HEADER_SIZE 12
#define AB_RDP_MAX_PAYLOAD (8u * 1024u * 1024u)

#define AB_RDP_MSG_FRAME_JPEG     1
#define AB_RDP_MSG_CLIPBOARD_PC   2
#define AB_RDP_MSG_SESSION_INFO   3
#define AB_RDP_MSG_PONG           4

#define AB_RDP_MSG_MOUSE_MOVE     10
#define AB_RDP_MSG_MOUSE_BTN      11
#define AB_RDP_MSG_MOUSE_WHEEL    12
#define AB_RDP_MSG_KEY_EVENT      13
#define AB_RDP_MSG_TEXT_INPUT     14
#define AB_RDP_MSG_SPECIAL_ACTION 15
#define AB_RDP_MSG_STREAM_OPTS    16
#define AB_RDP_MSG_CLIPBOARD_SET  17
#define AB_RDP_MSG_FRAME_ACK      18
#define AB_RDP_MSG_PING           19

#define AB_RDP_BTN_LEFT   1
#define AB_RDP_BTN_RIGHT  2
#define AB_RDP_BTN_MIDDLE 3

#define AB_RDP_ACT_DOWN     1
#define AB_RDP_ACT_UP       2
#define AB_RDP_ACT_CLICK    3
#define AB_RDP_ACT_DBLCLICK 4
#define AB_RDP_ACT_TAP      3

#define AB_RDP_FLAG_HAS_COORDS 0x01

#define AB_RDP_SPEC_WIN_D          1
#define AB_RDP_SPEC_ALT_TAB        2
#define AB_RDP_SPEC_TASK_MGR       3
#define AB_RDP_SPEC_LOCK_PC        4
#define AB_RDP_SPEC_ALT_F4         5
#define AB_RDP_SPEC_PRTSC          6
#define AB_RDP_SPEC_VOL_UP         7
#define AB_RDP_SPEC_VOL_DOWN       8
#define AB_RDP_SPEC_VOL_MUTE       9
#define AB_RDP_SPEC_MEDIA_PP       10
#define AB_RDP_SPEC_CLIP_PULL      11
#define AB_RDP_SPEC_WIN_KEY        12
#define AB_RDP_SPEC_WIN_E          13
#define AB_RDP_SPEC_WIN_R          14
#define AB_RDP_SPEC_WIN_TAB        15

typedef struct {
    uint32_t magic;
    uint8_t msg_type;
    uint8_t flags;
    uint16_t aux;
    uint32_t payload_len;
} AbRdpHeader;

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} AbBuf;

typedef struct {
    char device_id[96];
    char name[96];
    char model[96];
    char manufacturer[64];
    char ip[64];
    int port;
    int battery;
    int charging;
    int64_t last_seen_ms;
    int manual_pinned;
} AbDevice;

void ab_buf_init(AbBuf *b, size_t initial_cap);
void ab_buf_free(AbBuf *b);
int ab_buf_append_n(AbBuf *b, const char *s, size_t n);
int ab_buf_append(AbBuf *b, const char *s);
int ab_buf_appendf(AbBuf *b, const char *fmt, ...);
int ab_buf_append_json_str(AbBuf *b, const char *s);

void ab_strlcpy(char *dst, const char *src, size_t dst_sz);
void ab_sanitize_filename(const char *in, char *out, size_t out_sz);
int ab_url_decode(const char *src, char *dst, size_t dst_sz);
int ab_url_encode(const char *src, char *dst, size_t dst_sz);

int ab_get_query_param(const char *query, const char *key, char *out, size_t out_sz);
int ab_parse_http_request_line(const char *line, char *method, size_t m_sz,
                               char *path, size_t p_sz, char *query, size_t q_sz);
int ab_get_http_header(const char *headers_block, const char *header_name,
                       char *out, size_t out_sz);

int ab_json_get_str(const char *json, const char *key, char *out, size_t out_sz);
int ab_json_get_int(const char *json, const char *key, int *out_val);
int ab_json_get_bool(const char *json, const char *key, int *out_val);

int ab_parse_beacon_json(const char *json, const char *sender_ip, AbDevice *out_dev);
int ab_upsert_device(AbDevice *list, int *count, int max_count, const AbDevice *dev, int64_t now_ms);

int ab_find_header_end(const char *buf, size_t len);

void ab_write_u16_be(uint8_t *p, uint16_t v);
void ab_write_u32_be(uint8_t *p, uint32_t v);
uint16_t ab_read_u16_be(const uint8_t *p);
uint32_t ab_read_u32_be(const uint8_t *p);
int ab_rdp_pack_header(uint8_t *out12, uint8_t msg_type, uint8_t flags, uint16_t aux, uint32_t payload_len);
int ab_rdp_unpack_header(const uint8_t *in12, AbRdpHeader *out);
void ab_rdp_norm_to_px(uint16_t norm_x, uint16_t norm_y, int mon_x, int mon_y, int mon_w, int mon_h, int *out_px, int *out_py);
void ab_rdp_px_to_virt_abs(int px, int py, int virt_x, int virt_y, int virt_w, int virt_h, int *out_ax, int *out_ay);
int ab_rdp_px_to_norm(int px, int py, int mon_x, int mon_y, int mon_w, int mon_h, uint16_t *out_nx, uint16_t *out_ny);

#ifdef __cplusplus
}
#endif

#endif
