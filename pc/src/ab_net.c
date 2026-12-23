#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ab_net.h"
#include "ab_win_sys.h"
#include "ab_rdp.h"

static CRITICAL_SECTION g_dev_cs;
static AbDevice g_devices[AB_MAX_DEVICES];
static int g_dev_count = 0;

static char g_net_pc_id[96] = {0};
static char g_net_pc_name[128] = {0};

static CRITICAL_SECTION g_xfer_cs;
static AbTransferStatus g_xfer = {0};

static volatile int g_net_running = 0;
static SOCKET g_udp_sock = INVALID_SOCKET;
static HANDLE g_udp_thread = NULL;

static void set_xfer_start(const char *dir, const char *name, uint64_t total) {
    EnterCriticalSection(&g_xfer_cs);
    g_xfer.active = 1;
    ab_strlcpy(g_xfer.direction, dir, sizeof(g_xfer.direction));
    ab_strlcpy(g_xfer.file_name, name, sizeof(g_xfer.file_name));
    g_xfer.bytes_done = 0;
    g_xfer.bytes_total = total;
    g_xfer.ok = 1;
    g_xfer.message[0] = '\0';
    LeaveCriticalSection(&g_xfer_cs);
}

static void set_xfer_progress(uint64_t done, uint64_t total) {
    EnterCriticalSection(&g_xfer_cs);
    g_xfer.bytes_done = done;
    if (total > 0) g_xfer.bytes_total = total;
    LeaveCriticalSection(&g_xfer_cs);
}

static void set_xfer_done(int ok, const char *msg) {
    EnterCriticalSection(&g_xfer_cs);
    g_xfer.active = 0;
    g_xfer.ok = ok;
    ab_strlcpy(g_xfer.message, msg ? msg : "", sizeof(g_xfer.message));
    LeaveCriticalSection(&g_xfer_cs);
}

void ab_net_get_transfer_status(AbTransferStatus *out) {
    if (!out) return;
    EnterCriticalSection(&g_xfer_cs);
    *out = g_xfer;
    LeaveCriticalSection(&g_xfer_cs);
}

static void record_beacon(const char *json, const char *sender_ip, int manual_pin) {
    AbDevice dev;
    if (!ab_parse_beacon_json(json, sender_ip, &dev)) return;
    dev.manual_pinned = manual_pin ? 1 : 0;
    int64_t now = ab_now_ms();
    EnterCriticalSection(&g_dev_cs);
    ab_upsert_device(g_devices, &g_dev_count, AB_MAX_DEVICES, &dev, now);
    LeaveCriticalSection(&g_dev_cs);
}

void ab_net_set_pc_info(const char *pc_id, const char *pc_name) {
    ab_strlcpy(g_net_pc_id, pc_id ? pc_id : "", sizeof(g_net_pc_id));
    ab_strlcpy(g_net_pc_name, pc_name ? pc_name : "Windows PC", sizeof(g_net_pc_name));
}

static void build_pc_beacon(AbBuf *out) {
    ab_buf_append(out, "{\"proto\":\"airbridge-pc/1\",\"pc_id\":");
    ab_buf_append_json_str(out, g_net_pc_id);
    ab_buf_append(out, ",\"pc_name\":");
    ab_buf_append_json_str(out, g_net_pc_name[0] ? g_net_pc_name : "Windows PC");
    ab_buf_appendf(out, ",\"rdp_port\":%d,\"rdp_enabled\":%s}",
                   ab_rdp_get_port(), ab_rdp_is_enabled() ? "true" : "false");
}

static void broadcast_pc_beacon(void) {
    if (g_udp_sock == INVALID_SOCKET || !g_net_pc_id[0] || !ab_rdp_is_enabled()) return;
    AbBuf msg;
    ab_buf_init(&msg, 256);
    build_pc_beacon(&msg);

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port = htons(AB_DISCOVERY_PORT);
    dst.sin_addr.s_addr = INADDR_BROADCAST;
    sendto(g_udp_sock, msg.data, (int)msg.len, 0, (struct sockaddr *)&dst, sizeof(dst));

    AbNetIface ifaces[16];
    int n = ab_get_ipv4_ifaces(ifaces, 16);
    for (int i = 0; i < n; i++) {
        dst.sin_addr.s_addr = ifaces[i].bcast_net_order;
        sendto(g_udp_sock, msg.data, (int)msg.len, 0, (struct sockaddr *)&dst, sizeof(dst));
    }
    ab_buf_free(&msg);
}

