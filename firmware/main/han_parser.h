// HAN-NVE (Aidon) decoder: HDLC frame -> DLMS/COSEM -> meter values.
// Plain C++17 without ESP dependencies, so it can be tested on a PC (see test/).
#pragma once

#include <cstddef>
#include <cstdint>

namespace han {

// Which fields were present in the last frame (bit mask in MeterData::fields).
enum Field : uint32_t {
    F_IMPORT_W        = 1u << 0,
    F_EXPORT_W        = 1u << 1,
    F_REACT_IMPORT    = 1u << 2,
    F_REACT_EXPORT    = 1u << 3,
    F_CURRENT_L1      = 1u << 4,
    F_CURRENT_L2      = 1u << 5,
    F_CURRENT_L3      = 1u << 6,
    F_VOLTAGE_L1      = 1u << 7,
    F_VOLTAGE_L2      = 1u << 8,
    F_VOLTAGE_L3      = 1u << 9,
    F_PHASE_IMPORT_L1 = 1u << 10,
    F_PHASE_IMPORT_L2 = 1u << 11,
    F_PHASE_IMPORT_L3 = 1u << 12,
    F_PHASE_EXPORT_L1 = 1u << 13,
    F_PHASE_EXPORT_L2 = 1u << 14,
    F_PHASE_EXPORT_L3 = 1u << 15,
    F_ENERGY_IMPORT   = 1u << 16,
    F_ENERGY_EXPORT   = 1u << 17,
    F_RENERGY_IMPORT  = 1u << 18,
    F_RENERGY_EXPORT  = 1u << 19,
    F_METER_ID        = 1u << 20,
    F_METER_TYPE      = 1u << 21,
    F_LIST_VERSION    = 1u << 22,
    F_CLOCK           = 1u << 23,
};

// All values in milli-units, as Matter wants them:
// mW, mVAr, mA, mV, mWh, mVArh.
struct MeterData {
    uint32_t fields = 0;

    int64_t import_mw = 0;
    int64_t export_mw = 0;
    int64_t react_import_mvar = 0;
    int64_t react_export_mvar = 0;

    int64_t current_ma[3] = {0, 0, 0};
    int64_t voltage_mv[3] = {0, 0, 0};
    int64_t phase_import_mw[3] = {0, 0, 0};
    int64_t phase_export_mw[3] = {0, 0, 0};

    int64_t energy_import_mwh = 0;
    int64_t energy_export_mwh = 0;
    int64_t renergy_import_mvarh = 0;
    int64_t renergy_export_mvarh = 0;

    char meter_id[24] = {0};
    char meter_type[24] = {0};
    char list_version[24] = {0};

    // The meter clock (local time), only in the hourly frame (list 3).
    uint16_t year = 0;
    uint8_t month = 0, day = 0, hour = 0, minute = 0, second = 0;

    bool has(uint32_t f) const { return (fields & f) == f; }
};

enum class Result {
    Ok,
    TooShort,
    BadFlag,
    BadFormat,
    BadLength,
    BadHcs,
    BadFcs,
    Segmented,      // segmented frame - not used by Aidon in Norway
    NotDataNotify,  // not a DLMS data-notification
    BadPayload,
};

const char *result_str(Result r);

// CRC-16/X-25 as used by HDLC.
uint16_t crc16_x25(const uint8_t *data, size_t len);

// Decode one complete HDLC frame (from the first 0x7E up to and including the last 0x7E).
// Fields in `out` are only updated for values present in the frame; `out.fields`
// is set to exactly the fields this frame contained.
Result parse_frame(const uint8_t *frame, size_t len, MeterData &out);

// Frame assembler for a byte stream from the UART. Feed one byte at a time; when a
// whole frame has been received, push() returns true and frame()/frame_len() point to it.
// Call next() before the next push().
class FrameAssembler {
public:
    static constexpr size_t kMax = 2048;

    bool push(uint8_t b);
    const uint8_t *frame() const { return buf_; }
    size_t frame_len() const { return len_; }
    // Called after a frame has been handled. The closing flag can also be the
    // opening flag of the next frame, so it is kept.
    void next() { buf_[0] = 0x7E; len_ = 1; expected_ = 0; header_ok_ = false; }
    void reset() { len_ = 0; expected_ = 0; header_ok_ = false; }

private:
    int check_header() const;

    uint8_t buf_[kMax];
    size_t len_ = 0;
    size_t expected_ = 0;
    bool header_ok_ = false;
};

} // namespace han
