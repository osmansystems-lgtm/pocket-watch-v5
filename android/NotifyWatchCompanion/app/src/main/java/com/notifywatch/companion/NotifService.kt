package com.notifywatch.companion

import android.Manifest
import android.app.Notification
import android.app.RemoteInput
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.provider.CallLog
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import android.util.Log
import java.util.TimeZone

/**
 * Reads the phone's notifications (after the user allows "Notification access"),
 * sends WhatsApp / Messenger ones to the watch, and carries out replies coming back from the watch.
 */
class NotifService : NotificationListenerService() {

    companion object {
        private const val TAG = "NotifService"
        @Volatile var instance: NotifService? = null
        const val PREFS = "notifywatch"

        fun prefs(ctx: Context) = ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        fun quickReplies(ctx: Context): List<String> =
            (prefs(ctx).getString("quick", null) ?: DEFAULT_QUICK).split('\n').map { it.trim() }.filter { it.isNotEmpty() }.take(8)
        const val DEFAULT_QUICK = "تمام 👍\nحاضر\nفي الطريق 🚗\nشكراً 🌹\nسأتصل بك لاحقاً\nمشغول الآن، سأرد بعد قليل"
    }

    // notification key -> small number used on the watch
    private val ids = HashMap<String, Int>()
    private var nextId = 1
    // id -> entry; removed notifications stay a while so a late reply still works
    private val entries = LinkedHashMap<Int, Entry>()
    private val lastSent = HashMap<Int, Int>()
    private val lastImage = HashMap<Int, String>()
    private val lastAvatar = HashMap<Int, Int>()
    private val chatSent = LinkedHashSet<Int>()          // chat messages already sent (cleared when the watch says hello)
    private val missedSent = HashMap<String, Int>()
    private var calls: Calls? = null
    private val weatherTimer = object : Runnable {
        override fun run() {
            if (WatchLink.state == WatchLink.State.CONNECTED) sendWeather(false)
            WatchLink.handler.postDelayed(this, Weather.MAX_AGE_MS)
        }
    }

    override fun onListenerConnected() {
        instance = this
        WatchLink.init(this)
        WatchLink.onFrame = { t, p -> onWatchFrame(t, p) }
        WatchLink.onLost = { lost -> watchLost(lost) }
        if (calls == null) calls = Calls(this) { t, p -> WatchLink.send(t, p) }
        calls?.start()
        prefs(this).getString("address", null)?.let { WatchLink.connect(it) }
        WatchLink.handler.removeCallbacks(weatherTimer)
        WatchLink.handler.postDelayed(weatherTimer, Weather.MAX_AGE_MS)
    }

    // ---------------------------------------------------------------- the watch is out of range
    private val LOST_ID = 7001

    private val ACTION_STOP_ALARM = "com.notifywatch.companion.STOP_LOST_ALARM"
    private var alarmTone: android.media.Ringtone? = null
    private var alarmOn = false
    private var stopReceiver: android.content.BroadcastReceiver? = null
    /** Old Android cannot loop a Ringtone: start it again whenever it ends. */
    private val alarmLoop = object : Runnable {
        override fun run() {
            if (!alarmOn) return
            try { alarmTone?.let { if (!it.isPlaying) it.play() } } catch (_: Exception) {}
            WatchLink.handler.postDelayed(this, 1000)
        }
    }

    private fun vibrator(): android.os.Vibrator =
        if (Build.VERSION.SDK_INT >= 31) (getSystemService(android.os.VibratorManager::class.java)).defaultVibrator
        else @Suppress("DEPRECATION") (getSystemService(VIBRATOR_SERVICE) as android.os.Vibrator)

    private fun registerStopReceiver() {
        if (stopReceiver != null) return
        val r = object : android.content.BroadcastReceiver() {
            override fun onReceive(c: Context?, i: Intent?) { stopAlarm(true) }
        }
        val f = android.content.IntentFilter(ACTION_STOP_ALARM)
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(r, f, Context.RECEIVER_NOT_EXPORTED)
        else @Suppress("UnspecifiedRegisterReceiverFlag") registerReceiver(r, f)
        stopReceiver = r
    }

