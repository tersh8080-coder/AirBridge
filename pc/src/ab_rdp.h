#ifndef AB_RDP_H
#define AB_RDP_H

#include <stddef.h>
#include "ab_common.h"

void ab_rdp_init(const char *appdata_dir, const char *pc_id, const char *pc_name);
void ab_rdp_shutdown(void);

int ab_rdp_get_port(void);
int ab_rdp_is_enabled(void);
void ab_rdp_set_enabled(int enabled);
void ab_rdp_rotate_pin(void);
void ab_rdp_disconnect_active(void);
void ab_rdp_unpair_all(void);
int ab_rdp_resolve_pending(const char *device_id, int approve);

int ab_rdp_ensure_token_for_paired_phone(const char *device_id, const char *phone_name,
                                         char *out_tok, size_t tok_sz);
void ab_rdp_build_status_json(AbBuf *out_json);

#endif
