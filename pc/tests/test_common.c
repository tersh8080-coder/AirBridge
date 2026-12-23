#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../src/ab_common.h"

static void test_json_escape_and_backslash_parity(void) {
    AbBuf b;
    ab_buf_init(&b, 64);
    ab_buf_append(&b, "{\"pc_dir\":");
    ab_buf_append_json_str(&b, "C:\\");
    ab_buf_append(&b, ",\"name\":");
    ab_buf_append_json_str(&b, "hello \"world\"\nline2");
    ab_buf_append(&b, ",\"port\":47821,\"ok\":true}");

    char dir[128] = {0};
    char name[128] = {0};
    int port = 0;
    int ok = 0;
    assert(ab_json_get_str(b.data, "pc_dir", dir, sizeof(dir)) == 1);
    assert(strcmp(dir, "C:\\") == 0);
    assert(ab_json_get_str(b.data, "name", name, sizeof(name)) == 1);
    assert(strcmp(name, "hello \"world\"\nline2") == 0);
    assert(ab_json_get_int(b.data, "port", &port) == 1 && port == 47821);
    assert(ab_json_get_bool(b.data, "ok", &ok) == 1 && ok == 1);
    ab_buf_free(&b);
}

static void test_url_and_query_and_sanitize(void) {
    char enc[256], dec[256];
    assert(ab_url_encode("/storage/emulated/0/My Photos/pic 1.jpg", enc, sizeof(enc)) == 1);
    assert(ab_url_decode(enc, dec, sizeof(dec)) == 1);
    assert(strcmp(dec, "/storage/emulated/0/My Photos/pic 1.jpg") == 0);

    char method[16], path[128], query[256];
    assert(ab_parse_http_request_line(
        "POST /api/phone/upload?dir=%2Fsdcard%2FDownload&name=my%20video.mp4 HTTP/1.1",
        method, sizeof(method), path, sizeof(path), query, sizeof(query)) == 1);
    assert(strcmp(method, "POST") == 0);
    assert(strcmp(path, "/api/phone/upload") == 0);

    char dir[128], name[128];
    assert(ab_get_query_param(query, "dir", dir, sizeof(dir)) == 1);
    assert(strcmp(dir, "/sdcard/Download") == 0);
    assert(ab_get_query_param(query, "name", name, sizeof(name)) == 1);
    assert(strcmp(name, "my video.mp4") == 0);

    char safe[128];
    ab_sanitize_filename("../../evil/..\\..\\secret:file?.txt", safe, sizeof(safe));
    assert(strcmp(safe, "secret_file_.txt") == 0);
    ab_sanitize_filename("..", safe, sizeof(safe));
    assert(strcmp(safe, "file.bin") == 0);
}

static void test_http_headers_and_beacon_and_upsert(void) {
    const char *hdrs = "Host: 127.0.0.1:47835\r\nX-AirBridge-UI: 1\r\nContent-Length: 1048576\r\n\r\nBODY";
    int hend = ab_find_header_end(hdrs, strlen(hdrs));
    assert(hend == (int)(strlen(hdrs) - 8));

    char val[64];
    assert(ab_get_http_header(hdrs, "host", val, sizeof(val)) == 1);
    assert(strcmp(val, "127.0.0.1:47835") == 0);
    assert(ab_get_http_header(hdrs, "X-AirBridge-UI", val, sizeof(val)) == 1);
    assert(strcmp(val, "1") == 0);
    assert(ab_get_http_header(hdrs, "Content-Length", val, sizeof(val)) == 1);
    assert(strcmp(val, "1048576") == 0);

    const char *beacon = "{\"proto\":\"airbridge/1\",\"device_id\":\"dev-123\",\"name\":\"Galaxy S24\","
                         "\"model\":\"SM-S921B\",\"port\":47821,\"battery\":88,\"charging\":true,\"ip\":\"192.168.1.25\"}";
    AbDevice d;
    assert(ab_parse_beacon_json(beacon, "192.168.43.1", &d) == 1);
    assert(strcmp(d.device_id, "dev-123") == 0);
    assert(strcmp(d.name, "Galaxy S24") == 0);
    assert(strcmp(d.ip, "192.168.43.1") == 0);
    assert(d.port == 47821);
    assert(d.battery == 88);
    assert(d.charging == 1);

    AbDevice list[4];
    int cnt = 0;
    ab_upsert_device(list, &cnt, 4, &d, 1000);
    assert(cnt == 1);
    d.battery = 89;
    ab_upsert_device(list, &cnt, 4, &d, 2000);
    assert(cnt == 1);
    assert(list[0].battery == 89);
    assert(list[0].last_seen_ms == 2000);
}

int main(void) {
    test_json_escape_and_backslash_parity();
    test_url_and_query_and_sanitize();
    test_http_headers_and_beacon_and_upsert();

    /* Remote Desktop binary protocol & coordinate tests */
    {
        uint8_t hdr[AB_RDP_HEADER_SIZE];
        assert(ab_rdp_pack_header(hdr, AB_RDP_MSG_FRAME_JPEG, AB_RDP_FLAG_HAS_COORDS, 42, 123456u) == 1);
        AbRdpHeader parsed;
        assert(ab_rdp_unpack_header(hdr, &parsed) == 1);
        assert(parsed.magic == AB_RDP_MAGIC);
        assert(parsed.msg_type == AB_RDP_MSG_FRAME_JPEG);
        assert(parsed.flags == AB_RDP_FLAG_HAS_COORDS);
        assert(parsed.aux == 42);
        assert(parsed.payload_len == 123456u);

        /* Reject bad magic and oversized payload */
        hdr[0] = 'X';
        assert(ab_rdp_unpack_header(hdr, &parsed) == 0);
        assert(ab_rdp_pack_header(hdr, AB_RDP_MSG_FRAME_JPEG, 0, 0, AB_RDP_MAX_PAYLOAD + 1u) == 0);

        /* Coordinate mapping across dual-monitor virtual desktop */
        int px = 0, py = 0, ax = 0, ay = 0;
        ab_rdp_norm_to_px(0, 65535, 1920, 0, 1920, 1080, &px, &py);
        assert(px == 1920 && py == 1079);
        ab_rdp_norm_to_px(65535, 0, 1920, 0, 1920, 1080, &px, &py);
        assert(px == 3839 && py == 0);

        ab_rdp_px_to_virt_abs(1920, 540, 0, 0, 3840, 1080, &ax, &ay);
        assert(ax > 32700 && ax < 32850);
        assert(ay > 32700 && ay < 32850);

        uint16_t nx = 0, ny = 0;
        assert(ab_rdp_px_to_norm(2880, 540, 1920, 0, 1920, 1080, &nx, &ny) == 1);
        assert(nx > 32700 && nx < 32850);
        assert(ab_rdp_px_to_norm(100, 540, 1920, 0, 1920, 1080, &nx, &ny) == 0);
        assert(nx == 0);
    }

    printf("ALL C COMMON TESTS PASSED!\n");
    return 0;
}
