package de.kathrein.gateway

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Check
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.unit.dp
import android.os.Build

@Composable
private fun Section(title: String, content: @Composable ColumnScope.() -> Unit) {
    ElevatedCard(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(title, style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.primary)
            content()
        }
    }
}

@Composable
private fun SwitchRow(label: String, hint: String? = null, checked: Boolean, enabled: Boolean = true, onChange: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(label)
            if (hint != null) Text(hint, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        Switch(checked, onChange, enabled = enabled)
    }
}

@Composable
private fun AccentPicker(selected: Int, enabled: Boolean, onPick: (Int) -> Unit) {
    FlowRowCompat {
        AccentColors.forEachIndexed { i, (name, color) ->
            val sel = i == selected
            Box(
                Modifier.size(44.dp).clip(CircleShape).background(color.copy(alpha = if (enabled) 1f else 0.35f))
                    .border(if (sel) 3.dp else 0.dp, MaterialTheme.colorScheme.onSurface, CircleShape)
                    .clickable(enabled = enabled) { onPick(i) }.semantics { contentDescription = name },
                contentAlignment = Alignment.Center,
            ) {
                if (sel) Icon(Icons.Filled.Check, null, tint = if (color.luminance() > 0.5f) Color.Black else Color.White)
            }
        }
    }
}