    /** Stops the sound and vibration; the notification goes too. */
    private fun stopAlarm(cancelNotification: Boolean) {
        alarmOn = false
        WatchLink.handler.removeCallbacks(alarmLoop)
        try { alarmTone?.stop() } catch (_: Exception) {}
        alarmTone = null
        try { vibrator().cancel() } catch (_: Exception) {}
        if (cancelNotification) (getSystemService(NOTIFICATION_SERVICE) as android.app.NotificationManager).cancel(LOST_ID)
    }

    /** The link dropped and did not come back for a while: a continuous alarm until stopped on the phone or the watch returns. */
    private fun watchLost(lost: Boolean) {
        val nm = getSystemService(NOTIFICATION_SERVICE) as android.app.NotificationManager
        if (!lost) { stopAlarm(true); return }
        if (!prefs(this).getBoolean("lost_alarm", true)) return
        if (alarmOn) return
        registerStopReceiver()
        try {
            if (Build.VERSION.SDK_INT >= 26 && nm.getNotificationChannel("watch_lost") == null)
                nm.createNotificationChannel(android.app.NotificationChannel("watch_lost", "ابتعاد الساعة", android.app.NotificationManager.IMPORTANCE_HIGH))
            val flags = android.app.PendingIntent.FLAG_UPDATE_CURRENT or android.app.PendingIntent.FLAG_IMMUTABLE
            val stop = android.app.PendingIntent.getBroadcast(this, 1, Intent(ACTION_STOP_ALARM).setPackage(packageName), flags)
            val n = Notification.Builder(this, "watch_lost")
                .setSmallIcon(android.R.drawable.stat_sys_data_bluetooth)
                .setContentTitle("انقطع الاتصال بالساعة")
                .setContentText("الساعة بعيدة أو مطفأة، أو البلوتوث مغلق. اضغط لإيقاف التنبيه")
                .setContentIntent(stop)
                .setDeleteIntent(stop)
                .addAction(Notification.Action.Builder(null, "إيقاف التنبيه", stop).build())
                .setAutoCancel(true)
                .setCategory(Notification.CATEGORY_ALARM)
                .build()
            nm.notify(LOST_ID, n)
        } catch (e: Exception) { Log.w(TAG, "lost notification", e) }
        alarmOn = true
        try {
            val uri = android.media.RingtoneManager.getDefaultUri(android.media.RingtoneManager.TYPE_ALARM)
                ?: android.media.RingtoneManager.getDefaultUri(android.media.RingtoneManager.TYPE_RINGTONE)
                ?: android.media.RingtoneManager.getDefaultUri(android.media.RingtoneManager.TYPE_NOTIFICATION)
            val r = android.media.RingtoneManager.getRingtone(this, uri)
            if (r != null) {
                r.audioAttributes = android.media.AudioAttributes.Builder()
                    .setUsage(android.media.AudioAttributes.USAGE_ALARM)
                    .setContentType(android.media.AudioAttributes.CONTENT_TYPE_SONIFICATION).build()
                if (Build.VERSION.SDK_INT >= 28) r.isLooping = true
                r.play()
            }
            alarmTone = r
            WatchLink.handler.postDelayed(alarmLoop, 1000)
        } catch (e: Exception) { Log.w(TAG, "lost alarm sound", e) }
        try {
            vibrator().vibrate(android.os.VibrationEffect.createWaveform(longArrayOf(0, 700, 500), 0))
        } catch (e: Exception) { Log.w(TAG, "lost alarm vibrate", e) }
    }

    /** After the call permissions were granted in the app. */
    fun startCalls() { calls?.start() }

    override fun onListenerDisconnected() {
        stopAlarm(false)
        stopReceiver?.let { try { unregisterReceiver(it) } catch (_: Exception) {} }
        stopReceiver = null
        calls?.stop()
        WatchLink.handler.removeCallbacks(weatherTimer)
        if (instance === this) instance = null
    }

    private fun wanted(pkg: String): Boolean {
        if (pkg == packageName) return false
        if (pkg in Extract.WHATSAPP || pkg in Extract.MESSENGER) return true
        return prefs(this).getBoolean("all_apps", false)
    }

    private fun idFor(key: String): Int = ids.getOrPut(key) { nextId++ }

    override fun onNotificationPosted(sbn: StatusBarNotification) {
        WatchLink.handler.post {
            if (missedCall(sbn)) return@post                    // missed WhatsApp / Messenger call
            if (calls?.onPosted(sbn) == true) return@post      // incoming call (phone dialer, WhatsApp, Messenger)
            if (wanted(sbn.packageName)) handlePosted(sbn)
        }
    }

