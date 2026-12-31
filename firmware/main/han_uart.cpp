#include "han_uart.h"
#include "diag_faults.h"

#include <driver/gpio.h>
#include <driver/uart.h>
#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

static const char *TAG = "han";

#define HAN_UART UART_NUM_1
#define STALE_AFTER_US (60LL * 1000 * 1000)
// The HAN task wakes at least every 200 ms. If it has not been round its loop for
// this long, it is stuck (for example waiting for the Matter lock), and the
// stale detection in the same task cannot react either. Restart: the energy
// counters are in NVS, and Thread/Matter come back on their own.
#define HANG_AFTER_US (120LL * 1000 * 1000)
// Fault limits (diag_faults.h): invalid frames in the last 60 minutes, and the lowest
// free heap since boot. A normal day has no invalid frames at all. The Beetle has about
// 225 kB minimum free heap in normal use, so 100 kB catches a leak long before it matters.
#define BAD_FRAMES_PER_HOUR 10
#define LOW_HEAP_BYTES (100 * 1024)

#include <atomic>
#include <esp_attr.h>
static std::atomic<int64_t> s_heartbeat{0};
// Survives the restart, so the reason can be logged after boot (the log buffer does not).
static RTC_NOINIT_ATTR uint32_t s_hang_marker;
static constexpr uint32_t kHangMarker = 0x48414E47; // "HANG"

static void hang_check(void *)
{
    const int64_t idle = esp_timer_get_time() - s_heartbeat.load();
    if (idle > HANG_AFTER_US) {
        ESP_LOGE("han", "HAN task stuck for %lld s. Restarting", idle / 1000000);
        s_hang_marker = kHangMarker;
        esp_restart();
    }
}

#if CONFIG_HAN_PARITY_EVEN
static constexpr bool kParityEven = true;
#else
static constexpr bool kParityEven = false;
#endif
#if CONFIG_HAN_UART_INVERT
static constexpr bool kInvert = true;
#else
static constexpr bool kInvert = false;
#endif

static han_frame_cb_t s_frame_cb;
static han_stale_cb_t s_stale_cb;

static void led_init()
{
#if CONFIG_HAN_LED_GPIO >= 0
    gpio_reset_pin(static_cast<gpio_num_t>(CONFIG_HAN_LED_GPIO));
    gpio_set_direction(static_cast<gpio_num_t>(CONFIG_HAN_LED_GPIO), GPIO_MODE_OUTPUT);
    gpio_set_level(static_cast<gpio_num_t>(CONFIG_HAN_LED_GPIO), 0);
#endif
}

static void led_set(bool on)
{
#if CONFIG_HAN_LED_GPIO >= 0
    gpio_set_level(static_cast<gpio_num_t>(CONFIG_HAN_LED_GPIO), on ? 1 : 0);
#else
    (void)on;
#endif
}

static void log_data(const han::MeterData &d)
{
    using namespace han;
    if (d.has(F_VOLTAGE_L1) || d.has(F_ENERGY_IMPORT)) {
        ESP_LOGI(TAG, "P=%lld W  -P=%lld W  U=%.1f/%.1f/%.1f V  I=%.2f/%.2f/%.2f A",
                 d.import_mw / 1000, d.export_mw / 1000,
                 d.voltage_mv[0] / 1000.0, d.voltage_mv[1] / 1000.0, d.voltage_mv[2] / 1000.0,
                 d.current_ma[0] / 1000.0, d.current_ma[1] / 1000.0, d.current_ma[2] / 1000.0);
        if (d.has(F_ENERGY_IMPORT)) {
            ESP_LOGI(TAG, "Energy: import %.3f kWh, export %.3f kWh (meter %s, %04u-%02u-%02u %02u:%02u)",
                     d.energy_import_mwh / 1e6, d.energy_export_mwh / 1e6, d.meter_id,
                     d.year, d.month, d.day, d.hour, d.minute);
        }
    } else {
#if CONFIG_HAN_LOG_EVERY_FRAME
        ESP_LOGI(TAG, "P=%lld W", d.import_mw / 1000);
#else
        ESP_LOGD(TAG, "P=%lld W", d.import_mw / 1000);
#endif
    }
}

