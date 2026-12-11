package com.notifywatch.companion

import android.Manifest
import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.PackageManager
import android.location.Geocoder
import android.location.Location
import android.location.LocationManager
import android.util.Base64
import android.util.Log
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import java.util.Locale
import java.util.concurrent.Executors

/**
 * Weather for the watch, from Open-Meteo (free, no account or key).
 * Place: the city typed in the app, or the phone's last known location (saved while the app is open,
 * because Android hides the location from apps in the background).
 * The last result is kept, so a watch that connects gets it at once.
 */
object Weather {
    private const val TAG = "Weather"
    private val worker = Executors.newSingleThreadExecutor()
    @Volatile private var busy = false
    const val MAX_AGE_MS = 30 * 60 * 1000L

    private fun prefs(ctx: Context) = NotifService.prefs(ctx)

    /** The last weather frame payload, or null. */
    fun cached(ctx: Context): ByteArray? =
        prefs(ctx).getString("wx_payload", null)?.let { try { Base64.decode(it, Base64.NO_WRAP) } catch (_: Exception) { null } }

    fun age(ctx: Context): Long = System.currentTimeMillis() - prefs(ctx).getLong("wx_at", 0)

    fun hasLocationPermission(ctx: Context) =
        ctx.checkSelfPermission(Manifest.permission.ACCESS_COARSE_LOCATION) == PackageManager.PERMISSION_GRANTED ||
            ctx.checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED

    /** Reads the phone's location now (call it while the app is on screen) and keeps it. */
    @SuppressLint("MissingPermission")
    fun saveLocation(ctx: Context): Boolean {
        if (!hasLocationPermission(ctx)) return false
        val lm = ctx.getSystemService(Context.LOCATION_SERVICE) as LocationManager
        var best: Location? = null
        for (p in listOf(LocationManager.NETWORK_PROVIDER, LocationManager.GPS_PROVIDER, LocationManager.PASSIVE_PROVIDER, "fused")) {
            val l = try { lm.getLastKnownLocation(p) } catch (_: Exception) { null } ?: continue
            if (best == null || l.time > best.time) best = l
        }
        val b = best ?: return false
        prefs(ctx).edit().putFloat("wx_lat", b.latitude.toFloat()).putFloat("wx_lon", b.longitude.toFloat()).remove("wx_place").apply()
        return true
    }

    /**
     * Fetches the weather (in the background) unless the saved one is recent; then calls [done] with the
     * payload of P_WEATHER, or null when it failed.
     */
    fun refresh(ctx: Context, force: Boolean, done: (ByteArray?) -> Unit) {
        if (!force && age(ctx) < MAX_AGE_MS) { done(cached(ctx)); return }
        if (busy) return
        busy = true
        val app = ctx.applicationContext
        worker.execute {
            val r = try { fetch(app) } catch (e: Exception) { Log.w(TAG, "fetch", e); null }
            busy = false
            if (r != null) prefs(app).edit().putString("wx_payload", Base64.encodeToString(r, Base64.NO_WRAP)).putLong("wx_at", System.currentTimeMillis()).apply()
            done(r ?: cached(app))
        }
    }

    private fun get(url: String): JSONObject {
        val c = URL(url).openConnection() as HttpURLConnection
        c.connectTimeout = 10_000; c.readTimeout = 10_000
        c.setRequestProperty("User-Agent", "PocketWatch-companion")
        try {
            if (c.responseCode != 200) throw IllegalStateException("HTTP ${c.responseCode}")
            return JSONObject(c.inputStream.bufferedReader().readText())
        } finally { c.disconnect() }
    }

    /** latitude, longitude, place name. */
    private fun place(ctx: Context): Triple<Double, Double, String>? {
        val p = prefs(ctx)
        val city = p.getString("wx_city", "")!!.trim()
        if (city.isNotEmpty()) {
            if (p.getString("wx_city_for", "") == city && p.contains("wx_city_lat"))
                return Triple(p.getFloat("wx_city_lat", 0f).toDouble(), p.getFloat("wx_city_lon", 0f).toDouble(), p.getString("wx_city_name", city)!!)
            val j = get("https://geocoding-api.open-meteo.com/v1/search?count=1&language=ar&name=" + URLEncoder.encode(city, "UTF-8"))
            val r = j.optJSONArray("results")?.optJSONObject(0) ?: return null
            val lat = r.getDouble("latitude"); val lon = r.getDouble("longitude"); val name = r.optString("name", city)
            p.edit().putString("wx_city_for", city).putFloat("wx_city_lat", lat.toFloat()).putFloat("wx_city_lon", lon.toFloat()).putString("wx_city_name", name).apply()
            return Triple(lat, lon, name)
        }
        saveLocation(ctx)          // works only while the app is open; otherwise the saved place is used
        if (!p.contains("wx_lat")) return null
        val lat = p.getFloat("wx_lat", 0f).toDouble(); val lon = p.getFloat("wx_lon", 0f).toDouble()
        var name = p.getString("wx_place", null)
        if (name == null) {
            name = try {
                @Suppress("DEPRECATION")
                Geocoder(ctx, Locale("ar")).getFromLocation(lat, lon, 1)?.firstOrNull()?.let { it.locality ?: it.subAdminArea ?: it.adminArea }
            } catch (_: Exception) { null } ?: ""
            p.edit().putString("wx_place", name).apply()
        }
        return Triple(lat, lon, name)
    }

    private fun fetch(ctx: Context): ByteArray? {
        val (lat, lon, name) = place(ctx) ?: return null
        val url = String.format(Locale.US,
            "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f" +
                "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m,is_day" +
                "&hourly=temperature_2m,weather_code&daily=temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=2",
            lat, lon)
        val j = get(url)
        val cur = j.getJSONObject("current")
        val daily = j.getJSONObject("daily")
        val hourly = j.getJSONObject("hourly")
        val t10 = { v: Double -> Math.round(v * 10).toInt() }

        // the next hours after the current one (times are local, "2026-12-11T17:00")
        val curTime = cur.optString("time", "")
        val times = hourly.getJSONArray("time")
        val ht = hourly.getJSONArray("temperature_2m")
        val hc = hourly.getJSONArray("weather_code")
        var start = 0
        while (start < times.length() && times.getString(start) <= curTime) start++
        val n = minOf(6, times.length() - start)

        val w = Proto.Writer()
            .i16(t10(cur.getDouble("temperature_2m")))
            .u8(cur.optInt("weather_code", 3))
            .u8(cur.optInt("relative_humidity_2m", 0))
            .u16(Math.round(cur.optDouble("wind_speed_10m", 0.0) * 10).toInt())
            .i16(t10(daily.getJSONArray("temperature_2m_max").getDouble(0)))
            .i16(t10(daily.getJSONArray("temperature_2m_min").getDouble(0)))
            .u8(cur.optInt("is_day", 1))
            .u32(System.currentTimeMillis() / 1000)
            .str(name, 44)
            .u8(n.coerceAtLeast(0))
        for (i in 0 until n) {
            val tm = times.getString(start + i)
            val hour = tm.substringAfter('T').substringBefore(':').toIntOrNull() ?: 0
            w.u8(hour).u8(hc.optInt(start + i, 3)).i16(t10(ht.getDouble(start + i)))
        }
        return w.build()
    }
}
