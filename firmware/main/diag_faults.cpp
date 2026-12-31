#include "diag_faults.h"

#include <atomic>

#include <app/clusters/general-diagnostics-server/CodegenIntegration.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <lib/support/TypeTraits.h>
#include <platform/CHIPDeviceLayer.h>
#include <platform/ESP32/DiagnosticDataProviderImpl.h>

using namespace chip;
using namespace chip::DeviceLayer;
using chip::app::Clusters::GeneralDiagnostics::HardwareFaultEnum;

static const char *TAG = "faults";

static std::atomic<uint32_t> s_mask{0};

static const char *const kNames[] = {"no HAN data", "many invalid frames", "low free heap", "restarted after a hang"};
static_assert(sizeof(kNames) / sizeof(kNames[0]) == static_cast<size_t>(DiagFault::Count), "kNames");

static HardwareFaultEnum hw_fault(int bit)
{
    return bit == static_cast<int>(DiagFault::NoHanData) ? HardwareFaultEnum::kSensor : HardwareFaultEnum::kUnspecified;
}

// Our faults as the attribute's list: each HardwareFault once.
static void to_list(uint32_t mask, GeneralFaults<kMaxHardwareFaults> &out)
{
    uint32_t added = 0; // bit per HardwareFaultEnum value
    for (int bit = 0; bit < static_cast<int>(DiagFault::Count); bit++) {
        if (!(mask & (1u << bit))) continue;
        const uint8_t v = to_underlying(hw_fault(bit));
        if (added & (1u << v)) continue;
        added |= 1u << v;
        out.add(v);
    }
}

// The ESP32 provider, plus our hardware faults.
class HanDiagnosticDataProvider : public DiagnosticDataProviderImpl {
public:
    CHIP_ERROR GetActiveHardwareFaults(GeneralFaults<kMaxHardwareFaults> &faults) override
    {
        to_list(s_mask.load(), faults);
        return CHIP_NO_ERROR;
    }
};
static HanDiagnosticDataProvider s_provider;

esp_err_t diag_faults_create(esp_matter::node_t *node)
{
    using namespace esp_matter;
    cluster_t *gd = cluster::get(endpoint::get(node, 0), chip::app::Clusters::GeneralDiagnostics::Id);
    if (!gd) return ESP_FAIL;
    if (!cluster::general_diagnostics::attribute::create_active_hardware_faults(gd, nullptr, 0, 0)) return ESP_FAIL;
    cluster::general_diagnostics::event::create_hardware_fault_change(gd);
    return ESP_OK;
}

void diag_faults_start()
{
    // InitChipStack() (in esp_matter::start) installs the ESP32 provider; replace it.
    SetDiagnosticDataProvider(&s_provider);
}

// On the Matter thread: attribute report and HardwareFaultChange event.
static void notify(intptr_t arg)
{
    const uint32_t prev = static_cast<uint32_t>(arg) & 0xFFFF, cur = static_cast<uint32_t>(arg) >> 16;
    GeneralFaults<kMaxHardwareFaults> p, c;
    to_list(prev, p);
    to_list(cur, c);
    chip::app::Clusters::GeneralDiagnostics::GlobalNotifyHardwareFaultsDetect(p, c);
}

void diag_fault_set(DiagFault fault, bool active)
{
    const uint32_t bit = 1u << static_cast<int>(fault);
    const uint32_t prev = active ? s_mask.fetch_or(bit) : s_mask.fetch_and(~bit);
    const uint32_t cur = active ? (prev | bit) : (prev & ~bit);
    if (cur == prev) return;
    if (active) {
        ESP_LOGW(TAG, "Fault: %s", kNames[static_cast<int>(fault)]);
    } else {
        ESP_LOGI(TAG, "Fault cleared: %s", kNames[static_cast<int>(fault)]);
    }
    PlatformMgr().ScheduleWork(notify, static_cast<intptr_t>(prev | (cur << 16)));
}

static void pulse_end(void *arg)
{
    diag_fault_set(static_cast<DiagFault>(reinterpret_cast<intptr_t>(arg)), false);
}

void diag_fault_pulse(DiagFault fault, uint32_t seconds)
{
    diag_fault_set(fault, true);
    esp_timer_create_args_t args = {};
    args.callback = pulse_end;
    args.arg = reinterpret_cast<void *>(static_cast<intptr_t>(fault));
    args.name = "fault_pulse";
    esp_timer_handle_t t;
    if (esp_timer_create(&args, &t) == ESP_OK) esp_timer_start_once(t, seconds * 1000000ULL);
}

uint32_t diag_faults_mask()
{
    return s_mask.load();
}
