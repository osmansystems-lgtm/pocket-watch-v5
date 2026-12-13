package com.notifywatch.companion

import java.io.ByteArrayOutputStream
import java.util.UUID

/**
 * Phone <-> watch protocol, mirror of firmware/NotifyWatch/protocol.h.
 * Frame: 0xA5 | type | payload length (uint32 LE) | payload.
 */
object Proto {
    val SERVICE: UUID = UUID.fromString("6e0f0001-4b1d-4c6e-9b7a-2f5e1c0d9a01")
    val RX: UUID = UUID.fromString("6e0f0002-4b1d-4c6e-9b7a-2f5e1c0d9a01")   // we write here
    val TX: UUID = UUID.fromString("6e0f0003-4b1d-4c6e-9b7a-2f5e1c0d9a01")   // watch notifies here
    val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")

    const val MAGIC = 0xA5

    // phone -> watch
    const val P_NOTIF = 0x01
    const val P_IMAGE = 0x02
    const val P_REMOVE = 0x03
    const val P_QUICK = 0x04
    const val P_TIME = 0x05
    const val P_REPLY_RESULT = 0x06
    const val P_NO_IMAGE = 0x07
    const val P_CALL = 0x08          // u8 state (1 ringing, 0 ended), u8 flags, name\0 number\0 app\0
    const val P_MISSED = 0x09        // u8 app, u8 kind (MC_*), u32 time, name\0
    const val P_CALLLOG = 0x0A       // u8 count, then per call: u8 type, u32 time, u16 seconds, name\0 number\0
    const val P_WEATHER = 0x0B       // see Weather.kt
    const val P_INFO = 0x0C          // appVersion\0
    const val P_AVATAR = 0x0D        // u32 id, JPEG 48 x 48 (sender / chat picture)
    const val P_MSG = 0x0E           // u8 app, u8 kind (MK_*), u32 time, u32 chatKey, u32 id, title\0 sender\0 text\0
    const val MK_IN = 0
    const val MK_OUT = 1
    const val MK_MISSED_VOICE = 2
    const val MK_MISSED_VIDEO = 3
    const val CS_RINGING = 1
    const val CS_DIALING = 2
    const val CS_ACTIVE = 3

    // watch -> phone
    const val W_HELLO = 0x80
    const val W_REPLY = 0x81
    const val W_DISMISS = 0x82
    const val W_GET_IMAGE = 0x83
    const val W_CALL = 0x84          // u8 action
    const val W_GET_CALLLOG = 0x85
    const val W_GET_WEATHER = 0x86
    const val W_DIAL = 0x87          // number\0
    const val CALL_MUTE = 1
    const val CALL_REJECT = 2
    const val CALL_ANSWER = 3
    const val CF_CAN_REJECT = 1
    const val CF_CAN_MUTE = 2
    const val CF_MUTED = 4
    const val CF_CAN_ANSWER = 8
    const val MC_VOICE = 0
    const val MC_VIDEO = 1

    const val APP_OTHER = 0
    const val APP_WHATSAPP = 1
    const val APP_MESSENGER = 2
    const val APP_WA_BUSINESS = 3
    const val APP_PHONE = 4

    const val F_CAN_REPLY = 1
    const val F_HAS_IMAGE = 2
    const val F_GROUP = 4
    const val F_SILENT = 8   // re-sent after a reconnect: no sound, no pop-up
    const val F_VIDEO = 16   // the picture is a frame of a video / reel
    const val F_IMG_CHANGED = 32   // same text, new picture (WhatsApp adds it a moment after the message)

    /** Limits of the watch (config.h). Strings longer than these are cut. */
    const val TITLE_MAX_BYTES = 96
    const val TEXT_MAX_BYTES = 1350
    const val APPNAME_MAX_BYTES = 22
    const val IMAGE_MAX_BYTES = 44000

