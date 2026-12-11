package com.notifywatch.companion

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothProfile
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Build
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.util.Log
import java.util.ArrayDeque

/**
 * Bluetooth LE connection to the watch. Everything runs on one background thread ([handler]).
 * Frames are cut into packets of (MTU - 3) bytes and written one at a time (write with response),
 * which gives flow control for free.
 */
@SuppressLint("MissingPermission")   // permissions are requested by MainActivity before connecting
object WatchLink {
    private const val TAG = "WatchLink"

    enum class State { OFF, CONNECTING, CONNECTED }

    @Volatile var state = State.OFF; private set
    @Volatile var statusText = "غير متصل"; private set

    /** Frames from the watch (called on the link thread). */
    var onFrame: ((type: Int, payload: ByteArray) -> Unit)? = null
    /** UI listener (called on the main thread). */
    var onStatus: (() -> Unit)? = null

    private val thread = HandlerThread("watch-link").apply { start() }
    val handler = Handler(thread.looper)
    private val main = Handler(Looper.getMainLooper())

    private lateinit var app: Context
    private var gatt: BluetoothGatt? = null
    private var rx: BluetoothGattCharacteristic? = null
    private var address: String? = null
    private var mtu = 23
    private val queue = ArrayDeque<ByteArray>()
    private var writing = false
    private var ready = false
    private var retries = 0
    private val parser = Proto.Parser { t, p -> onFrame?.invoke(t, p) }

    /** Called when the link is lost (not by the user) and not back after [LOST_AFTER_MS]; and when it is back. */
    var onLost: ((lost: Boolean) -> Unit)? = null
    const val LOST_AFTER_MS = 15_000L
    private var lostReported = false
    private val lostCheck = Runnable {
        if (address != null && !ready && !lostReported) { lostReported = true; onLost?.invoke(true) }
    }

