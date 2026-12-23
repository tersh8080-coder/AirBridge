#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <ole2.h>
#include <objidl.h>
#include <gdiplus.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ab_rdp.h"
#include "ab_win_sys.h"

#ifndef CAPTUREBLT
#define CAPTUREBLT 0x40000000
#endif

static const GUID AB_ENCODER_QUALITY = {
    0x1d5be4b5u, 0xfa4au, 0x452du, { 0x9c, 0xdd, 0x5d, 0xb3, 0x51, 0x05, 0xe7, 0xeb }
};

typedef struct {
    int x;
    int y;
    int w;
    int h;
    int primary;
} MonRect;

typedef struct {
    MonRect mons[16];
    int count;
} MonList;

typedef struct {
    int active;
    char device_id[96];
    char name[96];
    char model[96];
    char ip[64];
    char status[24]; /* "pending", "approved", "denied" */
    char token[128];
    int64_t created_ms;
} RdpPendingPair;

typedef struct {
    volatile int active;
    volatile int in_use;
    SOCKET sock;
    CRITICAL_SECTION send_cs;
    char device_id[96];
    char phone_name[96];
    char phone_ip[64];
    volatile int fps;
    volatile int quality;
    volatile int scale_pct;
    volatile int monitor_idx;
    volatile uint32_t last_sent_seq;
    volatile uint32_t last_acked_seq;
    volatile int64_t last_ack_ms;
    volatile int opts_dirty;
} RdpSession;

static CRITICAL_SECTION g_rdp_cs;
static char g_appdata_dir[MAX_PATH * 2] = {0};
static char g_pc_id[96] = {0};
static char g_pc_name[128] = {0};
static char g_rdp_pin[16] = "000000";
static volatile int g_rdp_running = 0;
static volatile int g_rdp_enabled = 1;
static int g_rdp_port = AB_RDP_PORT_DEFAULT;
static SOCKET g_rdp_srv = INVALID_SOCKET;
static HANDLE g_accept_thread = NULL;

static ULONG_PTR g_gdiplus_token = 0;
static CLSID g_jpeg_clsid = {0};
static int g_has_jpeg_clsid = 0;

static RdpPendingPair g_pending = {0};
static int g_pin_fails = 0;
static int64_t g_pin_lock_until = 0;

static RdpSession g_active_sess;
static int g_sess_cs_init = 0;

static int send_all_sock(SOCKET s, const char *data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        int chunk = (len - sent) > 65536 ? 65536 : (int)(len - sent);
        int r = send(s, data + sent, chunk, 0);
        if (r <= 0) return 0;
        sent += (size_t)r;
    }
    return 1;
}

static int recv_exact_sock(SOCKET s, uint8_t *buf, size_t len) {
    size_t got = 0;
    while (got < len) {
        int r = recv(s, (char *)(buf + got), (int)(len - got), 0);
        if (r <= 0) return 0;
        got += (size_t)r;
    }
    return 1;
}

static int rdp_send_packet(RdpSession *sess, uint8_t msg_type, uint8_t flags, uint16_t aux,
                           const void *payload, uint32_t payload_len) {
    uint8_t hdr[AB_RDP_HEADER_SIZE];
    if (!ab_rdp_pack_header(hdr, msg_type, flags, aux, payload_len)) return 0;

    EnterCriticalSection(&sess->send_cs);
    int ok = 0;
    if (sess->active && sess->sock != INVALID_SOCKET) {
        ok = send_all_sock(sess->sock, (const char *)hdr, sizeof(hdr));
        if (ok && payload_len > 0 && payload) {
            ok = send_all_sock(sess->sock, (const char *)payload, payload_len);
        }
    }
    LeaveCriticalSection(&sess->send_cs);
    return ok;
}

static BOOL CALLBACK mon_enum_cb(HMONITOR hMon, HDC hdc, LPRECT lprc, LPARAM lParam) {
    (void)hdc;
    (void)lprc;
    MonList *ml = (MonList *)lParam;
    if (ml->count >= 16) return FALSE;
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hMon, &mi)) {
        MonRect r;
        r.x = mi.rcMonitor.left;
        r.y = mi.rcMonitor.top;
        r.w = mi.rcMonitor.right - mi.rcMonitor.left;
        r.h = mi.rcMonitor.bottom - mi.rcMonitor.top;
        r.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) ? 1 : 0;
        if (r.w > 0 && r.h > 0) {
            if (r.primary && ml->count > 0) {
                /* Keep primary monitor at index 0 */
                memmove(&ml->mons[1], &ml->mons[0], (size_t)ml->count * sizeof(MonRect));
                ml->mons[0] = r;
            } else {
                ml->mons[ml->count] = r;
            }
            ml->count++;
        }
    }
    return TRUE;
}

static void get_monitors(MonList *out) {
    memset(out, 0, sizeof(*out));
    EnumDisplayMonitors(NULL, NULL, mon_enum_cb, (LPARAM)out);
    if (out->count == 0) {
        out->mons[0].x = 0;
        out->mons[0].y = 0;
        out->mons[0].w = GetSystemMetrics(SM_CXSCREEN);
        out->mons[0].h = GetSystemMetrics(SM_CYSCREEN);
        if (out->mons[0].w <= 0) out->mons[0].w = 1280;
        if (out->mons[0].h <= 0) out->mons[0].h = 720;
        out->mons[0].primary = 1;
        out->count = 1;
    }
}

static void get_target_capture_rect(const MonList *ml, int mon_idx, int *out_x, int *out_y, int *out_w, int *out_h, int *out_eff_idx) {
    if (mon_idx == 255) {
        int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (vw > 0 && vh > 0) {
            *out_x = vx;
            *out_y = vy;
            *out_w = vw;
            *out_h = vh;
            *out_eff_idx = 255;
            return;
        }
    }
    int idx = (mon_idx >= 0 && mon_idx < ml->count) ? mon_idx : 0;
    *out_x = ml->mons[idx].x;
    *out_y = ml->mons[idx].y;
    *out_w = ml->mons[idx].w;
    *out_h = ml->mons[idx].h;
    *out_eff_idx = idx;
}

static int find_jpeg_clsid(CLSID *out_clsid) {
    UINT num = 0, size = 0;
    if (GdipGetImageEncodersSize(&num, &size) != Ok || size == 0 || num == 0) return 0;
    ImageCodecInfo *info = (ImageCodecInfo *)malloc(size);
    if (!info) return 0;
    int found = 0;
    if (GdipGetImageEncoders(num, size, info) == Ok) {
        for (UINT i = 0; i < num; i++) {
            if (info[i].MimeType && wcscmp(info[i].MimeType, L"image/jpeg") == 0) {
                *out_clsid = info[i].Clsid;
                found = 1;
                break;
            }
        }
    }
    free(info);
    return found;
}

