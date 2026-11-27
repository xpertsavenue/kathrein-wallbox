package de.kathrein.gateway

import androidx.compose.material3.ColorScheme
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.graphics.toArgb

private fun Color.rgb(): String { val a = toArgb(); return "${(a shr 16) and 0xFF},${(a shr 8) and 0xFF},${a and 0xFF}" }

/**
 * Baut das CSS, das über die easyOperate-Seite gelegt wird. Die Seite (Vue + Tailwind) steuert alle Farben über
 * `--color-*`-Variablen als RGB-Tripel; diese werden mit dem aktuellen Material-You-Farbschema der App überschrieben.
 */
fun buildWebCss(c: ColorScheme, custom: String): String {
    val surface = c.surface
    val card = lerp(c.surface, c.primary, 0.06f)
    val head = lerp(c.surface, c.primary, 0.12f)
    val vars = """
        html:root, html.dark {
          --color-b-back:${c.background.rgb()} !important;
          --color-b-text-base:${c.onSurface.rgb()} !important;
          --color-b-text-mute:${c.onSurfaceVariant.rgb()} !important;
          --color-b-text-invt:${c.onPrimary.rgb()} !important;
          --color-b-list-back:${card.rgb()} !important;
          --color-b-list-head:${head.rgb()} !important;
          --color-b-list-bord:${c.outlineVariant.rgb()} !important;
          --color-b-list-text-base:${c.onSurface.rgb()} !important;
          --color-b-list-text-mute:${c.onSurfaceVariant.rgb()} !important;
          --color-text-base:${c.onSurface.rgb()} !important;
          --color-text-muted:${c.onSurfaceVariant.rgb()} !important;
          --color-text-inverted:${c.onPrimary.rgb()} !important;
          --color-text-inmuted:${c.onSurfaceVariant.rgb()} !important;
          --color-active-hsl-128:${c.primary.rgb()} !important;
          --color-active-hsl-192:${lerp(c.primary, c.primaryContainer, 0.5f).rgb()} !important;
          --color-active-hsl-224:${c.primaryContainer.rgb()} !important;
          --color-active-hsl-96:${lerp(c.primary, Color.Black, 0.2f).rgb()} !important;
          --color-grey-bright:${head.rgb()} !important;
          --color-grey-dark:${c.onSurfaceVariant.rgb()} !important;
          --color-fill:${c.primary.rgb()} !important;
          --color-main:${c.primary.rgb()} !important;
          --color-main-bright:${c.primaryContainer.rgb()} !important;
          --color-main-dark:${lerp(c.primary, Color.Black, 0.25f).rgb()} !important;
          --color-main-ddark:${c.onPrimaryContainer.rgb()} !important;
          --color-panel:${card.rgb()} !important;
          --color-border:${c.outlineVariant.rgb()} !important;
          --color-button-accent:${c.onPrimary.rgb()} !important;
          --color-button-accent-hover:${c.primaryContainer.rgb()} !important;
          --color-button-muted:${c.primary.rgb()} !important;
          --k-surface:${surface.rgb()}; --k-card:${card.rgb()}; --k-head:${head.rgb()}; --k-line:${c.outlineVariant.rgb()};
          font-family: Roboto, "Google Sans", system-ui, sans-serif !important;
        }
    """.trimIndent()

    val modern = """
        html, body { background: rgb(var(--color-b-back)) !important; color: rgb(var(--color-b-text-base)); -webkit-tap-highlight-color: transparent; }
        /* Dark-Utilities der Seite an das Farbschema anpassen */
        .dark .dark\:bg-slate-800, .dark .dark\:bg-slate-900, .dark .dark\:bg-slate-700 { background-color: rgb(var(--k-card)) !important; }
        .dark .dark\:border-slate-600, .dark .dark\:border-slate-700 { border-color: rgb(var(--k-line)) !important; }
        /* Karten, Felder, Buttons */
        .rounded, .rounded-md, .rounded-lg, .rounded-b-lg { border-radius: 16px !important; }
        .rounded-xl, .rounded-2xl { border-radius: 24px !important; }
        .shadow, .shadow-md, .shadow-lg, .shadow-xl { box-shadow: 0 1px 2px rgba(0,0,0,.18), 0 2px 8px rgba(0,0,0,.10) !important; }
        input[type=text], input[type=password], input[type=number], input[type=email], input[type=search], select, textarea {
          border-radius: 14px !important; border: 1px solid rgb(var(--k-line)) !important;
          background-color: rgb(var(--k-surface)) !important; color: rgb(var(--color-b-text-base)) !important; min-height: 48px; }
        input:focus, select:focus, textarea:focus { outline: 2px solid rgb(var(--color-fill)) !important; border-color: rgb(var(--color-fill)) !important; box-shadow: none !important; }
        button[type=submit], .btn, button.bg-skin-active128 { border-radius: 999px !important; min-height: 44px; font-weight: 600; letter-spacing: .01em; }
        ::-webkit-scrollbar { width: 6px; height: 6px; } ::-webkit-scrollbar-thumb { background: rgba(var(--color-grey-dark), .4); border-radius: 3px; }
        a { text-underline-offset: 3px; }
        /* 100vh durch die echte Fensterhöhe ersetzen (sonst Höhe 0 und die Login-Karte ragt nach oben heraus) */
        .h-screen { height: var(--vhpx, 100%) !important; }
        .min-h-screen { min-height: var(--vhpx, 100%) !important; }
        .h-\[calc\(100vh-var\(--startpoint\)-0\.5rem\)\] { height: calc(var(--vhpx, 100%) - var(--startpoint) - .5rem) !important; }
        .max-h-\[calc\(100vh-var\(--startpoint\)-0\.5rem\)\] { max-height: calc(var(--vhpx, 100%) - var(--startpoint) - .5rem) !important; }
        @media (min-width: 640px) {
          .sm\:h-\[calc\(100vh-var\(--startpoint\)-1rem\)\] { height: calc(var(--vhpx, 100%) - var(--startpoint) - 1rem) !important; }
          .sm\:max-h-\[calc\(100vh-var\(--startpoint\)-1rem\)\] { max-height: calc(var(--vhpx, 100%) - var(--startpoint) - 1rem) !important; }
        }
        /* Layout-Korrektur: Inhaltsbereich ist "fixed top-20 + h-full" und ragt dadurch unten über den Bildschirm hinaus */
        .fixed.top-20 { height: auto !important; bottom: 0 !important; }
        @media (min-width: 640px) { .fixed.sm\:top-24 { height: auto !important; bottom: 0 !important; } }
        html, body { overscroll-behavior: none; }
    """.trimIndent()

    return vars + "\n" + modern + "\n" + custom
}