private fun Color.luminance() = 0.299f * red + 0.587f * green + 0.114f * blue

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun FlowRowCompat(content: @Composable () -> Unit) {
    FlowRow(horizontalArrangement = Arrangement.spacedBy(10.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) { content() }
}

@Composable
fun SettingsScreen(prefs: Prefs, padding: PaddingValues, onMqttChanged: () -> Unit, onWebReload: () -> Unit) {
    var showPw by remember { mutableStateOf(false) }
    var showMqttPw by remember { mutableStateOf(false) }
    val num = KeyboardOptions(keyboardType = KeyboardType.Number)
    val dynSupported = Build.VERSION.SDK_INT >= Build.VERSION_CODES.S
    Column(Modifier.fillMaxSize().padding(padding).verticalScroll(rememberScrollState()).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)) {

        Section("MQTT-Verbindung") {
            OutlinedTextField(prefs.mqttHost, { prefs.mqttHost = it; onMqttChanged() }, label = { Text("Server (IP oder Name)") }, singleLine = true, modifier = Modifier.fillMaxWidth())
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(prefs.mqttPort, { prefs.mqttPort = it; onMqttChanged() }, label = { Text("Port") }, singleLine = true, keyboardOptions = num, modifier = Modifier.weight(1f))
                OutlinedTextField(prefs.baseTopic, { prefs.baseTopic = it; onMqttChanged() }, label = { Text("Basis-Topic") }, singleLine = true, modifier = Modifier.weight(2f))
            }
            OutlinedTextField(prefs.mqttUser, { prefs.mqttUser = it; onMqttChanged() }, label = { Text("Benutzer (optional)") }, singleLine = true, modifier = Modifier.fillMaxWidth())
            OutlinedTextField(
                prefs.mqttPass, { prefs.mqttPass = it; onMqttChanged() }, label = { Text("Passwort") }, singleLine = true,
                visualTransformation = if (showMqttPw) VisualTransformation.None else PasswordVisualTransformation(),
                trailingIcon = { TextButton(onClick = { showMqttPw = !showMqttPw }) { Text(if (showMqttPw) "Verbergen" else "Zeigen") } },
                supportingText = { Text("Wird verschlüsselt im Android Keystore gespeichert") },
                modifier = Modifier.fillMaxWidth(),
            )
            SwitchRow("TLS verwenden", "Verschlüsselte Verbindung (meist Port 8883)", prefs.mqttTls) { prefs.mqttTls = it; onMqttChanged() }
        }

        Section("RFID-Freigabe") {
            OutlinedTextField(prefs.prefix, { prefs.prefix = it }, label = { Text("Prefix (z. B. RFID:)") }, singleLine = true,
                supportingText = { Text("Muss zum Format passen, mit dem die Box den Tag kennt. Meist leer.") }, modifier = Modifier.fillMaxWidth())
            SwitchRow("UID-Byteorder umdrehen", checked = prefs.reverse) { prefs.reverse = it }
            SwitchRow("Beim Scannen automatisch Start senden", "Gilt nur für vom Handy gelesene Tags", prefs.autoSend) { prefs.autoSend = it }
        }

        Section("Web-Oberfläche") {
            SwitchRow("Web-Tab anzeigen", "Zeigt die Webseite im dritten Tab", prefs.webEnabled) { prefs.webEnabled = it }
            if (prefs.webEnabled) {
                OutlinedTextField(prefs.webUrl, { prefs.webUrl = it }, label = { Text("Adresse") }, singleLine = true,
                    supportingText = { Text("z. B. https://192.168.188.178 (Wallbox) oder http://<Gateway-IP>") }, modifier = Modifier.fillMaxWidth())
                SwitchRow("Ungültiges Zertifikat akzeptieren", "Für das selbstsignierte Zertifikat der Wallbox (nur dieser Host)", prefs.acceptCert) { prefs.acceptCert = it; onWebReload() }
                OutlinedTextField(prefs.webUser, { prefs.webUser = it }, label = { Text("Benutzername (optional)") }, singleLine = true, modifier = Modifier.fillMaxWidth())
                OutlinedTextField(
                    prefs.webPassword, { prefs.webPassword = it }, label = { Text("Passwort") }, singleLine = true,
                    visualTransformation = if (showPw) VisualTransformation.None else PasswordVisualTransformation(),
                    trailingIcon = { TextButton(onClick = { showPw = !showPw }) { Text(if (showPw) "Verbergen" else "Zeigen") } },
                    modifier = Modifier.fillMaxWidth(),
                )
                SwitchRow("Passwort speichern und automatisch eintragen", "Verschlüsselt im Android Keystore", prefs.savePassword) { prefs.onSavePasswordChanged(it) }
                SwitchRow("Moderne Darstellung", "Überschreibt das CSS der Wallbox-Seite mit den Farben der App", prefs.webStyle) { prefs.webStyle = it }
                if (prefs.webStyle) OutlinedTextField(prefs.webCss, { prefs.webCss = it }, label = { Text("Eigenes CSS (optional)") },
                    minLines = 3, supportingText = { Text("Wird zuletzt angehängt, z. B. html { font-size: 17px }") }, modifier = Modifier.fillMaxWidth())
            }
        }

        Section("Darstellung") {
            Text("Modus", style = MaterialTheme.typography.labelLarge)
            SingleChoiceSegmentedButtonRow(Modifier.fillMaxWidth()) {
                listOf("System", "Hell", "Dunkel").forEachIndexed { i, label ->
                    SegmentedButton(prefs.themeMode == i, { prefs.themeMode = i }, SegmentedButtonDefaults.itemShape(i, 3)) { Text(label) }
                }
            }
            SwitchRow("Dynamische Farben (Material You)", if (dynSupported) "Farben aus dem Hintergrundbild" else "Erst ab Android 12 verfügbar",
                prefs.dynamicColor && dynSupported, dynSupported) { prefs.dynamicColor = it }
            Text("Akzentfarbe", style = MaterialTheme.typography.labelLarge)
            val accentActive = !(prefs.dynamicColor && dynSupported)
            AccentPicker(prefs.accent, accentActive) { prefs.accent = it }
            if (!accentActive) Text("Zum Auswählen die dynamischen Farben ausschalten.", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            else Text("Gewählt: ${AccentColors[prefs.accent.coerceIn(0, AccentColors.lastIndex)].first}", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            SwitchRow("Reines Schwarz (AMOLED)", "Im dunklen Modus schwarzer Hintergrund", prefs.amoled) { prefs.amoled = it }
        }
    }
}