static int encode_hbitmap_jpeg(HBITMAP hbmp, int quality, AbBuf *out_jpeg) {
    if (!g_has_jpeg_clsid || !hbmp || !out_jpeg) return 0;
    GpBitmap *gp_bmp = NULL;
    if (GdipCreateBitmapFromHBITMAP(hbmp, NULL, &gp_bmp) != Ok || !gp_bmp) {
        return 0;
    }

    IStream *stream = NULL;
    int ok = 0;
    if (CreateStreamOnHGlobal(NULL, TRUE, &stream) == S_OK && stream) {
        ULONG q = (ULONG)(quality < 15 ? 15 : (quality > 95 ? 95 : quality));
        EncoderParameters ep;
        memset(&ep, 0, sizeof(ep));
        ep.Count = 1;
        ep.Parameter[0].Guid = AB_ENCODER_QUALITY;
        ep.Parameter[0].Type = EncoderParameterValueTypeLong;
        ep.Parameter[0].NumberOfValues = 1;
        ep.Parameter[0].Value = &q;

        if (GdipSaveImageToStream((GpImage *)gp_bmp, stream, &g_jpeg_clsid, &ep) == Ok) {
            LARGE_INTEGER zero = {0};
            ULARGE_INTEGER pos = {0};
            if (IStream_Seek(stream, zero, STREAM_SEEK_CUR, &pos) == S_OK && pos.QuadPart > 0 && pos.QuadPart <= AB_RDP_MAX_PAYLOAD - 64) {
                HGLOBAL hmem = NULL;
                if (GetHGlobalFromStream(stream, &hmem) == S_OK && hmem) {
                    void *ptr = GlobalLock(hmem);
                    if (ptr) {
                        out_jpeg->len = 0;
                        ok = ab_buf_append_n(out_jpeg, (const char *)ptr, (size_t)pos.QuadPart);
                        GlobalUnlock(hmem);
                    }
                }
            }
        }
        IStream_Release(stream);
    }

    GdipDisposeImage((GpImage *)gp_bmp);
    return ok;
}

