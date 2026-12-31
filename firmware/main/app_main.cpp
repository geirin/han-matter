// HAN reader for Aidon (HAN-NVE) meters with Matter over Thread on ESP32-C6.
#include <app/server/CommissioningWindowManager.h>
#include <app/server/Server.h>
#include <driver/gpio.h>
#include <esp_err.h>
#include <esp_log.h>
#include <esp_matter.h>
#include <esp_openthread.h>
#include <esp_openthread_lock.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs_flash.h>
#include <openthread/platform/radio.h>

#include <lib/support/logging/CHIPLogging.h>

#include <app_openthread_config.h>
#include <common_macros.h>

#include "diag_faults.h"
#include "han_uart.h"
#include "meter_endpoints.h"
#include "net_tools.h"
#include "pin_check.h"

static const char *TAG = "app_main";

using namespace esp_matter;

[[maybe_unused]] static void button_task(void *)
{
    const gpio_num_t pin = static_cast<gpio_num_t>(CONFIG_HAN_RESET_BUTTON_GPIO);
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_INPUT);
    gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY);

    // Only react after the button has been seen released at least once, so a
    // pin that is low from boot cannot erase the configuration.
    bool armed = false;
    int last = -1;
    int held_ms = 0;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(100));
        const int level = gpio_get_level(pin);
        if (level != last) {
            ESP_LOGW(TAG, "GPIO%d (BOOT) is now %s", static_cast<int>(pin), level ? "high" : "LOW");
            last = level;
        }
        if (level != 0) {
            armed = true;
            held_ms = 0;
            continue;
        }
        if (!armed) continue;
        held_ms += 100;
        if (held_ms == 5000) {
            ESP_LOGW(TAG, "Factory reset: erasing the Matter configuration and restarting");
            esp_matter::factory_reset();
        }
    }
}

// ---------------------------------------------------------------------------
// Rollback after an OTA update: a new image boots as "pending verify". It is marked
// valid once it is attached to the Thread network (or is ready for commissioning).
// If that has not happened within 5 minutes, or it crashes first, the bootloader
// goes back to the previous image.
// ---------------------------------------------------------------------------
static bool s_pending_verify = false;

static void mark_app_valid(const char *why)
{
    if (!s_pending_verify) return;
    s_pending_verify = false;
    esp_ota_mark_app_valid_cancel_rollback();
    ESP_LOGI(TAG, "New firmware marked valid (%s)", why);
}

static void rollback_timeout_cb(void *)
{
    if (!s_pending_verify) return;
    ESP_LOGE(TAG, "New firmware not attached to Thread after 5 minutes: rolling back");
    esp_ota_mark_app_invalid_rollback_and_reboot();
}

static void check_pending_verify()
{
    esp_ota_img_states_t state;
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(running, &state) != ESP_OK || state != ESP_OTA_IMG_PENDING_VERIFY) return;
    s_pending_verify = true;
    ESP_LOGW(TAG, "Running new firmware from %s, waiting for Thread before marking it valid", running->label);
    static esp_timer_handle_t t;
    const esp_timer_create_args_t args = {.callback = rollback_timeout_cb, .name = "rollback"};
    if (esp_timer_create(&args, &t) == ESP_OK) esp_timer_start_once(t, 5 * 60 * 1000000LL);
}

static void open_commissioning_window_if_necessary()
{
    VerifyOrReturn(chip::Server::GetInstance().GetFabricTable().FabricCount() == 0);
    chip::CommissioningWindowManager &mgr = chip::Server::GetInstance().GetCommissioningWindowManager();
    VerifyOrReturn(!mgr.IsCommissioningWindowOpen());
    CHIP_ERROR err = mgr.OpenBasicCommissioningWindow(chip::System::Clock::Seconds16(300),
                                                      chip::CommissioningWindowAdvertisement::kDnssdOnly);
    if (err != CHIP_NO_ERROR) {
        ESP_LOGE(TAG, "Could not open the commissioning window: %" CHIP_ERROR_FORMAT, err.Format());
    }
}

static void app_event_cb(const ChipDeviceEvent *event, intptr_t)
{
    switch (event->Type) {
    case chip::DeviceLayer::DeviceEventType::kCommissioningComplete:
        ESP_LOGI(TAG, "Commissioning complete");
        break;
    case chip::DeviceLayer::DeviceEventType::kServerReady: {
        // Thread transmit power. Full power (20 dBm) draws about 350 mA in each
        // transmission, which is a lot for a board powered from the HAN port.
        esp_openthread_lock_acquire(portMAX_DELAY);
        otInstance *ot = esp_openthread_get_instance();
        int8_t power = 0;
        if (otPlatRadioSetTransmitPower(ot, CONFIG_HAN_THREAD_TX_POWER) != OT_ERROR_NONE ||
            otPlatRadioGetTransmitPower(ot, &power) != OT_ERROR_NONE) {
            ESP_LOGW(TAG, "Could not set the Thread transmit power");
        } else {
            ESP_LOGI(TAG, "Thread transmit power: %d dBm", power);
        }
        esp_openthread_lock_release();
    }
        // esp_matter::start() returns before the server (and the fabric table)
        // is initialised, so the commissioned state is checked here.
        if (chip::Server::GetInstance().GetFabricTable().FabricCount() > 0) {
            meter_endpoints_start_unknown();
        } else {
            mark_app_valid("not commissioned yet");
            // The Matter log is limited to errors (CONFIG_CHIP_LOG_DEFAULT_LEVEL),
            // so the stack's own QR code printout is gone. These are the codes for
            // the Matter test credentials (passcode 20202021, discriminator 3840).
            ESP_LOGI(TAG, "Not commissioned. Manual pairing code: 3497-011-2332");
            ESP_LOGI(TAG, "QR code: https://project-chip.github.io/connectedhomeip/qrcode.html?data=MT:Y.K9042C00KA0648G00");
        }
        break;
    case chip::DeviceLayer::DeviceEventType::kThreadConnectivityChange:
        if (event->ThreadConnectivityChange.Result == chip::DeviceLayer::kConnectivity_Established) {
            net_tools_log_addresses();
            mark_app_valid("attached to Thread");
        }
        break;
    case chip::DeviceLayer::DeviceEventType::kFailSafeTimerExpired:
        ESP_LOGW(TAG, "Commissioning failed (fail-safe timer expired)");
        break;
    case chip::DeviceLayer::DeviceEventType::kFabricRemoved:
        ESP_LOGI(TAG, "Removed from a Matter fabric");
        open_commissioning_window_if_necessary();
        break;
    case chip::DeviceLayer::DeviceEventType::kBLEDeinitialized:
        ESP_LOGI(TAG, "BLE shut down after commissioning");
        break;
    default:
        break;
    }
}

