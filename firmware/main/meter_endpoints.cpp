#include "meter_endpoints.h"
#include "energy_guard.h"

#include <esp_log.h>
#include <esp_matter_core.h>
#include <nvs.h>

#include <app/clusters/electrical-energy-measurement-server/ElectricalEnergyMeasurementCluster.h>
#include <app/clusters/electrical-power-measurement-server/electrical-power-measurement-server.h>
#include <app/data-model/List.h>
#include <app/data-model/Nullable.h>
#include <app/reporting/reporting.h>
#include <app/server/Server.h>
#include <system/SystemClock.h>

#include <memory>

using namespace chip;
using namespace chip::app;
using namespace chip::app::Clusters;
using namespace esp_matter;

namespace EPM = chip::app::Clusters::ElectricalPowerMeasurement;
namespace EEM = chip::app::Clusters::ElectricalEnergyMeasurement;

static const char *TAG = "meter";

// ---------------------------------------------------------------------------
// Accuracy declarations. Matter requires the Accuracy list to describe every
// quantity the endpoint reports. HAN meters are class B (about 1 %).
// ---------------------------------------------------------------------------
namespace {

using AccRange = EPM::Structs::MeasurementAccuracyRangeStruct::Type;
using Accuracy = EPM::Structs::MeasurementAccuracyStruct::Type;

const AccRange kPowerRanges[] = {
    {
        .rangeMin       = -100'000'000, // -100 kW (mW)
        .rangeMax       = 100'000'000,  //  100 kW
        .percentMax     = MakeOptional(static_cast<chip::Percent100ths>(200)),
        .percentMin     = MakeOptional(static_cast<chip::Percent100ths>(50)),
        .percentTypical = MakeOptional(static_cast<chip::Percent100ths>(100)),
    },
};

const AccRange kCurrentRanges[] = {
    {
        .rangeMin       = 0,
        .rangeMax       = 125'000, // 125 A (mA)
        .percentMax     = MakeOptional(static_cast<chip::Percent100ths>(200)),
        .percentMin     = MakeOptional(static_cast<chip::Percent100ths>(50)),
        .percentTypical = MakeOptional(static_cast<chip::Percent100ths>(100)),
    },
};

const AccRange kVoltageRanges[] = {
    {
        .rangeMin       = 0,
        .rangeMax       = 500'000, // 500 V (mV)
        .percentMax     = MakeOptional(static_cast<chip::Percent100ths>(100)),
        .percentMin     = MakeOptional(static_cast<chip::Percent100ths>(20)),
        .percentTypical = MakeOptional(static_cast<chip::Percent100ths>(50)),
    },
};

const AccRange kReactiveRanges[] = {
    {
        .rangeMin       = -100'000'000,
        .rangeMax       = 100'000'000,
        .percentMax     = MakeOptional(static_cast<chip::Percent100ths>(300)),
        .percentMin     = MakeOptional(static_cast<chip::Percent100ths>(100)),
        .percentTypical = MakeOptional(static_cast<chip::Percent100ths>(200)),
    },
};

const Accuracy kTotalAccuracy[] = {
    {
        .measurementType  = EPM::MeasurementTypeEnum::kActivePower,
        .measured         = true,
        .minMeasuredValue = -100'000'000,
        .maxMeasuredValue = 100'000'000,
        .accuracyRanges   = DataModel::List<const AccRange>(kPowerRanges),
    },
    {
        .measurementType  = EPM::MeasurementTypeEnum::kReactivePower,
        .measured         = true,
        .minMeasuredValue = -100'000'000,
        .maxMeasuredValue = 100'000'000,
        .accuracyRanges   = DataModel::List<const AccRange>(kReactiveRanges),
    },
};

const Accuracy kPhaseAccuracy[] = {
    {
        .measurementType  = EPM::MeasurementTypeEnum::kVoltage,
        .measured         = true,
        .minMeasuredValue = 0,
        .maxMeasuredValue = 500'000,
        .accuracyRanges   = DataModel::List<const AccRange>(kVoltageRanges),
    },
    {
        .measurementType  = EPM::MeasurementTypeEnum::kActiveCurrent,
        .measured         = true,
        .minMeasuredValue = 0,
        .maxMeasuredValue = 125'000,
        .accuracyRanges   = DataModel::List<const AccRange>(kCurrentRanges),
    },
    {
        .measurementType  = EPM::MeasurementTypeEnum::kActivePower,
        .measured         = true,
        .minMeasuredValue = -100'000'000,
        .maxMeasuredValue = 100'000'000,
        .accuracyRanges   = DataModel::List<const AccRange>(kPowerRanges),
    },
};

// ---------------------------------------------------------------------------
// Delegate: holds the values the Electrical Power Measurement server reads.
// esp-matter creates the server instance itself and calls SetEndpointId().
// ---------------------------------------------------------------------------
class HanPowerDelegate : public EPM::Delegate {
public:
    HanPowerDelegate(const Accuracy *acc, uint8_t n, bool phase) : mAcc(acc), mAccCount(n)
    {
        if (phase) mActivePower.SetNull();
    }

