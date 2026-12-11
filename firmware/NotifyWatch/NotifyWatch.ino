// NotifyWatch - a "smart watch" for WhatsApp and Messenger notifications on the E32R28T (ESP32 2.8" display).
// Needs the libraries LovyanGFX, NimBLE-Arduino (2.x) and WiMPArabic. Settings are in config.h.
// The phone side is the Android app "NotifyWatch Companion" (folder android/).
void appSetup();
void appLoop();

void setup() { appSetup(); }
void loop() { appLoop(); }
