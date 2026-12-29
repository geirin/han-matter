#include "han_parser.h"

#include <cstring>

namespace han {

const char *result_str(Result r)
{
    switch (r) {
    case Result::Ok: return "ok";
    case Result::TooShort: return "too short";
    case Result::BadFlag: return "missing 0x7E";
    case Result::BadFormat: return "unknown format field";
    case Result::BadLength: return "wrong length";
    case Result::BadHcs: return "bad HCS";
    case Result::BadFcs: return "bad FCS";
    case Result::Segmented: return "segmented frame (not supported)";
    case Result::NotDataNotify: return "not a data-notification";
    case Result::BadPayload: return "invalid DLMS payload";
    }
    return "?";
}

uint16_t crc16_x25(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 1) ? (crc >> 1) ^ 0x8408 : (crc >> 1);
        }
    }
    return static_cast<uint16_t>(~crc);
}

namespace {

// --- DLMS/A-XDR reader --------------------------------------------------------

enum Tag : uint8_t {
    T_NULL = 0x00,
    T_ARRAY = 0x01,
    T_STRUCT = 0x02,
    T_BOOL = 0x03,
    T_INT32 = 0x05,
    T_UINT32 = 0x06,
    T_OCTETS = 0x09,
    T_VISIBLE = 0x0A,
    T_UTF8 = 0x0C,
    T_INT8 = 0x0F,
    T_INT16 = 0x10,
    T_UINT8 = 0x11,
    T_UINT16 = 0x12,
    T_INT64 = 0x14,
    T_UINT64 = 0x15,
    T_ENUM = 0x16,
};

struct Cursor {
    const uint8_t *p;
    const uint8_t *end;
    bool ok = true;