static unsigned __stdcall udp_listen_proc(void *arg) {
    (void)arg;
    char buf[2048];
    int64_t last_probe = 0;

    while (g_net_running) {
        int64_t now = ab_now_ms();
        if (now - last_probe >= 2200) {
            ab_net_send_discover();
            broadcast_pc_beacon();
            last_probe = now;
        }

        struct sockaddr_in from;
        int from_len = sizeof(from);
        int r = recvfrom(g_udp_sock, buf, sizeof(buf) - 1, 0, (struct sockaddr *)&from, &from_len);
        if (r > 0) {
            buf[r] = '\0';
            if (strstr(buf, "AIRBRIDGE_DISCOVER_PC") != NULL) {
                if (g_net_pc_id[0] && ab_rdp_is_enabled()) {
                    AbBuf reply;
                    ab_buf_init(&reply, 256);
                    build_pc_beacon(&reply);
                    sendto(g_udp_sock, reply.data, (int)reply.len, 0, (struct sockaddr *)&from, from_len);
                    ab_buf_free(&reply);
                }
            } else {
                char sender_ip[64] = {0};
                inet_ntop(AF_INET, &from.sin_addr, sender_ip, sizeof(sender_ip));
                record_beacon(buf, sender_ip, 0);
            }
        }
    }
    return 0;
}

void ab_net_init(void) {
    InitializeCriticalSection(&g_dev_cs);
    InitializeCriticalSection(&g_xfer_cs);
    memset(&g_xfer, 0, sizeof(g_xfer));
    g_net_running = 1;

    g_udp_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_udp_sock != INVALID_SOCKET) {
        BOOL opt = TRUE;
        setsockopt(g_udp_sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));
        setsockopt(g_udp_sock, SOL_SOCKET, SO_BROADCAST, (const char *)&opt, sizeof(opt));
        DWORD rcv_to = 500;
        setsockopt(g_udp_sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&rcv_to, sizeof(rcv_to));

        struct sockaddr_in sin;
        memset(&sin, 0, sizeof(sin));
        sin.sin_family = AF_INET;
        sin.sin_addr.s_addr = INADDR_ANY;
        sin.sin_port = htons(AB_DISCOVERY_PORT);
        if (bind(g_udp_sock, (struct sockaddr *)&sin, sizeof(sin)) != 0) {
            /* Bind ephemeral UDP port if 47820 is already held by another process */
            sin.sin_port = htons(0);
            bind(g_udp_sock, (struct sockaddr *)&sin, sizeof(sin));
        }
        g_udp_thread = (HANDLE)_beginthreadex(NULL, 0, udp_listen_proc, NULL, 0, NULL);
    }
}

void ab_net_shutdown(void) {
    g_net_running = 0;
    if (g_udp_sock != INVALID_SOCKET) {
        closesocket(g_udp_sock);
        g_udp_sock = INVALID_SOCKET;
    }
    if (g_udp_thread) {
        WaitForSingleObject(g_udp_thread, 1500);
        CloseHandle(g_udp_thread);
        g_udp_thread = NULL;
    }
    DeleteCriticalSection(&g_dev_cs);
    DeleteCriticalSection(&g_xfer_cs);
}

void ab_net_send_discover(void) {
    if (g_udp_sock == INVALID_SOCKET) return;
    static const char probe[] = "AIRBRIDGE_DISCOVER";

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port = htons(AB_DISCOVERY_PORT);
    dst.sin_addr.s_addr = INADDR_BROADCAST;
    sendto(g_udp_sock, probe, (int)sizeof(probe) - 1, 0, (struct sockaddr *)&dst, sizeof(dst));

    AbNetIface ifaces[16];
    int n = ab_get_ipv4_ifaces(ifaces, 16);
    for (int i = 0; i < n; i++) {
        dst.sin_addr.s_addr = ifaces[i].bcast_net_order;
        sendto(g_udp_sock, probe, (int)sizeof(probe) - 1, 0, (struct sockaddr *)&dst, sizeof(dst));
    }
}

