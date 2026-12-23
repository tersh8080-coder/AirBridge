#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ab_win_sys.h"

int64_t ab_now_ms(void) {
    return (int64_t)GetTickCount64();
}

int ab_utf8_to_wide(const char *utf8, wchar_t *wide, int wide_chars) {
    if (!wide || wide_chars <= 0) return 0;
    wide[0] = L'\0';
    if (!utf8 || !*utf8) return 1;
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, wide_chars);
    return n > 0;
}

int ab_wide_to_utf8(const wchar_t *wide, char *utf8, int utf8_bytes) {
    if (!utf8 || utf8_bytes <= 0) return 0;
    utf8[0] = '\0';
    if (!wide || !*wide) return 1;
    int n = WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, utf8_bytes, NULL, NULL);
    return n > 0;
}

static void ensure_dir_w(const wchar_t *wdir) {
    wchar_t tmp[MAX_PATH];
    wcsncpy(tmp, wdir, MAX_PATH - 1);
    tmp[MAX_PATH - 1] = L'\0';
    size_t len = wcslen(tmp);
    if (len == 0) return;
    if (tmp[len - 1] == L'\\' || tmp[len - 1] == L'/') tmp[len - 1] = L'\0';
    for (wchar_t *p = tmp + 1; *p; p++) {
        if (*p == L'\\' || *p == L'/') {
            wchar_t saved = *p;
            *p = L'\0';
            CreateDirectoryW(tmp, NULL);
            *p = saved;
        }
    }
    CreateDirectoryW(tmp, NULL);
}

void ab_init_appdata(char *out_dir, size_t sz) {
    wchar_t appdata[MAX_PATH] = {0};
    wchar_t full[MAX_PATH] = {0};
    if (SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, appdata) == S_OK) {
        _snwprintf(full, MAX_PATH, L"%ls\\AirBridge", appdata);
    } else {
        GetCurrentDirectoryW(MAX_PATH, appdata);
        _snwprintf(full, MAX_PATH, L"%ls\\AirBridgeData", appdata);
    }
    ensure_dir_w(full);
    ab_wide_to_utf8(full, out_dir, (int)sz);
}

void ab_get_pc_name(char *out, size_t sz) {
    wchar_t wname[128] = {0};
    DWORD n = 128;
    if (GetComputerNameW(wname, &n)) {
        ab_wide_to_utf8(wname, out, (int)sz);
        if (out[0]) return;
    }
    ab_strlcpy(out, "Windows PC", sz);
}

void ab_get_or_create_client_id(const char *appdata_dir, char *out, size_t sz) {
    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%s\\client_id.txt", appdata_dir);
    wchar_t wpath[MAX_PATH];
    ab_utf8_to_wide(path, wpath, MAX_PATH);
    HANDLE h = CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        char buf[96] = {0};
        DWORD r = 0;
        if (ReadFile(h, buf, sizeof(buf) - 1, &r, NULL) && r >= 8) {
            buf[r] = '\0';
            while (r > 0 && (buf[r - 1] == '\r' || buf[r - 1] == '\n' || buf[r - 1] == ' ')) {
                buf[--r] = '\0';
            }
            CloseHandle(h);
            ab_strlcpy(out, buf, sz);
            return;
        }
        CloseHandle(h);
    }
    /* Deterministic-enough unique random hex ID via CryptGenRandom / GetTickCount64 */
    HCRYPTPROV prov = 0;
    unsigned char rnd[16] = {0};
    if (CryptAcquireContextW(&prov, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
        CryptGenRandom(prov, sizeof(rnd), rnd);
        CryptReleaseContext(prov, 0);
    } else {
        uint64_t t = GetTickCount64() ^ ((uint64_t)GetCurrentProcessId() << 16);
        memcpy(rnd, &t, sizeof(t));
    }
    char cid[64];
    snprintf(cid, sizeof(cid),
             "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             rnd[0], rnd[1], rnd[2], rnd[3], rnd[4], rnd[5], rnd[6], rnd[7],
             rnd[8], rnd[9], rnd[10], rnd[11], rnd[12], rnd[13], rnd[14], rnd[15]);
    ab_strlcpy(out, cid, sz);

    HANDLE hw = CreateFileW(wpath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hw != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(hw, cid, (DWORD)strlen(cid), &w, NULL);
        CloseHandle(hw);
    }
}

