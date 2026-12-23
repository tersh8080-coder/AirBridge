#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ab_common.h"
#include "ab_win_sys.h"
#include "ab_net.h"
#include "ab_rdp.h"
#include "assets_data.h"

typedef struct {
    int connected;
    int pairing;
    char device_id[96];
    char name[96];
    char model[96];
    char ip[64];
    int port;
    char token[128];
} ActiveSession;

static CRITICAL_SECTION g_sess_cs;
static ActiveSession g_sess = {0};
static char g_appdata_dir[MAX_PATH * 2] = {0};
static char g_pc_name[128] = {0};
static char g_client_id[96] = {0};
static volatile int g_running = 1;
static int g_local_port = 47835;

static int get_active_conn(char *ip, size_t ip_sz, int *port, char *tok, size_t tok_sz, char *dev_id, size_t did_sz) {
    int ok = 0;
    EnterCriticalSection(&g_sess_cs);
    if ((g_sess.connected || g_sess.pairing) && g_sess.ip[0]) {
        if (ip) ab_strlcpy(ip, g_sess.ip, ip_sz);
        if (port) *port = g_sess.port;
        if (tok) ab_strlcpy(tok, g_sess.token, tok_sz);
        if (dev_id) ab_strlcpy(dev_id, g_sess.device_id, did_sz);
        ok = g_sess.connected ? 2 : 1;
    }
    LeaveCriticalSection(&g_sess_cs);
    return ok;
}

static void send_http_response(SOCKET s, int code, const char *status_text,
                               const char *ctype, const void *body, size_t len) {
    char hdr[512];
    int hlen = snprintf(hdr, sizeof(hdr),
                        "HTTP/1.1 %d %s\r\n"
                        "Content-Type: %s\r\n"
                        "Content-Length: %llu\r\n"
                        "Cache-Control: no-store\r\n"
                        "X-Content-Type-Options: nosniff\r\n"
                        "Connection: close\r\n\r\n",
                        code, status_text, ctype, (unsigned long long)len);
    size_t sent = 0;
    while ((int)sent < hlen) {
        int r = send(s, hdr + sent, hlen - (int)sent, 0);
        if (r <= 0) return;
        sent += (size_t)r;
    }
    sent = 0;
    const char *p = (const char *)body;
    while (sent < len) {
        size_t rem = len - sent;
        int chunk = rem > 65536 ? 65536 : (int)rem;
        int r = send(s, p + sent, chunk, 0);
        if (r <= 0) return;
        sent += (size_t)r;
    }
}

static void send_json(SOCKET s, int code, const char *json) {
    const char *st = code == 200 ? "OK" : code == 400 ? "Bad Request"
                   : code == 401 ? "Unauthorized" : code == 403 ? "Forbidden"
                   : code == 404 ? "Not Found" : "Internal Error";
    send_http_response(s, code, st, "application/json; charset=utf-8", json, strlen(json));
}

static int check_local_csrf(const char *headers_block, int is_post) {
    char host[128] = {0};
    if (!ab_get_http_header(headers_block, "Host", host, sizeof(host))) return 0;
    char *colon = strchr(host, ':');
    if (colon) *colon = '\0';
    if (_stricmp(host, "127.0.0.1") != 0 && _stricmp(host, "localhost") != 0) return 0;
    if (is_post) {
        char xreq[64] = {0};
        if (!ab_get_http_header(headers_block, "X-AirBridge-UI", xreq, sizeof(xreq)) || strcmp(xreq, "1") != 0) {
            return 0;
        }
    }
    return 1;
}

typedef struct {
    int to_phone;
    char ip[64];
    int port;
    char token[128];
    char src_path[1024];
    char dst_dir[1024];
    char file_name[260];
} BgTransferJob;

static unsigned __stdcall bg_transfer_proc(void *arg) {
    BgTransferJob *job = (BgTransferJob *)arg;
    char saved[1024] = {0};
    char err[256] = {0};
    if (job->to_phone) {
        ab_transfer_pc_to_phone(job->ip, job->port, job->token, job->src_path, job->dst_dir, err, sizeof(err));
    } else {
        ab_transfer_phone_to_pc(job->ip, job->port, job->token, job->src_path, job->dst_dir, job->file_name,
                                saved, sizeof(saved), err, sizeof(err));
    }
    free(job);
    return 0;
}

typedef struct {
    char ip[64];
    int port;
    char phone_token[128];
    char device_id[96];
    char phone_name[96];
} AnnounceJob;

static unsigned __stdcall bg_announce_proc(void *arg) {
    AnnounceJob *job = (AnnounceJob *)arg;
    char rdp_tok[128] = {0};
    if (ab_rdp_ensure_token_for_paired_phone(job->device_id, job->phone_name, rdp_tok, sizeof(rdp_tok))) {
        AbBuf req, resp;
        ab_buf_init(&req, 384);
        ab_buf_init(&resp, 256);
        ab_buf_append(&req, "{\"pc_id\":");
        ab_buf_append_json_str(&req, g_client_id);
        ab_buf_append(&req, ",\"pc_name\":");
        ab_buf_append_json_str(&req, g_pc_name);
        ab_buf_appendf(&req, ",\"rdp_port\":%d,\"rdp_enabled\":%s,\"rdp_token\":",
                       ab_rdp_get_port(), ab_rdp_is_enabled() ? "true" : "false");
        ab_buf_append_json_str(&req, rdp_tok);
        ab_buf_append(&req, "}");
        int sc = 0;
        ab_phone_request(job->ip, job->port, "POST", "/api/pc/announce", job->phone_token, req.data, 3500, &sc, &resp);
        ab_buf_free(&req);
        ab_buf_free(&resp);
    }
    free(job);
    return 0;
}

