package de.kathrein.gateway

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.collect

/** Hält die MQTT-Verbindung und stellt die Werte der Wallbox als Compose-State bereit. */
class GatewayModel(private val prefs: Prefs) {
    var values by mutableStateOf<Map<String, String>>(emptyMap())
        private set
    var conn by mutableStateOf<Conn>(Conn.Off)
        private set
    /** Zeitpunkt der letzten empfangenen Nachricht (ms), 0 = noch keine. */
    var lastMessageAt by mutableStateOf(0L)
        private set

    private var client: MqttClient? = null
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    private var jobs = emptyList<Job>()

    fun get(sub: String): String? = values[prefs.base() + "/" + sub]
    fun int(sub: String): Int? = get(sub)?.trim()?.toDoubleOrNull()?.toInt()
    fun num(sub: String): Double? = get(sub)?.trim()?.toDoubleOrNull()

    /** (Neu) verbinden mit den aktuellen Einstellungen. */
    fun restart() {
        stop()
        if (!prefs.mqttConfigured()) return
        val c = MqttClient(prefs.mqttHost.trim(), prefs.mqttPort.toIntOrNull() ?: 1883, prefs.mqttTls,
            prefs.mqttUser.trim(), prefs.mqttPass, prefs.filter())
        client = c
        jobs = listOf(
            scope.launch { c.values.collect { values = it; lastMessageAt = System.currentTimeMillis() } },
            scope.launch { c.conn.collect { conn = it } },
        )
        c.start()
    }

    fun stop() {
        jobs.forEach { it.cancel() }; jobs = emptyList()
        client?.stop(); client = null
        values = emptyMap(); conn = Conn.Off
    }

    /** Sendet einen Befehl unter `<basis>/cmd/<name>`. */
    fun command(name: String, payload: String): Boolean =
        client?.publish(prefs.base() + "/cmd/" + name, payload, false) == true

    /** Sofortiger Verbindungsversuch auf Knopfdruck, ohne auf den Backoff (bis zu 30 s) zu warten. */
    fun testConnection() {
        val c = client
        if (c != null) c.retryNow() else restart()
    }
}