private fun Color.arr(): String { val a = toArgb(); return "[${(a shr 16) and 0xFF},${(a shr 8) and 0xFF},${a and 0xFF}]" }

/**
 * JS, das alle fest codierten Tailwind-Palettenfarben der Seite (bg-yellow-100, text-red-600, hover:/focus:/dark:-Varianten …)
 * aus deren Stylesheets liest und als Override-Regeln (<style id="kath-style2">) auf das Material-You-Schema abbildet.
 * Die Abbildung richtet sich nach Farbton (Rolle) und Helligkeit der Originalfarbe.
 */
fun buildWebScript(c: ColorScheme, dark: Boolean): String {
    val card = lerp(c.surface, c.primary, 0.06f)
    val head = lerp(c.surface, c.primary, 0.12f)
    fun role(container: Color, main: Color, on: Color) =
        "{c:${container.arr()},m:${main.arr()},o:${on.arr()},s:${(if (dark) container else main).arr()}}"
    val palette = "{bg:${c.background.arr()}," +
        "n:{card:${card.arr()},head:${head.arr()},line:${c.outlineVariant.arr()},mute:${c.onSurfaceVariant.arr()},base:${c.onSurface.arr()}," +
        "dark:${(if (dark) card else c.inverseSurface).arr()},invert:${(if (dark) c.onSurface else c.surface).arr()}}," +
        "p:${role(c.primaryContainer, c.primary, c.onPrimaryContainer)}," +
        "e:${role(c.errorContainer, c.error, c.onErrorContainer)}," +
        "t:${role(c.tertiaryContainer, c.tertiary, c.onTertiaryContainer)}}"
    return "(function(P){" + WEB_PALETTE_JS + "})(" + palette + ");"
}

