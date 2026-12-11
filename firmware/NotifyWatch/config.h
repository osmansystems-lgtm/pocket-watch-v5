// Pocket Watch (NotifyWatch firmware) - settings you may want to change.
#pragma once

// ---- Board ---------------------------------------------------------------
// 0 = E32R28T (ILI9341, the usual version)   1 = E32R28T-1 (ST7789P3, newer version)
// If the screen stays white, try 1.
#define PANEL_ST7789      0
#define PANEL_RGB_ORDER   false   // swap if red and blue are swapped
#define PANEL_INVERT      false   // swap if colours look like a negative
// Screen direction is chosen in Settings on the watch (landscape / portrait / both flipped).

// Speaker: IO4 enables the amplifier, IO26 is the DAC output.
#define AMP_EN_PIN        4
#define AMP_EN_ON         LOW     // if you hear nothing, try HIGH
#define SPEAKER_PIN       26
#define BEEP_ENABLED      0       // 1 = beep on new messages (needs a speaker on the speaker connector)

// RGB LED (on when LOW)
#define LED_R_PIN         22
#define LED_G_PIN         16
#define LED_B_PIN         17

// ---- Bluetooth -----------------------------------------------------------
#define DEVICE_NAME       "PocketWatch"     // Bluetooth name (the phone finds the watch by its service, not by name)
#define PRODUCT_NAME      "Pocket Watch"
#define FW_VERSION        "0.5.1"
// 1 = the phone must pair (bond) once; the link is encrypted. 0 = open link (for first tests only).
#define BLE_REQUIRE_PAIRING 1

// ---- Behaviour -----------------------------------------------------------
// Defaults; brightness, screen timeout and the PIN lock are changed from the Settings menu on the watch.
#define DEFAULT_BRIGHTNESS 200
#define DEFAULT_OFF_SEC    30       // screen off after 30 s without touch (dims 10 s before)
#define BRIGHT_DIM         25
#define PEEK_BRIGHT        90       // a new message lights the screen at this level (swipe up to read)
#define BAT_ADC_PIN       34       // battery voltage through the board's divider
#define BAT_DIVIDER       2.0f     // change if the percentage looks wrong (measure the battery with a meter)
#define BAT_STEP_V        0.03f    // a rise / drop this big means the charger was plugged / unplugged
#define TOUCH_RELEASE_MS  60       // a lift shorter than this is touch bounce, not a new tap
#define WAKE_BUTTON_PIN    0        // BOOT button: switches the screen on / off

// ---- Memory (no PSRAM on this board: keep these modest) -------------------
#define MAX_NOTIFS        12        // notifications kept on the watch
#define TITLE_CAP         100       // bytes (UTF-8) of the sender / conversation name
#define TEXT_CAP          1400      // bytes (UTF-8) of the message text
#define APPNAME_CAP       24
#define IMG_CAP           45000     // largest JPEG accepted (the phone sends ~10-25 KB)
#define MAX_QUICK         8         // quick replies
#define QUICK_CAP         96
#define HIST_MAX          24        // recent messages + missed calls kept for the WhatsApp / Messenger logs
#define AVATAR_N          10       // sender pictures kept (48 x 48 JPEG each)
#define AVATAR_CAP        3000
#define CALLLOG_MAX       12        // phone call log entries asked from the phone
