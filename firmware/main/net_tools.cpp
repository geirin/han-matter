#include "net_tools.h"
#include "diag_faults.h"

#include <cstdio>
#include <cstring>

#include <esp_app_desc.h>
#include <esp_heap_caps.h>
#include <esp_http_server.h>
#include <esp_log.h>
#include <esp_openthread.h>
#include <esp_openthread_lock.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <fcntl.h>
#include <lwip/sockets.h>
#include <openthread/ip6.h>

static const char *TAG = "net";

#if CONFIG_HAN_NET_TOOLS

// ---------------------------------------------------------------------------
// Log capture: everything that goes through esp_log is also copied into a ring
// buffer, which the log server sends to the connected client.
// ---------------------------------------------------------------------------
static constexpr size_t kRingSize = 8192;
static char s_ring[kRingSize];
static uint64_t s_total;                // bytes ever written (position of the next byte)
static SemaphoreHandle_t s_ring_mtx;
static vprintf_like_t s_orig_vprintf;

static void ring_append(const char *data, size_t n)
{
    if (!s_ring_mtx || xSemaphoreTake(s_ring_mtx, 0) != pdTRUE) return;   // never block a logger
    for (size_t i = 0; i < n; i++) s_ring[(s_total + i) % kRingSize] = data[i];
    s_total += n;
    xSemaphoreGive(s_ring_mtx);
}

static int log_vprintf(const char *fmt, va_list args)
{
    va_list copy;
    va_copy(copy, args);
    const int r = s_orig_vprintf(fmt, args);
    if (!xPortInIsrContext()) {
        char line[200];                                                   // logger stacks can be small
        int n = vsnprintf(line, sizeof(line), fmt, copy);
        if (n >= (int)sizeof(line)) {                                     // cut: mark it, keep the line end
            n = sizeof(line) - 1;
            memcpy(line + n - 4, "...\n", 4);
        }
        if (n > 0) ring_append(line, n);
    }
    va_end(copy);
    return r;
}

void net_log_capture_start()
{
    if (s_ring_mtx) return;
    s_ring_mtx = xSemaphoreCreateMutex();
    s_orig_vprintf = esp_log_set_vprintf(log_vprintf);
}

// Copy what the client has not seen yet. Returns the number of bytes copied.
static size_t ring_read(uint64_t &pos, char *out, size_t max)
{
    size_t n = 0;
    if (xSemaphoreTake(s_ring_mtx, pdMS_TO_TICKS(50)) != pdTRUE) return 0;
    if (s_total - pos > kRingSize) pos = s_total - kRingSize;           // client fell behind
    while (pos < s_total && n < max) out[n++] = s_ring[pos++ % kRingSize];
    xSemaphoreGive(s_ring_mtx);
    return n;
}

// The token protects all of it: the log, /info and /ota. Empty token = everything disabled.
static bool token_ok(const char *t)
{
    const char *want = CONFIG_HAN_NET_TOKEN;
    const size_t n = strlen(want);
    if (n == 0 || strlen(t) != n) return false;
    unsigned diff = 0;                                   // constant time
    for (size_t i = 0; i < n; i++) diff |= (unsigned)(t[i] ^ want[i]);
    return diff == 0;
}

// Read the first line from a new log client (the token), with a timeout.
static bool read_token_line(int c)
{
    fcntl(c, F_SETFL, 0);                                // blocking, whatever accept() gave us
    const timeval tv = {.tv_sec = 5, .tv_usec = 0};
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    char line[80];
    size_t n = 0;
    while (n < sizeof(line) - 1) {
        char ch;
        if (recv(c, &ch, 1, 0) != 1) return false;
        if (ch == '\n') break;
        if (ch != '\r') line[n++] = ch;
    }
    line[n] = 0;
    return token_ok(line);
}