    override fun onNotificationRemoved(sbn: StatusBarNotification) {
        WatchLink.handler.post { calls?.onRemoved(sbn) }
        if (!wanted(sbn.packageName)) return
        WatchLink.handler.post {
            val id = ids[sbn.key] ?: return@post
            lastSent.remove(id); lastImage.remove(id)
            val b = ByteArray(4); Proto.putU32(b, 0, id.toLong())
            WatchLink.send(Proto.P_REMOVE, b)
        }
    }

    // ---------------------------------------------------------------- to the watch
    private fun handlePosted(sbn: StatusBarNotification, silent: Boolean = false) {
        val id = idFor(sbn.key)
        val e = Extract.from(this, sbn, id, myName = "أنت") ?: return
        entries.remove(id); entries[id] = e
        while (entries.size > 40) entries.remove(entries.keys.first())
        val sig = (e.title + "\u0000" + e.text).hashCode()
        val img = e.imageKey
        // WhatsApp re-posts the same notification silently; but it also re-posts it to add the picture,
        // so a new picture with the same text is sent too (flagged, so the watch asks for the picture again)
        if (lastSent[id] == sig && lastImage[id] == img) return
        val imgChanged = lastSent[id] == sig && e.hasImage
        lastSent[id] = sig; lastImage[id] = img
        sendNotif(e, silent, imgChanged)
        sendChat(e)
        sendAvatar(e)
    }

    /** Each message of a WhatsApp / Messenger chat, for the watch's chat pages (the watch skips the ones it has). */
    private fun sendChat(e: Entry) {
        if (e.app == Proto.APP_OTHER) return
        val key = Extract.chatKey(e.app, e.title)
        for (l in e.lines) {
            val sig = "$key|${l.time}|${l.out}|${l.text}".hashCode()
            if (!chatSent.add(sig)) continue
            if (chatSent.size > 600) chatSent.remove(chatSent.first())
            sendChatLine(e.app, if (l.out) Proto.MK_OUT else Proto.MK_IN, l.time, key, e.id, e.title, l.who, l.text)
        }
    }

    private fun sendChatLine(app: Int, kind: Int, time: Long, key: Long, id: Int, title: String, who: String, text: String) {
        val p = Proto.Writer().u8(app).u8(kind).u32(time / 1000).u32(key).u32(id.toLong())
            .str(title, 60).str(who, 38).str(text, 296).build()
        WatchLink.send(Proto.P_MSG, p)
    }

    /** The sender's picture, once per chat (again only when it changes). */
    private fun sendAvatar(e: Entry) {
        val j = try { Extract.avatarJpeg(this, e) } catch (ex: Exception) { null } ?: return
        val h = j.contentHashCode()
        if (lastAvatar[e.id] == h) return
        lastAvatar[e.id] = h
        WatchLink.send(Proto.P_AVATAR, Proto.Writer().u32(e.id.toLong()).bytes(j).build())
    }

    private fun sendNotif(e: Entry, silent: Boolean = false, imgChanged: Boolean = false) {
        var flags = 0
        if (imgChanged) flags = flags or Proto.F_IMG_CHANGED
        if (e.isVideo && e.hasImage) flags = flags or Proto.F_VIDEO
        if (e.reply != null) flags = flags or Proto.F_CAN_REPLY
        if (e.hasImage) flags = flags or Proto.F_HAS_IMAGE
        if (e.isGroup) flags = flags or Proto.F_GROUP
        if (silent) flags = flags or Proto.F_SILENT
        val p = Proto.Writer()
            .u32(e.id.toLong()).u8(e.app).u8(flags).u32(e.time / 1000)
            .str(e.appName, Proto.APPNAME_MAX_BYTES)
            .str(e.title, Proto.TITLE_MAX_BYTES)
            .str(Proto.utf8KeepEnd(e.text, Proto.TEXT_MAX_BYTES), Proto.TEXT_MAX_BYTES)
            .build()
        WatchLink.send(Proto.P_NOTIF, p)
    }

    fun sendTime() {
        val now = System.currentTimeMillis()
        val p = Proto.Writer().u32(now / 1000).u32((TimeZone.getDefault().getOffset(now) / 1000).toLong()).build()
        WatchLink.send(Proto.P_TIME, p)
    }

