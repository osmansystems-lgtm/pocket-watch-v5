// Bluetooth LE link to the phone: one service, one characteristic for each direction.
#pragma once
#include <stdint.h>
#include <stddef.h>

#define NW_SERVICE_UUID "6e0f0001-4b1d-4c6e-9b7a-2f5e1c0d9a01"
#define NW_RX_UUID      "6e0f0002-4b1d-4c6e-9b7a-2f5e1c0d9a01"   // phone writes here
#define NW_TX_UUID      "6e0f0003-4b1d-4c6e-9b7a-2f5e1c0d9a01"   // watch notifies here

namespace ble {
void begin(const char* name);
bool connected();          // a phone is connected and has subscribed to our notifications
size_t read(uint8_t* buf, size_t max);  // bytes received from the phone (non blocking)
bool sendFrame(uint8_t type, const uint8_t* payload, uint32_t len);
}