// ---------------------------------------------------------------------------
// Log server: one client at a time; a new connection replaces the old one.
// The client must send the token as its first line.
// ---------------------------------------------------------------------------
static void log_server_task(void *)
{
    const int srv = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in6 addr = {};
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(CONFIG_HAN_LOG_PORT);
    if (srv < 0 || bind(srv, (sockaddr *)&addr, sizeof(addr)) != 0 || listen(srv, 1) != 0) {
        ESP_LOGE(TAG, "Log server: could not listen on port %d", CONFIG_HAN_LOG_PORT);
        vTaskDelete(nullptr);
    }
    fcntl(srv, F_SETFL, O_NONBLOCK);

    int client = -1;
    uint64_t pos = 0;
    static char buf[512];
    while (true) {
        const int c = accept(srv, nullptr, nullptr);
        if (c >= 0 && !read_token_line(c)) {
            ESP_LOGW(TAG, "Log: connection without a valid token, closed");
            close(c);
        } else if (c >= 0) {
            if (client >= 0) close(client);
            client = c;
            const timeval tv = {.tv_sec = 5, .tv_usec = 0};          // never hang on a dead client
            setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
            pos = 0;                                                     // send the history first
            const esp_app_desc_t *app = esp_app_get_description();
            const int n = snprintf(buf, sizeof(buf), "--- %s %s, up %lld s ---\n", app->project_name,
                                   app->version, esp_timer_get_time() / 1000000);
            send(client, buf, n, 0);
        }
        if (client < 0) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        const size_t n = ring_read(pos, buf, sizeof(buf));
        if (n == 0) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (send(client, buf, n, 0) < 0) {                               // client gone
            close(client);
            client = -1;
        }
    }
}

// ---------------------------------------------------------------------------
// HTTP: /info and /ota
// ---------------------------------------------------------------------------
static size_t thread_addresses(char *out, size_t max)
{
    size_t n = 0;
    out[0] = 0;
    esp_openthread_lock_acquire(portMAX_DELAY);
    otInstance *ot = esp_openthread_get_instance();
    for (const otNetifAddress *a = ot ? otIp6GetUnicastAddresses(ot) : nullptr; a && n < max; a = a->mNext) {
        char s[OT_IP6_ADDRESS_STRING_SIZE];
        otIp6AddressToString(&a->mAddress, s, sizeof(s));
        n += snprintf(out + n, max - n, "%s\"%s\"", n ? "," : "", s);
        if (n >= max) {
            n = max - 1;
            break;
        }
    }
    esp_openthread_lock_release();
    return n;
}

void net_tools_log_addresses()
{
    // One line per address, so the lines stay short enough for the log buffer.
    esp_openthread_lock_acquire(portMAX_DELAY);
    otInstance *ot = esp_openthread_get_instance();
    for (const otNetifAddress *a = ot ? otIp6GetUnicastAddresses(ot) : nullptr; a; a = a->mNext) {
        char s[OT_IP6_ADDRESS_STRING_SIZE];
        otIp6AddressToString(&a->mAddress, s, sizeof(s));
        ESP_LOGI(TAG, "Thread address %s", s);
    }
    esp_openthread_lock_release();
}

static bool http_token_ok(httpd_req_t *req)
{
    char token[80] = "";
    if (httpd_req_get_hdr_value_str(req, "X-Token", token, sizeof(token)) == ESP_OK && token_ok(token)) return true;
    ESP_LOGW(TAG, "HTTP %s: wrong or missing token", req->uri);
    httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Wrong or missing token");
    return false;
}

// Written by tools/han-build.sh (git describe). Missing in a manual build.
#if __has_include("build_info.h")
#include "build_info.h"
#endif
#ifndef HAN_GIT_VERSION
#define HAN_GIT_VERSION "unknown"
#endif

static esp_err_t info_get(httpd_req_t *req)
{
    if (!http_token_ok(req)) return ESP_FAIL;
    const esp_app_desc_t *app = esp_app_get_description();
    const esp_partition_t *running = esp_ota_get_running_partition();
    char addrs[400];
    thread_addresses(addrs, sizeof(addrs));
    // SHA-256 of the ELF, also stored in the image file: lets han-build.sh check that
    // the device runs exactly the image it uploaded.
    char sha[65];
    for (int i = 0; i < 32; i++) snprintf(sha + 2 * i, 3, "%02x", app->app_elf_sha256[i]);
    char body[900];
    const int n = snprintf(body, sizeof(body),
        "{\"project\":\"%s\",\"version\":\"%s\",\"git\":\"%s\",\"idf\":\"%s\",\"built\":\"%s %s\",\"partition\":\"%s\","
        "\"elf_sha256\":\"%s\","
        "\"uptime_s\":%lld,\"reset_reason\":%d,\"free_heap\":%u,\"min_free_heap\":%u,\"faults\":%u,"
        "\"addresses\":[%s]}\n",
        app->project_name, app->version, HAN_GIT_VERSION, app->idf_ver, app->date, app->time, running ? running->label : "?", sha,
        esp_timer_get_time() / 1000000, (int)esp_reset_reason(), (unsigned)esp_get_free_heap_size(),
        (unsigned)esp_get_minimum_free_heap_size(), (unsigned)diag_faults_mask(), addrs);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, body, n);
}