static uint64_t hash_dib_sample(const uint32_t *pixels, int w, int h, uint64_t extra) {
    uint64_t hash = 14695981039346656037ULL ^ extra;
    size_t total = (size_t)w * (size_t)h;
    size_t step = total > 40000 ? (total / 32000) : 1;
    if ((step & 1u) == 0) step++;
    for (size_t i = 0; i < total; i += step) {
        hash ^= (uint64_t)pixels[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

static int is_extended_vk(uint16_t vk) {
    switch (vk) {
        case VK_RMENU:
        case VK_RCONTROL:
        case VK_INSERT:
        case VK_DELETE:
        case VK_HOME:
        case VK_END:
        case VK_PRIOR:
        case VK_NEXT:
        case VK_LEFT:
        case VK_UP:
        case VK_RIGHT:
        case VK_DOWN:
        case VK_LWIN:
        case VK_RWIN:
        case VK_APPS:
        case VK_SNAPSHOT:
        case VK_DIVIDE:
        case VK_NUMLOCK:
            return 1;
        default:
            return 0;
    }
}

static void inject_vk(uint16_t vk, int up) {
    INPUT inp;
    memset(&inp, 0, sizeof(inp));
    inp.type = INPUT_KEYBOARD;
    inp.ki.wVk = vk;
    inp.ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    DWORD flags = is_extended_vk(vk) ? KEYEVENTF_EXTENDEDKEY : 0;
    if (up) flags |= KEYEVENTF_KEYUP;
    inp.ki.dwFlags = flags;
    SendInput(1, &inp, sizeof(inp));
}

static void inject_vk_tap(uint16_t vk) {
    inject_vk(vk, 0);
    inject_vk(vk, 1);
}

static void inject_key_event(uint16_t vk, uint8_t action, uint8_t mods) {
    if (vk == 0) return;
    if (action == AB_RDP_ACT_DOWN) {
        inject_vk(vk, 0);
        return;
    }
    if (action == AB_RDP_ACT_UP) {
        inject_vk(vk, 1);
        return;
    }
    /* Tap with optional modifier bitmask (1=Ctrl, 2=Alt, 4=Shift, 8=Win) */
    if (mods & 1) inject_vk(VK_CONTROL, 0);
    if (mods & 2) inject_vk(VK_MENU, 0);
    if (mods & 4) inject_vk(VK_SHIFT, 0);
    if (mods & 8) inject_vk(VK_LWIN, 0);
    inject_vk_tap(vk);
    if (mods & 8) inject_vk(VK_LWIN, 1);
    if (mods & 4) inject_vk(VK_SHIFT, 1);
    if (mods & 2) inject_vk(VK_MENU, 1);
    if (mods & 1) inject_vk(VK_CONTROL, 1);
}

static void inject_unicode_text(const char *utf8, size_t len) {
    if (!utf8 || len == 0) return;
    char *z = (char *)malloc(len + 1);
    if (!z) return;
    memcpy(z, utf8, len);
    z[len] = '\0';

    int wlen = MultiByteToWideChar(CP_UTF8, 0, z, -1, NULL, 0);
    if (wlen > 1) {
        wchar_t *wbuf = (wchar_t *)malloc((size_t)wlen * sizeof(wchar_t));
        if (wbuf) {
            MultiByteToWideChar(CP_UTF8, 0, z, -1, wbuf, wlen);
            for (int i = 0; wbuf[i] != L'\0'; i++) {
                wchar_t ch = wbuf[i];
                if (ch == L'\r') {
                    if (wbuf[i + 1] == L'\n') i++;
                    inject_vk_tap(VK_RETURN);
                } else if (ch == L'\n') {
                    inject_vk_tap(VK_RETURN);
                } else if (ch == L'\t') {
                    inject_vk_tap(VK_TAB);
                } else {
                    INPUT inps[2];
                    memset(inps, 0, sizeof(inps));
                    inps[0].type = INPUT_KEYBOARD;
                    inps[0].ki.wScan = (WORD)ch;
                    inps[0].ki.dwFlags = KEYEVENTF_UNICODE;
                    inps[1].type = INPUT_KEYBOARD;
                    inps[1].ki.wScan = (WORD)ch;
                    inps[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
                    SendInput(2, inps, sizeof(INPUT));
                }
            }
            free(wbuf);
        }
    }
    free(z);
}

static void inject_mouse_move(uint16_t nx, uint16_t ny, int mon_idx) {
    MonList ml;
    get_monitors(&ml);
    int mx, my, mw, mh, eff;
    get_target_capture_rect(&ml, mon_idx, &mx, &my, &mw, &mh, &eff);

    int px = 0, py = 0;
    ab_rdp_norm_to_px(nx, ny, mx, my, mw, mh, &px, &py);

    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw <= 0 || vh <= 0) {
        vx = 0; vy = 0; vw = mw; vh = mh;
    }
    int ax = 0, ay = 0;
    ab_rdp_px_to_virt_abs(px, py, vx, vy, vw, vh, &ax, &ay);

    INPUT inp;
    memset(&inp, 0, sizeof(inp));
    inp.type = INPUT_MOUSE;
    inp.mi.dx = ax;
    inp.mi.dy = ay;
    inp.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    SendInput(1, &inp, sizeof(inp));
}

static void inject_mouse_btn(uint8_t button, uint8_t action, int has_coords, uint16_t nx, uint16_t ny, int mon_idx) {
    if (has_coords) {
        inject_mouse_move(nx, ny, mon_idx);
    }
    DWORD down_flag = 0, up_flag = 0;
    if (button == AB_RDP_BTN_LEFT) {
        down_flag = MOUSEEVENTF_LEFTDOWN;
        up_flag = MOUSEEVENTF_LEFTUP;
    } else if (button == AB_RDP_BTN_RIGHT) {
        down_flag = MOUSEEVENTF_RIGHTDOWN;
        up_flag = MOUSEEVENTF_RIGHTUP;
    } else if (button == AB_RDP_BTN_MIDDLE) {
        down_flag = MOUSEEVENTF_MIDDLEDOWN;
        up_flag = MOUSEEVENTF_MIDDLEUP;
    } else {
        return;
    }

    INPUT inp;
    memset(&inp, 0, sizeof(inp));
    inp.type = INPUT_MOUSE;
    if (action == AB_RDP_ACT_DOWN) {
        inp.mi.dwFlags = down_flag;
        SendInput(1, &inp, sizeof(inp));
    } else if (action == AB_RDP_ACT_UP) {
        inp.mi.dwFlags = up_flag;
        SendInput(1, &inp, sizeof(inp));
    } else if (action == AB_RDP_ACT_CLICK) {
        inp.mi.dwFlags = down_flag;
        SendInput(1, &inp, sizeof(inp));
        inp.mi.dwFlags = up_flag;
        SendInput(1, &inp, sizeof(inp));
    } else if (action == AB_RDP_ACT_DBLCLICK) {
        for (int i = 0; i < 2; i++) {
            inp.mi.dwFlags = down_flag;
            SendInput(1, &inp, sizeof(inp));
            inp.mi.dwFlags = up_flag;
            SendInput(1, &inp, sizeof(inp));
        }
    }
}

static void inject_mouse_wheel(int16_t dx, int16_t dy) {
    if (dy != 0) {
        INPUT inp;
        memset(&inp, 0, sizeof(inp));
        inp.type = INPUT_MOUSE;
        inp.mi.dwFlags = MOUSEEVENTF_WHEEL;
        inp.mi.mouseData = (DWORD)(int32_t)dy;
        SendInput(1, &inp, sizeof(inp));
    }
    if (dx != 0) {
        INPUT inp;
        memset(&inp, 0, sizeof(inp));
        inp.type = INPUT_MOUSE;
        inp.mi.dwFlags = MOUSEEVENTF_HWHEEL;
        inp.mi.mouseData = (DWORD)(int32_t)dx;
        SendInput(1, &inp, sizeof(inp));
    }
}

static void handle_special_action(RdpSession *sess, uint16_t code) {
    switch (code) {
        case AB_RDP_SPEC_WIN_D:
            inject_key_event('D', AB_RDP_ACT_TAP, 8);
            break;
        case AB_RDP_SPEC_ALT_TAB:
            inject_key_event(VK_TAB, AB_RDP_ACT_TAP, 2);
            break;
        case AB_RDP_SPEC_TASK_MGR:
            inject_key_event(VK_ESCAPE, AB_RDP_ACT_TAP, 1 | 4);
            break;
        case AB_RDP_SPEC_LOCK_PC:
            LockWorkStation();
            break;
        case AB_RDP_SPEC_ALT_F4:
            inject_key_event(VK_F4, AB_RDP_ACT_TAP, 2);
            break;
        case AB_RDP_SPEC_PRTSC:
            inject_vk_tap(VK_SNAPSHOT);
            break;
        case AB_RDP_SPEC_VOL_UP:
            inject_vk_tap(VK_VOLUME_UP);
            break;
        case AB_RDP_SPEC_VOL_DOWN:
            inject_vk_tap(VK_VOLUME_DOWN);
            break;
        case AB_RDP_SPEC_VOL_MUTE:
            inject_vk_tap(VK_VOLUME_MUTE);
            break;
        case AB_RDP_SPEC_MEDIA_PP:
            inject_vk_tap(VK_MEDIA_PLAY_PAUSE);
            break;
        case AB_RDP_SPEC_CLIP_PULL: {
            AbBuf clip;
            ab_buf_init(&clip, 256);
            if (ab_get_clipboard_utf8(&clip) && clip.len > 0) {
                rdp_send_packet(sess, AB_RDP_MSG_CLIPBOARD_PC, 0, 0, clip.data, (uint32_t)clip.len);
            } else {
                rdp_send_packet(sess, AB_RDP_MSG_CLIPBOARD_PC, 0, 0, "", 0);
            }
            ab_buf_free(&clip);
            break;
        }
        case AB_RDP_SPEC_WIN_KEY:
            inject_vk_tap(VK_LWIN);
            break;
        case AB_RDP_SPEC_WIN_E:
            inject_key_event('E', AB_RDP_ACT_TAP, 8);
            break;
        case AB_RDP_SPEC_WIN_R:
            inject_key_event('R', AB_RDP_ACT_TAP, 8);
            break;
        case AB_RDP_SPEC_WIN_TAB:
            inject_key_event(VK_TAB, AB_RDP_ACT_TAP, 8);
            break;
        default:
            break;
    }
}

static unsigned __stdcall rdp_sender_proc(void *arg) {
    RdpSession *sess = (RdpSession *)arg;

    HDC hMemDC = NULL;
    HBITMAP hDib = NULL;
    void *dibBits = NULL;
    int cur_w = 0, cur_h = 0;

    AbBuf jpeg_buf;
    ab_buf_init(&jpeg_buf, 131072);
    AbBuf payload_buf;
    ab_buf_init(&payload_buf, 131072 + 32);

    uint64_t prev_hash = 0;
    int64_t last_sent_ms = 0;
    uint32_t seq = 0;

    while (g_rdp_running && g_rdp_enabled && sess->active) {
        int fps = sess->fps;
        if (fps < 4) fps = 4;
        if (fps > 30) fps = 30;
        int interval_ms = 1000 / fps;
        int64_t frame_start = ab_now_ms();

        /* Flow control: allow at most 2 unacked frames unless 450ms elapsed */
        uint32_t sent_s = sess->last_sent_seq;
        uint32_t acked_s = sess->last_acked_seq;
        if (sent_s > acked_s && (sent_s - acked_s) >= 2 && (frame_start - sess->last_ack_ms) < 450) {
            Sleep(12);
            continue;
        }

        MonList ml;
        get_monitors(&ml);
        int mx, my, mw, mh, eff_idx;
        get_target_capture_rect(&ml, sess->monitor_idx, &mx, &my, &mw, &mh, &eff_idx);

        int scale = sess->scale_pct;
        if (scale < 25) scale = 25;
        if (scale > 100) scale = 100;
        int dst_w = (mw * scale) / 100;
        int dst_h = (mh * scale) / 100;
        if (dst_w < 64) dst_w = 64;
        if (dst_h < 64) dst_h = 64;
        dst_w &= ~1;
        dst_h &= ~1;

        HDC hScreen = GetDC(NULL);
        if (!hScreen) {
            Sleep(50);
            continue;
        }

        if (!hMemDC || cur_w != dst_w || cur_h != dst_h) {
            if (hDib) { DeleteObject(hDib); hDib = NULL; }
            if (hMemDC) { DeleteDC(hMemDC); hMemDC = NULL; }
            hMemDC = CreateCompatibleDC(hScreen);
            BITMAPINFO bmi;
            memset(&bmi, 0, sizeof(bmi));
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = dst_w;
            bmi.bmiHeader.biHeight = -dst_h; /* Top-down */
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            hDib = CreateDIBSection(hScreen, &bmi, DIB_RGB_COLORS, &dibBits, NULL, 0);
            if (hMemDC && hDib) {
                SelectObject(hMemDC, hDib);
                cur_w = dst_w;
                cur_h = dst_h;
                prev_hash = 0;
            }
        }

        int blt_ok = 0;
        if (hMemDC && hDib && dibBits) {
            if (dst_w == mw && dst_h == mh) {
                blt_ok = BitBlt(hMemDC, 0, 0, dst_w, dst_h, hScreen, mx, my, SRCCOPY | CAPTUREBLT);
            } else {
                SetStretchBltMode(hMemDC, HALFTONE);
                SetBrushOrgEx(hMemDC, 0, 0, NULL);
                blt_ok = StretchBlt(hMemDC, 0, 0, dst_w, dst_h, hScreen, mx, my, mw, mh, SRCCOPY | CAPTUREBLT);
            }
        }
        ReleaseDC(NULL, hScreen);

        if (!blt_ok && hMemDC && dibBits) {
            /* Secure desktop / lock screen fallback graphic so client knows PC is locked */
            RECT rc = { 0, 0, dst_w, dst_h };
            HBRUSH br = CreateSolidBrush(RGB(14, 20, 34));
            FillRect(hMemDC, &rc, br);
            DeleteObject(br);
            SetBkMode(hMemDC, TRANSPARENT);
            SetTextColor(hMemDC, RGB(148, 163, 184));
            DrawTextA(hMemDC, "PC Screen Locked / Secure Desktop Active\nUnlock Windows on PC to resume view", -1, &rc,
                      DT_CENTER | DT_VCENTER | DT_WORDBREAK);
        }

        uint16_t cur_nx = 0, cur_ny = 0;
        int cur_inside = 0;
        CURSORINFO ci;
        memset(&ci, 0, sizeof(ci));
        ci.cbSize = sizeof(ci);
        if (blt_ok && GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING)) {
            cur_inside = ab_rdp_px_to_norm(ci.ptScreenPos.x, ci.ptScreenPos.y, mx, my, mw, mh, &cur_nx, &cur_ny);
            if (cur_inside && hMemDC) {
                ICONINFO ii;
                memset(&ii, 0, sizeof(ii));
                if (GetIconInfo(ci.hCursor, &ii)) {
                    int cx = ((ci.ptScreenPos.x - (int)ii.xHotspot - mx) * dst_w) / mw;
                    int cy = ((ci.ptScreenPos.y - (int)ii.yHotspot - my) * dst_h) / mh;
                    DrawIconEx(hMemDC, cx, cy, ci.hCursor, 0, 0, 0, NULL, DI_NORMAL);
                    if (ii.hbmMask) DeleteObject(ii.hbmMask);
                    if (ii.hbmColor) DeleteObject(ii.hbmColor);
                }
            }
        }

        if (hDib && dibBits) {
            GdiFlush();
            uint64_t extra = ((uint64_t)cur_nx << 32) | ((uint64_t)cur_ny << 16) |
                             ((uint64_t)sess->quality << 8) | (uint64_t)eff_idx;
            if (!blt_ok) extra ^= 0xDEAD0001ULL;
            uint64_t h = hash_dib_sample((const uint32_t *)dibBits, dst_w, dst_h, extra);

            int force_send = (sess->opts_dirty != 0) || ((frame_start - last_sent_ms) >= 900);
            if (h != prev_hash || force_send) {
                sess->opts_dirty = 0;
                if (encode_hbitmap_jpeg(hDib, sess->quality, &jpeg_buf)) {
                    seq++;
                    uint8_t meta[16];
                    ab_write_u32_be(meta + 0, seq);
                    ab_write_u16_be(meta + 4, (uint16_t)(mw > 65535 ? 65535 : mw));
                    ab_write_u16_be(meta + 6, (uint16_t)(mh > 65535 ? 65535 : mh));
                    ab_write_u16_be(meta + 8, cur_nx);
                    ab_write_u16_be(meta + 10, cur_ny);
                    meta[12] = (uint8_t)eff_idx;
                    meta[13] = (uint8_t)ml.count;
                    meta[14] = (uint8_t)(cur_inside ? 1 : 0);
                    meta[15] = (uint8_t)(blt_ok ? 1 : 0);

                    payload_buf.len = 0;
                    ab_buf_append_n(&payload_buf, (const char *)meta, sizeof(meta));
                    ab_buf_append_n(&payload_buf, jpeg_buf.data, jpeg_buf.len);

                    if (!rdp_send_packet(sess, AB_RDP_MSG_FRAME_JPEG, 0, 0, payload_buf.data, (uint32_t)payload_buf.len)) {
                        sess->active = 0;
                        break;
                    }
                    sess->last_sent_seq = seq;
                    prev_hash = h;
                    last_sent_ms = frame_start;
                }
            }
        }

        int64_t elapsed = ab_now_ms() - frame_start;
        if (elapsed < interval_ms) {
            Sleep((DWORD)(interval_ms - elapsed));
        }
    }

    if (hDib) DeleteObject(hDib);
    if (hMemDC) DeleteDC(hMemDC);
    ab_buf_free(&jpeg_buf);
    ab_buf_free(&payload_buf);
    return 0;
}

static void build_session_info_json(RdpSession *sess, AbBuf *out) {
    MonList ml;
    get_monitors(&ml);
    ab_buf_append(out, "{\"ok\":true,\"pc_name\":");
    ab_buf_append_json_str(out, g_pc_name);
    ab_buf_appendf(out, ",\"fps\":%d,\"quality\":%d,\"scale\":%d,\"monitor\":%d,\"monitors\":[",
                   sess->fps, sess->quality, sess->scale_pct, sess->monitor_idx);
    for (int i = 0; i < ml.count; i++) {
        if (i > 0) ab_buf_append(out, ",");
        ab_buf_appendf(out, "{\"index\":%d,\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"primary\":%s}",
                       i, ml.mons[i].x, ml.mons[i].y, ml.mons[i].w, ml.mons[i].h,
                       ml.mons[i].primary ? "true" : "false");
    }
    ab_buf_append(out, "]}");
}

static void run_rdp_stream_session(SOCKET s, const char *dev_id, const char *phone_name,
                                   const char *phone_ip, const char *query) {
    char tmp[32] = {0};
    int fps = 20, quality = 65, scale = 75, mon = 0;
    if (ab_get_query_param(query, "fps", tmp, sizeof(tmp))) fps = atoi(tmp);
    if (ab_get_query_param(query, "quality", tmp, sizeof(tmp))) quality = atoi(tmp);
    if (ab_get_query_param(query, "scale", tmp, sizeof(tmp))) scale = atoi(tmp);
    if (ab_get_query_param(query, "monitor", tmp, sizeof(tmp))) mon = atoi(tmp);
    if (fps < 5 || fps > 30) fps = 20;
    if (quality < 20 || quality > 95) quality = 65;
    if (scale < 25 || scale > 100) scale = 75;

    /* Replace any existing active session cleanly */
    EnterCriticalSection(&g_rdp_cs);
    if (g_active_sess.in_use && g_active_sess.sock != INVALID_SOCKET) {
        g_active_sess.active = 0;
        shutdown(g_active_sess.sock, SD_BOTH);
    }
    LeaveCriticalSection(&g_rdp_cs);
    for (int w = 0; w < 40 && g_active_sess.in_use; w++) {
        Sleep(25);
    }

    BOOL nodelay = TRUE;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&nodelay, sizeof(nodelay));
    DWORD rw_to = 30000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&rw_to, sizeof(rw_to));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&rw_to, sizeof(rw_to));

    static const char ok_hdr[] =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/octet-stream\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n\r\n";
    if (!send_all_sock(s, ok_hdr, sizeof(ok_hdr) - 1)) {
        closesocket(s);
        return;
    }

    EnterCriticalSection(&g_rdp_cs);
    g_active_sess.in_use = 1;
    g_active_sess.active = 1;
    g_active_sess.sock = s;
    ab_strlcpy(g_active_sess.device_id, dev_id, sizeof(g_active_sess.device_id));
    ab_strlcpy(g_active_sess.phone_name, phone_name, sizeof(g_active_sess.phone_name));
    ab_strlcpy(g_active_sess.phone_ip, phone_ip, sizeof(g_active_sess.phone_ip));
    g_active_sess.fps = fps;
    g_active_sess.quality = quality;
    g_active_sess.scale_pct = scale;
    g_active_sess.monitor_idx = mon;
    g_active_sess.last_sent_seq = 0;
    g_active_sess.last_acked_seq = 0;
    g_active_sess.last_ack_ms = ab_now_ms();
    g_active_sess.opts_dirty = 1;
    LeaveCriticalSection(&g_rdp_cs);

    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);

    AbBuf info;
    ab_buf_init(&info, 512);
    build_session_info_json(&g_active_sess, &info);
    rdp_send_packet(&g_active_sess, AB_RDP_MSG_SESSION_INFO, 0, 0, info.data, (uint32_t)info.len);
    ab_buf_free(&info);

    HANDLE hSender = (HANDLE)_beginthreadex(NULL, 0, rdp_sender_proc, &g_active_sess, 0, NULL);

    uint8_t hdr_buf[AB_RDP_HEADER_SIZE];
    uint8_t *payload = (uint8_t *)malloc(65536);
    size_t payload_cap = 65536;

    while (g_rdp_running && g_rdp_enabled && g_active_sess.active && payload) {
        if (!recv_exact_sock(s, hdr_buf, sizeof(hdr_buf))) break;
        AbRdpHeader hdr;
        if (!ab_rdp_unpack_header(hdr_buf, &hdr)) break;
        if (hdr.payload_len > payload_cap) {
            if (hdr.payload_len > 1024u * 1024u) break;
            uint8_t *np = (uint8_t *)realloc(payload, hdr.payload_len + 1);
            if (!np) break;
            payload = np;
            payload_cap = hdr.payload_len + 1;
        }
        if (hdr.payload_len > 0 && !recv_exact_sock(s, payload, hdr.payload_len)) break;

        switch (hdr.msg_type) {
            case AB_RDP_MSG_MOUSE_MOVE:
                if (hdr.payload_len >= 4) {
                    uint16_t nx = ab_read_u16_be(payload);
                    uint16_t ny = ab_read_u16_be(payload + 2);
                    inject_mouse_move(nx, ny, g_active_sess.monitor_idx);
                }
                break;
            case AB_RDP_MSG_MOUSE_BTN:
                if (hdr.payload_len >= 6) {
                    uint8_t btn = payload[0];
                    uint8_t act = payload[1];
                    uint16_t nx = ab_read_u16_be(payload + 2);
                    uint16_t ny = ab_read_u16_be(payload + 4);
                    inject_mouse_btn(btn, act, (hdr.flags & AB_RDP_FLAG_HAS_COORDS) != 0,
                                     nx, ny, g_active_sess.monitor_idx);
                }
                break;
            case AB_RDP_MSG_MOUSE_WHEEL:
                if (hdr.payload_len >= 4) {
                    int16_t dx = (int16_t)ab_read_u16_be(payload);
                    int16_t dy = (int16_t)ab_read_u16_be(payload + 2);
                    inject_mouse_wheel(dx, dy);
                }
                break;
            case AB_RDP_MSG_KEY_EVENT:
                if (hdr.payload_len >= 4) {
                    uint16_t vk = ab_read_u16_be(payload);
                    uint8_t act = payload[2];
                    uint8_t mods = payload[3];
                    inject_key_event(vk, act, mods);
                }
                break;
            case AB_RDP_MSG_TEXT_INPUT:
                inject_unicode_text((const char *)payload, hdr.payload_len);
                break;
            case AB_RDP_MSG_SPECIAL_ACTION:
                handle_special_action(&g_active_sess, hdr.aux);
                break;
            case AB_RDP_MSG_STREAM_OPTS:
                if (hdr.payload_len >= 4) {
                    int nfps = payload[0];
                    int nq = payload[1];
                    int nsc = payload[2];
                    int nmon = payload[3];
                    if (nfps >= 4 && nfps <= 30) g_active_sess.fps = nfps;
                    if (nq >= 20 && nq <= 95) g_active_sess.quality = nq;
                    if (nsc >= 25 && nsc <= 100) g_active_sess.scale_pct = nsc;
                    g_active_sess.monitor_idx = nmon;
                    g_active_sess.opts_dirty = 1;
                }
                break;
            case AB_RDP_MSG_CLIPBOARD_SET:
                if (hdr.payload_len < 512 * 1024) {
                    payload[hdr.payload_len] = '\0';
                    ab_set_clipboard_utf8((const char *)payload);
                }
                break;
            case AB_RDP_MSG_FRAME_ACK:
                if (hdr.payload_len >= 4) {
                    g_active_sess.last_acked_seq = ab_read_u32_be(payload);
                    g_active_sess.last_ack_ms = ab_now_ms();
                }
                break;
            case AB_RDP_MSG_PING:
                if (hdr.payload_len >= 8) {
                    rdp_send_packet(&g_active_sess, AB_RDP_MSG_PONG, 0, 0, payload, 8);
                }
                break;
            default:
                break;
        }
    }

    free(payload);

    EnterCriticalSection(&g_rdp_cs);
    g_active_sess.active = 0;
    if (g_active_sess.sock == s) {
        g_active_sess.sock = INVALID_SOCKET;
    }
    LeaveCriticalSection(&g_rdp_cs);

    shutdown(s, SD_BOTH);
    if (hSender) {
        WaitForSingleObject(hSender, 2000);
        CloseHandle(hSender);
    }
    closesocket(s);
    g_active_sess.in_use = 0;
    SetThreadExecutionState(ES_CONTINUOUS);
}

