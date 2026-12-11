#include "ble_link.h"
#include "config.h"
#include "protocol.h"
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <freertos/FreeRTOS.h>
#include <freertos/stream_buffer.h>

namespace ble {

static NimBLEServer*         gServer = nullptr;
static NimBLECharacteristic* gTx = nullptr;
static StreamBufferHandle_t  gRx = nullptr;
static volatile bool         gConnected = false;
static volatile bool         gSubscribed = false;
static volatile uint16_t     gConn = 0xFFFF;
static volatile uint16_t     gMtu = 23;

class ServerCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* s, NimBLEConnInfo& info) override {
    gConnected = true; gConn = info.getConnHandle(); gMtu = info.getMTU();
    // faster connection interval while we exchange data (7.5 - 30 ms)
    s->updateConnParams(info.getConnHandle(), 6, 24, 0, 400);
  }
  void onDisconnect(NimBLEServer*, NimBLEConnInfo&, int) override {
    gConnected = false; gSubscribed = false; gConn = 0xFFFF; gMtu = 23;
    xStreamBufferReset(gRx);
    NimBLEDevice::startAdvertising();
  }
  void onMTUChange(uint16_t mtu, NimBLEConnInfo&) override { gMtu = mtu; }
};

class RxCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c, NimBLEConnInfo&) override {
    NimBLEAttValue v = c->getValue();
    const uint8_t* d = v.data();
    size_t n = v.length(), done = 0;
    // The phone waits for each write to be acknowledged, so blocking here a little is our flow control.
    while (done < n) {
      size_t k = xStreamBufferSend(gRx, d + done, n - done, pdMS_TO_TICKS(500));
      if (k == 0) break;   // main loop stuck: drop rather than hang the BLE stack
      done += k;
    }
  }
};

class TxCb : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic*, NimBLEConnInfo&, uint16_t sub) override { gSubscribed = sub != 0; }
};

void begin(const char* name) {
  gRx = xStreamBufferCreate(12 * 1024, 1);
  NimBLEDevice::init(name);
  NimBLEDevice::setMTU(517);
  NimBLEDevice::setPower(9);  // dBm
#if BLE_REQUIRE_PAIRING
  NimBLEDevice::setSecurityAuth(true, false, true);  // bonding, no PIN ("just works"), secure connections
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  const uint32_t W = NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC;
  const uint32_t N = NIMBLE_PROPERTY::NOTIFY;
#else
  const uint32_t W = NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR;
  const uint32_t N = NIMBLE_PROPERTY::NOTIFY;
#endif
  gServer = NimBLEDevice::createServer();
  gServer->setCallbacks(new ServerCb());
  NimBLEService* svc = gServer->createService(NW_SERVICE_UUID);
  NimBLECharacteristic* rx = svc->createCharacteristic(NW_RX_UUID, W);
  rx->setCallbacks(new RxCb());
  gTx = svc->createCharacteristic(NW_TX_UUID, N);
  gTx->setCallbacks(new TxCb());
  svc->start();

  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->setName(name);
  adv->addServiceUUID(NW_SERVICE_UUID);
  adv->enableScanResponse(true);
  adv->setMinInterval(32);   // 20-40 ms: the phone finds the watch quickly after a reset
  adv->setMaxInterval(64);
  adv->start();
}

bool connected() { return gConnected && gSubscribed; }

size_t read(uint8_t* buf, size_t max) {
  if (!gRx) return 0;
  return xStreamBufferReceive(gRx, buf, max, 0);
}

bool sendFrame(uint8_t type, const uint8_t* payload, uint32_t len) {
  if (!connected() || !gTx) return false;
  static uint8_t frame[600];
  if (len + 6 > sizeof(frame)) return false;
  frame[0] = proto::MAGIC; frame[1] = type; proto::wr32(frame + 2, len);
  if (len) memcpy(frame + 6, payload, len);
  size_t total = len + 6, chunk = gMtu > 23 ? gMtu - 3 : 20, off = 0;
  while (off < total) {
    size_t k = total - off < chunk ? total - off : chunk;
    if (!gTx->notify(frame + off, k)) return false;
    off += k;
    delay(4);
  }
  return true;
}

}  // namespace ble