    size_t left() const { return ok ? static_cast<size_t>(end - p) : 0; }
    bool need(size_t n)
    {
        if (!ok || static_cast<size_t>(end - p) < n) {
            ok = false;
        }
        return ok;
    }
    uint8_t u8()
    {
        if (!need(1)) return 0;
        return *p++;
    }
    uint64_t be(size_t n)
    {
        if (!need(n)) return 0;
        uint64_t v = 0;
        for (size_t i = 0; i < n; i++) v = (v << 8) | *p++;
        return v;
    }
    // A-XDR length: 0..127 directly, otherwise 0x8N + N bytes.
    size_t length()
    {
        uint8_t b = u8();
        if (b < 0x80) return b;
        size_t n = b & 0x7F;
        if (n == 0 || n > 2) {
            ok = false;
            return 0;
        }
        return static_cast<size_t>(be(n));
    }
};

struct Value {
    uint8_t tag = T_NULL;
    bool numeric = false;
    int64_t num = 0;
    const uint8_t *bytes = nullptr;
    size_t len = 0;     // byte length for strings
    size_t count = 0;   // number of elements for array/struct
};

// Reads tag + scalar value. For array/struct only the count is read; the children follow.
bool read_value(Cursor &c, Value &v)
{
    v = Value();
    v.tag = c.u8();
    switch (v.tag) {
    case T_NULL: break;
    case T_ARRAY:
    case T_STRUCT:
        v.count = c.length();
        // Every element takes at least one byte, so a count larger than what is left is corrupt.
        // Fail now instead of looping over elements that cannot be there.
        if (v.count > c.left()) c.ok = false;
        break;
    case T_BOOL:
    case T_UINT8:
    case T_ENUM: v.numeric = true; v.num = c.u8(); break;
    case T_INT8: v.numeric = true; v.num = static_cast<int8_t>(c.u8()); break;
    case T_INT16: v.numeric = true; v.num = static_cast<int16_t>(c.be(2)); break;
    case T_UINT16: v.numeric = true; v.num = static_cast<uint16_t>(c.be(2)); break;
    case T_INT32: v.numeric = true; v.num = static_cast<int32_t>(c.be(4)); break;
    case T_UINT32: v.numeric = true; v.num = static_cast<uint32_t>(c.be(4)); break;
    case T_INT64: v.numeric = true; v.num = static_cast<int64_t>(c.be(8)); break;
    case T_UINT64: v.numeric = true; v.num = static_cast<int64_t>(c.be(8)); break;
    case T_OCTETS:
    case T_VISIBLE:
    case T_UTF8:
        v.len = c.length();
        if (c.need(v.len)) {
            v.bytes = c.p;
            c.p += v.len;
        }
        break;
    default:
        c.ok = false; // unknown type: the length cannot be known
        break;
    }
    return c.ok;
}

bool skip_value(Cursor &c, int depth = 0)
{
    if (depth > 8) return false;
    Value v;
    if (!read_value(c, v)) return false;
    if (v.tag == T_ARRAY || v.tag == T_STRUCT) {
        for (size_t i = 0; i < v.count; i++) {
            if (!skip_value(c, depth + 1)) return false;
        }
    }
    return c.ok;
}

// out = value * 10^exp, rounded for negative exponents. Returns false (and leaves out alone)
// if the result does not fit in an int64_t, so a corrupt or hostile frame cannot overflow.
bool scale(int64_t value, int exp, int64_t &out)
{
    if (exp > 18 || exp < -18) return false;
    for (; exp > 0; exp--) {
        if (__builtin_mul_overflow(value, static_cast<int64_t>(10), &value)) return false;
    }
    if (exp < 0) {
        int64_t div = 1;
        for (; exp < 0; exp++) div *= 10;
        const int64_t half = div / 2;
        int64_t rounded;
        if (value >= 0 ? __builtin_add_overflow(value, half, &rounded)
                       : __builtin_sub_overflow(value, half, &rounded)) {
            return false;
        }
        value = rounded / div;
    }
    out = value;
    return true;
}

void copy_str(char *dst, size_t cap, const Value &v)
{
    size_t n = v.len < cap - 1 ? v.len : cap - 1;
    if (v.bytes && n) memcpy(dst, v.bytes, n);
    dst[n] = 0;
}

bool obis_is(const uint8_t *o, uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint8_t e)
{
    return o[0] == a && o[1] == b && o[2] == c && o[3] == d && o[4] == e;
}

void parse_clock(const Value &v, MeterData &out)
{
    if (v.len < 7 || !v.bytes) return;
    const uint8_t *b = v.bytes;
    out.year = static_cast<uint16_t>((b[0] << 8) | b[1]);
    out.month = b[2];
    out.day = b[3];
    out.hour = b[5];
    out.minute = b[6];
    out.second = (v.len > 7 && b[7] != 0xFF) ? b[7] : 0;   // 0xFF = not specified
    // Only report a clock that makes sense; a corrupt value is dropped.
    const bool valid = out.year >= 2000 && out.year < 2100 && out.month >= 1 && out.month <= 12 &&
                       out.day >= 1 && out.day <= 31 && out.hour < 24 && out.minute < 60 && out.second < 60;
    if (valid) out.fields |= F_CLOCK;
}

// One register value: OBIS code, raw value and scaling (10^scaler).
void apply(const uint8_t *obis, const Value &val, int scaler, MeterData &out)
{
    // Text fields and clock
    if (obis_is(obis, 1, 1, 0, 2, 129) && !val.numeric) {
        copy_str(out.list_version, sizeof(out.list_version), val);
        out.fields |= F_LIST_VERSION;
        return;
    }
    if (obis_is(obis, 0, 0, 96, 1, 0) && !val.numeric) {
        copy_str(out.meter_id, sizeof(out.meter_id), val);
        out.fields |= F_METER_ID;
        return;
    }
    if (obis_is(obis, 0, 0, 96, 1, 7) && !val.numeric) {
        copy_str(out.meter_type, sizeof(out.meter_type), val);
        out.fields |= F_METER_TYPE;
        return;
    }
    if (obis_is(obis, 0, 0, 1, 0, 0) && val.tag == T_OCTETS) {
        parse_clock(val, out);
        return;
    }
    // Aidon's documentation gives B=1 for list 1 (1-1:1.7.0), while the meters
    // send B=0 in practice. Accept both.
    if (!val.numeric || obis[0] != 1 || obis[1] > 1) return;

    // Electrical quantities (A=1, B=0/1). C = quantity, D = 7 (instantaneous) / 8 (cumulative).
    const uint8_t C = obis[2], D = obis[3];
    int64_t milli;
    if (!scale(val.num, scaler + 3, milli)) return;   // W->mW, V->mV, A->mA, Wh->mWh; skip if out of range

    if (D == 7) {
        switch (C) {
        case 1: out.import_mw = milli; out.fields |= F_IMPORT_W; break;
        case 2: out.export_mw = milli; out.fields |= F_EXPORT_W; break;
        case 3: out.react_import_mvar = milli; out.fields |= F_REACT_IMPORT; break;
        case 4: out.react_export_mvar = milli; out.fields |= F_REACT_EXPORT; break;
        case 31: out.current_ma[0] = milli; out.fields |= F_CURRENT_L1; break;
        case 51: out.current_ma[1] = milli; out.fields |= F_CURRENT_L2; break;
        case 71: out.current_ma[2] = milli; out.fields |= F_CURRENT_L3; break;
        case 32: out.voltage_mv[0] = milli; out.fields |= F_VOLTAGE_L1; break;
        case 52: out.voltage_mv[1] = milli; out.fields |= F_VOLTAGE_L2; break;
        case 72: out.voltage_mv[2] = milli; out.fields |= F_VOLTAGE_L3; break;
        case 21: out.phase_import_mw[0] = milli; out.fields |= F_PHASE_IMPORT_L1; break;
        case 41: out.phase_import_mw[1] = milli; out.fields |= F_PHASE_IMPORT_L2; break;
        case 61: out.phase_import_mw[2] = milli; out.fields |= F_PHASE_IMPORT_L3; break;
        case 22: out.phase_export_mw[0] = milli; out.fields |= F_PHASE_EXPORT_L1; break;
        case 42: out.phase_export_mw[1] = milli; out.fields |= F_PHASE_EXPORT_L2; break;
        case 62: out.phase_export_mw[2] = milli; out.fields |= F_PHASE_EXPORT_L3; break;
        default: break;
        }
    } else if (D == 8) {
        switch (C) {
        case 1: out.energy_import_mwh = milli; out.fields |= F_ENERGY_IMPORT; break;
        case 2: out.energy_export_mwh = milli; out.fields |= F_ENERGY_EXPORT; break;
        case 3: out.renergy_import_mvarh = milli; out.fields |= F_RENERGY_IMPORT; break;
        case 4: out.renergy_export_mvarh = milli; out.fields |= F_RENERGY_EXPORT; break;
        default: break;
        }
    }
}

// Walks the DLMS value recursively and picks out every structure of the form
// { OBIS(octet-string 6), value [, { scaler, unit }] }.
bool walk(Cursor &c, MeterData &out, int depth)
{
    if (depth > 6) return false;
    Value v;
    if (!read_value(c, v)) return false;
    if (v.tag != T_ARRAY && v.tag != T_STRUCT) return true;

    // Is this a register structure? Peek at the first child without moving the cursor.
    if (v.tag == T_STRUCT && (v.count == 2 || v.count == 3) && c.left() >= 8 &&
        c.p[0] == T_OCTETS && c.p[1] == 6) {
        Value obisv, val;
        read_value(c, obisv);
        const uint8_t *obis = obisv.bytes;

        const uint8_t *before = c.p;
        if (!read_value(c, val)) return false;
        if (val.tag == T_ARRAY || val.tag == T_STRUCT) {
            c.p = before; // compound value: skip it
            if (!skip_value(c)) return false;
            val = Value();
        }

        int scaler = 0;
        if (v.count == 3) {
            // Expected: struct(2) { int8 scaler, enum unit }
            if (c.left() >= 6 && c.p[0] == T_STRUCT && c.p[1] == 2 && c.p[2] == T_INT8) {
                scaler = static_cast<int8_t>(c.p[3]);
                c.p += 6;
            } else if (!skip_value(c)) {
                return false;
            }
        }
        if (obis) apply(obis, val, scaler, out);
        return c.ok;
    }

    for (size_t i = 0; i < v.count; i++) {
        if (!walk(c, out, depth + 1)) return false;
    }
    return c.ok;
}

} // namespace

