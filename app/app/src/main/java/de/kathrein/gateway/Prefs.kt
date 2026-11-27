package de.kathrein.gateway

import android.content.Context
import android.content.SharedPreferences
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec
import kotlin.reflect.KProperty

/** AES-GCM-Verschlüsselung mit Schlüssel im Android Keystore (für gespeicherte Passwörter). */
object SecretBox {
    private const val ALIAS = "gateway_secret"

    private fun key(): SecretKey {
        val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (ks.getKey(ALIAS, null) as? SecretKey)?.let { return it }
        val gen = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore")
        gen.init(KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build())
        return gen.generateKey()
    }

    fun encrypt(plain: String): String {
        val c = Cipher.getInstance("AES/GCM/NoPadding").apply { init(Cipher.ENCRYPT_MODE, key()) }
        return Base64.encodeToString(c.iv + c.doFinal(plain.toByteArray()), Base64.NO_WRAP)
    }

    fun decrypt(data: String): String = try {
        val b = Base64.decode(data, Base64.NO_WRAP)
        val c = Cipher.getInstance("AES/GCM/NoPadding").apply { init(Cipher.DECRYPT_MODE, key(), GCMParameterSpec(128, b.copyOfRange(0, 12))) }
        String(c.doFinal(b, 12, b.size - 12))
    } catch (e: Exception) { "" }
}

private class StrPref(private val sp: SharedPreferences, private val key: String, def: String) {
    private var state by mutableStateOf(sp.getString(key, def) ?: def)
    operator fun getValue(t: Any?, p: KProperty<*>) = state
    operator fun setValue(t: Any?, p: KProperty<*>, v: String) { state = v; sp.edit().putString(key, v).apply() }
}

private class BoolPref(private val sp: SharedPreferences, private val key: String, def: Boolean) {
    private var state by mutableStateOf(sp.getBoolean(key, def))
    operator fun getValue(t: Any?, p: KProperty<*>) = state
    operator fun setValue(t: Any?, p: KProperty<*>, v: Boolean) { state = v; sp.edit().putBoolean(key, v).apply() }
}

private class IntPref(private val sp: SharedPreferences, private val key: String, def: Int) {
    private var state by mutableStateOf(sp.getInt(key, def))
    operator fun getValue(t: Any?, p: KProperty<*>) = state
    operator fun setValue(t: Any?, p: KProperty<*>, v: Int) { state = v; sp.edit().putInt(key, v).apply() }
}

/** Passwort, das immer verschlüsselt im Keystore liegt. */
private class SecretPref(private val sp: SharedPreferences, private val key: String) {
    private var state by mutableStateOf(sp.getString(key, null)?.let { SecretBox.decrypt(it) } ?: "")
    operator fun getValue(t: Any?, p: KProperty<*>) = state
    operator fun setValue(t: Any?, p: KProperty<*>, v: String) {
        state = v; sp.edit().apply { if (v.isEmpty()) remove(key) else putString(key, SecretBox.encrypt(v)) }.apply()
    }
}

/** Alle Einstellungen als Compose-State; jede Änderung wird sofort gespeichert. */
class Prefs(ctx: Context) {
    private val sp = ctx.getSharedPreferences("gw_cfg", Context.MODE_PRIVATE)

    // MQTT
    var mqttHost by StrPref(sp, "mqttHost", "")
    var mqttPort by StrPref(sp, "mqttPort", "1883")
    var mqttTls by BoolPref(sp, "mqttTls", false)
    var mqttUser by StrPref(sp, "mqttUser", "")
    var mqttPass by SecretPref(sp, "mqttPassEnc")
    var baseTopic by StrPref(sp, "baseTopic", "kathrein/wallbox")

    // RFID
    var prefix by StrPref(sp, "prefix", "")
    var reverse by BoolPref(sp, "reverse", false)
    var autoSend by BoolPref(sp, "autoSend", false)

    // Web-Tab (standardmäßig aus)
    var webEnabled by BoolPref(sp, "webEnabled", false)
    var webUrl by StrPref(sp, "webUrl", "https://192.168.188.178")
    var acceptCert by BoolPref(sp, "acceptCert", true)
    var webUser by StrPref(sp, "webUser", "")
    var savePassword by BoolPref(sp, "savePw", false)
    var webStyle by BoolPref(sp, "webStyle", true)
    var webCss by StrPref(sp, "webCss", "")

    // Darstellung
    var themeMode by IntPref(sp, "themeMode", 0)        // 0 System, 1 Hell, 2 Dunkel
    var dynamicColor by BoolPref(sp, "dynamicColor", true)
    var accent by IntPref(sp, "accent", 8)               // Index in AccentColors
    var amoled by BoolPref(sp, "amoled", false)

    private var pwState by mutableStateOf(sp.getString("webPwEnc", null)?.let { SecretBox.decrypt(it) } ?: "")

    /** Web-Passwort; wird nur gespeichert (verschlüsselt), wenn [savePassword] aktiv ist. */
    var webPassword: String
        get() = pwState
        set(v) {
            pwState = v
            if (savePassword) sp.edit().putString("webPwEnc", if (v.isEmpty()) null else SecretBox.encrypt(v)).apply()
        }

    fun onSavePasswordChanged(on: Boolean) {
        savePassword = on
        sp.edit().apply { if (on && pwState.isNotEmpty()) putString("webPwEnc", SecretBox.encrypt(pwState)) else remove("webPwEnc") }.apply()
    }

    fun mqttConfigured() = mqttHost.isNotBlank()
    fun base() = baseTopic.trim().trimEnd('/')
    fun filter() = base() + "/#"
    fun webHost(): String = android.net.Uri.parse(webUrlNormalized()).host ?: ""
    fun webUrlNormalized(): String = webUrl.trim().let { if (it.startsWith("http://") || it.startsWith("https://")) it else "https://$it" }
}
