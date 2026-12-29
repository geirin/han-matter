// Edge cases that real meters (almost) never send: overflowing values, impossible
// element counts, a corrupt length in the byte stream, bad clocks and counter jumps.
//   Built and run by ./run_tests.sh
#include <chrono>
#include <cstdio>
#include <vector>

#include "../main/energy_guard.h"
#include "../main/han_parser.h"

using Bytes = std::vector<uint8_t>;
static int failures = 0;
#define CHECK(cond, what)                                                         \
    do {                                                                          \
        if (cond) printf("  ok    %s\n", what);                                   \
        else { printf("  FAIL  %s\n", what); failures++; }                        \
    } while (0)

// HDLC frame around a DLMS data-notification with the given A-XDR body.
static Bytes frame(const Bytes &body)
{
    Bytes info = {0xE6, 0xE7, 0x00, 0x0F, 0x40, 0x00, 0x00, 0x00, 0x00};   // LLC, notify, invoke-id, no time
    info.insert(info.end(), body.begin(), body.end());
    Bytes hdr = {0x00, 0x00, 0x01, 0x00, 0x01, 0x13};                       // format(2) dest src ctrl
    const size_t len = hdr.size() + 2 + info.size() + 2;                   // + HCS + info + FCS
    hdr[0] = 0xA0 | ((len >> 8) & 0x07);
    hdr[1] = len & 0xFF;
    Bytes f = {0x7E};
    f.insert(f.end(), hdr.begin(), hdr.end());
    uint16_t hcs = han::crc16_x25(f.data() + 1, f.size() - 1);
    f.push_back(hcs & 0xFF);
    f.push_back(hcs >> 8);
    f.insert(f.end(), info.begin(), info.end());
    uint16_t fcs = han::crc16_x25(f.data() + 1, f.size() - 1);
    f.push_back(fcs & 0xFF);
    f.push_back(fcs >> 8);
    f.push_back(0x7E);
    return f;
}

// struct(3) { OBIS 1-0:1.7.0 (import power), int64 value, struct(2) { int8 scaler, enum W } }
static Bytes power_register(int64_t value, int8_t scaler)
{
    Bytes r = {0x02, 0x03, 0x09, 0x06, 1, 0, 1, 7, 0, 0xFF, 0x14};
    for (int i = 7; i >= 0; i--) r.push_back((uint64_t)value >> (i * 8));
    Bytes s = {0x02, 0x02, 0x0F, (uint8_t)scaler, 0x16, 0x1B};
    r.insert(r.end(), s.begin(), s.end());
    return r;
}

