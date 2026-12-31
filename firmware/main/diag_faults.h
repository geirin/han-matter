// Faults reported to Matter controllers in General Diagnostics ActiveHardwareFaults.
// Home Assistant (2026.7+) shows the attribute as the "Active hardware faults"
// problem sensor (disabled by default), so a fault there is the signal to start the
// network log and look closer. The details are always in the log.
#pragma once

#include <esp_matter.h>

enum class DiagFault : uint8_t {
    NoHanData,    // no valid frame for 60 s          -> HardwareFault "Sensor"
    BadFrames,    // many invalid frames the last hour -> "Unspecified"
    LowHeap,      // minimum free heap below the limit -> "Unspecified"
    HangRestart,  // restarted by the HAN task watchdog (active for an hour) -> "Unspecified"
    Count
};

// Before esp_matter::start(): adds the attribute and its event to the root endpoint.
esp_err_t diag_faults_create(esp_matter::node_t *node);
// After esp_matter::start(): serve the attribute.
void diag_faults_start();
// Any task. Logs and reports a change.
void diag_fault_set(DiagFault fault, bool active);
// Sets the fault now and clears it after `seconds`.
void diag_fault_pulse(DiagFault fault, uint32_t seconds);
// Bit n = DiagFault n, for /info.
uint32_t diag_faults_mask();
