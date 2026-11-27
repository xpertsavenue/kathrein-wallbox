package de.kathrein.gateway

import android.annotation.SuppressLint
import android.graphics.Bitmap
import android.webkit.HttpAuthHandler
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.viewinterop.AndroidView
import org.json.JSONObject

/** Hält die WebView über Tab-Wechsel hinweg am Leben. */
class WebHolder(private val prefs: Prefs) {
    /** Letzte diagnostizierte Antwort der Box (wird im Web-Tab als Dialog angezeigt). */
    val diag = androidx.compose.runtime.mutableStateOf<String?>(null)

    inner class DiagBridge {
        @android.webkit.JavascriptInterface
        fun log(t: String) { if (false) android.os.Handler(android.os.Looper.getMainLooper()).post { diag.value = t.take(1500) } }
    }

    /** Hängt sich an XMLHttpRequest und meldet Antworten von pairing.php (Session-Token wird ausgeblendet). */
    fun injectDiag(v: WebView) {
        return
        v.evaluateJavascript("""(function(){if(window.__kd)return;window.__kd=1;var o=XMLHttpRequest.prototype.open,s=XMLHttpRequest.prototype.send;XMLHttpRequest.prototype.open=function(m,u){this.__u=u;return o.apply(this,arguments);};XMLHttpRequest.prototype.send=function(){var x=this;x.addEventListener("loadend",function(){try{var u=String(x.__u||"");if(/(pairing|settings)\.php/.test(u)&&(/action=add_pairing/.test(u)||String(x.responseText).indexOf("\"ok\"")<0)){KathreinDiag.log(u.replace(/user=[^&]*/,"user=***")+"\n-> HTTP "+x.status+"\n"+String(x.responseText).slice(0,800));}}catch(e){}});return s.apply(this,arguments);};})();""", null)
    }

    var view: WebView? = null
    private var loadedUrl: String? = null

    /** Trägt Benutzer/Passwort in das Login-Formular ein (SPA-tauglich: wartet bis zu 20 s auf das Passwortfeld). */
    fun fill(v: WebView) {
        val pw = prefs.webPassword
        if (pw.isEmpty()) return
        val js = """
            (function(){
              var PW=${JSONObject.quote(pw)}, US=${JSONObject.quote(prefs.webUser)};
              function set(el,v){var d=Object.getOwnPropertyDescriptor(HTMLInputElement.prototype,'value');d.set.call(el,v);
                el.dispatchEvent(new Event('input',{bubbles:true}));el.dispatchEvent(new Event('change',{bubbles:true}));}
              var n=0,t=setInterval(function(){
                var p=document.querySelector('input[type=password]');
                if(p&&p.value===''){
                  if(US){var u=document.querySelector('input[type=text],input[type=email],input:not([type])');if(u&&u.value==='')set(u,US);}
                  set(p,PW);clearInterval(t);
                }
                if(++n>66)clearInterval(t);
              },300);
            })();
        """.trimIndent()
        v.evaluateJavascript(js, null)
    }

    var css = ""          // leer = Original-Darstellung
    var script = ""       // Palette-Mapping (fest codierte Tailwind-Farben -> Material You)
    var dark = false

    /** Legt das CSS als <style id="kath-style"> über die Seite (idempotent, SPA-tauglich) und hält die dark-Klasse synchron. */
    fun applyCss(v: WebView) {
        val js = """
            (function(){
              var css=${JSONObject.quote(css)}, DARK=$dark;
              function go(){
                var r=document.documentElement; if(!r){setTimeout(go,20);return;}
                var s=document.getElementById('kath-style');
                if(!css){ if(s)s.remove(); var s2=document.getElementById('kath-style2'); if(s2)s2.remove(); if(window.__kathObs){window.__kathObs.disconnect();window.__kathObs=null;} return; }
                if(!s){s=document.createElement('style');s.id='kath-style';r.appendChild(s);}
                if(s.textContent!==css)s.textContent=css;
                r.classList.toggle('dark',DARK);
                // Echte Fensterhöhe als CSS-Variable (100vh ist in manchen WebView-Zuständen 0)
                var setVh=function(){r.style.setProperty('--vhpx',window.innerHeight+'px');};
                setVh(); if(!window.__kathVh){window.__kathVh=true;window.addEventListener('resize',setVh);}
                if(window.__kathObs)window.__kathObs.disconnect();
                window.__kathObs=new MutationObserver(function(){if(r.classList.contains('dark')!==DARK)r.classList.toggle('dark',DARK);});
                window.__kathObs.observe(r,{attributes:true,attributeFilter:['class']});
              }
              go();
            })();
        """.trimIndent()
        v.evaluateJavascript(js, null)
        if (css.isNotEmpty() && script.isNotEmpty()) v.evaluateJavascript(script, null)
    }

