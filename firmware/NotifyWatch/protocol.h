// Phone <-> watch protocol (same on both sides, see android/.../Proto.kt).
//
// Every message is a frame:  0xA5 | type (1 byte) | payload length (uint32 little endian) | payload
// Frames are cut into BLE packets by the sender and joined again by the receiver (a byte stream).
// Strings are UTF-8; several strings in one payload are separated by a 0 byte.
#pragma once
#include <stdint.h>

namespace proto {

static const uint8_t MAGIC = 0xA5;

// phone -> watch
enum : uint8_t {
  P_NOTIF        = 0x01,  // u32 id, u8 app, u8 flags, u32 unixTime, appName\0 title\0 text\0
  P_IMAGE        = 0x02,  // u32 id, u16 width, u16 height, JPEG bytes
  P_REMOVE       = 0x03,  // u32 id   (the notification was read / removed on the phone)
  P_QUICK        = 0x04,  // reply\0 reply\0 ...
  P_TIME         = 0x05,  // u32 unixTime, i32 utcOffsetSeconds
  P_REPLY_RESULT = 0x06,  // u32 id, u8 ok (1 = sent)
  P_NO_IMAGE     = 0x07,  // u32 id  (the phone could not get the picture)
  P_CALL         = 0x08,  // u8 state (CS_*), u8 callFlags, name\0 number\0 appName\0
  P_MISSED       = 0x09,  // u8 app, u8 kind (MC_*), u32 unixTime, name\0
  P_CALLLOG      = 0x0A,  // u8 count, then per call: u8 type (CL_*), u32 unixTime, u16 seconds, name\0 number\0
  P_WEATHER      = 0x0B,  // i16 temp*10, u8 code (WMO), u8 humidity, u16 wind*10 (km/h), i16 max*10, i16 min*10,
                          // u8 isDay, u32 updated, city\0, u8 n, n x (u8 hour, u8 code, i16 temp*10)
  P_INFO         = 0x0C,  // appVersion\0
  P_AVATAR       = 0x0D,  // u32 notification id, JPEG (the sender's / chat's picture, 48 x 48)
  P_MSG          = 0x0E,  // u8 app, u8 kind (MK_*), u32 unixTime, u32 chatKey, u32 notification id, title\0 sender\0 text\0
                          // one message of a WhatsApp / Messenger chat, kept on the watch (sent again freely: the watch skips repeats)
};
enum : uint8_t { CS_ENDED = 0, CS_RINGING = 1, CS_DIALING = 2, CS_ACTIVE = 3 };   // call state
enum : uint8_t { CF_CAN_REJECT = 1, CF_CAN_MUTE = 2, CF_MUTED = 4, CF_CAN_ANSWER = 8 };
enum : uint8_t { CALL_MUTE = 1, CALL_REJECT = 2, CALL_ANSWER = 3 };   // REJECT also ends a call in progress
enum : uint8_t { MC_VOICE = 0, MC_VIDEO = 1 };
enum : uint8_t { MK_IN = 0, MK_OUT = 1, MK_MISSED_VOICE = 2, MK_MISSED_VIDEO = 3 };   // P_MSG kind                       // missed call kind
enum : uint8_t { CL_IN = 1, CL_OUT = 2, CL_MISSED = 3, CL_REJECTED = 5 };  // as Android CallLog.Calls.TYPE

// watch -> phone
enum : uint8_t {
  W_HELLO       = 0x80,  // u8 protocol version  -> phone answers with P_TIME, P_QUICK, P_INFO, P_WEATHER and the active notifications
  W_REPLY       = 0x81,  // u32 id, text
  W_DISMISS     = 0x82,  // u32 id  (remove the notification on the phone too)
  W_GET_IMAGE   = 0x83,  // u32 id, u16 maxWidth, u16 maxHeight
  W_CALL        = 0x84,  // u8 action (CALL_*)
  W_GET_CALLLOG = 0x85,  // (empty) -> P_CALLLOG
  W_GET_WEATHER = 0x86,  // (empty) -> P_WEATHER (fetched again)
  W_DIAL        = 0x87,  // number\0  (the phone calls it)
};

// app codes
enum : uint8_t { APP_OTHER = 0, APP_WHATSAPP = 1, APP_MESSENGER = 2, APP_WA_BUSINESS = 3, APP_PHONE = 4 };

// notification flags
enum : uint8_t {
  F_CAN_REPLY = 1, F_HAS_IMAGE = 2, F_GROUP = 4,
  F_SILENT = 8,        // re-sent after a reconnect: no alert
  F_VIDEO = 16,        // the picture is a frame of a video / reel
  F_IMG_CHANGED = 32,  // same text, but the picture is new (WhatsApp adds it a moment after the message)
};

static const uint8_t VERSION = 2;

inline uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
inline uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline void wr32(uint8_t* p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
inline void wr16(uint8_t* p, uint16_t v) { p[0] = v; p[1] = v >> 8; }

}  // namespace proto
