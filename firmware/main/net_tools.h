// Log and firmware update over the network (Thread/IPv6), so the device can be followed and
// updated where it is mounted, without USB.
//
//   TCP port CONFIG_HAN_LOG_PORT : the device log. The client sends the token as its first line;
//                                  the last few kB are sent first, then the log follows live.
//   HTTP port CONFIG_HAN_OTA_PORT: GET /info  (version, uptime, partition, addresses)
//                                  POST /ota  (app image)
//                                  Both need the header X-Token: <token>.
//
// Everything is disabled when CONFIG_HAN_NET_TOKEN is empty.
#pragma once

#include <esp_err.h>

// Start the log capture as early as possible, so the boot log is in the history.
void net_log_capture_start();

// Start the log server and the HTTP server. Call after esp_matter::start().
esp_err_t net_tools_start();

// Log the Thread addresses (call when Thread is attached).
void net_tools_log_addresses();