static void trigger_announce_to_active_phone(void) {
    AnnounceJob *job = (AnnounceJob *)calloc(1, sizeof(AnnounceJob));
    if (!job) return;
    int ok = 0;
    EnterCriticalSection(&g_sess_cs);
    if (g_sess.connected && g_sess.ip[0] && g_sess.token[0] && g_sess.device_id[0]) {
        ab_strlcpy(job->ip, g_sess.ip, sizeof(job->ip));
        job->port = g_sess.port;
        ab_strlcpy(job->phone_token, g_sess.token, sizeof(job->phone_token));
        ab_strlcpy(job->device_id, g_sess.device_id, sizeof(job->device_id));
        ab_strlcpy(job->phone_name, g_sess.name, sizeof(job->phone_name));
        ok = 1;
    }
    LeaveCriticalSection(&g_sess_cs);
    if (!ok) {
        free(job);
        return;
    }
    HANDLE ht = (HANDLE)_beginthreadex(NULL, 0, bg_announce_proc, job, 0, NULL);
    if (ht) CloseHandle(ht);
    else free(job);
}

static void build_devices_json(AbBuf *out) {
    AbDevice list[AB_MAX_DEVICES];
    int n = ab_net_get_devices(list, AB_MAX_DEVICES);
    char active_id[96] = {0};
    char active_name[96] = {0};
    char active_ip[64] = {0};
    char active_model[96] = {0};
    int active_port = 0;
    int connected = 0;
    int pairing = 0;

    EnterCriticalSection(&g_sess_cs);
    connected = g_sess.connected;
    pairing = g_sess.pairing;
    ab_strlcpy(active_id, g_sess.device_id, sizeof(active_id));
    ab_strlcpy(active_name, g_sess.name, sizeof(active_name));
    ab_strlcpy(active_ip, g_sess.ip, sizeof(active_ip));
    ab_strlcpy(active_model, g_sess.model, sizeof(active_model));
    active_port = g_sess.port;
    LeaveCriticalSection(&g_sess_cs);

    ab_buf_appendf(out, "{\"ok\":true,\"connected\":%s,\"pairing\":%s,\"pc_name\":",
                   connected ? "true" : "false", pairing ? "true" : "false");
    ab_buf_append_json_str(out, g_pc_name);
    ab_buf_append(out, ",\"active\":{\"device_id\":");
    ab_buf_append_json_str(out, active_id);
    ab_buf_append(out, ",\"name\":");
    ab_buf_append_json_str(out, active_name);
    ab_buf_append(out, ",\"model\":");
    ab_buf_append_json_str(out, active_model);
    ab_buf_append(out, ",\"ip\":");
    ab_buf_append_json_str(out, active_ip);
    ab_buf_appendf(out, ",\"port\":%d},\"devices\":[", active_port);

    for (int i = 0; i < n; i++) {
        char tok[128];
        int has_trust = ab_load_trusted_token(g_appdata_dir, list[i].device_id, tok, sizeof(tok));
        if (i > 0) ab_buf_append(out, ",");
        ab_buf_append(out, "{\"device_id\":");
        ab_buf_append_json_str(out, list[i].device_id);
        ab_buf_append(out, ",\"name\":");
        ab_buf_append_json_str(out, list[i].name);
        ab_buf_append(out, ",\"model\":");
        ab_buf_append_json_str(out, list[i].model);
        ab_buf_append(out, ",\"ip\":");
        ab_buf_append_json_str(out, list[i].ip);
        ab_buf_appendf(out, ",\"port\":%d,\"battery\":%d,\"charging\":%s,\"paired\":%s}",
                       list[i].port, list[i].battery,
                       list[i].charging ? "true" : "false",
                       has_trust ? "true" : "false");
    }
    ab_buf_append(out, "]}");
}

