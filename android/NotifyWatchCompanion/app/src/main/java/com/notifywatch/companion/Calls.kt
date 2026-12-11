package com.notifywatch.companion

import android.Manifest
import android.annotation.SuppressLint
import android.app.Notification
import android.content.Context
import android.content.pm.PackageManager
import android.media.AudioManager
import android.net.Uri
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.provider.ContactsContract
import android.service.notification.StatusBarNotification
import android.telecom.TelecomManager
import android.telephony.PhoneStateListener
import android.telephony.TelephonyManager
import android.util.Log

/**
 * Incoming calls for the watch.
 *  - Phone calls: TelephonyManager gives "ringing" + the number (needs READ_PHONE_STATE + READ_CALL_LOG),
 *    the name comes from the contacts (READ_CONTACTS) or from the dialer's notification.
 *  - WhatsApp / Messenger calls: their "incoming call" notification (name only, no number).
 * Mute: turns the ring volume off until the call ends. Reject: the notification's "Decline" button,
 * or TelecomManager.endCall() for phone calls (needs ANSWER_PHONE_CALLS).
 * Answer: the notification's "Answer" button, or TelecomManager.acceptRingingCall() (useful with a Bluetooth headset).
 * A phone call that rang and was never picked up is sent to the watch as a missed call.
 */
@SuppressLint("MissingPermission")
class Calls(private val ctx: Context, private val send: (Int, ByteArray) -> Unit) {
    private val TAG = "Calls"
    private val main = Handler(Looper.getMainLooper())

    private var active = false
    private var name = ""
    private var number = ""
    private var app = ""
    private var notifKey: String? = null
    private var decline: Notification.Action? = null
    private var answerAct: Notification.Action? = null
    private var ringing = false          // the phone rang ...
    private var pickedUp = false         // ... and was answered
    private var rejectedHere = false
    private var callState = 1            // Proto.CS_RINGING / CS_DIALING / CS_ACTIVE
    private var isPhoneCall = false
    private var muted = false
    private var savedRingerMode = -1
    private var mutedStream = false

    private fun has(p: String) = ctx.checkSelfPermission(p) == PackageManager.PERMISSION_GRANTED

    // ------------------------------------------------------------------ phone calls
    @Suppress("DEPRECATION")
    private val listener = object : PhoneStateListener() {
        @Deprecated("still the only way to get the incoming number without being the dialer")
        override fun onCallStateChanged(state: Int, phoneNumber: String?) {
            WatchLink.handler.post {
                when (state) {
                    TelephonyManager.CALL_STATE_RINGING -> {
                        isPhoneCall = true; callState = Proto.CS_RINGING
                        ringing = true; pickedUp = false; rejectedHere = false
                        if (!phoneNumber.isNullOrBlank()) number = phoneNumber
                        if (name.isBlank() || name == number) contactName(number)?.let { name = it }
                        if (app.isBlank()) app = "الهاتف"
                        active = true
                        push()
                    }
                    TelephonyManager.CALL_STATE_OFFHOOK -> {
                        if (ringing) pickedUp = true
                        if (active && isPhoneCall) {          // answered, or our own call started: "call in progress" with an end button
                            restoreRinger(); decline = null; answerAct = null
                            callState = Proto.CS_ACTIVE
                            push()
                        } else end()
                    }
                    else -> {           // IDLE: finished
                        if (ringing && !pickedUp && !rejectedHere) {
                            val who = name.ifBlank { number.ifBlank { phoneNumber ?: "" } }.ifBlank { "رقم خاص" }
                            val p = Proto.Writer().u8(Proto.APP_PHONE).u8(Proto.MC_VOICE).u32(System.currentTimeMillis() / 1000).str(who, 60).build()
                            send(Proto.P_MISSED, p)
                        }
                        ringing = false; pickedUp = false; rejectedHere = false
                        end()
                    }
                }
            }
        }
    }