int ab_net_get_devices(AbDevice *out_list, int max_count) {
    int64_t now = ab_now_ms();
    int n = 0;
    EnterCriticalSection(&g_dev_cs);
    for (int i = 0; i < g_dev_count && n < max_count; i++) {
        if (g_devices[i].manual_pinned || (now - g_devices[i].last_seen_ms) < 25000) {
            out_list[n++] = g_devices[i];
        }
    }
    LeaveCriticalSection(&g_dev_cs);
    return n;
}

static SOCKET connect_tcp_timeout(const char *ip, int port, int timeout_ms) {
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    if (inet_pton(AF_INET, ip, &addr.sin_addr) != 1) {
        return INVALID_SOCKET;
    }

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;

    u_long nonblock = 1;
    ioctlsocket(s, FIONBIO, &nonblock);
    connect(s, (struct sockaddr *)&addr, sizeof(addr));

    fd_set wfds, efds;
    FD_ZERO(&wfds);
    FD_ZERO(&efds);
    FD_SET(s, &wfds);
    FD_SET(s, &efds);

    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;

    int sel = select(0, NULL, &wfds, &efds, &tv);
    if (sel <= 0 || !FD_ISSET(s, &wfds)) {
        closesocket(s);
        return INVALID_SOCKET;
    }

    int err = 0;
    int errlen = sizeof(err);
    getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&err, &errlen);
    if (err != 0) {
        closesocket(s);
        return INVALID_SOCKET;
    }

    nonblock = 0;
    ioctlsocket(s, FIONBIO, &nonblock);
    DWORD rw_to = (DWORD)(timeout_ms < 5000 ? 5000 : timeout_ms);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&rw_to, sizeof(rw_to));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&rw_to, sizeof(rw_to));
    return s;
}

static int send_all(SOCKET s, const char *data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        int chunk = (len - sent) > 65536 ? 65536 : (int)(len - sent);
        int r = send(s, data + sent, chunk, 0);
        if (r <= 0) return 0;
        sent += (size_t)r;
    }
    return 1;
}

int ab_phone_request(const char *ip, int port, const char *method, const char *path_and_query,
                     const char *token, const char *json_body, int timeout_ms,
                     int *out_status, AbBuf *out_body) {
    if (out_status) *out_status = 0;
    SOCKET s = connect_tcp_timeout(ip, port, timeout_ms);
    if (s == INVALID_SOCKET) return 0;

    size_t body_len = json_body ? strlen(json_body) : 0;
    AbBuf req;
    ab_buf_init(&req, 512 + body_len);
    ab_buf_appendf(&req,
                   "%s %s HTTP/1.1\r\n"
                   "Host: %s:%d\r\n"
                   "Connection: close\r\n",
                   method, path_and_query, ip, port);
    if (token && *token) {
        ab_buf_appendf(&req, "X-AirBridge-Token: %s\r\n", token);
    }
    if (json_body) {
        ab_buf_appendf(&req, "Content-Type: application/json; charset=utf-8\r\nContent-Length: %llu\r\n",
                       (unsigned long long)body_len);
    }
    ab_buf_append(&req, "\r\n");
    if (body_len > 0) ab_buf_append_n(&req, json_body, body_len);

    int ok = send_all(s, req.data, req.len);
    ab_buf_free(&req);
    if (!ok) {
        closesocket(s);
        return 0;
    }

    AbBuf raw;
    ab_buf_init(&raw, 4096);
    char tmp[8192];
    int hend = -1;
    while (raw.len < 16384) {
        int r = recv(s, tmp, sizeof(tmp), 0);
        if (r <= 0) break;
        ab_buf_append_n(&raw, tmp, (size_t)r);
        hend = ab_find_header_end(raw.data, raw.len);
        if (hend >= 0) break;
    }
    if (hend < 0) {
        ab_buf_free(&raw);
        closesocket(s);
        return 0;
    }

    int status = 0;
    sscanf(raw.data, "HTTP/%*d.%*d %d", &status);
    if (out_status) *out_status = status;

    char hdr_block[8192];
    size_t hcopy = (size_t)hend < sizeof(hdr_block) - 1 ? (size_t)hend : sizeof(hdr_block) - 1;
    memcpy(hdr_block, raw.data, hcopy);
    hdr_block[hcopy] = '\0';

    char cl_str[32] = {0};
    long long expected_len = -1;
    if (ab_get_http_header(hdr_block, "Content-Length", cl_str, sizeof(cl_str))) {
        expected_len = _atoi64(cl_str);
    }

    size_t init_body = raw.len - (size_t)(hend + 4);
    if (init_body > 0) {
        ab_buf_append_n(out_body, raw.data + hend + 4, init_body);
    }
    ab_buf_free(&raw);

    while (expected_len < 0 || (long long)out_body->len < expected_len) {
        int r = recv(s, tmp, sizeof(tmp), 0);
        if (r <= 0) break;
        ab_buf_append_n(out_body, tmp, (size_t)r);
        if (out_body->len > 16 * 1024 * 1024) break;
    }
    closesocket(s);
    return status > 0;
}