    @SuppressLint("SetJavaScriptEnabled")
    fun create(ctx: android.content.Context): WebView {
        view?.let { return it }
        val w = WebView(ctx)
        w.settings.javaScriptEnabled = true
        w.settings.domStorageEnabled = true
        w.settings.mixedContentMode = android.webkit.WebSettings.MIXED_CONTENT_ALWAYS_ALLOW
        w.settings.builtInZoomControls = true
        w.settings.displayZoomControls = false
        w.settings.loadWithOverviewMode = true
        w.settings.useWideViewPort = true
        w.webViewClient = object : WebViewClient() {
            override fun onPageStarted(view: WebView, url: String?, favicon: Bitmap?) { applyCss(view); fill(view); injectDiag(view) }
            override fun onPageFinished(view: WebView, url: String?) { applyCss(view); injectDiag(view) }
            override fun onReceivedSslError(view: WebView, handler: android.webkit.SslErrorHandler, error: android.net.http.SslError) {
                // Nur für die konfigurierte Wallbox und nur wenn in den Einstellungen erlaubt
                val host = android.net.Uri.parse(error.url).host
                if (prefs.acceptCert && host == prefs.webHost()) handler.proceed() else handler.cancel()
            }
            override fun onReceivedError(view: WebView, request: android.webkit.WebResourceRequest, error: android.webkit.WebResourceError) {
                if (request.isForMainFrame) {
                    val html = "<html><body style='font-family:sans-serif;padding:24px'><h3>Seite nicht erreichbar</h3>" +
                        "<p>${error.description}</p><p>${request.url}</p>" +
                        "<p>Prüfe die Web-Adresse in den Einstellungen.</p></body></html>"
                    view.loadDataWithBaseURL(null, html, "text/html", "utf-8", null)
                }
            }
            override fun onReceivedHttpAuthRequest(view: WebView, handler: HttpAuthHandler, host: String?, realm: String?) {
                if (prefs.webPassword.isNotEmpty()) handler.proceed(prefs.webUser, prefs.webPassword) else handler.cancel()
            }
        }
        w.addOnLayoutChangeListener { v, _, _, _, _, _, _, _, _ -> onLayout(v as WebView) }
        w.addJavascriptInterface(DiagBridge(), "KathreinDiag")
        view = w
        return w
    }

    private var pendingLoad = false

    /** Lädt erst, wenn die WebView eine Größe hat – sonst wertet Chromium `100vh` mit 0 aus (Seite rutscht nach oben). */
    fun load(force: Boolean = false) {
        val v = view ?: return
        val url = prefs.webUrlNormalized()
        if (!force && loadedUrl == url) return
        if (v.height == 0) { pendingLoad = true; return }
        loadedUrl = url
        v.loadUrl(url)
    }

    fun onLayout(v: WebView) { if (pendingLoad && v.height > 0) { pendingLoad = false; load(force = true) } }
}

@Composable
fun WebScreen(holder: WebHolder, prefs: Prefs, padding: PaddingValues) {
    val scheme = androidx.compose.material3.MaterialTheme.colorScheme
    val dark = isDark(prefs, androidx.compose.foundation.isSystemInDarkTheme())
    val css = remember(scheme, prefs.webStyle, prefs.webCss) { if (prefs.webStyle) buildWebCss(scheme, prefs.webCss) else "" }
    val script = remember(scheme, dark) { buildWebScript(scheme, dark) }
    LaunchedEffect(css, dark, script) { holder.css = css; holder.dark = dark; holder.script = script; holder.view?.let { holder.applyCss(it) } }
    LaunchedEffect(prefs.webUrl) { holder.load() }
    BackHandler(enabled = holder.view?.canGoBack() == true) { holder.view?.goBack() }
    holder.diag.value?.let { text ->
        androidx.compose.material3.AlertDialog(
            onDismissRequest = { holder.diag.value = null },
            confirmButton = { androidx.compose.material3.TextButton(onClick = { holder.diag.value = null }) { androidx.compose.material3.Text("OK") } },
            title = { androidx.compose.material3.Text("Antwort der Box") },
            text = { androidx.compose.foundation.text.selection.SelectionContainer { androidx.compose.material3.Text(text) } },
        )
    }
    AndroidView(
        modifier = Modifier.fillMaxSize().padding(padding),
        factory = { ctx -> holder.create(ctx).also { holder.load() } },
    )
}