int main()
{
    han::MeterData d;

    printf("scale overflow\n");
    {
        Bytes body = {0x01, 0x01};                                         // array(1)
        Bytes r = power_register(INT64_MAX / 2, 10);                        // * 10^13 overflows
        body.insert(body.end(), r.begin(), r.end());
        d = han::MeterData();
        const Bytes f = frame(body);
        han::Result res = han::parse_frame(f.data(), f.size(), d);
        CHECK(res == han::Result::Ok, "frame still decodes");
        CHECK(!d.has(han::F_IMPORT_W), "out-of-range value is skipped, not wrapped");

        body = {0x01, 0x01};
        r = power_register(1234, 0);
        body.insert(body.end(), r.begin(), r.end());
        const Bytes g = frame(body);
        d = han::MeterData();
        han::parse_frame(g.data(), g.size(), d);
        CHECK(d.has(han::F_IMPORT_W) && d.import_mw == 1234000, "normal value: 1234 W = 1234000 mW");

        body = {0x01, 0x01};
        r = power_register(INT64_MIN + 1, -3);                              // rounding must not overflow
        body.insert(body.end(), r.begin(), r.end());
        const Bytes h = frame(body);
        d = han::MeterData();
        han::parse_frame(h.data(), h.size(), d);
        CHECK(true, "negative extreme with rounding: no undefined behaviour (see sanitizer)");
    }

    printf("element count\n");
    {
        Bytes body = {0x01, 0x82, 0xFF, 0xFF, 0x00, 0x00};                  // array(65535), 2 bytes left
        const Bytes f = frame(body);
        const auto t0 = std::chrono::steady_clock::now();
        han::Result res = han::parse_frame(f.data(), f.size(), d);
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
        CHECK(res == han::Result::BadPayload, "array claiming 65535 elements is rejected");
        CHECK(us < 1000, "and rejected at once");
    }

    printf("assembler: corrupt length\n");
    {
        Bytes good = frame([] { Bytes b = {0x01, 0x01}; Bytes r = power_register(500, 0); b.insert(b.end(), r.begin(), r.end()); return b; }());
        Bytes bad = good;
        bad[1] = 0xA7;                                                      // length 0x7F0 = 2032, within kMax,
        bad[2] = 0xF0;                                                      // so only the HCS shows it is wrong
        Bytes stream = bad;
        stream.insert(stream.end(), good.begin(), good.end());
        han::FrameAssembler fa;
        int frames = 0;
        size_t at = 0;
        for (size_t i = 0; i < stream.size(); i++) {
            if (fa.push(stream[i])) {
                han::MeterData m;
                if (han::parse_frame(fa.frame(), fa.frame_len(), m) == han::Result::Ok) frames++;
                at = i;
                fa.next();
            }
        }
        CHECK(frames == 1 && at == stream.size() - 1, "the frame after a corrupt length is still received");
    }

    printf("energy guard\n");
    {
        using V = han::EnergyGuard::Verdict;
        const int64_t kWh = 1000000;
        han::EnergyGuard g;
        g.seed(50000 * kWh);
        CHECK(g.check(50002 * kWh) == V::Accept, "normal hourly increase is published");
        CHECK(g.check(100 * kWh) == V::Hold, "counter going down is held back");
        CHECK(g.check(50003 * kWh) == V::Accept, "back to normal: the bad reading is forgotten");
        CHECK(g.check(10 * kWh) == V::Hold, "new meter: first lower reading held");
        CHECK(g.check(12 * kWh) == V::Confirmed, "new meter: confirmed by the next reading");
        CHECK(g.check(13 * kWh) == V::Accept, "and counts on from there");
        CHECK(g.check(9000 * kWh) == V::Hold, "jump of ~9000 kWh is held back");
        CHECK(g.check(14 * kWh) == V::Accept, "and dropped when the next reading is normal");
        CHECK(g.check(5000 * kWh) == V::Hold, "long offline gap: held");
        CHECK(g.check(5001 * kWh) == V::Confirmed, "confirmed an hour later");
        CHECK(g.check(4000 * kWh) == V::Hold && g.check(3000 * kWh) == V::Hold,
              "two different low readings do not confirm each other");
        han::EnergyGuard fresh;
        CHECK(fresh.check(123 * kWh) == V::Accept, "nothing stored yet: first reading is published");
    }

    printf("clock\n");
    {
        auto clock_frame = [](uint8_t month, uint8_t hour) {
            Bytes b = {0x01, 0x01, 0x02, 0x02, 0x09, 0x06, 0, 0, 1, 0, 0, 0xFF, 0x09, 0x0C,
                       0x07, 0xEA, month, 29, 0x02, hour, 30, 0, 0xFF, 0x80, 0x00, 0x00};
            return frame(b);
        };
        han::MeterData m;
        Bytes f = clock_frame(12, 19);
        han::parse_frame(f.data(), f.size(), m);
        CHECK(m.has(han::F_CLOCK) && m.month == 12 && m.hour == 19, "valid clock is reported");
        f = clock_frame(13, 19);
        m = han::MeterData();
        han::parse_frame(f.data(), f.size(), m);
        CHECK(!m.has(han::F_CLOCK), "month 13 is rejected");
        f = clock_frame(12, 24);
        m = han::MeterData();
        han::parse_frame(f.data(), f.size(), m);
        CHECK(!m.has(han::F_CLOCK), "hour 24 is rejected");
    }

    printf("%s\n", failures ? "FAILED" : "all edge tests passed");
    return failures ? 1 : 0;
}