int ab_net_probe_ip(const char *ip, int port, int manual_pin) {
    AbBuf resp;
    ab_buf_init(&resp, 512);
    int status = 0;
    int ok = ab_phone_request(ip, port, "GET", "/api/ping", NULL, NULL, 700, &status, &resp);
    if (ok && status == 200 && resp.len > 0) {
        record_beacon(resp.data, ip, manual_pin);
        ab_buf_free(&resp);
        return 1;
    }
    ab_buf_free(&resp);
    return 0;
}

int ab_net_scan_lan(int port) {
    ab_net_send_discover();
    AbNetIface ifaces[8];
    int iface_cnt = ab_get_ipv4_ifaces(ifaces, 8);
    int found = 0;

    for (int i = 0; i < iface_cnt; i++) {
        uint32_t ip_h = ntohl(ifaces[i].ip_net_order);
        uint32_t base_h = ip_h & 0xFFFFFF00u;
        uint32_t self_host = ip_h & 0xFFu;

        /* Scan 1..254 in batches of 48 non-blocking sockets */
        for (int start = 1; start <= 254; start += 48) {
            SOCKET socks[48];
            int hosts[48];
            int n_socks = 0;
            fd_set wfds;
            FD_ZERO(&wfds);

            for (int h = start; h < start + 48 && h <= 254; h++) {
                if ((uint32_t)h == self_host) continue;
                SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
                if (s == INVALID_SOCKET) continue;
                u_long nb = 1;
                ioctlsocket(s, FIONBIO, &nb);
                struct sockaddr_in sa;
                memset(&sa, 0, sizeof(sa));
                sa.sin_family = AF_INET;
                sa.sin_port = htons((unsigned short)port);
                sa.sin_addr.s_addr = htonl(base_h | (uint32_t)h);
                connect(s, (struct sockaddr *)&sa, sizeof(sa));
                socks[n_socks] = s;
                hosts[n_socks] = h;
                FD_SET(s, &wfds);
                n_socks++;
            }

            if (n_socks == 0) continue;
            struct timeval tv;
            tv.tv_sec = 0;
            tv.tv_usec = 160000;
            int sel = select(0, NULL, &wfds, NULL, &tv);
            for (int k = 0; k < n_socks; k++) {
                int open = 0;
                if (sel > 0 && FD_ISSET(socks[k], &wfds)) {
                    int err = 1;
                    int elen = sizeof(err);
                    getsockopt(socks[k], SOL_SOCKET, SO_ERROR, (char *)&err, &elen);
                    if (err == 0) open = 1;
                }
                closesocket(socks[k]);
                if (open) {
                    struct in_addr ia;
                    ia.s_addr = htonl(base_h | (uint32_t)hosts[k]);
                    char ip_str[64] = {0};
                    inet_ntop(AF_INET, &ia, ip_str, sizeof(ip_str));
                    if (ab_net_probe_ip(ip_str, port, 0)) found++;
                }
            }
        }
    }
    return found;
}

