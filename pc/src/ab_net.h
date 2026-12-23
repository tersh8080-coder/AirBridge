#ifndef AB_NET_H
#define AB_NET_H

#include <winsock2.h>
#include <stdint.h>
#include "ab_common.h"

typedef struct {
    int active;
    char direction[16]; /* "to_pc" or "to_phone" */
    char file_name[260];
    uint64_t bytes_done;
    uint64_t bytes_total;
    int ok;
    char message[256];
} AbTransferStatus;

void ab_net_init(void);
void ab_net_set_pc_info(const char *pc_id, const char *pc_name);
void ab_net_shutdown(void);

void ab_net_send_discover(void);
int ab_net_scan_lan(int port);
int ab_net_probe_ip(const char *ip, int port, int manual_pin);
int ab_net_get_devices(AbDevice *out_list, int max_count);

int ab_phone_request(const char *ip, int port, const char *method, const char *path_and_query,
                     const char *token, const char *json_body, int timeout_ms,
                     int *out_status, AbBuf *out_body);

int ab_transfer_phone_to_pc(const char *ip, int port, const char *token,
                            const char *phone_path, const char *pc_dir, const char *file_name,
                            char *out_saved_path, size_t saved_sz, char *err_buf, size_t err_sz);

int ab_transfer_pc_to_phone(const char *ip, int port, const char *token,
                            const char *pc_file_path, const char *phone_dir,
                            char *err_buf, size_t err_sz);

int ab_proxy_browser_upload_to_phone(SOCKET client_sock, const char *initial_bytes, int initial_len,
                                     uint64_t content_length, const char *ip, int port, const char *token,
                                     const char *phone_dir, const char *file_name, AbBuf *out_resp);

int ab_proxy_phone_download_to_browser(SOCKET client_sock, const char *ip, int port, const char *token,
                                       const char *phone_path, const char *range_hdr, int head_only);

void ab_net_get_transfer_status(AbTransferStatus *out);

#endif