static void send_http_json(SOCKET s, int code, const char *json) {
    const char *st = code == 200 ? "OK" : code == 400 ? "Bad Request"
                   : code == 401 ? "Unauthorized" : code == 403 ? "Forbidden"
                   : code == 404 ? "Not Found" : "Too Many Requests";
    AbBuf resp;
    ab_buf_init(&resp, strlen(json) + 256);
    ab_buf_appendf(&resp,
                   "HTTP/1.1 %d %s\r\n"
                   "Content-Type: application/json; charset=utf-8\r\n"
                   "Content-Length: %llu\r\n"
                   "Cache-Control: no-store\r\n"
                   "Connection: close\r\n\r\n%s",
                   code, st, (unsigned long long)strlen(json), json);
    send_all_sock(s, resp.data, resp.len);
    ab_buf_free(&resp);
}

static unsigned __stdcall handle_rdp_client(void *arg) {
    SOCKET s = (SOCKET)(uintptr_t)arg;
    struct sockaddr_in peer;
    int plen = sizeof(peer);
    char peer_ip[64] = "0.0.0.0";
    if (getpeername(s, (struct sockaddr *)&peer, &plen) == 0) {
        inet_ntop(AF_INET, &peer.sin_addr, peer_ip, sizeof(peer_ip));
    }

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
        send_http_json(s, 400, "{\"ok\":false,\"error\":\"Bad request\"}");
        free(hbuf);
        closesocket(s);
        return 0;
    }
    const char *headers_block = eol1 ? (eol1 + 2) : "";

    char cl_str[32] = {0};
    uint64_t content_len = 0;
    if (ab_get_http_header(headers_block, "Content-Length", cl_str, sizeof(cl_str))) {
        content_len = (uint64_t)_atoi64(cl_str);
    }
    const char *init_ptr = hbuf + hend + 4;
    int init_len = (int)(hread - (size_t)(hend + 4));

    /* Persistent binary Remote Desktop session */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/rdp/session") == 0) {
        char tok[128] = {0};
        if (!ab_get_http_header(headers_block, "X-AirBridge-Token", tok, sizeof(tok))) {
            ab_get_query_param(query, "token", tok, sizeof(tok));
        }
        char did[96] = {0}, pname[96] = {0};
        if (!g_rdp_enabled) {
            send_http_json(s, 403, "{\"ok\":false,\"error\":\"Remote Control is disabled on PC\"}");
            free(hbuf);
            closesocket(s);
            return 0;
        }
        if (!ab_verify_rdp_token(g_appdata_dir, tok, did, sizeof(did), pname, sizeof(pname))) {
            send_http_json(s, 401, "{\"ok\":false,\"error\":\"Unauthorized\"}");
            free(hbuf);
            closesocket(s);
            return 0;
        }
        free(hbuf);
        run_rdp_stream_session(s, did, pname, peer_ip, query);
        return 0;
    }

    AbBuf body;
    ab_buf_init(&body, 512);
    if (strcmp(method, "POST") == 0 && content_len > 0 && content_len <= 65536) {
        int take = (uint64_t)init_len > content_len ? (int)content_len : init_len;
        if (take > 0) ab_buf_append_n(&body, init_ptr, (size_t)take);
        char tmp[2048];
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
    ab_buf_init(&out, 512);
    int code = 200;

    if (strcmp(method, "GET") == 0 && strcmp(path, "/rdp/ping") == 0) {
        MonList ml;
        get_monitors(&ml);
        ab_buf_append( &out, "{\"ok\":true,\"proto\":\"airbridge-pc/1\",\"pc_id\":");
        ab_buf_append_json_str(&out, g_pc_id);
        ab_buf_append(&out, ",\"pc_name\":");
        ab_buf_append_json_str(&out, g_pc_name);
        ab_buf_appendf(&out, ",\"rdp_port\":%d,\"rdp_enabled\":%s,\"monitors\":%d}",
                       g_rdp_port, g_rdp_enabled ? "true" : "false", ml.count);
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/rdp/pair/request") == 0) {
        if (!g_rdp_enabled) {
            code = 403;
            ab_buf_append(&out, "{\"ok\":false,\"error\":\"Remote Control disabled on PC\"}");
        } else {
            char did[96] = {0}, name[96] = {0}, model[96] = {0};
            ab_json_get_str(body.data, "device_id", did, sizeof(did));
            ab_json_get_str(body.data, "name", name, sizeof(name));
            ab_json_get_str(body.data, "model", model, sizeof(model));
            if (!name[0]) ab_strlcpy(name, "Android Phone", sizeof(name));
            if (!did[0]) {
                code = 400;
                ab_buf_append(&out, "{\"ok\":false,\"error\":\"device_id required\"}");
            } else {
                EnterCriticalSection(&g_rdp_cs);
                int64_t now = ab_now_ms();
                if (!g_pending.active || strcmp(g_pending.device_id, did) != 0 ||
                    strcmp(g_pending.status, "pending") != 0 || (now - g_pending.created_ms) > 120000) {
                    memset(&g_pending, 0, sizeof(g_pending));
                    g_pending.active = 1;
                    ab_strlcpy(g_pending.device_id, did, sizeof(g_pending.device_id));
                    ab_strlcpy(g_pending.name, name, sizeof(g_pending.name));
                    ab_strlcpy(g_pending.model, model, sizeof(g_pending.model));
                    ab_strlcpy(g_pending.ip, peer_ip, sizeof(g_pending.ip));
                    ab_strlcpy(g_pending.status, "pending", sizeof(g_pending.status));
                    g_pending.created_ms = now;
                }
                ab_buf_append(&out, "{\"ok\":true,\"status\":\"pending\"}");
                LeaveCriticalSection(&g_rdp_cs);
            }
        }
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/rdp/pair/poll") == 0) {
        char did[96] = {0};
        ab_get_query_param(query, "device_id", did, sizeof(did));
        EnterCriticalSection(&g_rdp_cs);
        int64_t now = ab_now_ms();
        if (!g_pending.active || !did[0] || strcmp(g_pending.device_id, did) != 0 ||
            (now - g_pending.created_ms) > 120000) {
            ab_buf_append(&out, "{\"ok\":false,\"status\":\"expired\"}");
        } else {
            ab_buf_append(&out, "{\"ok\":true,\"status\":");
            ab_buf_append_json_str(&out, g_pending.status);
            if (strcmp(g_pending.status, "approved") == 0 && g_pending.token[0]) {
                ab_buf_append(&out, ",\"token\":");
                ab_buf_append_json_str(&out, g_pending.token);
                g_pending.active = 0;
            }
            ab_buf_append(&out, "}");
        }
        LeaveCriticalSection(&g_rdp_cs);
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/rdp/pair/pin") == 0) {
        if (!g_rdp_enabled) {
            code = 403;
            ab_buf_append(&out, "{\"ok\":false,\"error\":\"Remote Control disabled on PC\"}");
        } else {
            char did[96] = {0}, name[96] = {0}, pin[32] = {0};
            ab_json_get_str(body.data, "device_id", did, sizeof(did));
            ab_json_get_str(body.data, "name", name, sizeof(name));
            ab_json_get_str(body.data, "pin", pin, sizeof(pin));
            if (!name[0]) ab_strlcpy(name, "Android Phone", sizeof(name));

            EnterCriticalSection(&g_rdp_cs);
            int64_t now = ab_now_ms();
            if (now < g_pin_lock_until) {
                code = 429;
                ab_buf_append(&out, "{\"ok\":false,\"error\":\"Too many wrong PIN attempts. Wait 10s.\"}");
            } else if (!did[0] || !ab_const_time_eq(pin, g_rdp_pin)) {
                g_pin_fails++;
                if (g_pin_fails >= 5) {
                    g_pin_lock_until = now + 10000;
                    g_pin_fails = 0;
                }
                code = 403;
                ab_buf_append(&out, "{\"ok\":false,\"error\":\"Invalid PC Remote PIN\"}");
            } else {
                g_pin_fails = 0;
                char new_tok[64] = {0};
                ab_gen_random_hex(new_tok, sizeof(new_tok));
                ab_save_rdp_token(g_appdata_dir, did, name, new_tok);
                if (g_pending.active && strcmp(g_pending.device_id, did) == 0) {
                    g_pending.active = 0;
                }
                ab_buf_append(&out, "{\"ok\":true,\"token\":");
                ab_buf_append_json_str(&out, new_tok);
                ab_buf_append(&out, "}");
            }
            LeaveCriticalSection(&g_rdp_cs);
        }
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/rdp/auth") == 0) {
        char tok[128] = {0};
        if (!ab_get_http_header(headers_block, "X-AirBridge-Token", tok, sizeof(tok))) {
            ab_json_get_str(body.data, "token", tok, sizeof(tok));
        }
        char did[96] = {0}, pname[96] = {0};
        if (g_rdp_enabled && ab_verify_rdp_token(g_appdata_dir, tok, did, sizeof(did), pname, sizeof(pname))) {
            ab_buf_append(&out, "{\"ok\":true,\"pc_name\":");
            ab_buf_append_json_str(&out, g_pc_name);
            ab_buf_append(&out, "}");
        } else {
            code = 401;
            ab_buf_append(&out, "{\"ok\":false,\"error\":\"Unauthorized\"}");
        }
    } else {
        code = 404;
        ab_buf_append(&out, "{\"ok\":false,\"error\":\"Unknown endpoint\"}");
    }

    send_http_json(s, code, out.data);
    ab_buf_free(&out);
    ab_buf_free(&body);
    closesocket(s);
    return 0;
}