    EPM::PowerModeEnum GetPowerMode() override { return EPM::PowerModeEnum::kAc; }
    uint8_t GetNumberOfMeasurementTypes() override { return mAccCount; }

    CHIP_ERROR StartAccuracyRead() override { return CHIP_NO_ERROR; }
    CHIP_ERROR GetAccuracyByIndex(uint8_t i, Accuracy &out) override
    {
        if (i >= mAccCount) return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
        out = mAcc[i];
        return CHIP_NO_ERROR;
    }
    CHIP_ERROR EndAccuracyRead() override { return CHIP_NO_ERROR; }

    CHIP_ERROR StartRangesRead() override { return CHIP_NO_ERROR; }
    CHIP_ERROR GetRangeByIndex(uint8_t, EPM::Structs::MeasurementRangeStruct::Type &) override
    {
        return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
    }
    CHIP_ERROR EndRangesRead() override { return CHIP_NO_ERROR; }

    CHIP_ERROR StartHarmonicCurrentsRead() override { return CHIP_NO_ERROR; }
    CHIP_ERROR GetHarmonicCurrentsByIndex(uint8_t, EPM::Structs::HarmonicMeasurementStruct::Type &) override
    {
        return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
    }
    CHIP_ERROR EndHarmonicCurrentsRead() override { return CHIP_NO_ERROR; }

    CHIP_ERROR StartHarmonicPhasesRead() override { return CHIP_NO_ERROR; }
    CHIP_ERROR GetHarmonicPhasesByIndex(uint8_t, EPM::Structs::HarmonicMeasurementStruct::Type &) override
    {
        return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
    }
    CHIP_ERROR EndHarmonicPhasesRead() override { return CHIP_NO_ERROR; }

    DataModel::Nullable<int64_t> GetVoltage() override { return mVoltage; }
    DataModel::Nullable<int64_t> GetActiveCurrent() override { return mActiveCurrent; }
    DataModel::Nullable<int64_t> GetReactiveCurrent() override { return DataModel::NullNullable; }
    DataModel::Nullable<int64_t> GetApparentCurrent() override { return DataModel::NullNullable; }
    DataModel::Nullable<int64_t> GetActivePower() override { return mActivePower; }
    DataModel::Nullable<int64_t> GetReactivePower() override { return mReactivePower; }
    DataModel::Nullable<int64_t> GetApparentPower() override { return DataModel::NullNullable; }
    DataModel::Nullable<int64_t> GetRMSVoltage() override { return DataModel::NullNullable; }
    DataModel::Nullable<int64_t> GetRMSCurrent() override { return DataModel::NullNullable; }
    DataModel::Nullable<int64_t> GetRMSPower() override { return DataModel::NullNullable; }
    DataModel::Nullable<int64_t> GetFrequency() override { return DataModel::NullNullable; }
    DataModel::Nullable<int64_t> GetPowerFactor() override { return DataModel::NullNullable; }
    DataModel::Nullable<int64_t> GetNeutralCurrent() override { return DataModel::NullNullable; }

