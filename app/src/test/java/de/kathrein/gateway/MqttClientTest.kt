package de.kathrein.gateway

import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.delay
import org.junit.Assert.*
import org.junit.Assume.assumeTrue
import org.junit.Test

/** Läuft nur, wenn MQTT_TEST_HOST gesetzt ist (Test gegen den echten Broker, lesend). */
class MqttClientTest {
    @Test fun receivesRetainedAndPublishes() = runBlocking {
        val host = System.getenv("MQTT_TEST_HOST"); assumeTrue(host != null)
        val c = MqttClient(host!!, (System.getenv("MQTT_TEST_PORT") ?: "1883").toInt(), false,
            System.getenv("MQTT_TEST_USER") ?: "", System.getenv("MQTT_TEST_PASS") ?: "", "kathrein/wallbox/#")
        c.start()
        var n = 0
        while (c.conn.value != Conn.Online && n++ < 100) delay(100)
        assertEquals("Verbindung: ${c.conn.value}", Conn.Online, c.conn.value)
        delay(4000)
        val v = c.values.value
        println("TOPICS=${v.size} status=${v["kathrein/wallbox/status"]} state=${v["kathrein/wallbox/state/charging_state_text"]} reader=${v["kathrein/wallbox/rfid/reader_ok"]}")
        assertTrue(v.size > 10)
        assertEquals("online", v["kathrein/wallbox/status"])
        assertTrue(c.publish("kathrein/wallbox/cmd/_apptest", "1"))
        delay(35000)  // ueber ein Keepalive-Intervall hinaus verbunden bleiben
        assertEquals(Conn.Online, c.conn.value)
        c.stop()
    }
}