private const val WEB_PALETTE_JS = """
function hsl(r,g,b){r/=255;g/=255;b/=255;var mx=Math.max(r,g,b),mn=Math.min(r,g,b),l=(mx+mn)/2,h=0,s=0,d=mx-mn;
  if(d){s=l>.5?d/(2-mx-mn):d/(mx+mn);if(mx===r)h=(g-b)/d+(g<b?6:0);else if(mx===g)h=(b-r)/d+2;else h=(r-g)/d+4;h*=60;}return[h,s,l];}
function mix(a,b,t){return[0,1,2].map(function(i){return Math.round(a[i]+(b[i]-a[i])*t);});}
function pickRole(h,s){if(s<.18)return'n';if(h<20||h>=340)return'e';if(h<70)return't';return'p';}
function map(rgb,kind){
  if(kind==='grad')return P.bg;
  var q=hsl(rgb[0],rgb[1],rgb[2]),l=q[2],role=pickRole(q[0],q[1]);
  if(role==='n'){var N=P.n;
    if(kind==='bg'){if(l>=.97)return N.card;if(l>=.93)return N.head;if(l>=.85)return mix(N.head,N.line,.5);if(l>=.7)return N.line;if(l>=.4)return mix(N.line,N.mute,.5);return N.dark;}
    if(kind==='text'){if(l>=.8)return N.invert;if(l>=.4)return N.mute;return N.base;}
    return l>=.7?N.line:N.mute;}
  var R=P[role];
  if(kind==='bg'){if(l>=.85)return R.c;if(l>=.6)return mix(R.c,R.m,(.85-l)/.25);return R.s;}
  if(kind==='text'){if(l>=.8)return R.c;if(l>=.5)return R.m;return R.o;}
  return l>=.7?mix(R.c,R.m,.4):R.m;}
function kindOf(p){if(p==='background-color'||p==='background')return'bg';if(p==='color'||p==='fill'||p==='stroke')return'text';
  if(/^--tw-gradient/.test(p))return'grad';if(/color${'$'}/.test(p)||/ring/.test(p)||p==='border')return'bd';return null;}
var RX=/#[0-9a-fA-F]{6}\b|#[0-9a-fA-F]{3}\b|rgba?\(\s*\d+[ ,]+\d+[ ,]+\d+/g;
function hex2(v){return('0'+v.toString(16)).slice(-2);}
function recolor(val,kind){return val.replace(RX,function(m){
  if(m.charAt(0)==='#'){var x=m.slice(1);if(x.length===3)x=x.replace(/./g,function(ch){return ch+ch;});
    var n=map([parseInt(x.substr(0,2),16),parseInt(x.substr(2,2),16),parseInt(x.substr(4,2),16)],kind);return'#'+hex2(n[0])+hex2(n[1])+hex2(n[2]);}
  var mm=m.match(/^(rgba?\(\s*)(\d+)([ ,]+)(\d+)([ ,]+)(\d+)/),n2=map([+mm[2],+mm[4],+mm[6]],kind);
  return mm[1]+n2[0]+mm[3]+n2[1]+mm[5]+n2[2];});}
var FAM=/(bg|text|border|ring|divide|from|to|via|fill|stroke|placeholder|outline|accent|caret|decoration)-((slate|gray|zinc|neutral|stone|red|orange|amber|yellow|lime|green|emerald|teal|cyan|sky|blue|indigo|violet|purple|fuchsia|pink|rose)-\d+|vtd-[a-z]+-\d+|white)/;
function ruleText(rule){
  if(rule.type===1){var sel=rule.selectorText;if(!FAM.test(sel)||/text-white/.test(sel))return'';
    var d=[];for(var i=0;i<rule.style.length;i++){var p=rule.style[i],v=rule.style.getPropertyValue(p),k=kindOf(p);
      if(k&&v.search(RX)>=0)d.push(p+':'+recolor(v,k)+' !important');}
    return d.length?sel+'{'+d.join(';')+'}':'';}
  if(rule.type===4){var inner=[];for(var j=0;j<rule.cssRules.length;j++){var t=ruleText(rule.cssRules[j]);if(t)inner.push(t);}
    return inner.length?'@media '+rule.conditionText+'{'+inner.join('')+'}':'';}
  return'';}
function build(){var out=[];
  for(var i=0;i<document.styleSheets.length;i++){var ss=document.styleSheets[i];
    if(ss.ownerNode&&ss.ownerNode.id&&/^kath/.test(ss.ownerNode.id))continue;
    try{for(var j=0;j<ss.cssRules.length;j++){var t=ruleText(ss.cssRules[j]);if(t)out.push(t);}}catch(e){}}
  var s=document.getElementById('kath-style2');
  if(!s){s=document.createElement('style');s.id='kath-style2';document.documentElement.appendChild(s);}
  s.textContent=out.join('\n');return out.length;}
window.__kathBuild=build;
build();setTimeout(build,400);setTimeout(build,1500);
"""