static void get_tsv_file_w(const char *appdata_dir, const char *fname, wchar_t *out_w, size_t wchars) {
    char p[MAX_PATH];
    snprintf(p, sizeof(p), "%s\\%s", appdata_dir, fname);
    ab_utf8_to_wide(p, out_w, (int)wchars);
}

static char *read_entire_file_utf8(const wchar_t *wpath, size_t *out_len) {
    HANDLE h = CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 1024 * 1024) {
        CloseHandle(h);
        return NULL;
    }
    char *buf = (char *)malloc((size_t)sz.QuadPart + 1);
    if (!buf) {
        CloseHandle(h);
        return NULL;
    }
    DWORD r = 0;
    if (!ReadFile(h, buf, (DWORD)sz.QuadPart, &r, NULL)) {
        free(buf);
        CloseHandle(h);
        return NULL;
    }
    buf[r] = '\0';
    CloseHandle(h);
    if (out_len) *out_len = (size_t)r;
    return buf;
}

static int load_tsv_token(const char *appdata_dir, const char *fname, const char *device_id, char *out_tok, size_t tok_sz) {
    if (!out_tok || tok_sz == 0) return 0;
    out_tok[0] = '\0';
    if (!device_id || !*device_id) return 0;

    wchar_t wpath[MAX_PATH];
    get_tsv_file_w(appdata_dir, fname, wpath, MAX_PATH);
    size_t len = 0;
    char *data = read_entire_file_utf8(wpath, &len);
    if (!data) return 0;

    int found = 0;
    char *line = data;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        size_t l = strlen(line);
        if (l > 0 && line[l - 1] == '\r') line[l - 1] = '\0';
        char *t1 = strchr(line, '\t');
        if (t1) {
            *t1 = '\0';
            char *t2 = strchr(t1 + 1, '\t');
            if (t2) {
                *t2 = '\0';
                if (strcmp(line, device_id) == 0 && t2[1] != '\0') {
                    ab_strlcpy(out_tok, t2 + 1, tok_sz);
                    found = 1;
                    break;
                }
            }
        }
        line = nl ? (nl + 1) : NULL;
    }
    free(data);
    return found;
}

static void save_tsv_token(const char *appdata_dir, const char *fname, const char *device_id, const char *name, const char *token) {
    if (!device_id || !*device_id || !token || !*token) return;
    wchar_t wpath[MAX_PATH];
    get_tsv_file_w(appdata_dir, fname, wpath, MAX_PATH);

    AbBuf out;
    ab_buf_init(&out, 1024);

    size_t len = 0;
    char *old = read_entire_file_utf8(wpath, &len);
    if (old) {
        char *line = old;
        while (line && *line) {
            char *nl = strchr(line, '\n');
            if (nl) *nl = '\0';
            size_t l = strlen(line);
            if (l > 0 && line[l - 1] == '\r') line[l - 1] = '\0';
            if (line[0]) {
                char *tab = strchr(line, '\t');
                if (!tab || (size_t)(tab - line) != strlen(device_id) || strncmp(line, device_id, strlen(device_id)) != 0) {
                    ab_buf_append(&out, line);
                    ab_buf_append(&out, "\n");
                }
            }
            line = nl ? (nl + 1) : NULL;
        }
        free(old);
    }

    char clean_name[128];
    ab_strlcpy(clean_name, name ? name : "Android Phone", sizeof(clean_name));
    for (char *p = clean_name; *p; p++) {
        if (*p == '\t' || *p == '\r' || *p == '\n') *p = ' ';
    }
    ab_buf_appendf(&out, "%s\t%s\t%s\n", device_id, clean_name, token);

    HANDLE h = CreateFileW(wpath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, out.data, (DWORD)out.len, &w, NULL);
        CloseHandle(h);
    }
    ab_buf_free(&out);
}

