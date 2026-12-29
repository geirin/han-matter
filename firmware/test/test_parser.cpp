// Test of the HAN decoder on a PC:  ./run_tests.sh <frame files...>
// The files can be hex with or without spaces, one frame per line
// (the format amsreader-firmware uses in its frames/ folder).
#include "../main/han_parser.h"

#include <cctype>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace han;

static std::vector<uint8_t> hex_line(const std::string &line)
{
    std::vector<uint8_t> out;
    int hi = -1;
    for (char ch : line) {
        if (!isxdigit(static_cast<unsigned char>(ch))) {
            if (!isspace(static_cast<unsigned char>(ch))) return {};
            continue;
        }
        int v = isdigit(static_cast<unsigned char>(ch)) ? ch - '0' : (toupper(ch) - 'A' + 10);
        if (hi < 0) hi = v;
        else {
            out.push_back(static_cast<uint8_t>(hi << 4 | v));
            hi = -1;
        }
    }
    return out;
}

static void print(const MeterData &d)
{
    if (d.has(F_LIST_VERSION)) printf("  list: %s", d.list_version);
    if (d.has(F_METER_ID)) printf("  id: %s", d.meter_id);
    if (d.has(F_METER_TYPE)) printf("  type: %s", d.meter_type);
    printf("\n");
    if (d.has(F_IMPORT_W)) printf("  import %.3f W", d.import_mw / 1000.0);
    if (d.has(F_EXPORT_W)) printf("  export %.3f W", d.export_mw / 1000.0);
    if (d.has(F_REACT_IMPORT)) printf("  Q+ %.3f var", d.react_import_mvar / 1000.0);
    if (d.has(F_REACT_EXPORT)) printf("  Q- %.3f var", d.react_export_mvar / 1000.0);
    printf("\n");
    for (int p = 0; p < 3; p++) {
        if (d.has(F_VOLTAGE_L1 << p) || d.has(F_CURRENT_L1 << p)) {
            printf("  L%d: %.1f V  %.3f A", p + 1, d.voltage_mv[p] / 1000.0, d.current_ma[p] / 1000.0);
            if (d.has(F_PHASE_IMPORT_L1 << p)) printf("  %.0f W", d.phase_import_mw[p] / 1000.0);
            printf("\n");
        }
    }
    if (d.has(F_ENERGY_IMPORT)) printf("  energy import %.3f kWh\n", d.energy_import_mwh / 1e6);
    if (d.has(F_ENERGY_EXPORT)) printf("  energy export %.3f kWh\n", d.energy_export_mwh / 1e6);
    if (d.has(F_CLOCK))
        printf("  clock %04u-%02u-%02u %02u:%02u:%02u\n", d.year, d.month, d.day, d.hour, d.minute, d.second);
}

// Some of the sample files in the amsreader repo lack the last two bytes
// (FCS high byte + 0x7E), and some have one frame spread over several lines.
// The lines are joined, and truncated frames are repaired when the FCS low byte matches.
static std::vector<std::vector<uint8_t>> read_frames(const char *path, int &repaired)
{
    std::ifstream in(path);
    std::string line;
    std::vector<std::vector<uint8_t>> frames;
    std::vector<uint8_t> cur;
    auto flush = [&]() {
        if (cur.size() >= 3) {
            size_t n = ((static_cast<size_t>(cur[1] & 0x07) << 8) | cur[2]);
            if (cur.size() == n) {
                uint16_t fcs = crc16_x25(cur.data() + 1, n - 2);
                if ((fcs & 0xFF) == cur.back()) {
                    cur.push_back(static_cast<uint8_t>(fcs >> 8));
                    cur.push_back(0x7E);
                    repaired++;
                }
            }
            frames.push_back(cur);
        }
        cur.clear();
    };
    while (std::getline(in, line)) {
        auto bytes = hex_line(line);
        if (bytes.empty()) continue;
        if (bytes[0] == 0x7E && bytes.size() > 1 && (bytes[1] & 0xF0) == 0xA0) flush();
        if (cur.empty() && bytes[0] != 0x7E) continue;
        cur.insert(cur.end(), bytes.begin(), bytes.end());
    }
    flush();
    return frames;
}

int main(int argc, char **argv)
{
    int ok = 0, bad = 0;
    for (int a = 1; a < argc; a++) {
        int repaired = 0;
        auto frames = read_frames(argv[a], repaired);
        std::vector<uint8_t> stream;
        printf("=== %s (%zu frames, %d repaired)\n", argv[a], frames.size(), repaired);
        for (auto &bytes : frames) {
            MeterData d;
            Result r = parse_frame(bytes.data(), bytes.size(), d);
            printf("-- %zu byte: %s\n", bytes.size(), result_str(r));
            if (r == Result::Ok) {
                ok++;
                print(d);
            } else {
                bad++;
            }
            stream.insert(stream.end(), bytes.begin(), bytes.end());
        }

        // Feed everything as one byte stream through the frame assembler
        FrameAssembler fa;
        int good = 0;
        for (uint8_t b : stream) {
            if (fa.push(b)) {
                MeterData d;
                if (parse_frame(fa.frame(), fa.frame_len(), d) == Result::Ok) good++;
                fa.next();
            }
        }
        printf("frame assembler: %d valid frames from the byte stream\n\n", good);
    }
    // Robustness: random errors in the payload, with a valid CRC, must never crash.
    {
        unsigned seed = 12345;
        auto rnd = [&]() { seed = seed * 1103515245u + 12345u; return seed >> 16; };
        int runs = 0;
        for (int a = 1; a < argc; a++) {
            int rep = 0;
            for (auto base : read_frames(argv[a], rep)) {
                if (base.size() < 20) continue;
                for (int k = 0; k < 3000; k++) {
                    auto f = base;
                    int flips = 1 + rnd() % 4;
                    for (int j = 0; j < flips; j++) f[11 + rnd() % (f.size() - 14)] = static_cast<uint8_t>(rnd());
                    uint16_t fcs = crc16_x25(f.data() + 1, f.size() - 4);
                    f[f.size() - 3] = fcs & 0xFF;
                    f[f.size() - 2] = fcs >> 8;
                    MeterData d;
                    parse_frame(f.data(), f.size(), d);
                    runs++;
                }
            }
        }
        printf("robustness: %d corrupted frames decoded without crashing\n", runs);
    }
    printf("TOTAL: %d ok, %d bad\n", ok, bad);
    return bad ? 1 : 0;
}