static unsigned __stdcall rdp_accept_proc(void *arg) {
    (void)arg;
    while (g_rdp_running) {
        SOCKET c = accept(g_rdp_srv, NULL, NULL);
        if (c == INVALID_SOCKET) {
            if (!g_rdp_running) break;
            Sleep(20);
            continue;
        }
        HANDLE ht = (HANDLE)_beginthreadex(NULL, 0, handle_rdp_client, (void *)(uintptr_t)c, 0, NULL);
        if (ht) CloseHandle(ht);
        else closesocket(c);
    }
    return 0;
}

void ab_rdp_init(const char *appdata_dir, const char *pc_id, const char *pc_name) {
    InitializeCriticalSection(&g_rdp_cs);
    if (!g_sess_cs_init) {
        memset(&g_active_sess, 0, sizeof(g_active_sess));
        g_active_sess.sock = INVALID_SOCKET;
        InitializeCriticalSection(&g_active_sess.send_cs);
        g_sess_cs_init = 1;
    }

    ab_strlcpy(g_appdata_dir, appdata_dir, sizeof(g_appdata_dir));
    ab_strlcpy(g_pc_id, pc_id, sizeof(g_pc_id));
    ab_strlcpy(g_pc_name, pc_name, sizeof(g_pc_name));
    ab_gen_6digit_pin(g_rdp_pin, sizeof(g_rdp_pin));

    GdiplusStartupInput gsi;
    memset(&gsi, 0, sizeof(gsi));
    gsi.GdiplusVersion = 1;
    if (GdiplusStartup(&g_gdiplus_token, &gsi, NULL) == Ok) {
        g_has_jpeg_clsid = find_jpeg_clsid(&g_jpeg_clsid);
    }

    g_rdp_running = 1;
    g_rdp_srv = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (g_rdp_srv != INVALID_SOCKET) {
        BOOL opt = TRUE;
        setsockopt(g_rdp_srv, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));
        int bound = 0;
        for (int port = AB_RDP_PORT_DEFAULT; port < AB_RDP_PORT_DEFAULT + 10; port++) {
            struct sockaddr_in sin;
            memset(&sin, 0, sizeof(sin));
            sin.sin_family = AF_INET;
            sin.sin_addr.s_addr = INADDR_ANY;
            sin.sin_port = htons((unsigned short)port);
            if (bind(g_rdp_srv, (struct sockaddr *)&sin, sizeof(sin)) == 0) {
                g_rdp_port = port;
                bound = 1;
                break;
            }
        }
        if (bound && listen(g_rdp_srv, 16) == 0) {
            g_accept_thread = (HANDLE)_beginthreadex(NULL, 0, rdp_accept_proc, NULL, 0, NULL);
        } else {
            closesocket(g_rdp_srv);
            g_rdp_srv = INVALID_SOCKET;
        }
    }
}

