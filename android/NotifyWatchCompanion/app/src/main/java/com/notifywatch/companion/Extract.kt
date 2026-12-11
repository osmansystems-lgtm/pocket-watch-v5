package com.notifywatch.companion

import android.app.Notification
import android.app.Person
import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.drawable.BitmapDrawable
import android.graphics.drawable.Icon
import android.media.MediaMetadataRetriever
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Parcelable
import android.service.notification.StatusBarNotification
import android.util.Log
import android.util.Size
import java.io.ByteArrayOutputStream

/** One message of a chat, as the watch keeps it. */
class ChatLine(val time: Long, val who: String, val text: String, val out: Boolean)

/** What we keep about one notification on the phone. */
class Entry(
    val id: Int,
    val key: String,
    val pkg: String,
    val app: Int,
    val appName: String,
    val title: String,
    val text: String,
    val isGroup: Boolean,
    val reply: Notification.Action?,
    val imageUri: Uri?,
    val pictureBitmap: Bitmap?,
    val pictureIcon: Icon?,
    val time: Long,
    val videoUri: Uri? = null,
    val isVideo: Boolean = false,
    val avatar: Icon? = null,            // the sender's / chat's picture (the notification's large icon)
    val lines: List<ChatLine> = emptyList(),   // the chat's messages, one by one (MessagingStyle)
) {
    val hasImage get() = imageUri != null || videoUri != null || pictureBitmap != null || pictureIcon != null
    /** Changes when the notification gets another picture (WhatsApp adds it a moment after the text). */
    val imageKey: String get() = "${imageUri ?: ""}|${videoUri ?: ""}|${pictureBitmap?.generationId ?: 0}|${pictureIcon?.hashCode() ?: 0}"
    @Volatile var jpeg: ByteArray? = null      // the picture, made small for the watch (filled when asked)
    @Volatile var jpegMax = 0                  // the size limit it was made for (maxW * 10000 + maxH)
    @Volatile var imageW = 0
    @Volatile var imageH = 0
}

object Extract {
    val WHATSAPP = setOf("com.whatsapp", "com.whatsapp.w4b")
    val MESSENGER = setOf("com.facebook.orca", "com.facebook.mlite")

    fun appCode(pkg: String) = when (pkg) {
        "com.whatsapp" -> Proto.APP_WHATSAPP
        "com.whatsapp.w4b" -> Proto.APP_WA_BUSINESS
        in MESSENGER -> Proto.APP_MESSENGER
        else -> Proto.APP_OTHER
    }

    private fun cs(b: Bundle, key: String): String? = b.getCharSequence(key)?.toString()?.takeIf { it.isNotBlank() }