    @Suppress("DEPRECATION")
    fun start() = main.post {
        if (!has(Manifest.permission.READ_PHONE_STATE)) return@post
        try {
            val tm = ctx.getSystemService(Context.TELEPHONY_SERVICE) as TelephonyManager
            tm.listen(listener, PhoneStateListener.LISTEN_CALL_STATE)
        } catch (e: Exception) { Log.w(TAG, "listen", e) }
    }

    @Suppress("DEPRECATION")
    fun stop() = main.post {
        try { (ctx.getSystemService(Context.TELEPHONY_SERVICE) as TelephonyManager).listen(listener, PhoneStateListener.LISTEN_NONE) } catch (_: Exception) {}
    }

    private fun contactName(num: String): String? {
        if (num.isBlank() || !has(Manifest.permission.READ_CONTACTS)) return null
        return try {
            val uri = Uri.withAppendedPath(ContactsContract.PhoneLookup.CONTENT_FILTER_URI, Uri.encode(num))
            ctx.contentResolver.query(uri, arrayOf(ContactsContract.PhoneLookup.DISPLAY_NAME), null, null, null)?.use {
                if (it.moveToFirst()) it.getString(0) else null
            }
        } catch (_: Exception) { null }
    }

    // ------------------------------------------------------------------ call notifications (all apps)
    /** Returns true when the notification was a call notification (handled here). Runs on the link thread. */
    fun onPosted(sbn: StatusBarNotification): Boolean {
        val n = sbn.notification
        if (n.category != Notification.CATEGORY_CALL) return false
        val ex = n.extras
        val callType = ex.getInt("android.callType", 0)          // CallStyle: 1 incoming, 2 ongoing, 3 screening
        val actions = n.actions ?: emptyArray()
        val dec = findDecline(actions, callType)
        val ringing = callType == 1 || (callType == 0 && actions.any { isAnswer(it) })
        if (!ringing) {
            if (sbn.key == notifKey) end()
            return true
        }
        notifKey = sbn.key
        decline = dec
        answerAct = actions.firstOrNull { isAnswer(it) } ?: if (callType == 1 && actions.size >= 2) actions[1] else null
        val title = ex.getCharSequence(Notification.EXTRA_TITLE)?.toString()?.trim().orEmpty()
        if (title.isNotBlank()) name = Extract.clean(title)
        if (!isPhoneCall) app = Extract.appLabel(ctx, sbn.packageName)
        if (number.isBlank() && title.any { it.isDigit() } && title.count { it.isDigit() } >= 6) number = title
        active = true
        push()
        return true
    }

    fun onRemoved(sbn: StatusBarNotification) {
        if (sbn.key == notifKey) {
            notifKey = null; decline = null; answerAct = null
            if (!isPhoneCall) end()
        }
    }

    private fun isAnswer(a: Notification.Action): Boolean {
        val t = a.title?.toString()?.lowercase() ?: return false
        return listOf("answer", "accept", "رد", "إجابة", "اجابة", "قبول", "الرد").any { t.contains(it) } && !isDeclineTitle(t)
    }
    private fun isDeclineTitle(t: String) =
        listOf("decline", "reject", "dismiss", "hang up", "end", "رفض", "تجاهل", "إنهاء", "انهاء", "إغلاق").any { t.contains(it) }

    private fun findDecline(actions: Array<Notification.Action>, callType: Int): Notification.Action? {
        actions.firstOrNull { isDeclineTitle(it.title?.toString()?.lowercase() ?: "") }?.let { return it }
        // CallStyle incoming call: [decline, answer]
        if (callType == 1 && actions.size >= 2) return actions[0]
        return null
    }

    // ------------------------------------------------------------------ watch
    private fun canRejectPhone() = isPhoneCall && Build.VERSION.SDK_INT >= 28 && has(Manifest.permission.ANSWER_PHONE_CALLS)

    private fun canAnswerPhone() = isPhoneCall && has(Manifest.permission.ANSWER_PHONE_CALLS)