    fun sendInfo() {
        val ver = try { packageManager.getPackageInfo(packageName, 0).versionName ?: "" } catch (_: Exception) { "" }
        WatchLink.send(Proto.P_INFO, Proto.Writer().str(ver, 14).build())
    }

    /** Sends the weather (fetched again when older than 30 minutes, or when [force]). */
    fun sendWeather(force: Boolean) {
        Weather.refresh(this, force) { p -> if (p != null) WatchLink.send(Proto.P_WEATHER, p) }
    }

    // ---------------------------------------------------------------- missed calls
    private val MISSED = Regex("missed|فائت|لم يتم الرد|لم يُرد|لم يرد|لم تُجب|لم تجب", RegexOption.IGNORE_CASE)
    private val VIDEO = Regex("video|فيديو|مرئي", RegexOption.IGNORE_CASE)

    /** A WhatsApp / Messenger "missed call" notification: sent to the watch's call list instead of the messages. */
    private fun missedCall(sbn: StatusBarNotification): Boolean {
        val app = Extract.appCode(sbn.packageName)
        if (app == Proto.APP_OTHER) return false
        val n = sbn.notification
        if (n.flags and Notification.FLAG_GROUP_SUMMARY != 0) return false
        val ex = n.extras ?: return false
        val title = ex.getCharSequence(Notification.EXTRA_TITLE)?.toString()?.trim().orEmpty()
        val text = ex.getCharSequence(Notification.EXTRA_TEXT)?.toString()?.trim().orEmpty()
        val isMissed = n.category == "missed_call" ||
            (n.category == Notification.CATEGORY_CALL || n.category == null || ex.getParcelableArray(Notification.EXTRA_MESSAGES) == null) &&
            text.length < 80 && MISSED.containsMatchIn(text)
        if (!isMissed) return false
        val sig = (title + "\u0000" + text).hashCode()
        if (missedSent[sbn.key] == sig) return true
        missedSent[sbn.key] = sig
        val who = Extract.clean(if (title.isBlank() || title.equals(Extract.appLabel(this, sbn.packageName), true)) text else title)
        val kind = if (VIDEO.containsMatchIn(text)) Proto.MC_VIDEO else Proto.MC_VOICE
        val p = Proto.Writer().u8(app).u8(kind).u32((if (n.`when` > 0) n.`when` else sbn.postTime) / 1000).str(who, 60).build()
        WatchLink.send(Proto.P_MISSED, p)
        // and into that person's chat on the watch
        val t = if (n.`when` > 0) n.`when` else sbn.postTime
        sendChatLine(app, if (kind == Proto.MC_VIDEO) Proto.MK_MISSED_VIDEO else Proto.MK_MISSED_VOICE, t, Extract.chatKey(app, who), 0, who, who, "")
        return true
    }

    // ---------------------------------------------------------------- call log
    private fun sendCallLog() {
        val w = Proto.Writer()
        val rows = ArrayList<ByteArray>()
        if (checkSelfPermission(Manifest.permission.READ_CALL_LOG) == PackageManager.PERMISSION_GRANTED) {
            try {
                contentResolver.query(
                    CallLog.Calls.CONTENT_URI,
                    arrayOf(CallLog.Calls.TYPE, CallLog.Calls.DATE, CallLog.Calls.DURATION, CallLog.Calls.CACHED_NAME, CallLog.Calls.NUMBER),
                    null, null, CallLog.Calls.DATE + " DESC",
                )?.use { c ->
                    while (c.moveToNext() && rows.size < 12) {
                        val type = when (val t = c.getInt(0)) { CallLog.Calls.BLOCKED_TYPE -> CallLog.Calls.REJECTED_TYPE; CallLog.Calls.VOICEMAIL_TYPE -> CallLog.Calls.MISSED_TYPE; else -> t }
                        rows.add(Proto.Writer().u8(type).u32(c.getLong(1) / 1000).u16(c.getLong(2).coerceIn(0, 65535).toInt())
                            .str(Extract.clean(c.getString(3) ?: ""), 38).str(c.getString(4) ?: "", 22).build())
                    }
                }
            } catch (ex: Exception) { Log.w(TAG, "call log", ex) }
        }
        w.u8(rows.size)
        for (r in rows) w.bytes(r)
        WatchLink.send(Proto.P_CALLLOG, w.build())
    }

    fun sendQuick() {
        val w = Proto.Writer()
        for (q in quickReplies(this)) w.str(q, 90)
        WatchLink.send(Proto.P_QUICK, w.build())
    }

