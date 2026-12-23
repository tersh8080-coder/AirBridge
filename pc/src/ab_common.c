#include "ab_common.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void ab_strlcpy(char *dst, const char *src, size_t dst_sz) {
    if (!dst || dst_sz == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t i = 0;
    while (i + 1 < dst_sz && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

void ab_buf_init(AbBuf *b, size_t initial_cap) {
    if (!b) return;
    size_t cap = initial_cap < 256 ? 256 : initial_cap;
    b->data = (char *)malloc(cap);
    if (b->data) {
        b->data[0] = '\0';
        b->cap = cap;
    } else {
        b->cap = 0;
    }
    b->len = 0;
}

void ab_buf_free(AbBuf *b) {
    if (!b) return;
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

static int ab_buf_ensure(AbBuf *b, size_t extra) {
    if (!b) return 0;
    if (b->len + extra + 1 <= b->cap) return 1;
    size_t new_cap = b->cap ? b->cap : 256;
    while (new_cap < b->len + extra + 1) {
        if (new_cap > (size_t)64 * 1024 * 1024) return 0;
        new_cap *= 2;
    }
    char *p = (char *)realloc(b->data, new_cap);
    if (!p) return 0;
    b->data = p;
    b->cap = new_cap;
    return 1;
}

int ab_buf_append_n(AbBuf *b, const char *s, size_t n) {
    if (!b || (!s && n > 0)) return 0;
    if (!ab_buf_ensure(b, n)) return 0;
    if (n > 0) memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
    return 1;
}

int ab_buf_append(AbBuf *b, const char *s) {
    if (!s) return 1;
    return ab_buf_append_n(b, s, strlen(s));
}

int ab_buf_appendf(AbBuf *b, const char *fmt, ...) {
    char tmp[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n < 0) return 0;
    if ((size_t)n < sizeof(tmp)) {
        return ab_buf_append_n(b, tmp, (size_t)n);
    }
    char *dyn = (char *)malloc((size_t)n + 1);
    if (!dyn) return 0;
    va_start(ap, fmt);
    vsnprintf(dyn, (size_t)n + 1, fmt, ap);
    va_end(ap);
    int ok = ab_buf_append_n(b, dyn, (size_t)n);
    free(dyn);
    return ok;
}

int ab_buf_append_json_str(AbBuf *b, const char *s) {
    if (!ab_buf_append_n(b, "\"", 1)) return 0;
    if (s) {
        const unsigned char *p = (const unsigned char *)s;
        while (*p) {
            unsigned char c = *p++;
            if (c == '"') {
                if (!ab_buf_append_n(b, "\\\"", 2)) return 0;
            } else if (c == '\\') {
                if (!ab_buf_append_n(b, "\\\\", 2)) return 0;
            } else if (c == '\b') {
                if (!ab_buf_append_n(b, "\\b", 2)) return 0;
            } else if (c == '\f') {
                if (!ab_buf_append_n(b, "\\f", 2)) return 0;
            } else if (c == '\n') {
                if (!ab_buf_append_n(b, "\\n", 2)) return 0;
            } else if (c == '\r') {
                if (!ab_buf_append_n(b, "\\r", 2)) return 0;
            } else if (c == '\t') {
                if (!ab_buf_append_n(b, "\\t", 2)) return 0;
            } else if (c < 0x20) {
                if (!ab_buf_appendf(b, "\\u%04x", (unsigned int)c)) return 0;
            } else {
                if (!ab_buf_append_n(b, (const char *)&c, 1)) return 0;
            }
        }
    }
    return ab_buf_append_n(b, "\"", 1);
}

void ab_sanitize_filename(const char *in, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return;
    if (!in || !*in) {
        ab_strlcpy(out, "file.bin", out_sz);
        return;
    }
    /* Take basename after / or \ */
    const char *base = in;
    for (const char *p = in; *p; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    size_t idx = 0;
    for (const char *p = base; *p && idx + 1 < out_sz; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 0x20 || c == '<' || c == '>' || c == ':' || c == '"' ||
            c == '/' || c == '\\' || c == '|' || c == '?' || c == '*') {
            out[idx++] = '_';
        } else {
            out[idx++] = (char)c;
        }
    }
    out[idx] = '\0';
    /* Trim trailing spaces/dots */
    while (idx > 0 && (out[idx - 1] == ' ' || out[idx - 1] == '.')) {
        out[--idx] = '\0';
    }
    if (idx == 0 || strcmp(out, ".") == 0 || strcmp(out, "..") == 0) {
        ab_strlcpy(out, "file.bin", out_sz);
    }
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int ab_url_decode(const char *src, char *dst, size_t dst_sz) {
    if (!dst || dst_sz == 0) return 0;
    if (!src) {
        dst[0] = '\0';
        return 1;
    }
    size_t out = 0;
    for (size_t i = 0; src[i] != '\0' && out + 1 < dst_sz; i++) {
        if (src[i] == '+') {
            dst[out++] = ' ';
        } else if (src[i] == '%' && src[i + 1] && src[i + 2]) {
            int h1 = hex_val(src[i + 1]);
            int h2 = hex_val(src[i + 2]);
            if (h1 >= 0 && h2 >= 0) {
                char decoded = (char)((h1 << 4) | h2);
                if (decoded == '\0') return 0;
                dst[out++] = decoded;
                i += 2;
            } else {
                dst[out++] = src[i];
            }
        } else {
            dst[out++] = src[i];
        }
    }
    dst[out] = '\0';
    return 1;
}

int ab_url_encode(const char *src, char *dst, size_t dst_sz) {
    static const char hex[] = "0123456789ABCDEF";
    if (!dst || dst_sz == 0) return 0;
    if (!src) {
        dst[0] = '\0';
        return 1;
    }
    size_t out = 0;
    for (size_t i = 0; src[i] != '\0'; i++) {
        unsigned char c = (unsigned char)src[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            if (out + 1 >= dst_sz) break;
            dst[out++] = (char)c;
        } else {
            if (out + 3 >= dst_sz) break;
            dst[out++] = '%';
            dst[out++] = hex[(c >> 4) & 0x0F];
            dst[out++] = hex[c & 0x0F];
        }
    }
    dst[out] = '\0';
    return 1;
}

int ab_get_query_param(const char *query, const char *key, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return 0;
    out[0] = '\0';
    if (!query || !key || !*key) return 0;

    size_t key_len = strlen(key);
    const char *p = query;
    while (*p) {
        const char *amp = strchr(p, '&');
        size_t pair_len = amp ? (size_t)(amp - p) : strlen(p);
        const char *eq = (const char *)memchr(p, '=', pair_len);
        if (eq) {
            size_t klen = (size_t)(eq - p);
            char dec_k[128];
            if (klen < sizeof(dec_k)) {
                char raw_k[128];
                memcpy(raw_k, p, klen);
                raw_k[klen] = '\0';
                if (ab_url_decode(raw_k, dec_k, sizeof(dec_k)) &&
                    strlen(dec_k) == key_len && strcmp(dec_k, key) == 0) {
                    size_t vlen = pair_len - klen - 1;
                    char *raw_v = (char *)malloc(vlen + 1);
                    if (!raw_v) return 0;
                    memcpy(raw_v, eq + 1, vlen);
                    raw_v[vlen] = '\0';
                    int ok = ab_url_decode(raw_v, out, out_sz);
                    free(raw_v);
                    return ok;
                }
            }
        }
        if (!amp) break;
        p = amp + 1;
    }
    return 0;
}

int ab_parse_http_request_line(const char *line, char *method, size_t m_sz,
                               char *path, size_t p_sz, char *query, size_t q_sz) {
    if (!line || !method || !path || !query) return 0;
    method[0] = '\0';
    path[0] = '\0';
    query[0] = '\0';

    const char *sp1 = strchr(line, ' ');
    if (!sp1 || sp1 == line) return 0;
    size_t mlen = (size_t)(sp1 - line);
    if (mlen >= m_sz) return 0;
    memcpy(method, line, mlen);
    method[mlen] = '\0';

    const char *uri = sp1 + 1;
    while (*uri == ' ') uri++;
    const char *sp2 = strchr(uri, ' ');
    size_t ulen = sp2 ? (size_t)(sp2 - uri) : strlen(uri);
    if (ulen == 0) return 0;

    const char *qmark = (const char *)memchr(uri, '?', ulen);
    if (qmark) {
        size_t plen = (size_t)(qmark - uri);
        size_t qlen = ulen - plen - 1;
        if (plen >= p_sz) plen = p_sz - 1;
        memcpy(path, uri, plen);
        path[plen] = '\0';
        if (qlen >= q_sz) qlen = q_sz - 1;
        memcpy(query, qmark + 1, qlen);
        query[qlen] = '\0';
    } else {
        size_t plen = ulen;
        if (plen >= p_sz) plen = p_sz - 1;
        memcpy(path, uri, plen);
        path[plen] = '\0';
    }
    return 1;
}

static int ascii_strncasecmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char ca = (unsigned char)tolower((unsigned char)a[i]);
        unsigned char cb = (unsigned char)tolower((unsigned char)b[i]);
        if (ca != cb) return (int)ca - (int)cb;
        if (ca == 0) return 0;
    }
    return 0;
}

int ab_get_http_header(const char *headers_block, const char *header_name,
                       char *out, size_t out_sz) {
    if (!out || out_sz == 0) return 0;
    out[0] = '\0';
    if (!headers_block || !header_name) return 0;
    size_t hlen = strlen(header_name);

    const char *line = headers_block;
    while (*line) {
        const char *eol = strstr(line, "\r\n");
        size_t llen = eol ? (size_t)(eol - line) : strlen(line);
        if (llen > hlen && line[hlen] == ':' && ascii_strncasecmp(line, header_name, hlen) == 0) {
            const char *val = line + hlen + 1;
            const char *end = line + llen;
            while (val < end && (*val == ' ' || *val == '\t')) val++;
            while (end > val && (end[-1] == ' ' || end[-1] == '\t')) end--;
            size_t vlen = (size_t)(end - val);
            if (vlen >= out_sz) vlen = out_sz - 1;
            memcpy(out, val, vlen);
            out[vlen] = '\0';
            return 1;
        }
        if (!eol) break;
        line = eol + 2;
    }
    return 0;
}

static int is_unescaped_quote(const char *start, const char *p) {
    if (*p != '"') return 0;
    size_t backslashes = 0;
    while (p > start && p[-1] == '\\') {
        backslashes++;
        p--;
    }
    return (backslashes % 2) == 0;
}

static const char *find_json_value_start(const char *json, const char *key) {
    if (!json || !key || !*key) return NULL;
    size_t klen = strlen(key);
    const char *p = json;
    int in_str = 0;
    int depth = 0;

    while (*p) {
        if (is_unescaped_quote(json, p)) {
            if (!in_str) {
                if (depth == 1 && strncmp(p + 1, key, klen) == 0 && p[1 + klen] == '"') {
                    const char *after = p + 1 + klen + 1;
                    while (*after && (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n')) after++;
                    if (*after == ':') {
                        after++;
                        while (*after && (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n')) after++;
                        return after;
                    }
                }
                in_str = 1;
            } else {
                in_str = 0;
            }
        } else if (!in_str) {
            if (*p == '{') depth++;
            else if (*p == '}') depth--;
        }
        p++;
    }
    return NULL;
}

int ab_json_get_str(const char *json, const char *key, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return 0;
    out[0] = '\0';
    const char *v = find_json_value_start(json, key);
    if (!v || *v != '"') return 0;
    v++;
    size_t idx = 0;
    while (*v && *v != '"') {
        if (*v == '\\' && v[1]) {
            v++;
            char c = *v;
            if (c == 'n') c = '\n';
            else if (c == 'r') c = '\r';
            else if (c == 't') c = '\t';
            else if (c == 'b') c = '\b';
            else if (c == 'f') c = '\f';
            if (idx + 1 < out_sz) out[idx++] = c;
        } else {
            if (idx + 1 < out_sz) out[idx++] = *v;
        }
        v++;
    }
    out[idx] = '\0';
    return *v == '"';
}

int ab_json_get_int(const char *json, const char *key, int *out_val) {
    const char *v = find_json_value_start(json, key);
    if (!v || (!isdigit((unsigned char)*v) && *v != '-')) return 0;
    char *end = NULL;
    long val = strtol(v, &end, 10);
    if (end == v) return 0;
    if (out_val) *out_val = (int)val;
    return 1;
}

int ab_json_get_bool(const char *json, const char *key, int *out_val) {
    const char *v = find_json_value_start(json, key);
    if (!v) return 0;
    if (strncmp(v, "true", 4) == 0) {
        if (out_val) *out_val = 1;
        return 1;
    }
    if (strncmp(v, "false", 5) == 0) {
        if (out_val) *out_val = 0;
        return 1;
    }
    return 0;
}

int ab_parse_beacon_json(const char *json, const char *sender_ip, AbDevice *out_dev) {
    if (!json || !out_dev) return 0;
    char proto[32];
    if (!ab_json_get_str(json, "proto", proto, sizeof(proto)) || strcmp(proto, "airbridge/1") != 0) {
        return 0;
    }
    memset(out_dev, 0, sizeof(*out_dev));
    if (!ab_json_get_str(json, "device_id", out_dev->device_id, sizeof(out_dev->device_id)) ||
        out_dev->device_id[0] == '\0') {
        return 0;
    }
    ab_json_get_str(json, "name", out_dev->name, sizeof(out_dev->name));
    if (out_dev->name[0] == '\0') ab_strlcpy(out_dev->name, "Android Phone", sizeof(out_dev->name));
    ab_json_get_str(json, "model", out_dev->model, sizeof(out_dev->model));
    ab_json_get_str(json, "manufacturer", out_dev->manufacturer, sizeof(out_dev->manufacturer));
    ab_json_get_str(json, "ip", out_dev->ip, sizeof(out_dev->ip));
    if (sender_ip && sender_ip[0] != '\0') {
        /* Prefer packet source IP if valid so subnet/hotspot interface matches PC route */
        ab_strlcpy(out_dev->ip, sender_ip, sizeof(out_dev->ip));
    }
    if (out_dev->ip[0] == '\0') return 0;
    if (!ab_json_get_int(json, "port", &out_dev->port) || out_dev->port <= 0 || out_dev->port > 65535) {
        out_dev->port = AB_HTTP_PORT_DEFAULT;
    }
    out_dev->battery = -1;
    ab_json_get_int(json, "battery", &out_dev->battery);
    ab_json_get_bool(json, "charging", &out_dev->charging);
    return 1;
}

int ab_upsert_device(AbDevice *list, int *count, int max_count, const AbDevice *dev, int64_t now_ms) {
    if (!list || !count || !dev || dev->device_id[0] == '\0') return -1;
    for (int i = 0; i < *count; i++) {
        if (strcmp(list[i].device_id, dev->device_id) == 0) {
            int pinned = list[i].manual_pinned || dev->manual_pinned;
            list[i] = *dev;
            list[i].last_seen_ms = now_ms;
            list[i].manual_pinned = pinned;
            return i;
        }
    }
    if (*count < max_count) {
        int idx = *count;
        list[idx] = *dev;
        list[idx].last_seen_ms = now_ms;
        (*count)++;
        return idx;
    }
    /* Replace oldest */
    int oldest_idx = 0;
    for (int i = 1; i < max_count; i++) {
        if (list[i].last_seen_ms < list[oldest_idx].last_seen_ms) oldest_idx = i;
    }
    list[oldest_idx] = *dev;
    list[oldest_idx].last_seen_ms = now_ms;
    return oldest_idx;
}

int ab_find_header_end(const char *buf, size_t len) {
    if (!buf || len < 4) return -1;
    for (size_t i = 0; i + 3 < len; i++) {
        if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n') {
            return (int)i;
        }
    }
    return -1;
}

void ab_write_u16_be(uint8_t *p, uint16_t v) {
    if (!p) return;
    p[0] = (uint8_t)((v >> 8) & 0xFFu);
    p[1] = (uint8_t)(v & 0xFFu);
}

void ab_write_u32_be(uint8_t *p, uint32_t v) {
    if (!p) return;
    p[0] = (uint8_t)((v >> 24) & 0xFFu);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

uint16_t ab_read_u16_be(const uint8_t *p) {
    if (!p) return 0;
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

uint32_t ab_read_u32_be(const uint8_t *p) {
    if (!p) return 0;
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

int ab_rdp_pack_header(uint8_t *out12, uint8_t msg_type, uint8_t flags, uint16_t aux, uint32_t payload_len) {
    if (!out12 || payload_len > AB_RDP_MAX_PAYLOAD) return 0;
    ab_write_u32_be(out12, AB_RDP_MAGIC);
    out12[4] = msg_type;
    out12[5] = flags;
    ab_write_u16_be(out12 + 6, aux);
    ab_write_u32_be(out12 + 8, payload_len);
    return 1;
}

int ab_rdp_unpack_header(const uint8_t *in12, AbRdpHeader *out) {
    if (!in12 || !out) return 0;
    uint32_t magic = ab_read_u32_be(in12);
    if (magic != AB_RDP_MAGIC) return 0;
    uint32_t len = ab_read_u32_be(in12 + 8);
    if (len > AB_RDP_MAX_PAYLOAD) return 0;
    out->magic = magic;
    out->msg_type = in12[4];
    out->flags = in12[5];
    out->aux = ab_read_u16_be(in12 + 6);
    out->payload_len = len;
    return 1;
}

void ab_rdp_norm_to_px(uint16_t norm_x, uint16_t norm_y, int mon_x, int mon_y, int mon_w, int mon_h, int *out_px, int *out_py) {
    int w = mon_w > 1 ? mon_w - 1 : 0;
    int h = mon_h > 1 ? mon_h - 1 : 0;
    int px = mon_x + (int)(((uint64_t)norm_x * (uint64_t)w + 32767ULL) / 65535ULL);
    int py = mon_y + (int)(((uint64_t)norm_y * (uint64_t)h + 32767ULL) / 65535ULL);
    if (out_px) *out_px = px;
    if (out_py) *out_py = py;
}

void ab_rdp_px_to_virt_abs(int px, int py, int virt_x, int virt_y, int virt_w, int virt_h, int *out_ax, int *out_ay) {
    int vw = virt_w > 1 ? virt_w : 1;
    int vh = virt_h > 1 ? virt_h : 1;
    int cx = px < virt_x ? virt_x : (px >= virt_x + vw ? virt_x + vw - 1 : px);
    int cy = py < virt_y ? virt_y : (py >= virt_y + vh ? virt_y + vh - 1 : py);
    int denom_x = vw > 1 ? vw - 1 : 1;
    int denom_y = vh > 1 ? vh - 1 : 1;
    int ax = (int)(((uint64_t)(cx - virt_x) * 65535ULL + (uint64_t)(denom_x / 2)) / (uint64_t)denom_x);
    int ay = (int)(((uint64_t)(cy - virt_y) * 65535ULL + (uint64_t)(denom_y / 2)) / (uint64_t)denom_y);
    if (ax < 0) ax = 0;
    if (ax > 65535) ax = 65535;
    if (ay < 0) ay = 0;
    if (ay > 65535) ay = 65535;
    if (out_ax) *out_ax = ax;
    if (out_ay) *out_ay = ay;
}

int ab_rdp_px_to_norm(int px, int py, int mon_x, int mon_y, int mon_w, int mon_h, uint16_t *out_nx, uint16_t *out_ny) {
    int inside = (px >= mon_x && px < mon_x + mon_w && py >= mon_y && py < mon_y + mon_h);
    int denom_x = mon_w > 1 ? mon_w - 1 : 1;
    int denom_y = mon_h > 1 ? mon_h - 1 : 1;
    int rx = px - mon_x;
    int ry = py - mon_y;
    if (rx < 0) rx = 0;
    if (rx > denom_x) rx = denom_x;
    if (ry < 0) ry = 0;
    if (ry > denom_y) ry = denom_y;
    uint16_t nx = (uint16_t)(((uint64_t)rx * 65535ULL + (uint64_t)(denom_x / 2)) / (uint64_t)denom_x);
    uint16_t ny = (uint16_t)(((uint64_t)ry * 65535ULL + (uint64_t)(denom_y / 2)) / (uint64_t)denom_y);
    if (out_nx) *out_nx = nx;
    if (out_ny) *out_ny = ny;
    return inside;
}