static void remove_tsv_token(const char *appdata_dir, const char *fname, const char *device_id) {
    if (!device_id || !*device_id) return;
    wchar_t wpath[MAX_PATH];
    get_tsv_file_w(appdata_dir, fname, wpath, MAX_PATH);
    size_t len = 0;
    char *old = read_entire_file_utf8(wpath, &len);
    if (!old) return;

    AbBuf out;
    ab_buf_init(&out, 1024);
    char *line = old;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        size_t l = strlen(line);
        if (l > 0 && line[l - 1] == '\r') line[l - 1] = '\0';
        if (line[0]) {
            char *tab = strchr(line, '\t');
            if (!tab || (size_t)(tab - line) != strlen(device_id) || strncmp(line, device_id, strlen(device_id)) != 0) {
                ab_buf_append(&out, line);
                ab_buf_append(&out, "\n");
            }
        }
        line = nl ? (nl + 1) : NULL;
    }
    free(old);
    HANDLE h = CreateFileW(wpath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, out.data, (DWORD)out.len, &w, NULL);
        CloseHandle(h);
    }
    ab_buf_free(&out);
}

int ab_load_trusted_token(const char *appdata_dir, const char *device_id, char *out_tok, size_t tok_sz) {
    return load_tsv_token(appdata_dir, "trusted.tsv", device_id, out_tok, tok_sz);
}

void ab_save_trusted_token(const char *appdata_dir, const char *device_id, const char *name, const char *token) {
    save_tsv_token(appdata_dir, "trusted.tsv", device_id, name, token);
}

void ab_remove_trusted_token(const char *appdata_dir, const char *device_id) {
    remove_tsv_token(appdata_dir, "trusted.tsv", device_id);
}

static void fill_random_bytes(unsigned char *buf, size_t sz) {
    HCRYPTPROV prov = 0;
    if (CryptAcquireContextW(&prov, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
        if (CryptGenRandom(prov, (DWORD)sz, buf)) {
            CryptReleaseContext(prov, 0);
            return;
        }
        CryptReleaseContext(prov, 0);
    }
    uint64_t seed = GetTickCount64() ^ ((uint64_t)GetCurrentProcessId() << 20);
    for (size_t i = 0; i < sz; i++) {
        seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
        buf[i] = (unsigned char)((seed >> 24) & 0xFFu);
    }
}

void ab_gen_random_hex(char *out, size_t out_sz) {
    if (!out || out_sz < 3) return;
    size_t bytes = (out_sz - 1) / 2;
    if (bytes > 32) bytes = 32;
    unsigned char rnd[32];
    fill_random_bytes(rnd, bytes);
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < bytes; i++) {
        out[i * 2] = hex[(rnd[i] >> 4) & 0x0Fu];
        out[i * 2 + 1] = hex[rnd[i] & 0x0Fu];
    }
    out[bytes * 2] = '\0';
}

void ab_gen_6digit_pin(char *out, size_t out_sz) {
    if (!out || out_sz < 7) return;
    unsigned char rnd[4];
    fill_random_bytes(rnd, sizeof(rnd));
    uint32_t v = ((uint32_t)rnd[0] << 24) | ((uint32_t)rnd[1] << 16) | ((uint32_t)rnd[2] << 8) | (uint32_t)rnd[3];
    uint32_t code = 100000u + (v % 900000u);
    snprintf(out, out_sz, "%06u", code);
}

int ab_const_time_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    size_t la = strlen(a);
    size_t lb = strlen(b);
    if (la != lb || la == 0) return 0;
    unsigned char diff = 0;
    for (size_t i = 0; i < la; i++) {
        diff |= (unsigned char)a[i] ^ (unsigned char)b[i];
    }
    return diff == 0;
}

int ab_load_rdp_token(const char *appdata_dir, const char *device_id, char *out_tok, size_t tok_sz) {
    return load_tsv_token(appdata_dir, "trusted_rdp.tsv", device_id, out_tok, tok_sz);
}

void ab_save_rdp_token(const char *appdata_dir, const char *device_id, const char *name, const char *token) {
    save_tsv_token(appdata_dir, "trusted_rdp.tsv", device_id, name, token);
}

