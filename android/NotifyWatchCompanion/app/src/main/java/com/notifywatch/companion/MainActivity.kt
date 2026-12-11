package com.notifywatch.companion

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.bluetooth.BluetoothManager
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Color
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.ParcelUuid
import android.os.PowerManager
import android.provider.Settings
import android.text.InputType
import android.view.Gravity
import android.view.View
import android.widget.Button
import android.widget.CheckBox
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast

/** Setup screen: permissions, choosing the watch, quick replies. Built in code (no layout files). */
@SuppressLint("MissingPermission", "SetTextI18n")
class MainActivity : Activity() {

    private lateinit var status: TextView
    private lateinit var access: TextView
    private lateinit var found: LinearLayout
    private val main = Handler(Looper.getMainLooper())
    private var scanning = false
    private val seen = HashSet<String>()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WatchLink.init(this)
        val prefs = NotifService.prefs(this)

        val col = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(18), dp(18), dp(18), dp(18))
            layoutDirection = View.LAYOUT_DIRECTION_RTL
        }
        fun title(t: String) = col.addView(TextView(this).apply { text = t; textSize = 18f; setPadding(0, dp(16), 0, dp(6)) })
        fun note(t: String) = TextView(this).apply { text = t; textSize = 14f; alpha = 0.8f }.also { col.addView(it) }
        fun button(t: String, f: () -> Unit) = Button(this).apply { text = t; setOnClickListener { f() } }.also { col.addView(it) }

        col.addView(TextView(this).apply { text = "Pocket Watch"; textSize = 26f })
        status = TextView(this).apply { textSize = 16f; setPadding(0, dp(8), 0, dp(8)) }
        col.addView(status)

        title("١. صلاحية قراءة الإشعارات")
        access = note("")
        button("فتح إعدادات صلاحية الإشعارات") { startActivity(Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)) }

        title("٢. صلاحية البلوتوث")
        button("منح صلاحية البلوتوث") { askBt() }
        button("استثناء التطبيق من توفير البطارية") { askBattery() }

        title("٣. اختيار الساعة")
        note("شغّل الساعة ثم اضغط بحث. أول اتصال يطلب الإقران: اقبله.")
        button("بحث عن الساعة") { scan() }
        found = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        col.addView(found)
        button("قطع الاتصال ونسيان الساعة") {
            prefs.edit().remove("address").apply(); WatchLink.disconnect()
        }

        title("٤. الردود السريعة (سطر لكل رد)")
        val quick = EditText(this).apply {
            setText(prefs.getString("quick", NotifService.DEFAULT_QUICK))
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_MULTI_LINE
            minLines = 4; gravity = Gravity.TOP or Gravity.START
        }
        col.addView(quick)
        button("حفظ وإرسال للساعة") {
            prefs.edit().putString("quick", quick.text.toString()).apply()
            NotifService.instance?.sendQuick()
            toast("تم الحفظ")
        }

        title("٥. المكالمات على الساعة")
        note("لعرض رقم المتصل واسمه، والرد والرفض من الساعة، وسجل المكالمات، والاتصال من الساعة. مكالمات واتساب وماسنجر تعمل بدون هذه الصلاحيات (الاسم فقط).")
        button("منح صلاحيات المكالمات") { askCalls() }
        button("السماح بكتم الجرس (عدم الإزعاج)") {
            startActivity(Intent(Settings.ACTION_NOTIFICATION_POLICY_ACCESS_SETTINGS))
        }

        title("٦. الطقس على الساعة")
        note("اسمح بالموقع ليعرض الطقس لمدينتك، أو اكتب اسم المدينة. يتحدث كل 30 دقيقة من Open-Meteo.")
        button("السماح بالموقع للطقس") {
            if (Weather.hasLocationPermission(this)) { Weather.saveLocation(this); toast("تم حفظ موقعك") }
            else requestPermissions(arrayOf(Manifest.permission.ACCESS_COARSE_LOCATION), 3)
        }
        val city = EditText(this).apply {
            hint = "اسم المدينة (اتركه فارغاً لاستخدام موقعك)"
            setText(prefs.getString("wx_city", ""))
            inputType = InputType.TYPE_CLASS_TEXT
        }
        col.addView(city)
        button("حفظ وتحديث الطقس الآن") {
            prefs.edit().putString("wx_city", city.text.toString().trim()).apply()
            if (city.text.isBlank()) Weather.saveLocation(this)
            Weather.refresh(this, true) { p ->
                main.post { toast(if (p != null) "تم تحديث الطقس" else "تعذر جلب الطقس: تحقق من الإنترنت أو الموقع") }
                if (p != null) WatchLink.send(Proto.P_WEATHER, p)
            }
        }

        title("٧. خيارات")
        col.addView(CheckBox(this).apply {
            text = "إرسال إشعارات كل التطبيقات (وليس واتساب وماسنجر فقط)"
            isChecked = prefs.getBoolean("all_apps", false)
            setOnCheckedChangeListener { _, v -> prefs.edit().putBoolean("all_apps", v).apply() }
        })
        col.addView(CheckBox(this).apply {
            text = "تنبيه صوتي على الهاتف عند ابتعاد الساعة وانقطاع الاتصال"
            isChecked = prefs.getBoolean("lost_alarm", true)
            setOnCheckedChangeListener { _, v ->
                prefs.edit().putBoolean("lost_alarm", v).apply()
                if (v && Build.VERSION.SDK_INT >= 33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
                    requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 4)
            }
        })
        button("إرسال رسالة تجريبية للساعة") {
            val s = NotifService.instance
            if (s == null) toast("فعّل صلاحية الإشعارات أولاً") else if (WatchLink.state != WatchLink.State.CONNECTED) toast("الساعة غير متصلة") else s.sendTest()
        }
        note("\nملاحظة: الرد يعمل عبر زر «رد» الذي يضعه واتساب وماسنجر في الإشعار نفسه. الصور تظهر عندما يرفقها التطبيق بالإشعار.")

        setContentView(ScrollView(this).apply { addView(col) })
        WatchLink.onStatus = { refresh() }
    }

    override fun onResume() {
        super.onResume()
        refresh()
        // Android gives the location only while the app is open: keep it for the weather
        if (NotifService.prefs(this).getString("wx_city", "").isNullOrBlank()) Weather.saveLocation(this)
        // the listener may need a nudge after the permission was just granted
        if (hasAccess() && NotifService.instance == null && Build.VERSION.SDK_INT >= 24) {
            android.service.notification.NotificationListenerService.requestRebind(ComponentName(this, NotifService::class.java))
        }
    }

    override fun onDestroy() {
        stopScan()
        if (WatchLink.onStatus != null) WatchLink.onStatus = null
        super.onDestroy()
    }

    private fun refresh() {
        status.text = "الحالة: " + WatchLink.statusText
        status.setTextColor(if (WatchLink.state == WatchLink.State.CONNECTED) Color.rgb(40, 170, 90) else Color.rgb(220, 90, 70))
        access.text = if (hasAccess()) "✔ مفعّلة" else "✘ غير مفعّلة: افتح الإعدادات وفعّل Pocket Watch"
    }

    private fun hasAccess(): Boolean {
        val flat = Settings.Secure.getString(contentResolver, "enabled_notification_listeners") ?: return false
        return flat.contains(ComponentName(this, NotifService::class.java).flattenToString())
    }

    private fun btPermissions(): Array<String> =
        if (Build.VERSION.SDK_INT >= 31) arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
        else arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)

    private fun hasBt() = btPermissions().all { checkSelfPermission(it) == PackageManager.PERMISSION_GRANTED }

    private fun askCalls() {
        val perms = mutableListOf(Manifest.permission.READ_PHONE_STATE, Manifest.permission.READ_CALL_LOG, Manifest.permission.READ_CONTACTS, Manifest.permission.CALL_PHONE)
        if (Build.VERSION.SDK_INT >= 28) perms.add(Manifest.permission.ANSWER_PHONE_CALLS)
        val missing = perms.filter { checkSelfPermission(it) != PackageManager.PERMISSION_GRANTED }
        if (missing.isEmpty()) toast("الصلاحيات ممنوحة") else requestPermissions(missing.toTypedArray(), 2)
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        // start listening for calls right away (otherwise it starts with the next connection of the listener)
        if (requestCode == 2) NotifService.instance?.startCalls()
        if (requestCode == 3 && Weather.hasLocationPermission(this)) {
            Weather.saveLocation(this)
            Weather.refresh(this, true) { p -> if (p != null) WatchLink.send(Proto.P_WEATHER, p) }
        }
    }

    private fun askBt() { if (!hasBt()) requestPermissions(btPermissions(), 1) else toast("الصلاحية ممنوحة") }

    @SuppressLint("BatteryLife")
    private fun askBattery() {
        val pm = getSystemService(Context.POWER_SERVICE) as PowerManager
        if (pm.isIgnoringBatteryOptimizations(packageName)) { toast("مستثنى بالفعل"); return }
        startActivity(Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:$packageName")))
    }

    // ---------------------------------------------------------------- scanning
    private val scanCb = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, r: ScanResult) {
            val addr = r.device.address
            if (!seen.add(addr)) return
            val name = r.scanRecord?.deviceName ?: r.device.name ?: "PocketWatch"
            main.post {
                found.addView(Button(this@MainActivity).apply {
                    text = "اتصال بـ $name  ($addr)"
                    setOnClickListener {
                        stopScan()
                        NotifService.prefs(this@MainActivity).edit().putString("address", addr).apply()
                        WatchLink.connect(addr)
                        toast("جارٍ الاتصال…")
                    }
                })
            }
        }
        override fun onScanFailed(errorCode: Int) { main.post { toast("فشل البحث ($errorCode)") } }
    }

    private fun scan() {
        if (!hasBt()) { askBt(); return }
        val bt = (getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager).adapter
        if (bt == null || !bt.isEnabled) { toast("شغّل البلوتوث أولاً"); return }
        val sc = bt.bluetoothLeScanner ?: return
        stopScan()
        found.removeAllViews(); seen.clear()
        val filter = ScanFilter.Builder().setServiceUuid(ParcelUuid(Proto.SERVICE)).build()
        val settings = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
        sc.startScan(listOf(filter), settings, scanCb)
        scanning = true
        toast("جارٍ البحث لمدة 10 ثوانٍ…")
        main.postDelayed({ stopScan(); if (seen.isEmpty()) toast("لم يتم العثور على الساعة") }, 10_000)
    }

    private fun stopScan() {
        if (!scanning) return
        scanning = false
        try {
            (getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager).adapter?.bluetoothLeScanner?.stopScan(scanCb)
        } catch (_: Exception) {}
    }

    private fun toast(t: String) = Toast.makeText(this, t, Toast.LENGTH_SHORT).show()
    private fun dp(v: Int) = (v * resources.displayMetrics.density).toInt()
}