    fun frame(type: Int, payload: ByteArray): ByteArray {
        val out = ByteArray(6 + payload.size)
        out[0] = MAGIC.toByte(); out[1] = type.toByte()
        putU32(out, 2, payload.size.toLong())
        System.arraycopy(payload, 0, out, 6, payload.size)
        return out
    }

    fun putU32(b: ByteArray, off: Int, v: Long) {
        b[off] = (v and 0xFF).toByte(); b[off + 1] = ((v shr 8) and 0xFF).toByte()
        b[off + 2] = ((v shr 16) and 0xFF).toByte(); b[off + 3] = ((v shr 24) and 0xFF).toByte()
    }

    fun u32(b: ByteArray, off: Int): Long =
        (b[off].toLong() and 0xFF) or ((b[off + 1].toLong() and 0xFF) shl 8) or
            ((b[off + 2].toLong() and 0xFF) shl 16) or ((b[off + 3].toLong() and 0xFF) shl 24)

    class Writer {
        private val s = ByteArrayOutputStream()
        fun u8(v: Int) = apply { s.write(v and 0xFF) }
        fun i16(v: Int) = u16(v and 0xFFFF)
        fun u16(v: Int) = apply { s.write(v and 0xFF); s.write((v shr 8) and 0xFF) }
        fun u32(v: Long) = apply { val b = ByteArray(4); putU32(b, 0, v); s.write(b) }
        fun bytes(b: ByteArray) = apply { s.write(b) }
        /** UTF-8 string cut to maxBytes (never inside a letter), followed by a 0 byte. */
        fun str(v: String, maxBytes: Int) = apply { s.write(utf8Cut(v, maxBytes)); s.write(0) }
        fun build(): ByteArray = s.toByteArray()
    }

    /** Cuts the start of the text if needed, keeping the end (the newest messages). */
    fun utf8KeepEnd(v: String, maxBytes: Int): String {
        if (v.toByteArray(Charsets.UTF_8).size <= maxBytes) return v
        var t = v
        while (t.toByteArray(Charsets.UTF_8).size > maxBytes - 3) {
            var cut = (t.length / 10).coerceAtLeast(1)
            if (cut < t.length && Character.isLowSurrogate(t[cut])) cut++   // do not split an emoji
            t = t.substring(cut)
            val nl = t.indexOf('\n')
            if (nl in 0..40) t = t.substring(nl + 1)   // prefer to start at a whole message
        }
        return "..\n$t"
    }

    fun utf8Cut(v: String, maxBytes: Int): ByteArray {
        val b = v.toByteArray(Charsets.UTF_8)
        if (b.size <= maxBytes) return b
        var n = maxBytes
        while (n > 0 && (b[n].toInt() and 0xC0) == 0x80) n--
        return b.copyOf(n)
    }

    /** Joins the BLE packets from the watch into frames. */
    class Parser(private val onFrame: (type: Int, payload: ByteArray) -> Unit) {
        private val hdr = ByteArray(6)
        private var hdrN = 0
        private var buf: ByteArray? = null
        private var got = 0

        fun feed(data: ByteArray) {
            var i = 0
            while (i < data.size) {
                if (hdrN < 6) {
                    val b = data[i++]
                    if (hdrN == 0 && (b.toInt() and 0xFF) != MAGIC) continue
                    hdr[hdrN++] = b
                    if (hdrN == 6) {
                        val len = u32(hdr, 2)
                        if (len > 4096) { hdrN = 0; continue }   // garbage
                        buf = ByteArray(len.toInt()); got = 0
                        if (len == 0L) { onFrame(hdr[1].toInt() and 0xFF, ByteArray(0)); hdrN = 0 }
                    }
                    continue
                }
                val b = buf!!
                val k = minOf(data.size - i, b.size - got)
                System.arraycopy(data, i, b, got, k)
                got += k; i += k
                if (got == b.size) { onFrame(hdr[1].toInt() and 0xFF, b); hdrN = 0 }
            }
        }

        fun reset() { hdrN = 0; buf = null; got = 0 }
    }
}