void ab_rdp_shutdown(void) {
    g_rdp_running = 0;
    ab_rdp_disconnect_active();
    if (g_rdp_srv != INVALID_SOCKET) {
        closesocket(g_rdp_srv);
        g_rdp_srv = INVALID_SOCKET;
    }
    if (g_accept_thread) {
        WaitForSingleObject(g_accept_thread, 1500);
        CloseHandle(g_accept_thread);
        g_accept_thread = NULL;
    }
    for (int w = 0; w < 60 && g_active_sess.in_use; w++) {
        Sleep(25);
    }
    if (g_gdiplus_token) {
        GdiplusShutdown(g_gdiplus_token);
        g_gdiplus_token = 0;
    }
    if (g_sess_cs_init) {
        DeleteCriticalSection(&g_active_sess.send_cs);
        g_sess_cs_init = 0;
    }
    DeleteCriticalSection(&g_rdp_cs);
}

int ab_rdp_get_port(void) {
    return g_rdp_port;
}

int ab_rdp_is_enabled(void) {
    return g_rdp_enabled;
}

void ab_rdp_set_enabled(int enabled) {
    g_rdp_enabled = enabled ? 1 : 0;
    if (!g_rdp_enabled) {
        ab_rdp_disconnect_active();
    }
}

void ab_rdp_rotate_pin(void) {
    EnterCriticalSection(&g_rdp_cs);
    ab_gen_6digit_pin(g_rdp_pin, sizeof(g_rdp_pin));
    g_pin_fails = 0;
    g_pin_lock_until = 0;
    LeaveCriticalSection(&g_rdp_cs);
}

