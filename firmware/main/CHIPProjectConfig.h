// Project-specific Matter settings. Included by the Matter SDK through
// CONFIG_CHIP_PROJECT_CONFIG (see sdkconfig.defaults).
#pragma once

// Shown in the Basic Information cluster (device info in Home Assistant).
// Vendor ID and Product ID stay at the test values (0xFFF1 / 0x8000) because
// the device uses the Matter test DAC, which is issued for exactly those IDs.
#define CHIP_DEVICE_CONFIG_DEVICE_VENDOR_NAME "GIN"
#define CHIP_DEVICE_CONFIG_DEVICE_PRODUCT_NAME "ESP32-C6_HAN-READER"
#define CHIP_DEVICE_CONFIG_DEFAULT_DEVICE_HARDWARE_VERSION_STRING "Rev 0"