static void restart_cb(void *) { esp_restart(); }

static esp_err_t ota_post(httpd_req_t *req)
{
    if (!http_token_ok(req)) return ESP_FAIL;
    const esp_partition_t *part = esp_ota_get_next_update_partition(nullptr);
    if (!part || req->content_len == 0 || req->content_len > part->size) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "No image, or image too large");
        return ESP_FAIL;
    }
    esp_ota_handle_t h;
    if (esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &h) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "esp_ota_begin failed");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "OTA: receiving %u bytes into %s", (unsigned)req->content_len, part->label);
    static char buf[2048];
    size_t left = req->content_len, done = 0;
    int last_pct = -1, timeouts = 0;
    const int64_t t0 = esp_timer_get_time();
    while (left > 0) {
        const int r = httpd_req_recv(req, buf, left < sizeof(buf) ? left : sizeof(buf));
        if (r == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 5) continue;
        if (r <= 0 || esp_ota_write(h, buf, r) != ESP_OK) {
            esp_ota_abort(h);
            ESP_LOGE(TAG, "OTA: transfer failed after %u bytes", (unsigned)done);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Transfer or write failed");
            return ESP_FAIL;
        }
        timeouts = 0;
        left -= r;
        done += r;
        const int pct = (int)(done * 100 / req->content_len);
        if (pct / 10 != last_pct / 10) {
            ESP_LOGI(TAG, "OTA: %d %%", pct);
            last_pct = pct;
        }
    }
    if (esp_ota_end(h) != ESP_OK || esp_ota_set_boot_partition(part) != ESP_OK) {
        ESP_LOGE(TAG, "OTA: image not valid");
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Image not valid");
        return ESP_FAIL;
    }
    const int secs = (int)((esp_timer_get_time() - t0) / 1000000);
    ESP_LOGI(TAG, "OTA: done in %d s, restarting into %s", secs, part->label);
    char msg[96];
    snprintf(msg, sizeof(msg), "OK: %u bytes in %d s, restarting into %s\n", (unsigned)done, secs, part->label);
    httpd_resp_sendstr(req, msg);

    static esp_timer_handle_t t;
    const esp_timer_create_args_t args = {.callback = restart_cb, .name = "ota_restart"};
    if (esp_timer_create(&args, &t) == ESP_OK) esp_timer_start_once(t, 1500 * 1000);
    return ESP_OK;
}

esp_err_t net_tools_start()
{
    net_log_capture_start();
    if (CONFIG_HAN_NET_TOKEN[0] == 0) {
        ESP_LOGW(TAG, "No CONFIG_HAN_NET_TOKEN: network log, /info and /ota are disabled");
        return ESP_OK;
    }
    if (xTaskCreate(log_server_task, "netlog", 3584, nullptr, 3, nullptr) != pdPASS) return ESP_FAIL;

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = CONFIG_HAN_OTA_PORT;
    cfg.ctrl_port = CONFIG_HAN_OTA_PORT + 1;
    cfg.max_open_sockets = 2;
    cfg.stack_size = 6144;
    cfg.recv_wait_timeout = 20;      // Thread is slow; a few lost frames must not abort the OTA
    cfg.send_wait_timeout = 20;
    cfg.lru_purge_enable = true;
    httpd_handle_t srv = nullptr;
    if (httpd_start(&srv, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "HTTP server: could not start on port %d", CONFIG_HAN_OTA_PORT);
        return ESP_FAIL;
    }
    const httpd_uri_t info = {.uri = "/info", .method = HTTP_GET, .handler = info_get, .user_ctx = nullptr};
    const httpd_uri_t ota = {.uri = "/ota", .method = HTTP_POST, .handler = ota_post, .user_ctx = nullptr};
    httpd_register_uri_handler(srv, &info);
    httpd_register_uri_handler(srv, &ota);
    ESP_LOGI(TAG, "Log on TCP port %d, info and OTA on HTTP port %d (token required)", CONFIG_HAN_LOG_PORT,
             CONFIG_HAN_OTA_PORT);
    return ESP_OK;
}

#else  // !CONFIG_HAN_NET_TOOLS

void net_log_capture_start() {}
esp_err_t net_tools_start() { return ESP_OK; }
void net_tools_log_addresses() {}

#endif