void ab_rdp_disconnect_active(void) {
    EnterCriticalSection(&g_rdp_cs);
    if (g_active_sess.active && g_active_sess.sock != INVALID_SOCKET) {
        g_active_sess.active = 0;
        shutdown(g_active_sess.sock, SD_BOTH);
    }
    LeaveCriticalSection(&g_rdp_cs);
}

void ab_rdp_unpair_all(void) {
    ab_rdp_disconnect_active();
    EnterCriticalSection(&g_rdp_cs);
    ab_clear_rdp_tokens(g_appdata_dir);
    ab_gen_6digit_pin(g_rdp_pin, sizeof(g_rdp_pin));
    memset(&g_pending, 0, sizeof(g_pending));
    LeaveCriticalSection(&g_rdp_cs);
}

int ab_rdp_resolve_pending(const char *device_id, int approve) {
    int ok = 0;
    EnterCriticalSection(&g_rdp_cs);
    if (g_pending.active && (!device_id || !*device_id || strcmp(g_pending.device_id, device_id) == 0)) {
        if (approve) {
            ab_gen_random_hex(g_pending.token, sizeof(g_pending.token));
            ab_save_rdp_token(g_appdata_dir, g_pending.device_id, g_pending.name, g_pending.token);
            ab_strlcpy(g_pending.status, "approved", sizeof(g_pending.status));
        } else {
            g_pending.token[0] = '\0';
            ab_strlcpy(g_pending.status, "denied", sizeof(g_pending.status));
        }
        ok = 1;
    }
    LeaveCriticalSection(&g_rdp_cs);
    return ok;
}