static esp_err_t app_identification_cb(identification::callback_type_t type, uint16_t endpoint_id, uint8_t effect_id,
                                       uint8_t effect_variant, void *)
{
    ESP_LOGI(TAG, "Identify: endpoint %u", endpoint_id);
    return ESP_OK;
}

static esp_err_t app_attribute_update_cb(attribute::callback_type_t, uint16_t, uint32_t, uint32_t,
                                         esp_matter_attr_val_t *, void *)
{
    return ESP_OK; // the device has no writable attributes
}

// CHIP's ESP32 log backend prints its prefix and line end with printf, around the
// message. Those parts bypass esp_log, so the network log got CHIP messages without
// prefix or newline, run together. Send the whole line through esp_log instead.
static void chip_log(const char *module, uint8_t category, const char *msg, va_list args)
{
    char text[160];
    vsnprintf(text, sizeof(text), msg, args);
    const esp_log_level_t level = category == chip::Logging::kLogCategory_Error      ? ESP_LOG_ERROR
                                  : category == chip::Logging::kLogCategory_Progress ? ESP_LOG_INFO
                                                                                     : ESP_LOG_DEBUG;
    const char letter = level == ESP_LOG_ERROR ? 'E' : level == ESP_LOG_INFO ? 'I' : 'D';
    esp_log_write(level, "chip", "%c (%lu) chip[%s]: %s\n", letter, (unsigned long)esp_log_timestamp(), module, text);
}

extern "C" void app_main()
{
    chip::Logging::SetLogRedirectCallback(chip_log);
    net_log_capture_start();   // keep the boot log for the network log
    check_pending_verify();

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

#if CONFIG_HAN_XIAO_ANTENNA_INTERNAL || CONFIG_HAN_XIAO_ANTENNA_EXTERNAL
    // XIAO ESP32-C6 RF switch: GPIO3 low enables it, GPIO14 low = built-in, high = U.FL.
#if CONFIG_HAN_XIAO_ANTENNA_EXTERNAL
    constexpr bool kExternalAntenna = true;
#else
    constexpr bool kExternalAntenna = false;
#endif
    gpio_set_direction(GPIO_NUM_3, GPIO_MODE_OUTPUT);
    gpio_set_level(GPIO_NUM_3, 0);
    gpio_set_direction(GPIO_NUM_14, GPIO_MODE_OUTPUT);
    gpio_set_level(GPIO_NUM_14, kExternalAntenna ? 1 : 0);
    ESP_LOGI(TAG, "XIAO antenna: %s", kExternalAntenna ? "external (U.FL)" : "built-in");
#endif

    node::config_t node_config;
    node_t *node = node::create(&node_config, app_attribute_update_cb, app_identification_cb);
    ABORT_APP_ON_FAILURE(node != nullptr, ESP_LOGE(TAG, "Could not create the Matter node"));

    err = meter_endpoints_create(node);
    ABORT_APP_ON_FAILURE(err == ESP_OK, ESP_LOGE(TAG, "Could not create the endpoints"));
    if (diag_faults_create(node) != ESP_OK) ESP_LOGE(TAG, "Could not add the fault attribute");

#if CHIP_DEVICE_CONFIG_ENABLE_THREAD
    esp_openthread_platform_config_t ot_config = {
        .radio_config = ESP_OPENTHREAD_DEFAULT_RADIO_CONFIG(),
        .host_config = ESP_OPENTHREAD_DEFAULT_HOST_CONFIG(),
        .port_config = ESP_OPENTHREAD_DEFAULT_PORT_CONFIG(),
    };
    set_openthread_platform_config(&ot_config);
#endif

    err = esp_matter::start(app_event_cb);
    ABORT_APP_ON_FAILURE(err == ESP_OK, ESP_LOGE(TAG, "Matter start failed: %d", err));
    diag_faults_start();

    err = net_tools_start();
    if (err != ESP_OK) ESP_LOGE(TAG, "Network log/OTA could not start");

    err = meter_endpoints_after_start();
    ABORT_APP_ON_FAILURE(err == ESP_OK, ESP_LOGE(TAG, "Energy cluster setup failed"));

#if CONFIG_HAN_RESET_BUTTON_GPIO >= 0
    xTaskCreate(button_task, "button", 3072, nullptr, 2, nullptr);
#endif

    err = han_uart_start(meter_endpoints_update, meter_endpoints_mark_stale);
    ABORT_APP_ON_FAILURE(err == ESP_OK, ESP_LOGE(TAG, "Could not start the HAN reader"));
}
