package de.kathrein.gateway

import android.nfc.NfcAdapter
import android.widget.Toast
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp

// Dieselben drei Signalfarben, die auch der LED-Ring der Wallbox selbst zeigt: Rot = Fehler/abgelehnt,
// Gruen = laedt/akzeptiert, Weiss = freigegeben und wartet (60-s-Fenster). Bewusst feste, kraeftige
// Farben statt Theme-Akzentfarben, damit die Anzeige wie ein echtes Signallicht wirkt, unabhaengig vom Theme.
private val LedRed = Color(0xFFD32F2F)
private val LedGreen = Color(0xFF2E7D32)
private val LedWhiteBg = Color(0xFFFAFAFA)
private val LedWhiteFg = Color(0xFF212121)
private val LedWhiteBorder = Color(0xFFBDBDBD)

private data class LedStatus(val dot: String, val title: String, val detail: String, val bg: Color, val fg: Color, val border: Color? = null)

private fun ledStatus(state: Int?, rfidResult: String?): LedStatus = when {
    state == 65535 -> LedStatus("🔴", "Fehler", "Die Wallbox meldet einen Fehler.", LedRed, Color.White)
    rfidResult == "denied" -> LedStatus("🔴", "Abgelehnt", "Die Box hat den zuletzt gesendeten Tag nicht akzeptiert.", LedRed, Color.White)
    state == 4 -> LedStatus("🟢", "Lädt", "Fahrzeug lädt gerade.", LedGreen, Color.White)
    rfidResult == "accepted" -> LedStatus("🟢", "Akzeptiert", "Tag wurde von der Box akzeptiert.", LedGreen, Color.White)
    state == 3 -> LedStatus("⚪", "Freigegeben", "Box wartet (60-s-Fenster) auf das Fahrzeug.", LedWhiteBg, LedWhiteFg, LedWhiteBorder)
    state == 5 -> LedStatus("⚪", "Pausiert", "Ladevorgang ist pausiert.", LedWhiteBg, LedWhiteFg, LedWhiteBorder)
    state == 6 -> LedStatus("⚪", "Abgeschlossen", "Ladevorgang ist beendet.", LedWhiteBg, LedWhiteFg, LedWhiteBorder)
    else -> LedStatus("⚫", stateName(state), "Kein Tag aktiv.", Color.Unspecified, Color.Unspecified)
}

@Composable
private fun LedBanner(status: LedStatus, neutral: Boolean) {
    val cs = MaterialTheme.colorScheme
    val bg = if (neutral) cs.surfaceVariant else status.bg
    val fg = if (neutral) cs.onSurfaceVariant else status.fg
    Card(
        Modifier.fillMaxWidth(),
        shape = RoundedCornerShape(24.dp),
        colors = CardDefaults.cardColors(containerColor = bg, contentColor = fg),
        border = status.border?.let { BorderStroke(1.5.dp, it) },
    ) {
        Row(Modifier.padding(horizontal = 20.dp, vertical = 18.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(status.dot, style = MaterialTheme.typography.headlineMedium)
            Spacer(Modifier.width(12.dp))
            Column {
                Text(status.title, style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.Bold)
                Text(status.detail, style = MaterialTheme.typography.bodyMedium)
            }
        }
    }
}

@Composable
fun RfidScreen(prefs: Prefs, m: GatewayModel, nfc: NfcAdapter?, uid: ByteArray?, padding: PaddingValues) {
    val ctx = LocalContext.current
    val clipboard = LocalClipboardManager.current
    var manual by remember { mutableStateOf("") }
    var sentInfo by remember { mutableStateOf<String?>(null) }

    fun fromUid(): String? = uid?.let { b -> (if (prefs.reverse) b.reversedArray() else b).joinToString("") { "%02X".format(it) } }
    // Eingabe hat Vorrang, sonst der zuletzt vom Handy gelesene Tag
    val plain = manual.trim().ifEmpty { fromUid().orEmpty() }
    val tag = if (plain.isEmpty()) "" else prefs.prefix + plain

    fun send(action: String) {
        if (tag.isEmpty()) return
        val ok = m.command(action, tag)
        sentInfo = if (ok) "${if (action == "authorize") "Start" else "Stop"} gesendet für $tag" else "Nicht gesendet: keine MQTT-Verbindung"
        if (!ok) Toast.makeText(ctx, "Keine MQTT-Verbindung", Toast.LENGTH_SHORT).show()
    }

    LaunchedEffect(uid) { if (prefs.autoSend && uid != null && manual.isBlank()) send("authorize") }

    val state = m.int("state/charging_state")
    val rfidResult = m.get("rfid/result")
    val status = ledStatus(state, rfidResult)
    val neutral = status.bg == Color.Unspecified

    Column(
        Modifier.fillMaxSize().padding(padding).verticalScroll(rememberScrollState()).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        // Großes Signal oben: dieselben drei Farben (Rot/Grün/Weiß) wie der LED-Ring der Wallbox.
        LedBanner(status, neutral)

        if (sentInfo != null || rfidResult == "blocked_active" || rfidResult == "already_active") {
            Text(
                sentInfo ?: when (rfidResult) {
                    "already_active" -> "Box war schon freigegeben (nicht eindeutig, ob dieser Tag akzeptiert wurde)"
                    "blocked_active" -> "Nicht gesendet: Box ist schon freigegeben"
                    else -> ""
                },
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }

        if (nfc == null) Text("Dieses Gerät hat kein NFC. Der Tag kann trotzdem von Hand eingegeben werden.", color = MaterialTheme.colorScheme.error)
        else if (!nfc.isEnabled) Text("NFC ist deaktiviert – bitte in den Systemeinstellungen einschalten.", color = MaterialTheme.colorScheme.error)

        ElevatedCard(Modifier.fillMaxWidth()) {
            Column(Modifier.padding(20.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text("Vom Handy gelesen", style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                Text(uid?.joinToString(":") { "%02X".format(it) } ?: "Tag an die Rückseite halten …", style = MaterialTheme.typography.headlineSmall)
                OutlinedTextField(manual, { manual = it.uppercase().filter { c -> c.isLetterOrDigit() || c == ':' }.replace(":", "") },
                    label = { Text("Oder Tag von Hand eingeben") }, singleLine = true, modifier = Modifier.fillMaxWidth())
                Text("Wird gesendet als: ${tag.ifEmpty { "–" }}", style = MaterialTheme.typography.bodySmall)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(onClick = { send("authorize") }, enabled = tag.isNotEmpty(), colors = ButtonDefaults.buttonColors(containerColor = LedGreen)) { Text("Start") }
                    FilledTonalButton(onClick = { send("stop") }, enabled = tag.isNotEmpty()) { Text("Stop") }
                    OutlinedButton(onClick = {
                        clipboard.setText(AnnotatedString(tag)); Toast.makeText(ctx, "Kopiert: $tag", Toast.LENGTH_SHORT).show()
                    }, enabled = tag.isNotEmpty()) { Text("Kopieren") }
                }
            }
        }

        val lastUid = m.get("rfid/uid").orEmpty()
        if (lastUid.isNotEmpty()) ElevatedCard(Modifier.fillMaxWidth()) {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text("Zuletzt am Gateway-Leser", style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                Text(lastUid, style = MaterialTheme.typography.titleMedium)
                OutlinedButton(onClick = { manual = lastUid }) { Text("Übernehmen") }
            }
        }
    }
}