int ab_verify_rdp_token(const char *appdata_dir, const char *token, char *out_device_id, size_t did_sz, char *out_name, size_t name_sz) {
    if (!token || strlen(token) < 16) return 0;
    wchar_t wpath[MAX_PATH];
    get_tsv_file_w(appdata_dir, "trusted_rdp.tsv", wpath, MAX_PATH);
    size_t len = 0;
    char *data = read_entire_file_utf8(wpath, &len);
    if (!data) return 0;

    int found = 0;
    char *line = data;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        size_t l = strlen(line);
        if (l > 0 && line[l - 1] == '\r') line[l - 1] = '\0';
        char *t1 = strchr(line, '\t');
        if (t1) {
            *t1 = '\0';
            char *t2 = strchr(t1 + 1, '\t');
            if (t2) {
                *t2 = '\0';
                if (ab_const_time_eq(token, t2 + 1)) {
                    if (out_device_id) ab_strlcpy(out_device_id, line, did_sz);
                    if (out_name) ab_strlcpy(out_name, t1 + 1, name_sz);
                    found = 1;
                    break;
                }
            }
        }
        line = nl ? (nl + 1) : NULL;
    }
    free(data);
    return found;
}

void ab_clear_rdp_tokens(const char *appdata_dir) {
    wchar_t wpath[MAX_PATH];
    get_tsv_file_w(appdata_dir, "trusted_rdp.tsv", wpath, MAX_PATH);
    DeleteFileW(wpath);
}

int ab_count_rdp_tokens(const char *appdata_dir) {
    wchar_t wpath[MAX_PATH];
    get_tsv_file_w(appdata_dir, "trusted_rdp.tsv", wpath, MAX_PATH);
    size_t len = 0;
    char *data = read_entire_file_utf8(wpath, &len);
    if (!data) return 0;
    int cnt = 0;
    char *line = data;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        if (strchr(line, '\t') != NULL) cnt++;
        line = nl ? (nl + 1) : NULL;
    }
    free(data);
    return cnt;
}

void ab_get_pc_quick_dir(const char *which, char *out_utf8, size_t sz) {
    wchar_t wpath[MAX_PATH] = {0};
    if (which && strcmp(which, "desktop") == 0) {
        SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, wpath);
    } else if (which && strcmp(which, "documents") == 0) {
        SHGetFolderPathW(NULL, CSIDL_MYDOCUMENTS, NULL, 0, wpath);
    } else if (which && strcmp(which, "pictures") == 0) {
        SHGetFolderPathW(NULL, CSIDL_MYPICTURES, NULL, 0, wpath);
    } else {
        /* Downloads: try USERPROFILE\Downloads first, fallback to Desktop */
        wchar_t prof[MAX_PATH] = {0};
        if (GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH) > 0) {
            _snwprintf(wpath, MAX_PATH, L"%ls\\Downloads", prof);
            DWORD attr = GetFileAttributesW(wpath);
            if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, wpath);
            }
        } else {
            SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, wpath);
        }
    }
    ab_wide_to_utf8(wpath, out_utf8, (int)sz);
}

typedef struct {
    char name[260];
    char path[MAX_PATH * 2];
    int is_dir;
    uint64_t size;
    int64_t mtime;
} PcEntry;

static int cmp_pc_entry(const void *pa, const void *pb) {
    const PcEntry *a = (const PcEntry *)pa;
    const PcEntry *b = (const PcEntry *)pb;
    if (a->is_dir != b->is_dir) return a->is_dir ? -1 : 1;
    return _stricmp(a->name, b->name);
}

static void append_shortcut_json(AbBuf *b, int *first, const char *label, const char *path) {
    if (!path || !*path) return;
    if (!*first) ab_buf_append(b, ",");
    *first = 0;
    ab_buf_append(b, "{\"label\":");
    ab_buf_append_json_str(b, label);
    ab_buf_append(b, ",\"path\":");
    ab_buf_append_json_str(b, path);
    ab_buf_append(b, "}");
}

