package de.kathrein.gateway

import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import java.util.Locale

private fun f(v: Double?, dec: Int, unit: String = ""): String =
    if (v == null) "–" else String.format(Locale.GERMANY, "%.${dec}f", v) + (if (unit.isEmpty()) "" else " $unit")

private fun dur(s: Int?): String {
    if (s == null) return "–"
    return String.format(Locale.GERMANY, "%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60)
}

internal fun stateName(s: Int?) = when (s) {
    0 -> "Bereit"; 1 -> "Fahrzeug verbunden"; 2 -> "Wartet auf Freigabe"; 3 -> "Freigegeben"; 4 -> "Lädt"
    5 -> "Pausiert"; 6 -> "Abgeschlossen"; 7 -> "RFID-Pairing"; 65535 -> "Fehler"; null -> "Keine Daten"; else -> "Status $s"
}

@Composable
private fun Card2(title: String, content: @Composable ColumnScope.() -> Unit) {
    ElevatedCard(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Text(title, style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.primary)
            content()
        }
    }
}

@Composable
private fun KV(k: String, v: String) {
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
        Text(k, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Text(v, fontWeight = FontWeight.Medium)
    }
}

@Composable
private fun Chip(text: String, ok: Boolean?) {
    val cs = MaterialTheme.colorScheme
    val (bg, fg) = when (ok) {
        true -> cs.primaryContainer to cs.onPrimaryContainer
        false -> cs.errorContainer to cs.onErrorContainer
        null -> cs.surfaceVariant to cs.onSurfaceVariant
    }
    Surface(shape = RoundedCornerShape(50), color = bg, contentColor = fg) {
        Text(text, Modifier.padding(horizontal = 12.dp, vertical = 6.dp), style = MaterialTheme.typography.labelLarge,
            maxLines = 1, softWrap = false)
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun StatusScreen(prefs: Prefs, m: GatewayModel, padding: PaddingValues) {
    Column(Modifier.fillMaxSize().padding(padding).verticalScroll(rememberScrollState()).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)) {

        if (!prefs.mqttConfigured()) {
            Card(colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.tertiaryContainer)) {
                Text("Noch kein MQTT-Server eingetragen. Bitte unter Einstellungen den Broker angeben.", Modifier.padding(16.dp))
            }
            return@Column
        }

        // Tickt jede Sekunde, damit das Alter der letzten Nachricht auch ohne neue Werte sichtbar altert
        // (die zuletzt empfangenen Werte bleiben nach einem Verbindungsabbruch sonst unveraendert stehen).
        var now by remember { mutableStateOf(System.currentTimeMillis()) }
        LaunchedEffect(Unit) { while (true) { delay(1000); now = System.currentTimeMillis() } }
        val dataAgeS = if (m.lastMessageAt == 0L) -1L else (now - m.lastMessageAt) / 1000
        val dataFresh = dataAgeS in 0..9
        val dataStale = dataAgeS >= 0 && !dataFresh

        val gwOnline = m.get("status") == "online"
        val modbus = m.get("modbus_connected") == "1"
        val reader = m.get("rfid/reader_ok")?.let { it == "1" }
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
            when (val c = m.conn) {
                is Conn.Online -> Chip("MQTT", true)
                is Conn.Connecting -> Chip("MQTT …", null)
                is Conn.Failed -> Chip("MQTT getrennt", false)
                Conn.Off -> Chip("MQTT aus", null)
            }
            // Zeigt deutlich, wenn die unten angezeigten Werte nicht mehr live sind, auch wenn der
            // MQTT-Chip (Verbindung an sich) kurz Online zeigt, aber schon lange keine Nachricht mehr kam.
            if (dataAgeS >= 0) Chip(if (dataFresh) "Daten aktuell" else "Daten veraltet (vor ${if (dataAgeS < 120) "${dataAgeS}s" else "${dataAgeS / 60}min"})", dataFresh)
            Chip("Gateway", if (m.values.isEmpty() || dataStale) null else gwOnline)
            Chip("Wallbox", if (m.values.isEmpty() || dataStale) null else modbus)
            Chip("Leser", if (dataStale) null else reader)
        }
        (m.conn as? Conn.Failed)?.let { Text(it.reason, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall) }

        val state = m.int("state/charging_state")
        val cs = MaterialTheme.colorScheme
        val container = when (state) { 4 -> cs.primaryContainer; 3 -> cs.tertiaryContainer; 65535 -> cs.errorContainer; else -> cs.secondaryContainer }
        val onC = when (state) { 4 -> cs.onPrimaryContainer; 3 -> cs.onTertiaryContainer; 65535 -> cs.onErrorContainer; else -> cs.onSecondaryContainer }
        Card(colors = CardDefaults.cardColors(containerColor = container, contentColor = onC), shape = RoundedCornerShape(28.dp)) {
            Column(Modifier.fillMaxWidth().padding(24.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                Text(stateName(state), style = MaterialTheme.typography.titleMedium)
                val p = m.num("meter/power_w")
                val big = if (p == null) "–" else if (p >= 1000) f(p / 1000, 2, "kW") else f(p, 0, "W")
                Text(big, fontSize = 52.sp, fontWeight = FontWeight.Bold)
                val grant = m.num("state/granted_current_ma")
                Text("Freigegeben: ${f(grant?.div(1000), 0, "A")}   ·   Fehler: ${m.get("state/error") ?: "–"}", style = MaterialTheme.typography.bodyMedium)
            }
        }

        Card2("Ladevorgang") {
            KV("Energie", f(m.num("session/energy_wh")?.div(1000), 2, "kWh"))
            KV("Dauer", dur(m.int("session/duration_s")))
            KV("Zählerstand gesamt", f(m.num("meter/energy_kwh"), 1, "kWh"))
            KV("Netzfrequenz", f(m.num("meter/frequency_hz"), 2, "Hz"))
        }

        Card2("Phasen") {
            Row(Modifier.fillMaxWidth()) {
                Text("", Modifier.weight(0.5f)); for (t in listOf("Spannung", "Strom", "Leistung")) Text(t, Modifier.weight(1f), style = MaterialTheme.typography.labelMedium, color = cs.onSurfaceVariant)
            }
            for (l in 1..3) Row(Modifier.fillMaxWidth()) {
                Text("L$l", Modifier.weight(0.5f), fontWeight = FontWeight.Bold)
                Text(f(m.num("meter/voltage_l$l"), 1, "V"), Modifier.weight(1f))
                Text(f(m.num("meter/current_l$l"), 2, "A"), Modifier.weight(1f))
                Text(f(m.num("meter/power_l$l"), 0, "W"), Modifier.weight(1f))
            }
        }

        Card2("RFID") {
            val tag = m.get("tag/current").orEmpty()
            KV("Aktueller Tag", tag.ifEmpty { "–" })
            val src = m.get("tag/source").orEmpty()
            if (src.isNotEmpty()) KV("Quelle", when (src) { "box" -> "Wallbox"; "gateway" -> "Gateway (bestätigt)"; "gateway_unverified" -> "Gateway (unbestätigt)"; else -> src })
            KV("Letzte gelesene UID", m.get("rfid/uid").orEmpty().ifEmpty { "–" })
            KV("Ergebnis", when (val r = m.get("rfid/result")) { "accepted" -> "akzeptiert"; "denied" -> "abgelehnt"; "already_active" -> "schon freigegeben"; "blocked_active" -> "nicht gesendet (schon frei)"; null -> "–"; else -> r })
        }

        Card2("Gateway") {
            KV("Adresse", m.get("gateway/ip") ?: "–")
            KV("WLAN-Signal", f(m.num("gateway/rssi"), 0, "dBm"))
            KV("Laufzeit", m.num("gateway/uptime_s")?.let { val s = it.toLong(); "${s / 86400} d ${(s / 3600) % 24} h ${(s / 60) % 60} min" } ?: "–")
            KV("RFID-Leser", when (reader) { true -> "ok (Resets: ${m.get("rfid/reader_resets") ?: "0"})"; false -> "Fehler: ${m.get("rfid/reader_last_error") ?: "?"}"; null -> "–" })
            KV("Watchdog-Eingriffe", m.get("watchdog/actions") ?: "–")
            val ser = m.get("device/serial"); if (!ser.isNullOrEmpty()) KV("Seriennummer", ser)
        }
    }
}