    private fun push() {
        var flags = Proto.CF_CAN_MUTE
        if (decline != null || canRejectPhone()) flags = flags or Proto.CF_CAN_REJECT
        if (answerAct != null || canAnswerPhone()) flags = flags or Proto.CF_CAN_ANSWER
        if (muted) flags = flags or Proto.CF_MUTED
        if (callState != Proto.CS_RINGING) flags = if (canRejectPhone()) Proto.CF_CAN_REJECT else 0
        val p = Proto.Writer().u8(callState).u8(flags)
            .str(name, 70).str(number, 30).str(app, 28).build()
        send(Proto.P_CALL, p)
    }

    private fun end() {
        if (!active) { isPhoneCall = false; return }
        active = false
        restoreRinger()
        name = ""; number = ""; app = ""; notifKey = null; decline = null; answerAct = null; isPhoneCall = false
        callState = Proto.CS_RINGING
        send(Proto.P_CALL, byteArrayOf(0, 0))
    }

    /** Calls [num] from the phone (asked from the watch's call log or dial pad). Needs CALL_PHONE. */
    fun dial(num: String): Boolean {
        val n = num.filter { it.isDigit() || it in "+*#" }
        if (n.isEmpty() || !has(Manifest.permission.CALL_PHONE)) { Log.w(TAG, "dial: no number or no CALL_PHONE permission"); return false }
        return try {
            (ctx.getSystemService(Context.TELECOM_SERVICE) as TelecomManager).placeCall(Uri.fromParts("tel", n, null), android.os.Bundle())
            isPhoneCall = true; active = true; ringing = false; pickedUp = false
            number = n; name = contactName(n) ?: ""; app = "الهاتف"
            callState = Proto.CS_DIALING
            push()
            true
        } catch (e: Exception) { Log.w(TAG, "placeCall", e); false }
    }

    /** Called when the watch sends HELLO, so a reconnecting watch learns about a call in progress. */
    fun resend() { if (active) push() }

    fun onWatchAction(action: Int) {
        when (action) {
            Proto.CALL_MUTE -> { muteRinger(); push() }
            Proto.CALL_REJECT -> { rejectedHere = true; reject() }
            Proto.CALL_ANSWER -> answer()
        }
    }

    @Suppress("DEPRECATION")
    private fun answer() {
        try { answerAct?.actionIntent?.send(); if (answerAct != null) return } catch (e: Exception) { Log.w(TAG, "answer action", e) }
        if (canAnswerPhone()) {
            try { (ctx.getSystemService(Context.TELECOM_SERVICE) as TelecomManager).acceptRingingCall() } catch (e: Exception) { Log.w(TAG, "acceptRingingCall", e) }
        }
    }

    @Suppress("DEPRECATION")
    private fun reject() {
        if (callState == Proto.CS_RINGING) {
            try { decline?.actionIntent?.send(); if (decline != null) return } catch (e: Exception) { Log.w(TAG, "decline", e) }
        }
        if (canRejectPhone()) {
            try { (ctx.getSystemService(Context.TELECOM_SERVICE) as TelecomManager).endCall() } catch (e: Exception) { Log.w(TAG, "endCall", e) }
        }
    }

    private fun muteRinger() {
        if (muted) return
        val am = ctx.getSystemService(Context.AUDIO_SERVICE) as AudioManager
        try {
            am.adjustStreamVolume(AudioManager.STREAM_RING, AudioManager.ADJUST_MUTE, 0)
            mutedStream = true; muted = true
            return
        } catch (e: SecurityException) { Log.w(TAG, "mute ring stream (needs Do Not Disturb access)", e) }
        try {
            savedRingerMode = am.ringerMode
            am.ringerMode = AudioManager.RINGER_MODE_VIBRATE
            muted = true
        } catch (e: Exception) { Log.w(TAG, "vibrate mode", e); savedRingerMode = -1 }
    }

    private fun restoreRinger() {
        if (!muted) return
        val am = ctx.getSystemService(Context.AUDIO_SERVICE) as AudioManager
        try {
            if (mutedStream) am.adjustStreamVolume(AudioManager.STREAM_RING, AudioManager.ADJUST_UNMUTE, 0)
            if (savedRingerMode >= 0) am.ringerMode = savedRingerMode
        } catch (e: Exception) { Log.w(TAG, "restore ringer", e) }
        muted = false; mutedStream = false; savedRingerMode = -1
    }
}
