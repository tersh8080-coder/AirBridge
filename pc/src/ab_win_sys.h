#ifndef AB_WIN_SYS_H
#define AB_WIN_SYS_H

#include <stddef.h>
#include <stdint.h>
#include "ab_common.h"

typedef struct {
    uint32_t ip_net_order;
    uint32_t mask_net_order;
    uint32_t bcast_net_order;
} AbNetIface;

int64_t ab_now_ms(void);
void ab_init_appdata(char *out_dir, size_t sz);
void ab_get_pc_name(char *out, size_t sz);
void ab_get_or_create_client_id(const char *appdata_dir, char *out, size_t sz);

int ab_load_trusted_token(const char *appdata_dir, const char *device_id, char *out_tok, size_t tok_sz);
void ab_save_trusted_token(const char *appdata_dir, const char *device_id, const char *name, const char *token);
void ab_remove_trusted_token(const char *appdata_dir, const char *device_id);

void ab_gen_random_hex(char *out, size_t out_sz);
void ab_gen_6digit_pin(char *out, size_t out_sz);
int ab_const_time_eq(const char *a, const char *b);
int ab_load_rdp_token(const char *appdata_dir, const char *device_id, char *out_tok, size_t tok_sz);
void ab_save_rdp_token(const char *appdata_dir, const char *device_id, const char *name, const char *token);
int ab_verify_rdp_token(const char *appdata_dir, const char *token, char *out_device_id, size_t did_sz, char *out_name, size_t name_sz);
void ab_clear_rdp_tokens(const char *appdata_dir);
int ab_count_rdp_tokens(const char *appdata_dir);

int ab_list_pc_dir_json(const char *raw_path, AbBuf *out_json);
int ab_pc_mkdir_json(const char *parent_path, const char *name, AbBuf *out_json);
int ab_pc_open_path(const char *utf8_path);
int ab_pc_unique_file(const char *dir_utf8, const char *file_name, wchar_t *out_wpath, size_t out_wchars, char *out_utf8, size_t out_utf8_sz);
int ab_utf8_to_wide(const char *utf8, wchar_t *wide, int wide_chars);
int ab_wide_to_utf8(const wchar_t *wide, char *utf8, int utf8_bytes);

int ab_get_clipboard_utf8(AbBuf *out);
int ab_set_clipboard_utf8(const char *utf8);

int ab_get_ipv4_ifaces(AbNetIface *out_ifaces, int max_ifaces);
void ab_get_pc_quick_dir(const char *which, char *out_utf8, size_t sz);

#endif