    // Setters: only report when the value actually changes.
    void SetActivePower(DataModel::Nullable<int64_t> v) { set(mActivePower, v, EPM::Attributes::ActivePower::Id); }
    void SetReactivePower(DataModel::Nullable<int64_t> v) { set(mReactivePower, v, EPM::Attributes::ReactivePower::Id); }
    void SetVoltage(DataModel::Nullable<int64_t> v) { set(mVoltage, v, EPM::Attributes::Voltage::Id); }
    void SetActiveCurrent(DataModel::Nullable<int64_t> v) { set(mActiveCurrent, v, EPM::Attributes::ActiveCurrent::Id); }

private:
    void set(DataModel::Nullable<int64_t> &field, const DataModel::Nullable<int64_t> &v, AttributeId attr)
    {
        if (field == v) return;
        field = v;
        MatterReportingAttributeChangeCallback(mEndpointId, EPM::Id, attr);
    }

    const Accuracy *mAcc;
    uint8_t mAccCount;
    // Start at 0 instead of null. Home Assistant only creates entities for
    // attributes that have a value when the device is added, so null here
    // would mean a missing entity until the next interview. Already
    // commissioned devices switch to null at start (meter_endpoints_start_unknown). Values the meter
    // turns out not to send are set back to null after the first full list.
    // Per-phase power is not sent by Norwegian Aidon meters and starts as null.
    DataModel::Nullable<int64_t> mActivePower = DataModel::MakeNullable<int64_t>(0);
    DataModel::Nullable<int64_t> mReactivePower = DataModel::MakeNullable<int64_t>(0);
    DataModel::Nullable<int64_t> mVoltage = DataModel::MakeNullable<int64_t>(0);
    DataModel::Nullable<int64_t> mActiveCurrent = DataModel::MakeNullable<int64_t>(0);
};

HanPowerDelegate gTotal(kTotalAccuracy, MATTER_ARRAY_SIZE(kTotalAccuracy), false);
HanPowerDelegate gPhase[3] = {
    HanPowerDelegate(kPhaseAccuracy, MATTER_ARRAY_SIZE(kPhaseAccuracy), true),
    HanPowerDelegate(kPhaseAccuracy, MATTER_ARRAY_SIZE(kPhaseAccuracy), true),
    HanPowerDelegate(kPhaseAccuracy, MATTER_ARRAY_SIZE(kPhaseAccuracy), true),
};
bool gPhaseEnabled = false;
bool gSeenFullList = false;

uint16_t gTotalEndpoint = 0;
std::unique_ptr<EEM::ElectricalEnergyMeasurementAttrAccess> gEnergyAccess;

// Last known values: list 1 (every 2.5 s) only contains imported power,
// so export has to be remembered from the previous list 2.
int64_t gLastImport = 0, gLastExport = 0;
bool gHaveImport = false, gHaveExport = false;

DataModel::Nullable<int64_t> N(int64_t v) { return DataModel::MakeNullable(v); }

// ---------------------------------------------------------------------------
// Energy counters in NVS. Aidon only sends them once an hour (list 3), so the
// last values are stored and published at boot. That way the energy entities
// exist as soon as the device is added, as long as it has seen one hourly
// reading before. Nothing is published before that: a counter starting at 0
// and jumping to the real value would show up as a huge consumption in the
// Home Assistant energy dashboard.
// ---------------------------------------------------------------------------
constexpr char kNvsNamespace[] = "han";
constexpr char kKeyImport[]    = "e_imp";
constexpr char kKeyExport[]    = "e_exp";

han::EnergyGuard gGuardImport, gGuardExport;

// Runs the reading through the guard. Returns true if it may be published.
bool energy_ok(han::EnergyGuard &g, const char *name, int64_t mwh)
{
    const int64_t before = g.last();
    switch (g.check(mwh)) {
    case han::EnergyGuard::Verdict::Accept:
        return true;
    case han::EnergyGuard::Verdict::Hold:
        ESP_LOGW(TAG, "%s counter went from %.3f to %.3f kWh. Not published unless the next reading confirms it",
                 name, before / 1e6, mwh / 1e6);
        return false;
    case han::EnergyGuard::Verdict::Confirmed:
        ESP_LOGW(TAG, "%s counter change to %.3f kWh confirmed (meter replaced or reset?). Publishing it",
                 name, mwh / 1e6);
        return true;
    }
    return false;
}

bool nvs_load(const char *key, int64_t &out)
{
    nvs_handle_t h;
    if (nvs_open(kNvsNamespace, NVS_READONLY, &h) != ESP_OK) return false;
    const bool ok = nvs_get_i64(h, key, &out) == ESP_OK;
    nvs_close(h);
    return ok;
}

void nvs_store(const char *key, int64_t value)
{
    int64_t old;
    if (nvs_load(key, old) && old == value) return;
    nvs_handle_t h;
    if (nvs_open(kNvsNamespace, NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_i64(h, key, value) != ESP_OK || nvs_commit(h) != ESP_OK) {
        ESP_LOGW(TAG, "Could not store %s in NVS", key);
    }
    nvs_close(h);
}

void publish_energy(bool hasImport, int64_t importMwh, bool hasExport, int64_t exportMwh)
{
    // endSystime is system time in microseconds (systime-us).
    const uint64_t now = System::SystemClock().GetMonotonicMicroseconds64().count();
    Optional<EEM::Structs::EnergyMeasurementStruct::Type> imported, exported;
    if (hasImport) {
        EEM::Structs::EnergyMeasurementStruct::Type e;
        e.energy     = importMwh;
        e.endSystime = MakeOptional(now);
        imported.SetValue(e);
    }
    if (hasExport) {
        EEM::Structs::EnergyMeasurementStruct::Type e;
        e.energy     = exportMwh;
        e.endSystime = MakeOptional(now);
        exported.SetValue(e);
    }
    if (!EEM::NotifyCumulativeEnergyMeasured(gTotalEndpoint, imported, exported)) {
        ESP_LOGW(TAG, "Could not update energy counters");
        return;
    }
    // NotifyCumulativeEnergyMeasured stores the values and sends the event, but
    // the attribute changes are not reported to subscribers. Without this, the
    // controller only sees new counter values when it re-reads the device.
    if (hasImport) MatterReportingAttributeChangeCallback(gTotalEndpoint, EEM::Id, EEM::Attributes::CumulativeEnergyImported::Id);
    if (hasExport) MatterReportingAttributeChangeCallback(gTotalEndpoint, EEM::Id, EEM::Attributes::CumulativeEnergyExported::Id);
}

endpoint_t *create_sensor(node_t *node, HanPowerDelegate *delegate, bool phase)
{
    endpoint::electrical_sensor::config_t cfg;
    cfg.electrical_power_measurement.feature_flags =
        cluster::electrical_power_measurement::feature::alternating_current::get_id();
    cfg.electrical_power_measurement.delegate = delegate;

    endpoint_t *ep = endpoint::electrical_sensor::create(node, &cfg, ENDPOINT_FLAG_NONE, nullptr);
    if (!ep) return nullptr;

    // Optional attributes must exist in the data model before start(), so
    // esp-matter reports them as supported when the server instance is created.
    cluster_t *epm = cluster::get(ep, EPM::Id);
    if (phase) {
        cluster::electrical_power_measurement::attribute::create_voltage(epm, nullable<int64_t>());
        cluster::electrical_power_measurement::attribute::create_active_current(epm, nullable<int64_t>());
    } else {
        cluster::electrical_power_measurement::attribute::create_reactive_power(epm, nullable<int64_t>());
    }
    return ep;
}

} // namespace

esp_err_t meter_endpoints_create(node_t *node)
{
    endpoint_t *total = create_sensor(node, &gTotal, false);
    if (!total) {
        ESP_LOGE(TAG, "Could not create the endpoint for the whole installation");
        return ESP_FAIL;
    }
    gTotalEndpoint = endpoint::get_id(total);

    cluster::electrical_energy_measurement::config_t eem;
    eem.feature_flags = cluster::electrical_energy_measurement::feature::imported_energy::get_id() |
                        cluster::electrical_energy_measurement::feature::exported_energy::get_id() |
                        cluster::electrical_energy_measurement::feature::cumulative_energy::get_id();
    if (!cluster::electrical_energy_measurement::create(total, &eem, CLUSTER_FLAG_SERVER)) {
        ESP_LOGE(TAG, "Could not create the energy cluster");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "Endpoint %u: whole installation (power + energy)", gTotalEndpoint);

#if CONFIG_HAN_PHASE_ENDPOINTS
    for (int p = 0; p < 3; p++) {
        endpoint_t *ep = create_sensor(node, &gPhase[p], true);
        if (!ep) {
            ESP_LOGE(TAG, "Could not create the endpoint for L%d", p + 1);
            return ESP_FAIL;
        }
        ESP_LOGI(TAG, "Endpoint %u: phase L%d", endpoint::get_id(ep), p + 1);
    }
    gPhaseEnabled = true;
#endif
    return ESP_OK;
}

esp_err_t meter_endpoints_after_start()
{
    lock::ScopedChipStackLock lock(portMAX_DELAY);

    gEnergyAccess = std::make_unique<EEM::ElectricalEnergyMeasurementAttrAccess>(
        BitMask<EEM::Feature, uint32_t>(EEM::Feature::kImportedEnergy, EEM::Feature::kExportedEnergy,
                                        EEM::Feature::kCumulativeEnergy),
        BitMask<EEM::OptionalAttributes, uint32_t>());
    CHIP_ERROR err = gEnergyAccess->Init();
    if (err != CHIP_NO_ERROR) {
        ESP_LOGE(TAG, "Energy cluster: Init failed: %" CHIP_ERROR_FORMAT, err.Format());
        return ESP_FAIL;
    }

    static const EEM::Structs::MeasurementAccuracyRangeStruct::Type energyRanges[] = {
        {
            .rangeMin       = 0,
            .rangeMax       = 1'000'000'000'000'000, // 1 TWh in mWh
            .percentMax     = MakeOptional(static_cast<chip::Percent100ths>(200)),
            .percentMin     = MakeOptional(static_cast<chip::Percent100ths>(50)),
            .percentTypical = MakeOptional(static_cast<chip::Percent100ths>(100)),
        },
    };
    EEM::Structs::MeasurementAccuracyStruct::Type acc = {
        .measurementType  = EEM::MeasurementTypeEnum::kElectricalEnergy,
        .measured         = true,
        .minMeasuredValue = 0,
        .maxMeasuredValue = 1'000'000'000'000'000,
        .accuracyRanges   = DataModel::List<const EEM::Structs::MeasurementAccuracyRangeStruct::Type>(energyRanges),
    };
    err = EEM::SetMeasurementAccuracy(gTotalEndpoint, acc);
    if (err != CHIP_NO_ERROR) {
        ESP_LOGE(TAG, "Energy cluster: SetMeasurementAccuracy failed: %" CHIP_ERROR_FORMAT, err.Format());
        return ESP_FAIL;
    }

    int64_t importMwh = 0, exportMwh = 0;
    const bool hasImp = nvs_load(kKeyImport, importMwh);
    const bool hasExp = nvs_load(kKeyExport, exportMwh);
    if (hasImp) gGuardImport.seed(importMwh);
    if (hasExp) gGuardExport.seed(exportMwh);
    if (hasImp || hasExp) {
        publish_energy(hasImp, importMwh, hasExp, exportMwh);
        ESP_LOGI(TAG, "Stored energy counters: import %.3f kWh, export %.3f kWh", importMwh / 1e6, exportMwh / 1e6);
    } else {
        ESP_LOGI(TAG, "No stored energy counters yet. They appear after the first hourly reading");
    }
    return ESP_OK;
}

void meter_endpoints_update(const han::MeterData &d)
{
    using namespace han;
    lock::ScopedChipStackLock lock(portMAX_DELAY);

    // Whole installation: net power = import - export (positive = buying from the grid)
    if (d.has(F_IMPORT_W)) {
        gLastImport = d.import_mw;
        gHaveImport = true;
        // The meter cannot import and export at the same time. List 1 only has
        // import, so clear the old export when import is above zero.
        if (d.import_mw > 0 && !d.has(F_EXPORT_W)) {
            gLastExport = 0;
            gHaveExport = true;
        }
    }
    if (d.has(F_EXPORT_W)) {
        gLastExport = d.export_mw;
        gHaveExport = true;
    }
    if (gHaveImport || gHaveExport) {
        gTotal.SetActivePower(N(gLastImport - gLastExport));
    }
    if (d.has(F_REACT_IMPORT) && d.has(F_REACT_EXPORT)) {
        gTotal.SetReactivePower(N(d.react_import_mvar - d.react_export_mvar));
    }

    // The phases. Voltage is only in the full lists (2 and 3), so a frame with
    // voltage tells which values this meter sends at all. Values it does not
    // send (e.g. L2 current on an IT grid) are set to null.
    const bool fullList = d.has(F_VOLTAGE_L1);
    if (fullList && !gSeenFullList) {
        gSeenFullList = true;
        if (!d.has(F_REACT_IMPORT) || !d.has(F_REACT_EXPORT)) gTotal.SetReactivePower(DataModel::NullNullable);
    }
    if (gPhaseEnabled) {
        for (int p = 0; p < 3; p++) {
            if (d.has(F_VOLTAGE_L1 << p)) {
                gPhase[p].SetVoltage(N(d.voltage_mv[p]));
            } else if (fullList) {
                gPhase[p].SetVoltage(DataModel::NullNullable);
            }
            // Aidon on an IT grid sends a signed current whose sign flips when the
            // power in a measuring element is close to zero. Report the magnitude;
            // the direction is in the power.
            if (d.has(F_CURRENT_L1 << p)) {
                const int64_t ma = d.current_ma[p];
                gPhase[p].SetActiveCurrent(N(ma < 0 ? -ma : ma));
            } else if (fullList) {
                gPhase[p].SetActiveCurrent(DataModel::NullNullable);
            }
            const bool pi = d.has(F_PHASE_IMPORT_L1 << p), pe = d.has(F_PHASE_EXPORT_L1 << p);
            if (pi || pe) {
                gPhase[p].SetActivePower(N((pi ? d.phase_import_mw[p] : 0) - (pe ? d.phase_export_mw[p] : 0)));
            }
        }
    }

    // Energy counters (list 3, once an hour)
    const bool hasImp = d.has(F_ENERGY_IMPORT) && energy_ok(gGuardImport, "Import", d.energy_import_mwh);
    const bool hasExp = d.has(F_ENERGY_EXPORT) && energy_ok(gGuardExport, "Export", d.energy_export_mwh);
    if (hasImp || hasExp) {
        publish_energy(hasImp, d.energy_import_mwh, hasExp, d.energy_export_mwh);
        if (hasImp) nvs_store(kKeyImport, d.energy_import_mwh);
        if (hasExp) nvs_store(kKeyExport, d.energy_export_mwh);
    }
}

void meter_endpoints_start_unknown()
{
    // Runs on the Matter thread (server-ready event), so no lock here.
    // Only overwrite values that are still the start value 0: HAN data may
    // already have arrived.
    const auto zero = DataModel::MakeNullable<int64_t>(0);
    if (gTotal.GetActivePower() == zero) gTotal.SetActivePower(DataModel::NullNullable);
    if (gTotal.GetReactivePower() == zero) gTotal.SetReactivePower(DataModel::NullNullable);
    for (auto &p : gPhase) {
        if (!gPhaseEnabled) break;
        if (p.GetVoltage() == zero) p.SetVoltage(DataModel::NullNullable);
        if (p.GetActiveCurrent() == zero) p.SetActiveCurrent(DataModel::NullNullable);
    }
}

void meter_endpoints_mark_stale()
{
    lock::ScopedChipStackLock lock(portMAX_DELAY);
    gHaveImport = gHaveExport = false;
    gTotal.SetActivePower(DataModel::NullNullable);
    gTotal.SetReactivePower(DataModel::NullNullable);
    if (gPhaseEnabled) {
        for (auto &p : gPhase) {
            p.SetVoltage(DataModel::NullNullable);
            p.SetActiveCurrent(DataModel::NullNullable);
            p.SetActivePower(DataModel::NullNullable);
        }
    }
}
