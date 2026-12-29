// Matter data model for the HAN reader:
//   endpoint 1:   whole installation (Electrical Sensor + Electrical Energy Measurement)
//   endpoints 2-4: phases L1-L3      (Electrical Sensor), if enabled in menuconfig
#pragma once

#include <esp_err.h>
#include <esp_matter.h>

#include "han_parser.h"

// Create the endpoints. Called before esp_matter::start().
esp_err_t meter_endpoints_create(esp_matter::node_t *node);

// The part of the setup that has to happen after esp_matter::start().
esp_err_t meter_endpoints_after_start();

// Update the Matter attributes from a decoded HAN frame. Thread safe.
void meter_endpoints_update(const han::MeterData &data);

// Already commissioned at boot: replace the start values of 0 with unknown, so
// a restart does not show up as a dip to 0 W in the history. The start values
// are only needed when the device is added (Home Assistant creates entities only
// for attributes with a value). Call on the Matter thread.
void meter_endpoints_start_unknown();

// No valid data for a while: set the values to unknown (null). Thread safe.
void meter_endpoints_mark_stale();
