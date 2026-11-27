package de.kathrein.gateway

import kotlinx.coroutines.*
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import java.io.DataInputStream
import java.io.EOFException
import java.io.OutputStream
import java.net.InetSocketAddress
import java.net.Socket
import java.net.SocketTimeoutException
import javax.net.ssl.SSLSocketFactory

sealed interface Conn {
    data object Off : Conn
    data object Connecting : Conn
    data object Online : Conn
    data class Failed(val reason: String) : Conn
}

/**
 * Minimaler MQTT-3.1.1-Client (QoS 0, ein Abonnement) ohne Fremdbibliothek.
 * Verbindet sich selbst neu (Backoff 2 bis 30 s) und meldet empfangene Werte als Map "Topic -> Payload".
 */
class MqttClient(
    private val host: String, private val port: Int, private val tls: Boolean,
    private val user: String, private val pass: String, private val filter: String,
) {
    private val _values = MutableStateFlow<Map<String, String>>(emptyMap())
    private val _conn = MutableStateFlow<Conn>(Conn.Off)
    val values: StateFlow<Map<String, String>> = _values
    val conn: StateFlow<Conn> = _conn

    private var job: Job? = null
    @Volatile private var out: OutputStream? = null
    private val writeLock = Any()
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)

    fun start() {
        if (job?.isActive == true) return
        job = scope.launch { run() }
    }

    fun stop() {
        job?.cancel(); job = null
        runCatching { socket?.close() }
        _conn.value = Conn.Off
    }

    /** Sofortiger neuer Verbindungsversuch, ohne auf den laufenden Backoff (bis zu 30 s) zu warten. */
    fun retryNow() {
        job?.cancel()
        runCatching { socket?.close() }
        job = scope.launch { run() }
    }

    @Volatile private var socket: Socket? = null

    /**
     * Veröffentlicht (QoS 0). Liefert false, wenn gerade keine Verbindung besteht.
     * Der eigentliche Socket-Schreibzugriff läuft bewusst asynchron auf [scope] (Dispatchers.IO):
     * `publish()` wird aus der UI (Button-Klick) auf dem Main-Thread aufgerufen, ein direkter,
     * blockierender Socket-Write wuerde dort eine NetworkOnMainThreadException auslösen, die
     * zuvor hier in der catch-Klausel lautlos als "false" (=> "keine MQTT-Verbindung") ankam,
     * obwohl die Verbindung in Wirklichkeit stand.
     */
    fun publish(topic: String, payload: String, retain: Boolean = false): Boolean {
        val o = out ?: return false
        scope.launch {
            try {
                val t = topic.toByteArray(); val p = payload.toByteArray()
                val body = ByteArray(2 + t.size + p.size)
                body[0] = (t.size shr 8).toByte(); body[1] = t.size.toByte()
                System.arraycopy(t, 0, body, 2, t.size); System.arraycopy(p, 0, body, 2 + t.size, p.size)
                send(o, (0x30 or if (retain) 1 else 0), body)
            } catch (e: Exception) {
                // Schreibfehler auf einer vermeintlich bestehenden Verbindung: die Lese-Schleife (run())
                // erkennt den toten Socket ueber ihren eigenen Timeout/EOF und baut die Verbindung neu auf.
            }
        }
        return true
    }

    private fun send(o: OutputStream, header: Int, body: ByteArray) {
        val head = ArrayList<Byte>(5); head.add(header.toByte())
        var n = body.size
        do { var d = n % 128; n /= 128; if (n > 0) d = d or 0x80; head.add(d.toByte()) } while (n > 0)
        synchronized(writeLock) { o.write(head.toByteArray() + body); o.flush() }
    }

    private fun str(s: String): ByteArray { val b = s.toByteArray(); return byteArrayOf((b.size shr 8).toByte(), b.size.toByte()) + b }

    private suspend fun run() {
        var backoff = 2000L
        while (currentCoroutineContext().isActive) {
            _conn.value = Conn.Connecting
            try {
                session()
                backoff = 2000L
            } catch (e: CancellationException) { throw e
            } catch (e: Exception) {
                _conn.value = Conn.Failed(e.message ?: e.javaClass.simpleName)
            } finally {
                out = null; runCatching { socket?.close() }; socket = null
            }
            delay(backoff); backoff = minOf(backoff * 2, 30000L)
        }
    }

    private fun session() {
        val s: Socket = if (tls) SSLSocketFactory.getDefault().createSocket() else Socket()
        socket = s
        s.tcpNoDelay = true
        s.connect(InetSocketAddress(host, port), 8000)
        s.soTimeout = 10000
        val o = s.getOutputStream(); val i = DataInputStream(s.getInputStream().buffered())

        val cid = "kgw-app-" + (100000..999999).random()
        var flags = 0x02
        if (user.isNotEmpty()) flags = flags or 0x80
        if (user.isNotEmpty() && pass.isNotEmpty()) flags = flags or 0x40
        var vh = str("MQTT") + byteArrayOf(4, flags.toByte(), 0, KEEPALIVE.toByte())
        var payload = str(cid)
        if (user.isNotEmpty()) payload += str(user)
        if (user.isNotEmpty() && pass.isNotEmpty()) payload += str(pass)
        send(o, 0x10, vh + payload)

        var lastIn = System.currentTimeMillis(); var lastOut = lastIn
        var connected = false
        while (true) {
            val first = try { i.read() } catch (e: SocketTimeoutException) { -1 }
            val now = System.currentTimeMillis()
            if (first == -1 && !connected && now - lastIn > 10000) throw EOFException("keine Antwort des Brokers")
            if (first == -1) {
                if (now - lastIn > KEEPALIVE * 1500L) throw EOFException("Verbindung verloren")
                if (now - lastOut > KEEPALIVE * 500L) { send(o, 0xC0, ByteArray(0)); lastOut = now }
                continue
            }
            if (first < 0) throw EOFException("Verbindung geschlossen")
            var len = 0; var mul = 1
            while (true) { val b = i.read(); if (b < 0) throw EOFException(); len += (b and 0x7F) * mul; if (b and 0x80 == 0) break; mul *= 128 }
            val body = ByteArray(len); i.readFully(body)
            lastIn = System.currentTimeMillis()
            when (first shr 4) {
                2 -> { // CONNACK
                    val rc = if (body.size >= 2) body[1].toInt() else -1
                    if (rc != 0) throw IllegalStateException(when (rc) { 4, 5 -> "Anmeldung abgelehnt (Benutzer/Passwort)"; else -> "Broker lehnt ab (Code $rc)" })
                    out = o; connected = true; _conn.value = Conn.Online
                    send(o, 0x82, byteArrayOf(0, 1) + str(filter) + byteArrayOf(0)); lastOut = lastIn
                }
                3 -> { // PUBLISH
                    val tl = ((body[0].toInt() and 0xFF) shl 8) or (body[1].toInt() and 0xFF)
                    val topic = String(body, 2, tl)
                    val qos = (first shr 1) and 3
                    val off = 2 + tl + if (qos > 0) 2 else 0
                    if (qos == 1) send(o, 0x40, byteArrayOf(body[2 + tl], body[3 + tl]))
                    _values.value = _values.value + (topic to String(body, off, body.size - off))
                }
            }
        }
    }

    companion object { const val KEEPALIVE = 30 }
}