    /** Returns null for notifications that should not go to the watch. */
    fun from(ctx: Context, sbn: StatusBarNotification, id: Int, myName: String): Entry? {
        val n = sbn.notification
        if (n.flags and Notification.FLAG_GROUP_SUMMARY != 0) return null      // WhatsApp "5 messages from 2 chats"
        if (n.flags and Notification.FLAG_ONGOING_EVENT != 0) return null      // "Checking for new messages", calls
        if (n.flags and Notification.FLAG_FOREGROUND_SERVICE != 0) return null
        val ex = n.extras ?: return null

        val convTitle = cs(ex, Notification.EXTRA_CONVERSATION_TITLE)
        val plainTitle = cs(ex, Notification.EXTRA_TITLE_BIG) ?: cs(ex, Notification.EXTRA_TITLE)
        val isGroup = if (Build.VERSION.SDK_INT >= 28) ex.getBoolean(Notification.EXTRA_IS_GROUP_CONVERSATION, convTitle != null) else convTitle != null
        val title = convTitle ?: plainTitle ?: appLabel(ctx, sbn.packageName)

        // Full text: MessagingStyle messages (WhatsApp, Messenger) or big text / inbox lines.
        var imageUri: Uri? = null
        var videoUri: Uri? = null
        var lastText = ""
        val sb = StringBuilder()
        val lines = ArrayList<ChatLine>()
        val postTime = if (n.`when` > 0) n.`when` else sbn.postTime
        @Suppress("DEPRECATION")
        val msgs = ex.getParcelableArray(Notification.EXTRA_MESSAGES)
        if (msgs != null && msgs.isNotEmpty()) {
            val all = msgs.filterIsInstance<Bundle>()
            val me = if (Build.VERSION.SDK_INT >= 28) {
                @Suppress("DEPRECATION")
                ex.getParcelable<Person>(Notification.EXTRA_MESSAGING_PERSON)?.name?.toString()
            } else null
            for (m in all.takeLast(20)) {               // the messages still in the notification, for the watch's chat page
                val s0 = senderOf(m)
                val sender = if (s0 != null && me != null && s0 == me) null else s0
                val mime0 = m.getString("type")
                var t = clean(cs(m, "text") ?: "").trim()
                if (t.isEmpty()) t = when {
                    mime0 != null && mime0.startsWith("video/") -> "🎥"
                    m.containsKey("uri") -> "📷"
                    else -> continue
                }
                val ts = m.getLong("time", 0L).takeIf { it > 0 } ?: postTime
                lines.add(ChatLine(ts, if (sender == null) "" else clean(sender), t, sender == null))
            }
            val list = all.takeLast(8)
            for (m in list) {
                val text = cs(m, "text") ?: ""
                val sender = senderOf(m)
                val mime = m.getString("type")
                @Suppress("DEPRECATION")
                val u = m.getParcelable<Uri>("uri")
                if (u != null) {                                 // keep the newest picture / video
                    when {
                        mime != null && mime.startsWith("video/") -> { videoUri = u; imageUri = null }
                        mime == null || mime.startsWith("image/") -> { imageUri = u; videoUri = null }
                    }
                }
                lastText = text
                val who = when {
                    sender == null -> myName                     // our own message
                    isGroup -> sender
                    list.any { senderOf(it) == null } -> sender  // 1:1 chat with our replies in between
                    else -> null
                }
                if (sb.isNotEmpty()) sb.append('\n')
                if (who != null) sb.append(who).append(": ")
                sb.append(text)
            }
        }
        if (sb.isEmpty()) {
            val lines = ex.getCharSequenceArray(Notification.EXTRA_TEXT_LINES)
            val big = cs(ex, Notification.EXTRA_BIG_TEXT)
            val text = cs(ex, Notification.EXTRA_TEXT)
            when {
                big != null -> sb.append(big)
                lines != null && lines.isNotEmpty() -> sb.append(lines.joinToString("\n"))
                text != null -> sb.append(text)
            }
        }
        val text = clean(sb.toString()).trim()
        if (text.isEmpty()) return null
        // not a MessagingStyle notification: the text is one message
        if (lines.isEmpty()) lines.add(ChatLine(postTime, if (isGroup) "" else clean(title), text, false))
        if (lastText.isEmpty()) lastText = text.substringAfterLast('\n')

        // Picture: BigPictureStyle (Messenger, many apps), or the picture of a MessagingStyle message (WhatsApp).
        @Suppress("DEPRECATION")
        val pic = ex.getParcelable<Parcelable>(Notification.EXTRA_PICTURE) as? Bitmap
        val picIcon = if (Build.VERSION.SDK_INT >= 31) {
            @Suppress("DEPRECATION")
            ex.getParcelable<Parcelable>(Notification.EXTRA_PICTURE_ICON) as? Icon
        } else null
        val app = appCode(sbn.packageName)
        if (pic == null && picIcon == null && imageUri == null && videoUri == null && app == Proto.APP_MESSENGER && mentionsMedia(lastText))
            Log.i("Extract", "messenger photo not in the notification, extras: ${ex.keySet()}")
        val isVideo = videoUri != null || VIDEO_WORDS.containsMatchIn(lastText)

        return Entry(
            id = id, key = sbn.key, pkg = sbn.packageName, app = appCode(sbn.packageName),
            appName = appLabel(ctx, sbn.packageName), title = clean(title), text = text, isGroup = isGroup,
            reply = findReply(n), imageUri = imageUri, pictureBitmap = pic, pictureIcon = picIcon,
            time = if (n.`when` > 0) n.`when` else sbn.postTime, videoUri = videoUri, isVideo = isVideo,
            avatar = avatarIcon(n, ex, isGroup), lines = lines,
        )
    }

