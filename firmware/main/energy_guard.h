// Sanity check for the cumulative energy counters before they are published.
//
// Home Assistant treats a counter that goes down as a meter reset, and counts a
// jump up as consumption. A single bad reading (a counter swap, a corrupt value
// that got past the CRC) would leave a permanent spike in the energy dashboard.
// So a reading that is lower than the last published value, or more than
// kMaxJumpMwh higher, is held back. It is published only if the next reading
// (one hour later) confirms it: not lower, and at most kMaxStepMwh higher. A
// replaced or reset meter therefore shows up one hour late, but only once.
//
// Header-only and free of ESP-IDF so it can be tested on a PC (test/test_edge.cpp).
#pragma once

#include <cstdint>

namespace han {

class EnergyGuard {
public:
    static constexpr int64_t kMaxJumpMwh = 1000LL * 1000 * 1000; // 1000 kWh since the last reading
    static constexpr int64_t kMaxStepMwh = 100LL * 1000 * 1000;  // 100 kWh in the hour that confirms it

    enum class Verdict {
        Accept,    // normal reading: publish
        Hold,      // suspicious: do not publish, wait for the next reading
        Confirmed, // the held reading was confirmed: publish (counter reset or long gap)
    };

    // Value last published (from NVS at boot).
    void seed(int64_t published)
    {
        have_ = true;
        last_ = published;
        pending_ = false;
    }

    Verdict check(int64_t v)
    {
        if (!have_) {
            seed(v);
            return Verdict::Accept;
        }
        const bool suspicious = v < last_ || v - last_ > kMaxJumpMwh;
        if (!suspicious) {
            seed(v);
            return Verdict::Accept;
        }
        if (pending_ && v >= pending_val_ && v - pending_val_ <= kMaxStepMwh) {
            seed(v);
            return Verdict::Confirmed;
        }
        pending_ = true;
        pending_val_ = v;
        return Verdict::Hold;
    }

    int64_t last() const { return last_; }

private:
    bool have_ = false;
    int64_t last_ = 0;
    bool pending_ = false;
    int64_t pending_val_ = 0;
};

} // namespace han
