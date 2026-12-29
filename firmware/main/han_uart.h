// Reads the HAN port over UART (TX from the TSS721 M-Bus receiver -> ESP32-C6 RX).
#pragma once

#include <esp_err.h>
#include "han_parser.h"

typedef void (*han_frame_cb_t)(const han::MeterData &data);
typedef void (*han_stale_cb_t)();

// Starts the UART and a task that assembles and decodes frames.
// frame_cb is called for every valid frame; stale_cb once when data stops arriving.
esp_err_t han_uart_start(han_frame_cb_t frame_cb, han_stale_cb_t stale_cb);