int ab_transfer_phone_to_pc(const char *ip, int port, const char *token,
                            const char *phone_path, const char *pc_dir, const char *file_name,
                            char *out_saved_path, size_t saved_sz, char *err_buf, size_t err_sz) {
    char enc_path[2048];
    ab_url_encode(phone_path, enc_path, sizeof(enc_path));
    char uri[2200];
    snprintf(uri, sizeof(uri), "/api/files/download?path=%s", enc_path);

    SOCKET s = connect_tcp_timeout(ip, port, 15000);
    if (s == INVALID_SOCKET) {
        ab_strlcpy(err_buf, "Cannot connect to phone", err_sz);
        return 0;
    }
    DWORD xfer_to = 120000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&xfer_to, sizeof(xfer_to));

    AbBuf req;
    ab_buf_init(&req, 1024);
    ab_buf_appendf(&req,
                   "GET %s HTTP/1.1\r\nHost: %s:%d\r\nX-AirBridge-Token: %s\r\nConnection: close\r\n\r\n",
                   uri, ip, port, token ? token : "");
    int sok = send_all(s, req.data, req.len);
    ab_buf_free(&req);
    if (!sok) {
        closesocket(s);
        ab_strlcpy(err_buf, "Failed sending request to phone", err_sz);
        return 0;
    }

    char hbuf[16384];
    size_t hread = 0;
    int hend = -1;
    while (hread < sizeof(hbuf)) {
        int r = recv(s, hbuf + hread, (int)(sizeof(hbuf) - hread), 0);
        if (r <= 0) break;
        hread += (size_t)r;
        hend = ab_find_header_end(hbuf, hread);
        if (hend >= 0) break;
    }
    if (hend < 0) {
        closesocket(s);
        ab_strlcpy(err_buf, "Invalid response from phone", err_sz);
        return 0;
    }

    int status = 0;
    sscanf(hbuf, "HTTP/%*d.%*d %d", &status);
    if (status != 200) {
        closesocket(s);
        snprintf(err_buf, err_sz, "Phone returned HTTP %d", status);
        return 0;
    }

    hbuf[hend] = '\0';
    char cl_str[32] = {0};
    uint64_t total_bytes = 0;
    int has_cl = ab_get_http_header(hbuf, "Content-Length", cl_str, sizeof(cl_str));
    if (has_cl) total_bytes = (uint64_t)_atoi64(cl_str);

    wchar_t wdest[MAX_PATH];
    if (!ab_pc_unique_file(pc_dir, file_name, wdest, MAX_PATH, out_saved_path, saved_sz)) {
        closesocket(s);
        ab_strlcpy(err_buf, "Failed to choose destination file path on PC", err_sz);
        return 0;
    }

    HANDLE hf = CreateFileW(wdest, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        closesocket(s);
        ab_strlcpy(err_buf, "Failed to create file on PC", err_sz);
        return 0;
    }

    set_xfer_start("to_pc", file_name, total_bytes);
    uint64_t done = 0;
    size_t init_body = hread - (size_t)(hend + 4);
    if (init_body > 0) {
        DWORD wr = 0;
        WriteFile(hf, hbuf + hend + 4, (DWORD)init_body, &wr, NULL);
        done += wr;
        set_xfer_progress(done, total_bytes);
    }

    char *chunk = (char *)malloc(65536);
    int io_ok = 1;
    if (!chunk) io_ok = 0;
    while (io_ok && (!has_cl || done < total_bytes)) {
        int r = recv(s, chunk, 65536, 0);
        if (r == 0) break;
        if (r < 0) {
            io_ok = 0;
            break;
        }
        DWORD wr = 0;
        if (!WriteFile(hf, chunk, (DWORD)r, &wr, NULL) || wr != (DWORD)r) {
            io_ok = 0;
            break;
        }
        done += wr;
        set_xfer_progress(done, total_bytes);
    }
    free(chunk);
    CloseHandle(hf);
    closesocket(s);

    if (!io_ok || (has_cl && done < total_bytes)) {
        DeleteFileW(wdest);
        set_xfer_done(0, "Transfer interrupted");
        ab_strlcpy(err_buf, "Download interrupted", err_sz);
        return 0;
    }
    set_xfer_done(1, "Saved to PC");
    return 1;
}

