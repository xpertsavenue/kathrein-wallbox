package de.kathrein.gateway

import android.content.Context
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.nfc.NfcAdapter
import android.nfc.Tag
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.layout.*
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.automirrored.filled.Send
import androidx.compose.material.icons.filled.Build
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.Warning
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalLifecycleOwner
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import kotlinx.coroutines.delay

/** true, wenn der Host eine Adresse im lokalen Netz ist (private IPv4 oder .local-Name): ohne das
 *  passende Netzwerk (Heim-WLAN oder VPN dorthin) nicht erreichbar, unabhaengig vom Internetzugang. */
private fun isPrivateHost(host: String): Boolean {
    val h = host.trim()
    if (h.isEmpty()) return false
    if (h.endsWith(".local")) return true
    val m = Regex("""^(\d{1,3})\.(\d{1,3})\.\d{1,3}\.\d{1,3}$""").find(h) ?: return false
    val a = m.groupValues[1].toIntOrNull() ?: return false
    val b = m.groupValues[2].toIntOrNull() ?: return false
    return a == 10 || a == 127 || (a == 172 && b in 16..31) || (a == 192 && b == 168)
}

/** true, wenn gerade WLAN oder Ethernet aktiv ist (nicht nur Mobilfunk/kein Netz). */
private fun isOnLan(ctx: Context): Boolean {
    val cm = ctx.getSystemService(Context.CONNECTIVITY_SERVICE) as? ConnectivityManager ?: return false
    val caps = cm.getNetworkCapabilities(cm.activeNetwork) ?: return false
    return caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) || caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET)
}