    /** The chat's picture: the large icon, the conversation icon (groups), or the last sender's own picture. */
    private fun avatarIcon(n: Notification, ex: Bundle, isGroup: Boolean): Icon? {
        n.getLargeIcon()?.let { return it }
        if (Build.VERSION.SDK_INT >= 30) {
            @Suppress("DEPRECATION")
            (ex.getParcelable<Parcelable>(Notification.EXTRA_CONVERSATION_ICON) as? Icon)?.let { return it }
        }
        @Suppress("DEPRECATION")
        (ex.getParcelable<Parcelable>(Notification.EXTRA_LARGE_ICON) as? Bitmap)?.let { return Icon.createWithBitmap(it) }
        if (Build.VERSION.SDK_INT >= 28) {
            @Suppress("DEPRECATION")
            val msgs = ex.getParcelableArray(Notification.EXTRA_MESSAGES)?.filterIsInstance<Bundle>() ?: emptyList()
            for (m in msgs.asReversed()) {
                @Suppress("DEPRECATION")
                val p = m.getParcelable<Person>("sender_person") ?: continue
                if (p.icon != null) return p.icon
            }
            if (!isGroup) {
                @Suppress("DEPRECATION")
                val people = ex.getParcelableArrayList<Person>(Notification.EXTRA_PEOPLE_LIST)
                people?.firstOrNull { it.icon != null }?.let { return it.icon }
            }
        }
        return null
    }

    private val VIDEO_WORDS = Regex("🎥|🎬|📹|\\bvideo\\b|\\breel\\b|فيديو|ريل|مقطع", RegexOption.IGNORE_CASE)
    private val MEDIA_WORDS = Regex("📷|🖼|🎥|📹|photo|picture|image|video|reel|صورة|صوره|فيديو|ريل|مقطع", RegexOption.IGNORE_CASE)
    /** The watch's id of a chat: the same for the chat's messages and its missed calls. */
    fun chatKey(app: Int, title: String): Long {
        val fam = if (app == Proto.APP_WA_BUSINESS) Proto.APP_WHATSAPP else app
        var h = 0x811C9DC5L
        for (b in ("$fam|" + title.trim().lowercase()).toByteArray(Charsets.UTF_8)) { h = h xor (b.toLong() and 0xFF); h = (h * 0x01000193L) and 0xFFFFFFFFL }
        return if (h == 0xFFFFFFFFL) 1L else h
    }

    private fun mentionsMedia(t: String) = MEDIA_WORDS.containsMatchIn(t)



    private fun senderOf(m: Bundle): String? {
        if (Build.VERSION.SDK_INT >= 28) {
            @Suppress("DEPRECATION")
            val p = m.getParcelable<Person>("sender_person")
            if (p != null) return p.name?.toString()
        }
        return m.getCharSequence("sender")?.toString()
    }

    /** The "Reply" action with a text input, also looking at the Wear OS actions. */
    fun findReply(n: Notification): Notification.Action? {
        val all = ArrayList<Notification.Action>()
        n.actions?.let { all.addAll(it) }
        try { all.addAll(Notification.WearableExtender(n).actions) } catch (_: Exception) {}
        val withInput = all.filter { a -> a.remoteInputs?.any { it.allowFreeFormInput } == true }
        if (Build.VERSION.SDK_INT >= 28) {
            withInput.firstOrNull { it.semanticAction == Notification.Action.SEMANTIC_ACTION_REPLY }?.let { return it }
        }
        return withInput.firstOrNull()
    }

    fun appLabel(ctx: Context, pkg: String): String = try {
        val pm = ctx.packageManager
        pm.getApplicationLabel(pm.getApplicationInfo(pkg, 0)).toString()
    } catch (_: Exception) { pkg }

    /**
     * Text cleanup for the watch. Emoji are kept: the watch draws ~380 common ones in colour
     * (others show as a blank space). Skin tones are removed because the watch has only the default colour.
     */
    fun clean(s: String): String {
        val out = StringBuilder(s.length)
        var i = 0
        while (i < s.length) {
            val cp = s.codePointAt(i)
            i += Character.charCount(cp)
            when {
                cp in 0x1F3FB..0x1F3FF -> {}            // skin tone modifiers
                cp in 0xE0020..0xE007F -> {}            // tag characters (sub-region flags)
                cp == '\r'.code -> {}
                cp == '\t'.code -> out.append(' ')
                else -> out.appendCodePoint(cp)
            }
        }
        return out.toString().replace(Regex(" {2,}"), " ")
    }