int ab_transfer_pc_to_phone(const char *ip, int port, const char *token,
                            const char *pc_file_path, const char *phone_dir,
                            char *err_buf, size_t err_sz) {
    wchar_t wsrc[MAX_PATH];
    ab_utf8_to_wide(pc_file_path, wsrc, MAX_PATH);
    HANDLE hf = CreateFileW(wsrc, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        ab_strlcpy(err_buf, "Cannot open file on PC", err_sz);
        return 0;
    }
    LARGE_INTEGER fsz;
    if (!GetFileSizeEx(hf, &fsz)) {
        CloseHandle(hf);
        ab_strlcpy(err_buf, "Failed reading file size", err_sz);
        return 0;
    }
    uint64_t total_bytes = (uint64_t)fsz.QuadPart;

    char clean_name[260];
    ab_sanitize_filename(pc_file_path, clean_name, sizeof(clean_name));

    char enc_dir[2048], enc_name[1024];
    ab_url_encode(phone_dir ? phone_dir : "", enc_dir, sizeof(enc_dir));
    ab_url_encode(clean_name, enc_name, sizeof(enc_name));

    SOCKET s = connect_tcp_timeout(ip, port, 15000);
    if (s == INVALID_SOCKET) {
        CloseHandle(hf);
        ab_strlcpy(err_buf, "Cannot connect to phone", err_sz);
        return 0;
    }
    DWORD xfer_to = 120000;
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&xfer_to, sizeof(xfer_to));
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&xfer_to, sizeof(xfer_to));

    AbBuf hdr;
    ab_buf_init(&hdr, 1024);
    ab_buf_appendf(&hdr,
                   "POST /api/files/upload?dir=%s&name=%s HTTP/1.1\r\n"
                   "Host: %s:%d\r\n"
                   "X-AirBridge-Token: %s\r\n"
                   "Content-Type: application/octet-stream\r\n"
                   "Content-Length: %llu\r\n"
                   "Connection: close\r\n\r\n",
                   enc_dir, enc_name, ip, port, token ? token : "",
                   (unsigned long long)total_bytes);
    int sok = send_all(s, hdr.data, hdr.len);
    ab_buf_free(&hdr);
    if (!sok) {
        CloseHandle(hf);
        closesocket(s);
        ab_strlcpy(err_buf, "Failed sending header to phone", err_sz);
        return 0;
    }

    set_xfer_start("to_phone", clean_name, total_bytes);
    char *chunk = (char *)malloc(65536);
    uint64_t sent = 0;
    int ok = (chunk != NULL);
    while (ok && sent < total_bytes) {
        DWORD rd = 0;
        if (!ReadFile(hf, chunk, 65536, &rd, NULL)) {
            ok = 0;
            break;
        }
        if (rd == 0) break;
        if (!send_all(s, chunk, rd)) {
            ok = 0;
            break;
        }
        sent += rd;
        set_xfer_progress(sent, total_bytes);
    }
    free(chunk);
    CloseHandle(hf);

    if (!ok) {
        closesocket(s);
        set_xfer_done(0, "Upload interrupted");
        ab_strlcpy(err_buf, "Upload interrupted", err_sz);
        return 0;
    }

    char resp_buf[4096];
    int rlen = 0;
    while (rlen < (int)sizeof(resp_buf) - 1) {
        int r = recv(s, resp_buf + rlen, (int)sizeof(resp_buf) - 1 - rlen, 0);
        if (r <= 0) break;
        rlen += r;
    }
    resp_buf[rlen] = '\0';
    closesocket(s);

    int status = 0;
    sscanf(resp_buf, "HTTP/%*d.%*d %d", &status);
    if (status == 200) {
        set_xfer_done(1, "Uploaded to Phone");
        return 1;
    }
    set_xfer_done(0, "Phone rejected file");
    ab_strlcpy(err_buf, "Phone rejected upload", err_sz);
    return 0;
}