Result parse_frame(const uint8_t *f, size_t len, MeterData &out)
{
    if (len < 12) return Result::TooShort;
    if (f[0] != 0x7E || f[len - 1] != 0x7E) return Result::BadFlag;
    if ((f[1] & 0xF0) != 0xA0) return Result::BadFormat;
    if (f[1] & 0x08) return Result::Segmented;

    const size_t flen = (static_cast<size_t>(f[1] & 0x07) << 8) | f[2];
    if (flen + 2 != len) return Result::BadLength;

    // Address fields: each address ends with a byte whose lowest bit is 1.
    size_t i = 3;
    for (int addr = 0; addr < 2; addr++) {
        size_t n = 0;
        while (i < len && !(f[i] & 1) && n < 4) {
            i++;
            n++;
        }
        if (i >= len || !(f[i] & 1)) return Result::BadFormat;
        i++;
    }
    i++; // control field
    if (i + 2 > len - 3) return Result::TooShort;

    // HCS covers format..control, FCS covers format..information field.
    const uint16_t hcs = static_cast<uint16_t>(f[i] | (f[i + 1] << 8));
    if (crc16_x25(f + 1, i - 1) != hcs) return Result::BadHcs;
    i += 2;

    const size_t fcs_pos = len - 3;
    const uint16_t fcs = static_cast<uint16_t>(f[fcs_pos] | (f[fcs_pos + 1] << 8));
    if (crc16_x25(f + 1, fcs_pos - 1) != fcs) return Result::BadFcs;

    Cursor c{f + i, f + fcs_pos};

    // LLC-header E6 E7 00
    if (c.left() < 3 || c.p[0] != 0xE6 || c.p[1] != 0xE7) return Result::BadPayload;
    c.p += 3;

    // DLMS data-notification: 0x0F, 4-byte invoke-id, then an optional date/time.
    if (c.u8() != 0x0F) return Result::NotDataNotify;
    c.be(4);
    uint8_t dt = c.u8();
    if (dt == 0x0C) {
        c.need(12) ? (void)(c.p += 12) : (void)0;
    } else if (dt == T_OCTETS) {
        size_t n = c.length();
        if (c.need(n)) c.p += n;
    } else if (dt != 0x00) {
        return Result::BadPayload;
    }
    if (!c.ok) return Result::BadPayload;

    out.fields = 0;
    if (!walk(c, out, 0)) return Result::BadPayload;
    return Result::Ok;
}