    // ------------------------------------------------------------------ pictures
    /** Loads the picture (or a frame of the video) and makes a JPEG that fits the watch screen. */
    fun loadJpeg(ctx: Context, e: Entry, maxWidth: Int = 300, maxHeight: Int = 200): Boolean {
        val key = maxWidth * 10000 + maxHeight
        if (e.jpeg != null && e.jpegMax == key) return true
        val bmp: Bitmap = try {
            when {
                e.videoUri != null -> videoFrame(ctx, e.videoUri)
                    ?: e.pictureBitmap ?: e.pictureIcon?.let { iconBitmap(ctx, it) }
                e.imageUri != null -> decodeUri(ctx, e.imageUri) ?: thumbnail(ctx, e.imageUri)
                    ?: e.pictureBitmap ?: e.pictureIcon?.let { iconBitmap(ctx, it) }
                e.pictureBitmap != null -> e.pictureBitmap
                e.pictureIcon != null -> iconBitmap(ctx, e.pictureIcon)
                else -> null
            }
        } catch (_: Exception) { null } ?: return false

        val maxW = maxWidth.coerceIn(40, 320).toFloat(); val maxH = maxHeight.coerceIn(40, 320).toFloat()
        val scale = minOf(maxW / bmp.width, maxH / bmp.height, 1f)
        val w = (bmp.width * scale).toInt().coerceAtLeast(1)
        val h = (bmp.height * scale).toInt().coerceAtLeast(1)
        val small = Bitmap.createScaledBitmap(bmp, w, h, true)
        var q = 75
        var data: ByteArray
        do {
            val os = ByteArrayOutputStream()
            small.compress(Bitmap.CompressFormat.JPEG, q, os)   // baseline JPEG, which the watch decodes
            data = os.toByteArray()
            q -= 15
        } while (data.size > Proto.IMAGE_MAX_BYTES - 64 && q > 20)
        if (data.size > Proto.IMAGE_MAX_BYTES - 64) return false
        e.imageW = w; e.imageH = h; e.jpeg = data; e.jpegMax = key
        return true
    }

    /** The sender's picture as a small square JPEG (48 x 48) for the watch, or null. */
    fun avatarJpeg(ctx: Context, e: Entry): ByteArray? {
        val icon = e.avatar ?: return null
        val b = iconBitmap(ctx, icon) ?: return null
        val side = minOf(b.width, b.height)
        if (side < 8) return null
        val sq = Bitmap.createBitmap(b, (b.width - side) / 2, (b.height - side) / 2, side, side)
        val small = Bitmap.createScaledBitmap(sq, 48, 48, true)
        // flatten on white (round avatars have transparent corners; the watch draws its own circle)
        val out = Bitmap.createBitmap(48, 48, Bitmap.Config.ARGB_8888)
        android.graphics.Canvas(out).apply { drawColor(android.graphics.Color.WHITE); drawBitmap(small, 0f, 0f, null) }
        var q = 85
        while (q >= 40) {
            val os = ByteArrayOutputStream()
            out.compress(Bitmap.CompressFormat.JPEG, q, os)
            val b2 = os.toByteArray()
            if (b2.size <= 2900) return b2
            q -= 15
        }
        return null
    }

    private fun thumbnail(ctx: Context, u: Uri): Bitmap? =
        if (Build.VERSION.SDK_INT >= 29) try { ctx.contentResolver.loadThumbnail(u, Size(480, 360), null) } catch (_: Exception) { null } else null

    /** A frame from the video (Android's own thumbnail first, then one second into the video). */
    private fun videoFrame(ctx: Context, u: Uri): Bitmap? {
        thumbnail(ctx, u)?.let { return it }
        val r = MediaMetadataRetriever()
        return try {
            r.setDataSource(ctx, u)
            r.getFrameAtTime(1_000_000, MediaMetadataRetriever.OPTION_CLOSEST_SYNC) ?: r.frameAtTime
        } catch (_: Exception) { null } finally { try { r.release() } catch (_: Exception) {} }
    }

    private fun decodeUri(ctx: Context, u: Uri): Bitmap? = try {
        // Only works when the app shares the picture with notification listeners; otherwise SecurityException.
        val opts = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        ctx.contentResolver.openInputStream(u)?.use { BitmapFactory.decodeStream(it, null, opts) }
        var sample = 1
        while (opts.outWidth / (sample * 2) >= 300 && opts.outHeight / (sample * 2) >= 200) sample *= 2
        val o2 = BitmapFactory.Options().apply { inSampleSize = sample }
        ctx.contentResolver.openInputStream(u)?.use { BitmapFactory.decodeStream(it, null, o2) }
    } catch (_: Exception) { null }

    private fun iconBitmap(ctx: Context, icon: Icon): Bitmap? = try {
        val d = icon.loadDrawable(ctx)
        if (d is BitmapDrawable) d.bitmap else d?.let {
            val w = it.intrinsicWidth.coerceIn(1, 1200); val h = it.intrinsicHeight.coerceIn(1, 1200)
            val b = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
            val c = android.graphics.Canvas(b); it.setBounds(0, 0, w, h); it.draw(c); b
        }
    } catch (_: Exception) { null }
}