int ab_proxy_browser_upload_to_phone(SOCKET client_sock, const char *initial_bytes, int initial_len,
                                     uint64_t content_length, const char *ip, int port, const char *token,
                                     const char *phone_dir, const char *file_name, AbBuf *out_resp) {
    char clean_name[260];
    ab_sanitize_filename(file_name, clean_name, sizeof(clean_name));

    char enc_dir[2048], enc_name[1024];
    ab_url_encode(phone_dir ? phone_dir : "", enc_dir, sizeof(enc_dir));
    ab_url_encode(clean_name, enc_name, sizeof(enc_name));

    SOCKET s = connect_tcp_timeout(ip, port, 15000);
    if (s == INVALID_SOCKET) {
        ab_buf_append(out_resp, "{\"ok\":false,\"error\":\"Phone unreachable\"}");
        return 0;
    }
    DWORD xfer_to = 120000;
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&xfer_to, sizeof(xfer_to));
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&xfer_to, sizeof(xfer_to));

    AbBuf hdr;
    ab_buf_init(&hdr, 1024);
    ab_buf_appendf(&hdr,
                   "POST /api/files/upload?dir=%s&name=%s HTTP/1.1\r\n"
                   "Host: %s:%d\r\n"
                   "X-AirBridge-Token: %s\r\n"
                   "Content-Type: application/octet-stream\r\n"
                   "Content-Length: %llu\r\n"
                   "Connection: close\r\n\r\n",
                   enc_dir, enc_name, ip, port, token ? token : "",
                   (unsigned long long)content_length);
    int sok = send_all(s, hdr.data, hdr.len);
    ab_buf_free(&hdr);
    if (!sok) {
        closesocket(s);
        ab_buf_append(out_resp, "{\"ok\":false,\"error\":\"Upload header failed\"}");
        return 0;
    }

    set_xfer_start("to_phone", clean_name, content_length);
    uint64_t done = 0;
    if (initial_len > 0) {
        size_t take = (uint64_t)initial_len > content_length ? (size_t)content_length : (size_t)initial_len;
        if (!send_all(s, initial_bytes, take)) {
            closesocket(s);
            set_xfer_done(0, "Upload failed");
            ab_buf_append(out_resp, "{\"ok\":false,\"error\":\"Upload stream failed\"}");
            return 0;
        }
        done += take;
        set_xfer_progress(done, content_length);
    }

    char *chunk = (char *)malloc(65536);
    int ok = (chunk != NULL);
    while (ok && done < content_length) {
        uint64_t rem = content_length - done;
        int want = rem > 65536 ? 65536 : (int)rem;
        int r = recv(client_sock, chunk, want, 0);
        if (r <= 0 || !send_all(s, chunk, (size_t)r)) {
            ok = 0;
            break;
        }
        done += (uint64_t)r;
        set_xfer_progress(done, content_length);
    }
    free(chunk);

    if (!ok) {
        closesocket(s);
        set_xfer_done(0, "Upload interrupted");
        ab_buf_append(out_resp, "{\"ok\":false,\"error\":\"Upload interrupted\"}");
        return 0;
    }

    AbBuf raw;
    ab_buf_init(&raw, 1024);
    char rbuf[4096];
    while (1) {
        int r = recv(s, rbuf, sizeof(rbuf), 0);
        if (r <= 0) break;
        ab_buf_append_n(&raw, rbuf, (size_t)r);
    }
    closesocket(s);

    int hend = ab_find_header_end(raw.data, raw.len);
    if (hend >= 0) {
        ab_buf_append_n(out_resp, raw.data + hend + 4, raw.len - (size_t)(hend + 4));
        set_xfer_done(1, "Uploaded to Phone");
    } else {
        ab_buf_append(out_resp, "{\"ok\":false,\"error\":\"Invalid phone response\"}");
        set_xfer_done(0, "Invalid phone response");
    }
    ab_buf_free(&raw);
    return 1;
}

int ab_proxy_phone_download_to_browser(SOCKET client_sock, const char *ip, int port, const char *token,
                                       const char *phone_path, const char *range_hdr, int head_only) {
    char enc_path[2048];
    ab_url_encode(phone_path, enc_path, sizeof(enc_path));

    SOCKET s = connect_tcp_timeout(ip, port, 15000);
    if (s == INVALID_SOCKET) return 0;

    AbBuf req;
    ab_buf_init(&req, 1024);
    ab_buf_appendf(&req,
                   "%s /api/files/download?path=%s HTTP/1.1\r\n"
                   "Host: %s:%d\r\n"
                   "X-AirBridge-Token: %s\r\n",
                   head_only ? "HEAD" : "GET", enc_path, ip, port, token ? token : "");
    if (range_hdr && *range_hdr) {
        ab_buf_appendf(&req, "Range: %s\r\n", range_hdr);
    }
    ab_buf_append(&req, "Connection: close\r\n\r\n");
    int sok = send_all(s, req.data, req.len);
    ab_buf_free(&req);
    if (!sok) {
        closesocket(s);
        return 0;
    }

    char *buf = (char *)malloc(65536);
    if (!buf) {
        closesocket(s);
        return 0;
    }
    while (1) {
        int r = recv(s, buf, 65536, 0);
        if (r <= 0) break;
        if (!send_all(client_sock, buf, (size_t)r)) break;
    }
    free(buf);
    closesocket(s);
    return 1;
}