int ab_list_pc_dir_json(const char *raw_path, AbBuf *out_json) {
    char target_utf8[MAX_PATH * 2] = {0};
    if (!raw_path || !*raw_path || strcmp(raw_path, "~") == 0) {
        ab_get_pc_quick_dir("desktop", target_utf8, sizeof(target_utf8));
    } else {
        ab_strlcpy(target_utf8, raw_path, sizeof(target_utf8));
    }

    wchar_t wraw[MAX_PATH];
    wchar_t wfull[MAX_PATH];
    ab_utf8_to_wide(target_utf8, wraw, MAX_PATH);
    if (!GetFullPathNameW(wraw, MAX_PATH, wfull, NULL)) {
        ab_buf_append(out_json, "{\"ok\":false,\"error\":\"Invalid PC path\"}");
        return 0;
    }
    DWORD attrs = GetFileAttributesW(wfull);
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        ab_buf_append(out_json, "{\"ok\":false,\"error\":\"PC folder not found\"}");
        return 0;
    }

    /* Strip trailing slash unless drive root like C:\ */
    size_t wlen = wcslen(wfull);
    if (wlen > 3 && (wfull[wlen - 1] == L'\\' || wfull[wlen - 1] == L'/')) {
        wfull[wlen - 1] = L'\0';
    }
    char resolved_utf8[MAX_PATH * 2];
    ab_wide_to_utf8(wfull, resolved_utf8, sizeof(resolved_utf8));

    /* Compute parent path */
    char parent_utf8[MAX_PATH * 2] = {0};
    wchar_t wparent[MAX_PATH];
    wcsncpy(wparent, wfull, MAX_PATH - 1);
    wparent[MAX_PATH - 1] = L'\0';
    if (wcslen(wparent) > 3) {
        wchar_t *slash = wcsrchr(wparent, L'\\');
        if (slash) {
            if (slash == wparent + 2 && wparent[1] == L':') slash[1] = L'\0';
            else *slash = L'\0';
            ab_wide_to_utf8(wparent, parent_utf8, sizeof(parent_utf8));
        }
    }

    wchar_t wpattern[MAX_PATH];
    size_t flen = wcslen(wfull);
    if (flen > 0 && wfull[flen - 1] == L'\\') {
        _snwprintf(wpattern, MAX_PATH, L"%ls*", wfull);
    } else {
        _snwprintf(wpattern, MAX_PATH, L"%ls\\*", wfull);
    }

    WIN32_FIND_DATAW fd;
    HANDLE hf = FindFirstFileW(wpattern, &fd);
    int cap = 128;
    int count = 0;
    PcEntry *items = (PcEntry *)calloc((size_t)cap, sizeof(PcEntry));
    if (hf != INVALID_HANDLE_VALUE && items) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) continue;
            if (count >= 600) break;
            if (count >= cap) {
                cap *= 2;
                PcEntry *nitems = (PcEntry *)realloc(items, (size_t)cap * sizeof(PcEntry));
                if (!nitems) break;
                items = nitems;
            }
            PcEntry *e = &items[count];
            memset(e, 0, sizeof(*e));
            ab_wide_to_utf8(fd.cFileName, e->name, sizeof(e->name));
            wchar_t wchild[MAX_PATH];
            if (flen > 0 && wfull[flen - 1] == L'\\') {
                _snwprintf(wchild, MAX_PATH, L"%ls%ls", wfull, fd.cFileName);
            } else {
                _snwprintf(wchild, MAX_PATH, L"%ls\\%ls", wfull, fd.cFileName);
            }
            ab_wide_to_utf8(wchild, e->path, sizeof(e->path));
            e->is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 1 : 0;
            e->size = e->is_dir ? 0ULL : (((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow);
            uint64_t ft = ((uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
            if (ft > 116444736000000000ULL) {
                e->mtime = (int64_t)((ft - 116444736000000000ULL) / 10000ULL);
            }
            count++;
        } while (FindNextFileW(hf, &fd));
        FindClose(hf);
    }

    if (items && count > 1) {
        qsort(items, (size_t)count, sizeof(PcEntry), cmp_pc_entry);
    }

    ab_buf_append(out_json, "{\"ok\":true,\"path\":");
    ab_buf_append_json_str(out_json, resolved_utf8);
    ab_buf_append(out_json, ",\"parent\":");
    ab_buf_append_json_str(out_json, parent_utf8);

    /* Shortcuts */
    ab_buf_append(out_json, ",\"shortcuts\":[");
    int first_sc = 1;
    char sc_buf[MAX_PATH * 2];
    ab_get_pc_quick_dir("desktop", sc_buf, sizeof(sc_buf));
    append_shortcut_json(out_json, &first_sc, "Desktop", sc_buf);
    ab_get_pc_quick_dir("downloads", sc_buf, sizeof(sc_buf));
    append_shortcut_json(out_json, &first_sc, "Downloads", sc_buf);
    ab_get_pc_quick_dir("documents", sc_buf, sizeof(sc_buf));
    append_shortcut_json(out_json, &first_sc, "Documents", sc_buf);
    ab_get_pc_quick_dir("pictures", sc_buf, sizeof(sc_buf));
    append_shortcut_json(out_json, &first_sc, "Pictures", sc_buf);

    DWORD drives = GetLogicalDrives();
    for (int d = 0; d < 26; d++) {
        if (drives & (1u << d)) {
            char dl[8], dp[8];
            snprintf(dl, sizeof(dl), "%c:", 'A' + d);
            snprintf(dp, sizeof(dp), "%c:\\", 'A' + d);
            append_shortcut_json(out_json, &first_sc, dl, dp);
        }
    }
    ab_buf_append(out_json, "],\"entries\":[");
    for (int i = 0; i < count; i++) {
        if (i > 0) ab_buf_append(out_json, ",");
        ab_buf_append(out_json, "{\"name\":");
        ab_buf_append_json_str(out_json, items[i].name);
        ab_buf_append(out_json, ",\"path\":");
        ab_buf_append_json_str(out_json, items[i].path);
        ab_buf_appendf(out_json, ",\"is_dir\":%s,\"size\":%llu,\"mtime\":%lld}",
                       items[i].is_dir ? "true" : "false",
                       (unsigned long long)items[i].size,
                       (long long)items[i].mtime);
    }
    ab_buf_append(out_json, "]}");
    free(items);
    return 1;
}

int ab_pc_mkdir_json(const char *parent_path, const char *name, AbBuf *out_json) {
    char clean[256];
    ab_sanitize_filename(name, clean, sizeof(clean));
    char full_utf8[MAX_PATH * 2];
    snprintf(full_utf8, sizeof(full_utf8), "%s\\%s", parent_path, clean);
    wchar_t wfull[MAX_PATH];
    ab_utf8_to_wide(full_utf8, wfull, MAX_PATH);
    if (CreateDirectoryW(wfull, NULL)) {
        ab_buf_append(out_json, "{\"ok\":true,\"path\":");
        ab_buf_append_json_str(out_json, full_utf8);
        ab_buf_append(out_json, "}");
        return 1;
    }
    ab_buf_append(out_json, "{\"ok\":false,\"error\":\"Failed to create folder on PC\"}");
    return 0;
}

int ab_pc_open_path(const char *utf8_path) {
    if (!utf8_path || !*utf8_path) return 0;
    wchar_t wpath[MAX_PATH];
    ab_utf8_to_wide(utf8_path, wpath, MAX_PATH);
    HINSTANCE res = ShellExecuteW(NULL, L"open", wpath, NULL, NULL, SW_SHOWNORMAL);
    return ((INT_PTR)res > 32) ? 1 : 0;
}

int ab_pc_unique_file(const char *dir_utf8, const char *file_name,
                      wchar_t *out_wpath, size_t out_wchars,
                      char *out_utf8, size_t out_utf8_sz) {
    char clean[256];
    ab_sanitize_filename(file_name, clean, sizeof(clean));

    char base_dir[MAX_PATH * 2];
    if (!dir_utf8 || !*dir_utf8) {
        ab_get_pc_quick_dir("downloads", base_dir, sizeof(base_dir));
    } else {
        ab_strlcpy(base_dir, dir_utf8, sizeof(base_dir));
    }

    size_t dlen = strlen(base_dir);
    if (dlen > 0 && (base_dir[dlen - 1] == '\\' || base_dir[dlen - 1] == '/')) {
        base_dir[dlen - 1] = '\0';
    }

    char cand_utf8[MAX_PATH * 2];
    snprintf(cand_utf8, sizeof(cand_utf8), "%s\\%s", base_dir, clean);
    ab_utf8_to_wide(cand_utf8, out_wpath, (int)out_wchars);
    if (GetFileAttributesW(out_wpath) == INVALID_FILE_ATTRIBUTES) {
        if (out_utf8) ab_strlcpy(out_utf8, cand_utf8, out_utf8_sz);
        return 1;
    }

    const char *dot = strrchr(clean, '.');
    char stem[256];
    char ext[64] = "";
    if (dot && dot != clean) {
        size_t slen = (size_t)(dot - clean);
        if (slen >= sizeof(stem)) slen = sizeof(stem) - 1;
        memcpy(stem, clean, slen);
        stem[slen] = '\0';
        ab_strlcpy(ext, dot, sizeof(ext));
    } else {
        ab_strlcpy(stem, clean, sizeof(stem));
    }

    for (int i = 1; i < 1000; i++) {
        snprintf(cand_utf8, sizeof(cand_utf8), "%s\\%s (%d)%s", base_dir, stem, i, ext);
        ab_utf8_to_wide(cand_utf8, out_wpath, (int)out_wchars);
        if (GetFileAttributesW(out_wpath) == INVALID_FILE_ATTRIBUTES) {
            if (out_utf8) ab_strlcpy(out_utf8, cand_utf8, out_utf8_sz);
            return 1;
        }
    }
    return 0;
}

int ab_get_clipboard_utf8(AbBuf *out) {
    if (!OpenClipboard(NULL)) return 0;
    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    int ok = 0;
    if (hData) {
        wchar_t *wtxt = (wchar_t *)GlobalLock(hData);
        if (wtxt) {
            int needed = WideCharToMultiByte(CP_UTF8, 0, wtxt, -1, NULL, 0, NULL, NULL);
            if (needed > 0) {
                char *tmp = (char *)malloc((size_t)needed);
                if (tmp) {
                    WideCharToMultiByte(CP_UTF8, 0, wtxt, -1, tmp, needed, NULL, NULL);
                    ab_buf_append(out, tmp);
                    free(tmp);
                    ok = 1;
                }
            }
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
    return ok;
}

int ab_set_clipboard_utf8(const char *utf8) {
    if (!utf8) utf8 = "";
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    if (wlen <= 0) return 0;
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, (size_t)wlen * sizeof(wchar_t));
    if (!hMem) return 0;
    wchar_t *dst = (wchar_t *)GlobalLock(hMem);
    if (!dst) {
        GlobalFree(hMem);
        return 0;
    }
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, dst, wlen);
    GlobalUnlock(hMem);

    if (!OpenClipboard(NULL)) {
        GlobalFree(hMem);
        return 0;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, hMem)) {
        CloseClipboard();
        GlobalFree(hMem);
        return 0;
    }
    CloseClipboard();
    return 1;
}