class MainActivity : ComponentActivity(), NfcAdapter.ReaderCallback {
    private var nfc: NfcAdapter? = null
    private val uidState = mutableStateOf<ByteArray?>(null)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        nfc = NfcAdapter.getDefaultAdapter(this)
        setContent {
            val prefs = remember { Prefs(applicationContext) }
            AppTheme(prefs) { App(prefs) }
        }
    }

    override fun onResume() {
        super.onResume()
        nfc?.enableReaderMode(
            this, this,
            NfcAdapter.FLAG_READER_NFC_A or NfcAdapter.FLAG_READER_NFC_B or NfcAdapter.FLAG_READER_NFC_F or
                NfcAdapter.FLAG_READER_NFC_V or NfcAdapter.FLAG_READER_SKIP_NDEF_CHECK, null
        )
    }

    override fun onPause() {
        super.onPause()
        nfc?.disableReaderMode(this)
    }

    override fun onTagDiscovered(tag: Tag) { uidState.value = tag.id }

    /** Seitenfüllender, nicht wegtippbarer Dialog: blockiert die App, solange keine MQTT-Verbindung
     *  besteht (länger als kurz, um bei normalen Reconnects nicht zu flackern). Mit Knopf für einen
     *  sofortigen erneuten Verbindungsversuch und einem Ausweg zu den Einstellungen (z. B. falsche IP). */
    @Composable
    private fun MqttBlockDialog(prefs: Prefs, model: GatewayModel, reason: String, onOpenSettings: () -> Unit) {
        var testing by remember { mutableStateOf(false) }
        LaunchedEffect(testing) { if (testing) { delay(3000); testing = false } }
        val hostIsPrivate = remember(prefs.mqttHost) { isPrivateHost(prefs.mqttHost) }
        val onLan = isOnLan(applicationContext)

        Dialog(
            onDismissRequest = {},
            properties = DialogProperties(dismissOnBackPress = false, dismissOnClickOutside = false, usePlatformDefaultWidth = false),
        ) {
            Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
                Column(
                    Modifier.fillMaxSize().padding(24.dp),
                    verticalArrangement = Arrangement.Center,
                    horizontalAlignment = Alignment.CenterHorizontally,
                ) {
                    Icon(Icons.Filled.Warning, null, Modifier.size(56.dp), tint = MaterialTheme.colorScheme.error)
                    Spacer(Modifier.height(16.dp))
                    Text("Keine MQTT-Verbindung", style = MaterialTheme.typography.headlineSmall, textAlign = TextAlign.Center)
                    Spacer(Modifier.height(8.dp))
                    Text("Server: ${prefs.mqttHost}:${prefs.mqttPort}", style = MaterialTheme.typography.bodyMedium, textAlign = TextAlign.Center)
                    if (reason.isNotEmpty()) {
                        Spacer(Modifier.height(4.dp))
                        Text(reason, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, textAlign = TextAlign.Center)
                    }
                    if (hostIsPrivate && !onLan) {
                        Spacer(Modifier.height(16.dp))
                        ElevatedCard(colors = CardDefaults.elevatedCardColors(containerColor = MaterialTheme.colorScheme.tertiaryContainer)) {
                            Text(
                                "„${prefs.mqttHost}“ ist eine Adresse in deinem Heimnetzwerk. Du bist gerade nicht per WLAN/Ethernet verbunden – " +
                                    "ohne Heim-WLAN (oder ein VPN dorthin) ist der Server von hier aus nicht erreichbar.",
                                Modifier.padding(14.dp), style = MaterialTheme.typography.bodySmall,
                            )
                        }
                    }
                    Spacer(Modifier.height(28.dp))
                    Button(onClick = { testing = true; model.testConnection() }, enabled = !testing) {
                        if (testing) {
                            CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp, color = MaterialTheme.colorScheme.onPrimary)
                            Spacer(Modifier.width(8.dp))
                            Text("Teste ...")
                        } else Text("Verbindung jetzt testen")
                    }
                    Spacer(Modifier.height(8.dp))
                    TextButton(onClick = onOpenSettings) { Text("Einstellungen öffnen") }
                }
            }
        }
    }

    @OptIn(ExperimentalMaterial3Api::class)
    @Composable
    fun App(prefs: Prefs) {
        var tab by rememberSaveable { mutableIntStateOf(0) }
        var settings by rememberSaveable { mutableStateOf(false) }
        val model = remember { GatewayModel(prefs) }
        val web = remember { WebHolder(prefs) }
        var mqttDirty by remember { mutableStateOf(false) }
        val closeSettings = { settings = false; if (mqttDirty) { mqttDirty = false; model.restart() } }
        BackHandler(enabled = settings) { closeSettings() }

        // MQTT nur verbinden, solange die App sichtbar ist
        val owner = LocalLifecycleOwner.current
        DisposableEffect(owner) {
            val obs = LifecycleEventObserver { _, e ->
                if (e == Lifecycle.Event.ON_START) model.restart() else if (e == Lifecycle.Event.ON_STOP) model.stop()
            }
            owner.lifecycle.addObserver(obs)
            onDispose { owner.lifecycle.removeObserver(obs); model.stop() }
        }

        // Ist der Web-Tab ausgeschaltet, nicht auf einem Tab bleiben, den es nicht mehr gibt
        LaunchedEffect(prefs.webEnabled) { if (!prefs.webEnabled && tab == 2) tab = 0 }

        // Blockier-Dialog erst zeigen, wenn die Verbindung laenger als kurz (4 s) ausfaellt:
        // ein normaler Reconnect-Zyklus (ein paar Sekunden) soll nicht jedes Mal aufblitzen.
        // Ein manueller Testversuch (Connecting) soll den einmal sichtbaren Dialog nicht verschwinden
        // lassen, sondern erst ein erfolgreiches Online den Zustand zuruecksetzen.
        var failingSince by remember { mutableStateOf<Long?>(null) }
        LaunchedEffect(model.conn) {
            when (model.conn) {
                is Conn.Online -> failingSince = null
                is Conn.Failed -> if (failingSince == null) failingSince = System.currentTimeMillis()
                else -> {}  // Connecting/Off: laufenden Zustand unveraendert lassen
            }
        }
        var blockTick by remember { mutableLongStateOf(System.currentTimeMillis()) }
        LaunchedEffect(failingSince) { while (failingSince != null) { delay(500); blockTick = System.currentTimeMillis() } }
        val showMqttBlock = prefs.mqttConfigured() && !settings &&
            failingSince != null && blockTick - failingSince!! > 4000

        val titles = listOf("Status", "RFID senden", "Web-Oberfläche")
        Scaffold(
            topBar = {
                TopAppBar(
                    title = { Text(if (settings) "Einstellungen" else titles[tab]) },
                    navigationIcon = { if (settings) IconButton(onClick = { closeSettings() }) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Zurück") } },
                    actions = {
                        if (!settings) {
                            if (tab == 0) IconButton(onClick = { model.restart() }) { Icon(Icons.Filled.Refresh, "Neu verbinden") }
                            if (tab == 2) IconButton(onClick = { web.load(force = true) }) { Icon(Icons.Filled.Refresh, "Neu laden") }
                            IconButton(onClick = { settings = true }) { Icon(Icons.Filled.Settings, "Einstellungen") }
                        }
                    },
                )
            },
            bottomBar = {
                if (!settings) NavigationBar {
                    NavigationBarItem(tab == 0, { tab = 0 }, { Icon(Icons.Filled.Home, null) }, label = { Text("Status") })
                    NavigationBarItem(tab == 1, { tab = 1 }, { Icon(Icons.AutoMirrored.Filled.Send, null) }, label = { Text("RFID") })
                    if (prefs.webEnabled) NavigationBarItem(tab == 2, { tab = 2 }, { Icon(Icons.Filled.Build, null) }, label = { Text("Web") })
                }
            },
        ) { padding ->
            when {
                settings -> SettingsScreen(prefs, padding, onMqttChanged = { mqttDirty = true }, onWebReload = { web.load(force = true) })
                tab == 0 -> StatusScreen(prefs, model, padding)
                tab == 1 -> RfidScreen(prefs, model, nfc, uidState.value, padding)
                else -> WebScreen(web, prefs, padding)
            }
        }

        if (showMqttBlock) {
            val reason = (model.conn as? Conn.Failed)?.reason ?: ""
            MqttBlockDialog(prefs, model, reason, onOpenSettings = { settings = true })
        }
    }
}