    fun init(ctx: Context) {
        if (::app.isInitialized) return
        app = ctx.applicationContext
        // Bluetooth switched off and on again: the old connection object is dead, start a fresh one
        app.registerReceiver(object : BroadcastReceiver() {
            override fun onReceive(c: Context, i: Intent) {
                val st = i.getIntExtra(BluetoothAdapter.EXTRA_STATE, -1)
                handler.post {
                    if (st == BluetoothAdapter.STATE_OFF || st == BluetoothAdapter.STATE_TURNING_OFF) {
                        closeGatt(); handler.removeCallbacks(lostCheck)
                        if (address != null) report(State.OFF, "البلوتوث مغلق")
                    } else if (st == BluetoothAdapter.STATE_ON && address != null) {
                        attempts = 0; closeGatt(); handler.removeCallbacks(reopen); handler.postDelayed(reopen, 1500)
                    }
                }
            }
        }, IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED))
    }

    private fun report(s: State, text: String) {
        state = s; statusText = text
        Log.i(TAG, text)
        main.post { onStatus?.invoke() }
    }

    fun connect(addr: String) = handler.post {
        if (address == addr && (ready || gatt != null)) return@post
        closeGatt()
        address = addr; attempts = 0
        open()
    }

    fun disconnect() = handler.post {
        address = null
        closeGatt(); handler.removeCallbacks(reopen); handler.removeCallbacks(lostCheck); handler.removeCallbacks(connectTimeout)
        if (lostReported) { lostReported = false; onLost?.invoke(false) }
        report(State.OFF, "غير متصل")
    }

    private fun open() {
        val a = address ?: return
        val bt = (app.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager).adapter
        if (bt == null || !bt.isEnabled) { report(State.OFF, "البلوتوث مغلق"); retryLater(); return }
        val dev = bt.getRemoteDevice(a)
        report(State.CONNECTING, "جارٍ الاتصال بالساعة…")
        // Always a direct connection with our own time limit. (A background "autoConnect" request could stay
        // pending forever after the watch went out of range or Bluetooth was restarted, so it never reconnected.)
        gatt = dev.connectGatt(app, false, callback, BluetoothDevice.TRANSPORT_LE)
        handler.removeCallbacks(connectTimeout)
        handler.postDelayed(connectTimeout, CONNECT_TIMEOUT_MS)
    }
    private const val CONNECT_TIMEOUT_MS = 12_000L
    /** Not ready in time: drop this attempt and start another. */
    private val connectTimeout = Runnable {
        if (address != null && !ready) { Log.i(TAG, "connect attempt timed out"); closeGatt(); retryLater() }
    }

    private fun closeGatt() {
        try { gatt?.disconnect(); gatt?.close() } catch (_: Exception) {}
        gatt = null; rx = null; ready = false; writing = false
        queue.clear(); parser.reset(); mtu = 23
    }

    private fun retryLater() {
        handler.removeCallbacks(reopen)
        // quickly at first, then every 5 s (the watch is found within a second or two when it is back in range)
        handler.postDelayed(reopen, if (attempts < 5) 1500 else 5000)
    }
    /** Reconnect attempts since the link was last ready. */
    private var attempts = 0
    private val reopen = Runnable {
        if (address != null && gatt == null) { attempts++; open() }
    }

    /** Queues a frame for the watch. Ignored when not connected. */
    fun send(type: Int, payload: ByteArray) = handler.post {
        if (!ready) return@post
        val f = Proto.frame(type, payload)
        val chunk = (mtu - 3).coerceIn(20, 512)
        var off = 0
        while (off < f.size) {
            val n = minOf(chunk, f.size - off)
            queue.add(f.copyOfRange(off, off + n))
            off += n
        }
        pump()
    }

    private fun pump() {
        if (writing || !ready) return
        val g = gatt ?: return
        val c = rx ?: return
        val data = queue.peekFirst() ?: return
        writing = true
        val ok = if (Build.VERSION.SDK_INT >= 33) {
            g.writeCharacteristic(c, data, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT) == BluetoothGatt.GATT_SUCCESS
        } else {
            @Suppress("DEPRECATION")
            c.writeType = BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
            @Suppress("DEPRECATION")
            c.value = data
            @Suppress("DEPRECATION")
            g.writeCharacteristic(c)
        }
        if (!ok) { writing = false; handler.postDelayed({ pump() }, 50) }
    }

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            handler.post {
                if (g != gatt) return@post
                if (newState == BluetoothProfile.STATE_CONNECTED) {
                    report(State.CONNECTING, "متصل، جارٍ التجهيز…")
                    g.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH)
                    if (!g.requestMtu(517)) g.discoverServices()
                } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                    val wasReady = ready
                    closeGatt()
                    if (wasReady) { handler.removeCallbacks(lostCheck); handler.postDelayed(lostCheck, LOST_AFTER_MS) }
                    report(State.OFF, "انقطع الاتصال، إعادة المحاولة…")
                    retryLater()
                }
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, newMtu: Int, status: Int) {
            handler.post { mtu = newMtu; g.discoverServices() }
        }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) {
            handler.post {
                val svc = g.getService(Proto.SERVICE)
                val r = svc?.getCharacteristic(Proto.RX)
                val t = svc?.getCharacteristic(Proto.TX)
                if (r == null || t == null) { report(State.OFF, "هذا الجهاز ليس ساعة Pocket Watch"); g.disconnect(); return@post }
                rx = r
                g.setCharacteristicNotification(t, true)
                val d = t.getDescriptor(Proto.CCCD)
                if (Build.VERSION.SDK_INT >= 33) {
                    g.writeDescriptor(d, android.bluetooth.BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)
                } else {
                    @Suppress("DEPRECATION")
                    d.value = android.bluetooth.BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
                    @Suppress("DEPRECATION")
                    g.writeDescriptor(d)
                }
            }
        }

        override fun onDescriptorWrite(g: BluetoothGatt, d: android.bluetooth.BluetoothGattDescriptor, status: Int) {
            handler.post {
                ready = true; retries = 0; attempts = 0
                handler.removeCallbacks(connectTimeout); handler.removeCallbacks(lostCheck)
                if (lostReported) { lostReported = false; onLost?.invoke(false) }
                report(State.CONNECTED, "متصل بالساعة")
                // The watch now says HELLO; we answer from NotifService.
                if (g.device.bondState == BluetoothDevice.BOND_NONE) g.device.createBond()
            }
        }

        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) {
            handler.post {
                writing = false
                if (status == BluetoothGatt.GATT_SUCCESS) {
                    queue.pollFirst(); retries = 0
                    pump()
                } else {
                    // usually "insufficient authentication": pairing is in progress. Keep the packet and try again.
                    Log.w(TAG, "write failed $status")
                    if (g.device.bondState == BluetoothDevice.BOND_NONE) g.device.createBond()
                    if (++retries > 30) { queue.clear(); retries = 0 }
                    handler.postDelayed({ pump() }, 1000)
                }
            }
        }

        @Deprecated("Android 12 and older")
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
            @Suppress("DEPRECATION")
            val v = c.value ?: return
            val copy = v.copyOf()
            handler.post { parser.feed(copy) }
        }

        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) {
            handler.post { parser.feed(value) }
        }
    }
}