static unsigned __stdcall handle_local_client(void *arg) {
    SOCKET s = (SOCKET)(uintptr_t)arg;
    DWORD to = 15000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to, sizeof(to));

    char *hbuf = (char *)malloc(16384);
    if (!hbuf) {
        closesocket(s);
        return 0;
    }
    size_t hread = 0;
    int hend = -1;
    while (hread < 16383) {
        int r = recv(s, hbuf + hread, (int)(16383 - hread), 0);
        if (r <= 0) break;
        hread += (size_t)r;
        hend = ab_find_header_end(hbuf, hread);
        if (hend >= 0) break;
    }
    if (hend < 0) {
        free(hbuf);
        closesocket(s);
        return 0;
    }
    hbuf[hend] = '\0';

    char *eol1 = strstr(hbuf, "\r\n");
    char req_line[2048] = {0};
    if (eol1) {
        size_t l = (size_t)(eol1 - hbuf);
        if (l >= sizeof(req_line)) l = sizeof(req_line) - 1;
        memcpy(req_line, hbuf, l);
    } else {
        ab_strlcpy(req_line, hbuf, sizeof(req_line));
    }

    char method[16], path[512], query[1536];
    if (!ab_parse_http_request_line(req_line, method, sizeof(method), path, sizeof(path), query, sizeof(query))) {
        send_json(s, 400, "{\"ok\":false,\"error\":\"Malformed request\"}");
        free(hbuf);
        closesocket(s);
        return 0;
    }

    const char *headers_block = eol1 ? (eol1 + 2) : "";
    int is_post = (strcmp(method, "POST") == 0);
    int is_upload = is_post && (strcmp(path, "/api/phone/upload") == 0);
    int is_download = (!is_post) && (strcmp(path, "/api/phone/download") == 0);

    if (strncmp(path, "/api/", 5) == 0 && !check_local_csrf(headers_block, is_post)) {
        send_json(s, 403, "{\"ok\":false,\"error\":\"Forbidden local origin\"}");
        free(hbuf);
        closesocket(s);
        return 0;
    }

    char cl_str[32] = {0};
    uint64_t content_len = 0;
    if (ab_get_http_header(headers_block, "Content-Length", cl_str, sizeof(cl_str))) {
        content_len = (uint64_t)_atoi64(cl_str);
    }
    const char *init_ptr = hbuf + hend + 4;
    int init_len = (int)(hread - (size_t)(hend + 4));

    /* Static UI assets */
    if (!is_post && (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0)) {
        send_http_response(s, 200, "OK", "text/html; charset=utf-8", ASSET_INDEX_HTML, sizeof(ASSET_INDEX_HTML) - 1);
        free(hbuf);
        closesocket(s);
        return 0;
    }
    if (!is_post && strcmp(path, "/styles.css") == 0) {
        send_http_response(s, 200, "OK", "text/css; charset=utf-8", ASSET_STYLES_CSS, sizeof(ASSET_STYLES_CSS) - 1);
        free(hbuf);
        closesocket(s);
        return 0;
    }
    if (!is_post && strcmp(path, "/app.js") == 0) {
        send_http_response(s, 200, "OK", "application/javascript; charset=utf-8", ASSET_APP_JS, sizeof(ASSET_APP_JS) - 1);
        free(hbuf);
        closesocket(s);
        return 0;
    }

    /* Streaming upload from Windows Explorer drop directly to Phone */
    if (is_upload) {
        char ip[64], tok[128];
        int port = 0;
        if (get_active_conn(ip, sizeof(ip), &port, tok, sizeof(tok), NULL, 0) != 2) {
            send_json(s, 400, "{\"ok\":false,\"error\":\"Phone not connected\"}");
            free(hbuf);
            closesocket(s);
            return 0;
        }
        char dir[1024] = {0}, name[260] = {0};
        ab_get_query_param(query, "dir", dir, sizeof(dir));
        ab_get_query_param(query, "name", name, sizeof(name));
        AbBuf resp;
        ab_buf_init(&resp, 512);
        int ok = ab_proxy_browser_upload_to_phone(s, init_ptr, init_len, content_len,
                                                  ip, port, tok, dir, name, &resp);
        send_json(s, ok ? 200 : 502, resp.data);
        ab_buf_free(&resp);
        free(hbuf);
        closesocket(s);
        return 0;
    }

    /* Streaming download proxy (previews & Chromium DownloadURL drag-out) */
    if (is_download) {
        char ip[64], tok[128];
        int port = 0;
        if (get_active_conn(ip, sizeof(ip), &port, tok, sizeof(tok), NULL, 0) != 2) {
            send_json(s, 400, "{\"ok\":false,\"error\":\"Phone not connected\"}");
            free(hbuf);
            closesocket(s);
            return 0;
        }
        char ppath[1024] = {0}, range_hdr[128] = {0};
        ab_get_query_param(query, "path", ppath, sizeof(ppath));
        ab_get_http_header(headers_block, "Range", range_hdr, sizeof(range_hdr));
        if (!ab_proxy_phone_download_to_browser(s, ip, port, tok, ppath, range_hdr, strcmp(method, "HEAD") == 0)) {
            send_json(s, 502, "{\"ok\":false,\"error\":\"Failed downloading from phone\"}");
        }
        free(hbuf);
        closesocket(s);
        return 0;
    }

    /* Read normal JSON body if POST */
    AbBuf body;
    ab_buf_init(&body, 512);
    if (is_post && content_len > 0 && content_len <= 1024 * 1024) {
        int take = (uint64_t)init_len > content_len ? (int)content_len : init_len;
        if (take > 0) ab_buf_append_n(&body, init_ptr, (size_t)take);
        char tmp[4096];
        while (body.len < (size_t)content_len) {
            int want = (int)(content_len - body.len);
            if (want > (int)sizeof(tmp)) want = (int)sizeof(tmp);
            int r = recv(s, tmp, want, 0);
            if (r <= 0) break;
            ab_buf_append_n(&body, tmp, (size_t)r);
        }
    }
    free(hbuf);

    AbBuf out;
    ab_buf_init(&out, 1024);
    int out_code = 200;

    if (!is_post && strcmp(path, "/api/devices") == 0) {
        build_devices_json(&out);
    } else if (is_post && strcmp(path, "/api/devices/scan") == 0) {
        ab_net_scan_lan(AB_HTTP_PORT_DEFAULT);
        build_devices_json(&out);
    } else if (is_post && strcmp(path, "/api/devices/probe") == 0) {
        char ip[64] = {0};
        int port = AB_HTTP_PORT_DEFAULT;
        ab_json_get_str(body.data, "ip", ip, sizeof(ip));
        ab_json_get_int(body.data, "port", &port);
        if (port <= 0 || port > 65535) port = AB_HTTP_PORT_DEFAULT;
        if (ip[0] && ab_net_probe_ip(ip, port, 1)) {
            build_devices_json(&out);
        } else {
            out_code = 404;
            ab_buf_append(&out, "{\"ok\":false,\"error\":\"No AirBridge phone found at that IP/port\"}");
        }
    } else if (is_post && strcmp(path, "/api/connect") == 0) {
        char did[96] = {0}, name[96] = {0}, model[96] = {0}, ip[64] = {0};
        int port = AB_HTTP_PORT_DEFAULT;
        ab_json_get_str(body.data, "device_id", did, sizeof(did));
        ab_json_get_str(body.data, "name", name, sizeof(name));
        ab_json_get_str(body.data, "model", model, sizeof(model));
        ab_json_get_str(body.data, "ip", ip, sizeof(ip));
        ab_json_get_int(body.data, "port", &port);

        if (!did[0] || !ip[0]) {
            out_code = 400;
            ab_buf_append(&out, "{\"ok\":false,\"error\":\"device_id and ip required\"}");
        } else {
            char tok[128] = {0};
            int trusted = ab_load_trusted_token(g_appdata_dir, did, tok, sizeof(tok));
            int already_ok = 0;
            if (trusted) {
                AbBuf st_resp;
                ab_buf_init(&st_resp, 512);
                int st_code = 0;
                if (ab_phone_request(ip, port, "GET", "/api/status", tok, NULL, 3000, &st_code, &st_resp) && st_code == 200) {
                    already_ok = 1;
                } else if (st_code == 401) {
                    ab_remove_trusted_token(g_appdata_dir, did);
                }
                ab_buf_free(&st_resp);
            }
            if (already_ok) {
                EnterCriticalSection(&g_sess_cs);
                g_sess.connected = 1;
                g_sess.pairing = 0;
                ab_strlcpy(g_sess.device_id, did, sizeof(g_sess.device_id));
                ab_strlcpy(g_sess.name, name, sizeof(g_sess.name));
                ab_strlcpy(g_sess.model, model, sizeof(g_sess.model));
                ab_strlcpy(g_sess.ip, ip, sizeof(g_sess.ip));
                g_sess.port = port;
                ab_strlcpy(g_sess.token, tok, sizeof(g_sess.token));
                LeaveCriticalSection(&g_sess_cs);
                trigger_announce_to_active_phone();
                ab_buf_append(&out, "{\"ok\":true,\"connected\":true,\"pairing\":false}");
            } else {
                AbBuf preq, presp;
                ab_buf_init(&preq, 256);
                ab_buf_init(&presp, 512);
                ab_buf_append(&preq, "{\"client_id\":");
                ab_buf_append_json_str(&preq, g_client_id);
                ab_buf_append(&preq, ",\"pc_name\":");
                ab_buf_append_json_str(&preq, g_pc_name);
                ab_buf_append(&preq, "}");

                int pcode = 0;
                if (ab_phone_request(ip, port, "POST", "/api/pair/request", NULL, preq.data, 4000, &pcode, &presp) && pcode == 200) {
                    char pstatus[32] = {0}, new_tok[128] = {0};
                    ab_json_get_str(presp.data, "status", pstatus, sizeof(pstatus));
                    ab_json_get_str(presp.data, "token", new_tok, sizeof(new_tok));
                    if (strcmp(pstatus, "approved") == 0 && new_tok[0]) {
                        ab_save_trusted_token(g_appdata_dir, did, name, new_tok);
                        EnterCriticalSection(&g_sess_cs);
                        g_sess.connected = 1;
                        g_sess.pairing = 0;
                        ab_strlcpy(g_sess.device_id, did, sizeof(g_sess.device_id));
                        ab_strlcpy(g_sess.name, name, sizeof(g_sess.name));
                        ab_strlcpy(g_sess.model, model, sizeof(g_sess.model));
                        ab_strlcpy(g_sess.ip, ip, sizeof(g_sess.ip));
                        g_sess.port = port;
                        ab_strlcpy(g_sess.token, new_tok, sizeof(g_sess.token));
                        LeaveCriticalSection(&g_sess_cs);
                        trigger_announce_to_active_phone();
                        ab_buf_append(&out, "{\"ok\":true,\"connected\":true,\"pairing\":false}");
                    } else {
                        EnterCriticalSection(&g_sess_cs);
                        g_sess.connected = 0;
                        g_sess.pairing = 1;
                        ab_strlcpy(g_sess.device_id, did, sizeof(g_sess.device_id));
                        ab_strlcpy(g_sess.name, name, sizeof(g_sess.name));
                        ab_strlcpy(g_sess.model, model, sizeof(g_sess.model));
                        ab_strlcpy(g_sess.ip, ip, sizeof(g_sess.ip));
                        g_sess.port = port;
                        g_sess.token[0] = '\0';
                        LeaveCriticalSection(&g_sess_cs);
                        ab_buf_append(&out, "{\"ok\":true,\"connected\":false,\"pairing\":true,\"status\":\"pending\"}");
                    }
                } else {
                    out_code = 502;
                    ab_buf_append(&out, "{\"ok\":false,\"error\":\"Phone unreachable on Wi-Fi\"}");
                }
                ab_buf_free(&preq);
                ab_buf_free(&presp);
            }
        }
    } else if (!is_post && strcmp(path, "/api/pair/poll") == 0) {
        char ip[64], did[96];
        int port = 0;
        int st = get_active_conn(ip, sizeof(ip), &port, NULL, 0, did, sizeof(did));
        if (st == 2) {
            ab_buf_append(&out, "{\"ok\":true,\"status\":\"approved\",\"connected\":true}");
        } else if (st == 1) {
            char enc_cid[256], pq[300];
            ab_url_encode(g_client_id, enc_cid, sizeof(enc_cid));
            snprintf(pq, sizeof(pq), "/api/pair/poll?client_id=%s", enc_cid);
            AbBuf presp;
            ab_buf_init(&presp, 512);
            int pcode = 0;
            if (ab_phone_request(ip, port, "GET", pq, NULL, NULL, 3000, &pcode, &presp) && pcode == 200) {
                char pstatus[32] = {0}, tok[128] = {0};
                ab_json_get_str(presp.data, "status", pstatus, sizeof(pstatus));
                ab_json_get_str(presp.data, "token", tok, sizeof(tok));
                if (strcmp(pstatus, "approved") == 0 && tok[0]) {
                    EnterCriticalSection(&g_sess_cs);
                    ab_save_trusted_token(g_appdata_dir, g_sess.device_id, g_sess.name, tok);
                    g_sess.connected = 1;
                    g_sess.pairing = 0;
                    ab_strlcpy(g_sess.token, tok, sizeof(g_sess.token));
                    LeaveCriticalSection(&g_sess_cs);
                    trigger_announce_to_active_phone();
                } else if (strcmp(pstatus, "denied") == 0) {
                    EnterCriticalSection(&g_sess_cs);
                    g_sess.pairing = 0;
                    LeaveCriticalSection(&g_sess_cs);
                }
                ab_buf_append(&out, presp.data);
            } else {
                ab_buf_append(&out, "{\"ok\":false,\"status\":\"unreachable\"}");
            }
            ab_buf_free(&presp);
        } else {
            ab_buf_append(&out, "{\"ok\":false,\"status\":\"idle\"}");
        }
    } else if (is_post && strcmp(path, "/api/pair/pin") == 0) {
        char pin[32] = {0}, ip[64], did[96];
        int port = 0;
        ab_json_get_str(body.data, "pin", pin, sizeof(pin));
        if (get_active_conn(ip, sizeof(ip), &port, NULL, 0, did, sizeof(did)) == 0) {
            out_code = 400;
            ab_buf_append(&out, "{\"ok\":false,\"error\":\"Select a phone first\"}");
        } else {
            AbBuf preq, presp;
            ab_buf_init(&preq, 256);
            ab_buf_init(&presp, 512);
            ab_buf_append(&preq, "{\"client_id\":");
            ab_buf_append_json_str(&preq, g_client_id);
            ab_buf_append(&preq, ",\"pc_name\":");
            ab_buf_append_json_str(&preq, g_pc_name);
            ab_buf_append(&preq, ",\"pin\":");
            ab_buf_append_json_str(&preq, pin);
            ab_buf_append(&preq, "}");
            int pcode = 0;
            if (ab_phone_request(ip, port, "POST", "/api/pair/pin", NULL, preq.data, 4000, &pcode, &presp) && pcode == 200) {
                char tok[128] = {0};
                ab_json_get_str(presp.data, "token", tok, sizeof(tok));
                if (tok[0]) {
                    EnterCriticalSection(&g_sess_cs);
                    ab_save_trusted_token(g_appdata_dir, g_sess.device_id, g_sess.name, tok);
                    g_sess.connected = 1;
                    g_sess.pairing = 0;
                    ab_strlcpy(g_sess.token, tok, sizeof(g_sess.token));
                    LeaveCriticalSection(&g_sess_cs);
                    trigger_announce_to_active_phone();
                    ab_buf_append(&out, "{\"ok\":true,\"connected\":true}");
                } else {
                    out_code = 403;
                    ab_buf_append(&out, "{\"ok\":false,\"error\":\"Invalid PIN\"}");
                }
            } else {
                out_code = pcode ? pcode : 502;
                ab_buf_append(&out, presp.len ? presp.data : "{\"ok\":false,\"error\":\"Invalid pairing PIN\"}");
            }
            ab_buf_free(&preq);
            ab_buf_free(&presp);
        }
    } else if (is_post && strcmp(path, "/api/disconnect") == 0) {
        EnterCriticalSection(&g_sess_cs);
        g_sess.connected = 0;
        g_sess.pairing = 0;
        g_sess.token[0] = '\0';
        LeaveCriticalSection(&g_sess_cs);
        ab_buf_append(&out, "{\"ok\":true}");
    } else if (is_post && strcmp(path, "/api/forget") == 0) {
        EnterCriticalSection(&g_sess_cs);
        ab_remove_trusted_token(g_appdata_dir, g_sess.device_id);
        g_sess.connected = 0;
        g_sess.pairing = 0;
        g_sess.token[0] = '\0';
        LeaveCriticalSection(&g_sess_cs);
        ab_buf_append(&out, "{\"ok\":true}");
    } else if (!is_post && strcmp(path, "/api/pc/files") == 0) {
        char ppath[1024] = {0};
        ab_get_query_param(query, "path", ppath, sizeof(ppath));
        ab_list_pc_dir_json(ppath, &out);
    } else if (is_post && strcmp(path, "/api/pc/mkdir") == 0) {
        char ppath[1024] = {0}, name[256] = {0};
        ab_json_get_str(body.data, "path", ppath, sizeof(ppath));
        ab_json_get_str(body.data, "name", name, sizeof(name));
        ab_pc_mkdir_json(ppath, name, &out);
    } else if (is_post && strcmp(path, "/api/pc/open") == 0) {
        char ppath[1024] = {0};
        ab_json_get_str(body.data, "path", ppath, sizeof(ppath));
        int ok = ab_pc_open_path(ppath);
        ab_buf_append(&out, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"Cannot open path\"}");
    } else if (!is_post && strcmp(path, "/api/transfer/status") == 0) {
        AbTransferStatus st;
        ab_net_get_transfer_status(&st);
        ab_buf_appendf(&out, "{\"ok\":true,\"active\":%s,\"direction\":", st.active ? "true" : "false");
        ab_buf_append_json_str(&out, st.direction);
        ab_buf_append(&out, ",\"file_name\":");
        ab_buf_append_json_str(&out, st.file_name);
        ab_buf_appendf(&out, ",\"bytes_done\":%llu,\"bytes_total\":%llu,\"xfer_ok\":%s,\"message\":",
                       (unsigned long long)st.bytes_done,
                       (unsigned long long)st.bytes_total,
                       st.ok ? "true" : "false");
        ab_buf_append_json_str(&out, st.message);
        ab_buf_append(&out, "}");
    } else if (is_post && (strcmp(path, "/api/transfer/to-pc") == 0 || strcmp(path, "/api/transfer/to-phone") == 0)) {
        char ip[64], tok[128];
        int port = 0;
        if (get_active_conn(ip, sizeof(ip), &port, tok, sizeof(tok), NULL, 0) != 2) {
            out_code = 400;
            ab_buf_append(&out, "{\"ok\":false,\"error\":\"Connect to phone first\"}");
        } else {
            BgTransferJob *job = (BgTransferJob *)calloc(1, sizeof(BgTransferJob));
            if (!job) {
                out_code = 500;
                ab_buf_append(&out, "{\"ok\":false,\"error\":\"Out of memory\"}");
            } else {
                ab_strlcpy(job->ip, ip, sizeof(job->ip));
                job->port = port;
                ab_strlcpy(job->token, tok, sizeof(job->token));
                if (strcmp(path, "/api/transfer/to-pc") == 0) {
                    job->to_phone = 0;
                    ab_json_get_str(body.data, "phone_path", job->src_path, sizeof(job->src_path));
                    ab_json_get_str(body.data, "pc_dir", job->dst_dir, sizeof(job->dst_dir));
                    ab_json_get_str(body.data, "file_name", job->file_name, sizeof(job->file_name));
                    if (!job->dst_dir[0]) ab_get_pc_quick_dir("downloads", job->dst_dir, sizeof(job->dst_dir));
                    if (strcmp(job->dst_dir, "desktop") == 0) ab_get_pc_quick_dir("desktop", job->dst_dir, sizeof(job->dst_dir));
                    else if (strcmp(job->dst_dir, "downloads") == 0) ab_get_pc_quick_dir("downloads", job->dst_dir, sizeof(job->dst_dir));
                } else {
                    job->to_phone = 1;
                    ab_json_get_str(body.data, "pc_path", job->src_path, sizeof(job->src_path));
                    ab_json_get_str(body.data, "phone_dir", job->dst_dir, sizeof(job->dst_dir));
                }
                HANDLE ht = (HANDLE)_beginthreadex(NULL, 0, bg_transfer_proc, job, 0, NULL);
                if (ht) {
                    CloseHandle(ht);
                    ab_buf_append(&out, "{\"ok\":true,\"started\":true}");
                } else {
                    free(job);
                    out_code = 500;
                    ab_buf_append(&out, "{\"ok\":false,\"error\":\"Failed starting transfer\"}");
                }
            }
        }
    } else if (is_post && strcmp(path, "/api/clipboard/push") == 0) {
        char ip[64], tok[128];
        int port = 0;
        if (get_active_conn(ip, sizeof(ip), &port, tok, sizeof(tok), NULL, 0) != 2) {
            out_code = 400;
            ab_buf_append(&out, "{\"ok\":false,\"error\":\"Phone not connected\"}");
        } else {
            AbBuf clip;
            ab_buf_init(&clip, 512);
            ab_get_clipboard_utf8(&clip);
            AbBuf req, resp;
            ab_buf_init(&req, clip.len + 32);
            ab_buf_init(&resp, 256);
            ab_buf_append(&req, "{\"text\":");
            ab_buf_append_json_str(&req, clip.data);
            ab_buf_append(&req, "}");
            int pcode = 0;
            if (ab_phone_request(ip, port, "POST", "/api/clipboard", tok, req.data, 4000, &pcode, &resp) && pcode == 200) {
                ab_buf_append(&out, "{\"ok\":true,\"text\":");
                ab_buf_append_json_str(&out, clip.data);
                ab_buf_append(&out, "}");
            } else {
                out_code = 502;
                ab_buf_append(&out, "{\"ok\":false,\"error\":\"Failed sending clipboard to phone\"}");
            }
            ab_buf_free(&clip);
            ab_buf_free(&req);
            ab_buf_free(&resp);
        }
    } else if (is_post && strcmp(path, "/api/clipboard/pull") == 0) {
        char ip[64], tok[128];
        int port = 0;
        if (get_active_conn(ip, sizeof(ip), &port, tok, sizeof(tok), NULL, 0) != 2) {
            out_code = 400;
            ab_buf_append(&out, "{\"ok\":false,\"error\":\"Phone not connected\"}");
        } else {
            AbBuf resp;
            ab_buf_init(&resp, 512);
            int pcode = 0;
            if (ab_phone_request(ip, port, "GET", "/api/clipboard", tok, NULL, 4000, &pcode, &resp) && pcode == 200) {
                char *txt = (char *)malloc(resp.len + 16);
                if (txt) {
                    txt[0] = '\0';
                    ab_json_get_str(resp.data, "text", txt, resp.len + 16);
                    ab_set_clipboard_utf8(txt);
                    ab_buf_append(&out, "{\"ok\":true,\"text\":");
                    ab_buf_append_json_str(&out, txt);
                    ab_buf_append(&out, "}");
                    free(txt);
                }
            } else {
                out_code = 502;
                ab_buf_append(&out, "{\"ok\":false,\"error\":\"Failed reading phone clipboard\"}");
            }
            ab_buf_free(&resp);
        }
    } else if (!is_post && strcmp(path, "/api/rdp/status") == 0) {
        ab_rdp_build_status_json(&out);
    } else if (is_post && strcmp(path, "/api/rdp/toggle") == 0) {
        int enabled = 1;
        ab_json_get_bool(body.data, "enabled", &enabled);
        ab_rdp_set_enabled(enabled);
        ab_rdp_build_status_json(&out);
    } else if (is_post && strcmp(path, "/api/rdp/pin/rotate") == 0) {
        ab_rdp_rotate_pin();
        ab_rdp_build_status_json(&out);
    } else if (is_post && strcmp(path, "/api/rdp/pair/resolve") == 0) {
        char did[96] = {0};
        int approve = 0;
        ab_json_get_str(body.data, "device_id", did, sizeof(did));
        ab_json_get_bool(body.data, "approve", &approve);
        ab_rdp_resolve_pending(did, approve);
        ab_rdp_build_status_json(&out);
    } else if (is_post && strcmp(path, "/api/rdp/disconnect") == 0) {
        ab_rdp_disconnect_active();
        ab_rdp_build_status_json(&out);
    } else if (is_post && strcmp(path, "/api/rdp/unpair-all") == 0) {
        ab_rdp_unpair_all();
        ab_rdp_build_status_json(&out);
    } else if (strncmp(path, "/api/phone/", 11) == 0) {
        char ip[64], tok[128];
        int port = 0;
        if (get_active_conn(ip, sizeof(ip), &port, tok, sizeof(tok), NULL, 0) != 2) {
            out_code = 400;
            ab_buf_append(&out, "{\"ok\":false,\"error\":\"Phone not connected\"}");
        } else {
            char target_uri[2048];
            if (query[0]) {
                snprintf(target_uri, sizeof(target_uri), "/api/%s?%s", path + 11, query);
            } else {
                snprintf(target_uri, sizeof(target_uri), "/api/%s", path + 11);
            }
            int pcode = 0;
            if (ab_phone_request(ip, port, method, target_uri, tok, is_post ? body.data : NULL, 8000, &pcode, &out)) {
                out_code = pcode ? pcode : 200;
                if (pcode == 401) {
                    EnterCriticalSection(&g_sess_cs);
                    g_sess.connected = 0;
                    LeaveCriticalSection(&g_sess_cs);
                }
            } else {
                out_code = 502;
                ab_buf_append(&out, "{\"ok\":false,\"error\":\"Phone connection lost\"}");
            }
        }
    } else {
        out_code = 404;
        ab_buf_append(&out, "{\"ok\":false,\"error\":\"Unknown endpoint\"}");
    }

    send_json(s, out_code, out.data);
    ab_buf_free(&body);
    ab_buf_free(&out);
    closesocket(s);
    return 0;
}