int ab_rdp_ensure_token_for_paired_phone(const char *device_id, const char *phone_name,
                                         char *out_tok, size_t tok_sz) {
    if (!device_id || !*device_id || !out_tok || tok_sz < 32) return 0;
    EnterCriticalSection(&g_rdp_cs);
    if (!ab_load_rdp_token(g_appdata_dir, device_id, out_tok, tok_sz) || strlen(out_tok) < 16) {
        ab_gen_random_hex(out_tok, tok_sz);
        ab_save_rdp_token(g_appdata_dir, device_id, phone_name, out_tok);
    }
    LeaveCriticalSection(&g_rdp_cs);
    return out_tok[0] != '\0';
}

void ab_rdp_build_status_json(AbBuf *out_json) {
    AbNetIface ifaces[8];
    int icnt = ab_get_ipv4_ifaces(ifaces, 8);

    EnterCriticalSection(&g_rdp_cs);
    int64_t now = ab_now_ms();
    int pend_valid = g_pending.active && strcmp(g_pending.status, "pending") == 0 &&
                     (now - g_pending.created_ms) < 120000;

    ab_buf_appendf(out_json,
                   "{\"ok\":true,\"rdp_enabled\":%s,\"rdp_port\":%d,\"pin\":",
                   g_rdp_enabled ? "true" : "false", g_rdp_port);
    ab_buf_append_json_str(out_json, g_rdp_pin);
    ab_buf_append(out_json, ",\"pc_name\":");
    ab_buf_append_json_str(out_json, g_pc_name);
    ab_buf_appendf(out_json, ",\"trusted_count\":%d,\"ips\":[", ab_count_rdp_tokens(g_appdata_dir));
    for (int i = 0; i < icnt; i++) {
        struct in_addr ia;
        ia.s_addr = ifaces[i].ip_net_order;
        char ip_s[64] = {0};
        inet_ntop(AF_INET, &ia, ip_s, sizeof(ip_s));
        if (i > 0) ab_buf_append(out_json, ",");
        ab_buf_append_json_str(out_json, ip_s);
    }
    ab_buf_appendf(out_json, "],\"session\":{\"active\":%s,\"phone_name\":",
                   g_active_sess.active ? "true" : "false");
    ab_buf_append_json_str(out_json, g_active_sess.active ? g_active_sess.phone_name : "");
    ab_buf_append(out_json, ",\"phone_ip\":");
    ab_buf_append_json_str(out_json, g_active_sess.active ? g_active_sess.phone_ip : "");
    ab_buf_appendf(out_json, ",\"fps\":%d,\"quality\":%d,\"scale\":%d}",
                   g_active_sess.fps, g_active_sess.quality, g_active_sess.scale_pct);

    ab_buf_appendf(out_json, ",\"pending\":{\"active\":%s,\"device_id\":",
                   pend_valid ? "true" : "false");
    ab_buf_append_json_str(out_json, pend_valid ? g_pending.device_id : "");
    ab_buf_append(out_json, ",\"name\":");
    ab_buf_append_json_str(out_json, pend_valid ? g_pending.name : "");
    ab_buf_append(out_json, ",\"model\":");
    ab_buf_append_json_str(out_json, pend_valid ? g_pending.model : "");
    ab_buf_append(out_json, ",\"ip\":");
    ab_buf_append_json_str(out_json, pend_valid ? g_pending.ip : "");
    ab_buf_append(out_json, "}}");
    LeaveCriticalSection(&g_rdp_cs);
}