static void han_task(void *)
{
    static han::FrameAssembler fa; // 2 kB, kept off the stack
    uint8_t buf[128];
    int64_t last_ok = esp_timer_get_time();
    bool stale = false;
    uint32_t ok = 0, bad = 0;
    // Per-minute statistics, to find gaps in the data
    int64_t stat_start = esp_timer_get_time(), prev_ok = 0;
    uint32_t stat_ok = 0, stat_bad = 0;
    int64_t max_gap_us = 0, max_cb_us = 0;
    uint16_t bad_per_minute[60] = {}; // invalid frames per minute, the last hour
    int minute = 0;

    while (true) {
        s_heartbeat.store(esp_timer_get_time());
        int n = uart_read_bytes(HAN_UART, buf, sizeof(buf), pdMS_TO_TICKS(200));
        led_set(false);

        for (int i = 0; i < n; i++) {
            if (!fa.push(buf[i])) continue;

            han::MeterData d;
            const size_t len = fa.frame_len();
            han::Result r = han::parse_frame(fa.frame(), len, d);
            fa.next();

            if (r != han::Result::Ok) {
                bad++;
                stat_bad++;
                ESP_LOGW(TAG, "Dropped frame (%u bytes): %s  [ok=%lu bad=%lu]",
                         static_cast<unsigned>(len), han::result_str(r),
                         static_cast<unsigned long>(ok), static_cast<unsigned long>(bad));
                continue;
            }
            ok++;
            stat_ok++;
            led_set(true);
            last_ok = esp_timer_get_time();
            if (prev_ok && last_ok - prev_ok > max_gap_us) max_gap_us = last_ok - prev_ok;
            prev_ok = last_ok;
            if (stale) diag_fault_set(DiagFault::NoHanData, false);
            stale = false;
            log_data(d);
            const int64_t t0 = esp_timer_get_time();
            if (s_frame_cb) s_frame_cb(d);
            const int64_t cb_us = esp_timer_get_time() - t0;
            if (cb_us > max_cb_us) max_cb_us = cb_us;
            if (cb_us > 1000000) {
                ESP_LOGW(TAG, "Matter update took %lld ms", cb_us / 1000);
            }
        }

        if (esp_timer_get_time() - stat_start >= 60 * 1000000LL) {
            ESP_LOGI(TAG, "Last minute: %lu frames ok, %lu bad, longest gap %lld ms, slowest Matter update %lld ms",
                     static_cast<unsigned long>(stat_ok), static_cast<unsigned long>(stat_bad),
                     max_gap_us / 1000, max_cb_us / 1000);
            stat_start = esp_timer_get_time();
            bad_per_minute[minute] = stat_bad > 0xFFFF ? 0xFFFF : stat_bad;
            minute = (minute + 1) % 60;
            uint32_t bad_hour = 0;
            for (uint16_t b : bad_per_minute) bad_hour += b;
            diag_fault_set(DiagFault::BadFrames, bad_hour >= BAD_FRAMES_PER_HOUR);
            const size_t min_heap = esp_get_minimum_free_heap_size();
            if (min_heap < LOW_HEAP_BYTES) {
                if (!(diag_faults_mask() & (1u << static_cast<int>(DiagFault::LowHeap)))) {
                    ESP_LOGW(TAG, "Minimum free heap since boot: %u bytes", static_cast<unsigned>(min_heap));
                }
                diag_fault_set(DiagFault::LowHeap, true); // the minimum only goes down: stays until restart
            }
            stat_ok = stat_bad = 0;
            max_gap_us = max_cb_us = 0;
        }

        if (!stale && esp_timer_get_time() - last_ok > STALE_AFTER_US) {
            stale = true;
            ESP_LOGW(TAG, "No valid data for 60 s. Is the HAN port enabled, and is RX connected to GPIO%d?",
                     CONFIG_HAN_UART_RX_GPIO);
            if (s_stale_cb) s_stale_cb();
            diag_fault_set(DiagFault::NoHanData, true);
        }
    }
}

esp_err_t han_uart_start(han_frame_cb_t frame_cb, han_stale_cb_t stale_cb)
{
    s_frame_cb = frame_cb;
    s_stale_cb = stale_cb;

    uart_config_t cfg = {};
    cfg.baud_rate = CONFIG_HAN_UART_BAUD;
    cfg.data_bits = UART_DATA_8_BITS;
    cfg.parity = kParityEven ? UART_PARITY_EVEN : UART_PARITY_DISABLE;
    cfg.stop_bits = UART_STOP_BITS_1;
    cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    cfg.source_clk = UART_SCLK_DEFAULT;

    ESP_ERROR_CHECK(uart_driver_install(HAN_UART, 4096, 0, 0, nullptr, 0));
    ESP_ERROR_CHECK(uart_param_config(HAN_UART, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(HAN_UART, UART_PIN_NO_CHANGE, CONFIG_HAN_UART_RX_GPIO,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    gpio_set_pull_mode(static_cast<gpio_num_t>(CONFIG_HAN_UART_RX_GPIO), GPIO_PULLUP_ONLY);
    if (kInvert) {
        ESP_ERROR_CHECK(uart_set_line_inverse(HAN_UART, UART_SIGNAL_RXD_INV));
    }

    led_init();
    if (s_hang_marker == kHangMarker) {
        ESP_LOGW(TAG, "Restarted because the HAN task was stuck for over %lld s", HANG_AFTER_US / 1000000);
        diag_fault_pulse(DiagFault::HangRestart, 3600);
    }
    s_hang_marker = 0;
    ESP_LOGI(TAG, "HAN: GPIO%d, %d baud, %s%s", CONFIG_HAN_UART_RX_GPIO, CONFIG_HAN_UART_BAUD,
             kParityEven ? "8E1" : "8N1", kInvert ? ", inverted" : "");

    s_heartbeat.store(esp_timer_get_time());
    if (xTaskCreate(han_task, "han", 6144, nullptr, 5, nullptr) != pdPASS) return ESP_FAIL;

    esp_timer_handle_t t;
    esp_timer_create_args_t args = {};
    args.callback = hang_check;
    args.name = "han_hang";
    ESP_ERROR_CHECK(esp_timer_create(&args, &t));
    return esp_timer_start_periodic(t, 10 * 1000000ULL);
}