static unsigned __stdcall local_server_proc(void *arg) {
    SOCKET srv = (SOCKET)(uintptr_t)arg;
    while (g_running) {
        SOCKET c = accept(srv, NULL, NULL);
        if (c == INVALID_SOCKET) {
            if (!g_running) break;
            continue;
        }
        HANDLE ht = (HANDLE)_beginthreadex(NULL, 0, handle_local_client, (void *)(uintptr_t)c, 0, NULL);
        if (ht) CloseHandle(ht);
        else closesocket(c);
    }
    return 0;
}

static int find_desktop_browser(char *out_path, size_t sz) {
    const char *candidates[] = {
        "%ProgramFiles(x86)%\\Microsoft\\Edge\\Application\\msedge.exe",
        "%ProgramFiles%\\Microsoft\\Edge\\Application\\msedge.exe",
        "%LocalAppData%\\Microsoft\\Edge\\Application\\msedge.exe",
        "%ProgramFiles%\\Google\\Chrome\\Application\\chrome.exe",
        "%ProgramFiles(x86)%\\Google\\Chrome\\Application\\chrome.exe",
        "%LocalAppData%\\Google\\Chrome\\Application\\chrome.exe",
        "%ProgramFiles%\\BraveSoftware\\Brave-Browser\\Application\\brave.exe",
        "%LocalAppData%\\BraveSoftware\\Brave-Browser\\Application\\brave.exe"
    };
    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        char expanded[MAX_PATH];
        ExpandEnvironmentStringsA(candidates[i], expanded, MAX_PATH);
        if (GetFileAttributesA(expanded) != INVALID_FILE_ATTRIBUTES) {
            ab_strlcpy(out_path, expanded, sz);
            return 1;
        }
    }
    return 0;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    (void)hInstance;
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    HANDLE hMutex = CreateMutexA(NULL, TRUE, "AirBridge_PC_SingleInstance_v1");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxA(NULL, "AirBridge PC is already running.", "AirBridge PC", MB_OK | MB_ICONINFORMATION);
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    InitializeCriticalSection(&g_sess_cs);
    ab_init_appdata(g_appdata_dir, sizeof(g_appdata_dir));
    ab_get_pc_name(g_pc_name, sizeof(g_pc_name));
    ab_get_or_create_client_id(g_appdata_dir, g_client_id, sizeof(g_client_id));

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        MessageBoxA(NULL, "Failed to start Windows networking (Winsock2).", "AirBridge Error", MB_OK | MB_ICONERROR);
        return 1;
    }

    ab_rdp_init(g_appdata_dir, g_client_id, g_pc_name);
    ab_net_set_pc_info(g_client_id, g_pc_name);
    ab_net_init();

    SOCKET srv = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (srv == INVALID_SOCKET) {
        ab_net_shutdown();
        ab_rdp_shutdown();
        WSACleanup();
        return 1;
    }
    BOOL opt = TRUE;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));

    struct sockaddr_in sin;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_addr.s_addr = inet_addr("127.0.0.1");
    sin.sin_port = htons((unsigned short)g_local_port);
    if (bind(srv, (struct sockaddr *)&sin, sizeof(sin)) != 0) {
        sin.sin_port = htons(0);
        if (bind(srv, (struct sockaddr *)&sin, sizeof(sin)) != 0) {
            closesocket(srv);
            ab_net_shutdown();
            ab_rdp_shutdown();
            WSACleanup();
            return 1;
        }
    }
    int slen = sizeof(sin);
    if (getsockname(srv, (struct sockaddr *)&sin, &slen) == 0) {
        g_local_port = ntohs(sin.sin_port);
    }
    if (listen(srv, 32) != 0) {
        closesocket(srv);
        ab_net_shutdown();
        ab_rdp_shutdown();
        WSACleanup();
        return 1;
    }

    HANDLE hServer = (HANDLE)_beginthreadex(NULL, 0, local_server_proc, (void *)(uintptr_t)srv, 0, NULL);

    char url[128];
    snprintf(url, sizeof(url), "http://127.0.0.1:%d/", g_local_port);

    char browser[MAX_PATH];
    if (find_desktop_browser(browser, sizeof(browser))) {
        char prof_dir[MAX_PATH];
        snprintf(prof_dir, sizeof(prof_dir), "%s\\WebProfile", g_appdata_dir);
        CreateDirectoryA(prof_dir, NULL);

        char cmdline[1024];
        snprintf(cmdline, sizeof(cmdline),
                 "\"%s\" --app=\"%s\" --user-data-dir=\"%s\" --window-size=1320,840",
                 browser, url, prof_dir);

        STARTUPINFOA si;
        PROCESS_INFORMATION pi;
        memset(&si, 0, sizeof(si));
        si.cb = sizeof(si);
        memset(&pi, 0, sizeof(pi));
        if (CreateProcessA(NULL, cmdline, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, INFINITE);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
        } else {
            ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
            MessageBoxA(NULL, "AirBridge PC is running in your browser.\nClick OK after you finish using AirBridge.", "AirBridge PC", MB_OK | MB_ICONINFORMATION);
        }
    } else {
        ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
        MessageBoxA(NULL, "AirBridge PC is running in your browser.\nClick OK after you finish using AirBridge.", "AirBridge PC", MB_OK | MB_ICONINFORMATION);
    }

    g_running = 0;
    closesocket(srv);
    if (hServer) {
        WaitForSingleObject(hServer, 1500);
        CloseHandle(hServer);
    }
    ab_net_shutdown();
    ab_rdp_shutdown();
    WSACleanup();
    DeleteCriticalSection(&g_sess_cs);
    if (hMutex) CloseHandle(hMutex);
    return 0;
}