    /** Sends a made-up message, to try the watch without waiting for a real one. */
    fun sendTest() = WatchLink.handler.post {
        val e = Entry(
            id = 999_999, key = "test", pkg = packageName, app = Proto.APP_WHATSAPP, appName = "WhatsApp",
            title = "رسالة تجريبية", text = "مرحباً! هذه رسالة تجريبية من تطبيق Pocket Watch.\nإذا ظهرت الحروف العربية متصلة فكل شيء يعمل.",
            isGroup = false, reply = null, imageUri = null, pictureBitmap = null, pictureIcon = null,
            time = System.currentTimeMillis(),
        )
        entries[e.id] = e
        sendNotif(e)
    }

    // ---------------------------------------------------------------- from the watch
    private fun onWatchFrame(type: Int, p: ByteArray) {
        when (type) {
            Proto.W_HELLO -> {
                Log.i(TAG, "watch says hello")
                sendTime(); sendQuick(); sendInfo()
                calls?.resend()
                sendWeather(false)
                // current notifications, oldest first so the newest ends on top
                try {
                    val active = activeNotifications?.filter { wanted(it.packageName) }?.sortedBy { it.postTime } ?: emptyList()
                    lastSent.clear(); lastAvatar.clear(); chatSent.clear()
                    for (sbn in active.takeLast(8)) handlePosted(sbn, silent = true)
                } catch (ex: Exception) { Log.w(TAG, "active list", ex) }
            }
            Proto.W_REPLY -> if (p.size > 4) {
                val id = Proto.u32(p, 0).toInt()
                val text = String(p, 4, p.size - 4, Charsets.UTF_8)
                val ok = reply(id, text)
                val r = ByteArray(5); Proto.putU32(r, 0, id.toLong()); r[4] = if (ok) 1 else 0
                WatchLink.send(Proto.P_REPLY_RESULT, r)
            }
            Proto.W_DISMISS -> if (p.size >= 4) {
                val id = Proto.u32(p, 0).toInt()
                entries[id]?.let { e -> try { if (e.key != "test") cancelNotification(e.key) } catch (_: Exception) {} }
            }
            Proto.W_CALL -> if (p.isNotEmpty()) calls?.onWatchAction(p[0].toInt())
            Proto.W_GET_CALLLOG -> sendCallLog()
            Proto.W_GET_WEATHER -> sendWeather(true)
            Proto.W_DIAL -> if (p.isNotEmpty()) {
                val num = String(p, Charsets.UTF_8).trimEnd('\u0000').trim()
                calls?.dial(num)
            }
            Proto.W_GET_IMAGE -> if (p.size >= 4) {
                val id = Proto.u32(p, 0).toInt()
                val e = entries[id]
                val b4 = ByteArray(4); Proto.putU32(b4, 0, id.toLong())
                val maxW = if (p.size >= 8) (p[4].toInt() and 0xFF) or ((p[5].toInt() and 0xFF) shl 8) else 300
                val maxH = if (p.size >= 8) (p[6].toInt() and 0xFF) or ((p[7].toInt() and 0xFF) shl 8) else 200
                if (e != null && e.hasImage && Extract.loadJpeg(this, e, maxW, maxH)) {
                    val j = e.jpeg!!
                    val payload = Proto.Writer().u32(id.toLong()).u16(e.imageW).u16(e.imageH).bytes(j).build()
                    WatchLink.send(Proto.P_IMAGE, payload)
                } else {
                    WatchLink.send(Proto.P_NO_IMAGE, b4)
                }
            }
        }
    }

    /** Replies like Android Wear does: fills the RemoteInput of the app's "Reply" action and fires it. */
    private fun reply(id: Int, text: String): Boolean {
        val e = entries[id] ?: return false
        val action = e.reply ?: return false
        val inputs = action.remoteInputs ?: return false
        return try {
            val intent = Intent()
            val results = Bundle()
            for (ri in inputs) results.putCharSequence(ri.resultKey, text)
            RemoteInput.addResultsToIntent(inputs, intent, results)
            if (Build.VERSION.SDK_INT >= 28) RemoteInput.setResultsSource(intent, RemoteInput.SOURCE_FREE_FORM_INPUT)
            action.actionIntent.send(this, 0, intent)
            true
        } catch (ex: Exception) {
            Log.w(TAG, "reply failed", ex)
            false
        }
    }
}