// As soon as the header (format, addresses, control, HCS) is complete, check the HCS. The HCS
// covers the length field, so a corrupt length is caught after a few bytes instead of the
// assembler waiting for up to kMax bytes and swallowing the frames that follow.
// Returns 0 = need more bytes, 1 = header valid, -1 = invalid.
int FrameAssembler::check_header() const
{
    size_t i = 3;
    for (int addr = 0; addr < 2; addr++) {
        size_t n = 0;
        while (i < len_ && !(buf_[i] & 1)) {
            if (++n > 4) return -1;                       // HDLC addresses are at most 4 bytes
            i++;
        }
        if (i >= len_) return 0;
        i++;
    }
    i++;                                                  // control field
    if (i + 2 > len_) return 0;
    if (i + 2 + 3 > expected_) return -1;                 // header + FCS + flag longer than the frame
    const uint16_t hcs = static_cast<uint16_t>(buf_[i] | (buf_[i + 1] << 8));
    return crc16_x25(buf_ + 1, i - 1) == hcs ? 1 : -1;
}

bool FrameAssembler::push(uint8_t b)
{
    if (len_ == 0) {
        if (b == 0x7E) buf_[len_++] = b;
        return false;
    }
    if (len_ == 1) {
        if (b == 0x7E) return false; // two flags in a row: stay put
        if ((b & 0xF0) != 0xA0) {
            len_ = 0;
            return false;
        }
        buf_[len_++] = b;
        return false;
    }
    if (len_ == 2) {
        expected_ = ((static_cast<size_t>(buf_[1] & 0x07) << 8) | b) + 2;
        if (expected_ < 12 || expected_ > kMax) {
            len_ = 0;
            return false;
        }
    }
    buf_[len_++] = b;
    if (!header_ok_ && len_ > 3) {
        const int h = check_header();
        if (h < 0) {
            reset();                                      // wait for the next flag
            if (b == 0x7E) buf_[len_++] = b;              // ... which may be this byte
            return false;
        }
        header_ok_ = h > 0;
    }
    if (len_ >= 3 && len_ == expected_) {
        if (b != 0x7E) {
            // Out of sync (the byte where the closing flag should be is something else): start over.
            reset();
            return false;
        }
        return true; // the caller reads frame() and calls next()
    }
    return false;
}

} // namespace han