int ab_get_ipv4_ifaces(AbNetIface *out_ifaces, int max_ifaces) {
    if (!out_ifaces || max_ifaces <= 0) return 0;
    ULONG buf_sz = 16384;
    PIP_ADAPTER_ADDRESSES addrs = (PIP_ADAPTER_ADDRESSES)malloc(buf_sz);
    if (!addrs) return 0;

    ULONG rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_PREFIX, NULL, addrs, &buf_sz);
    if (rc == ERROR_BUFFER_OVERFLOW) {
        free(addrs);
        addrs = (PIP_ADAPTER_ADDRESSES)malloc(buf_sz);
        if (!addrs) return 0;
        rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_PREFIX, NULL, addrs, &buf_sz);
    }

    int count = 0;
    if (rc == NO_ERROR) {
        for (PIP_ADAPTER_ADDRESSES a = addrs; a && count < max_ifaces; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp) continue;
            if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
            for (PIP_ADAPTER_UNICAST_ADDRESS ua = a->FirstUnicastAddress; ua && count < max_ifaces; ua = ua->Next) {
                if (ua->Address.lpSockaddr->sa_family != AF_INET) continue;
                struct sockaddr_in *sa = (struct sockaddr_in *)ua->Address.lpSockaddr;
                uint32_t ip_n = sa->sin_addr.s_addr;
                if ((ntohl(ip_n) & 0xFF000000u) == 0x7F000000u) continue;
                uint8_t plen = ua->OnLinkPrefixLength;
                if (plen > 32) plen = 24;
                uint32_t mask_h = plen == 0 ? 0u : (0xFFFFFFFFu << (32 - plen));
                uint32_t mask_n = htonl(mask_h);
                uint32_t bcast_n = ip_n | (~mask_n);
                out_ifaces[count].ip_net_order = ip_n;
                out_ifaces[count].mask_net_order = mask_n;
                out_ifaces[count].bcast_net_order = bcast_n;
                count++;
            }
        }
    }
    free(addrs);
    return count;
}
