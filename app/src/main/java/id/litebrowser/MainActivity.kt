package id.litebrowser

import android.app.DownloadManager
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.os.Bundle
import android.os.Environment
import android.view.ViewGroup
import android.webkit.JavascriptInterface
import android.webkit.WebResourceRequest
import android.webkit.WebSettings
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import org.xmlpull.v1.XmlPullParser
import java.net.HttpURLConnection
import java.net.URL
import kotlin.coroutines.resume

private data class TabState(
    val id: Int,
    val url: String = "",
    val title: String = "New tab",
    val text: String = ""
)

private data class HomeConfig(
    val title: String,
    val subtitle: String,
    val background: Long,
    val accent: Long
)

private data class DownloadEntry(
    val id: Long,
    val title: String,
    val url: String,
    val status: Int,
    val downloaded: Long,
    val total: Long,
    val localUri: String?
)

class MainActivity : ComponentActivity() {
    external fun nativeExtractText(html: String): String
    external fun nativeRender(html: String, width: Int, height: Int): Bitmap
    external fun nativeMeasureHeight(html: String, width: Int): Int
    external fun nativeHasJavaScript(): Boolean
    external fun nativeEvaluateJavaScript(source: String): String
    external fun nativeEvaluateJavaScriptForHtml(html: String, source: String): String
    external fun nativeCopyBitmapPixels(bitmap: Bitmap, output: IntArray): Int

    private val pageRuntimeDelegate = lazy { PersistentPageRuntime(this) }
    private val pageRuntime by pageRuntimeDelegate

    /** A single WebView JS realm is retained for the active document. The visible page
     * remains rendered by LITE's native C pipeline; WebView is an off-screen JS/DOM host.
     */
    suspend fun executePageJavaScript(
        html: String,
        baseUrl: String,
        onDomChanged: (String) -> Unit,
        onNavigate: (String) -> Unit
    ): String = pageRuntime.load(html, baseUrl, onDomChanged, onNavigate)

    fun dispatchPageTap(xCss: Float, yCss: Float) = pageRuntime.dispatchTap(xCss, yCss)

    companion object {
        private val nativeLoadError: String? = runCatching {
            System.loadLibrary("liteengine")
            null
        }.getOrElse { error ->
            "${error.javaClass.simpleName}: ${error.message ?: "native library could not be loaded"}"
        }
    }

    override fun onDestroy() {
        if (pageRuntimeDelegate.isInitialized()) pageRuntime.destroy()
        super.onDestroy()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        runCatching {
            android.net.http.HttpResponseCache.install(
                cacheDir.resolve("http-cache"),
                20L * 1024L * 1024L
            )
        }
        val settings = getSharedPreferences("lite_settings", Context.MODE_PRIVATE)
        val defaultAccent = readHomeConfig(this).accent
        setContent {
            var darkMode by remember { mutableStateOf(settings.getBoolean("dark", false)) }
            var accent by remember { mutableLongStateOf(settings.getLong("accent", defaultAccent)) }
            LiteTheme(darkMode = darkMode, accent = accent) {
                BrowserScreen(
                    extract = { html -> if (nativeLoadError == null) nativeExtractText(html) else "" },
                    render = { html, width, height ->
                        if (nativeLoadError == null) nativeRender(html, width, height)
                        else throw IllegalStateException(nativeLoadError)
                    },
                    measureHeight = { html, width ->
                        if (nativeLoadError == null) nativeMeasureHeight(html, width)
                        else 1
                    },
                    hasJavaScript = { nativeLoadError == null && nativeHasJavaScript() },
                    nativeEngineError = nativeLoadError,
                    executeJavaScript = { html, url, changed, nav ->
                        executePageJavaScript(html, url, changed, nav)
                    },
                    dispatchTap = ::dispatchPageTap,
                    darkMode = darkMode,
                    accent = accent,
                    onDarkModeChange = {
                        darkMode = it
                        settings.edit().putBoolean("dark", it).apply()
                    },
                    onAccentChange = {
                        accent = it
                        settings.edit().putLong("accent", it).apply()
                    }
                )
            }
        }
    }
}

private class PersistentPageRuntime(private val activity: MainActivity) {
    private var webView: WebView? = null
    private var loadCallback: ((String) -> Unit)? = null
    private var navigationCallback: ((String) -> Unit)? = null
    private var pageFinishedCallback: (() -> Unit)? = null
    private var generation = 0

    private fun ensureView(): WebView {
        webView?.let { return it }
        return WebView(activity).also { view ->
            view.settings.javaScriptEnabled = true
            view.settings.domStorageEnabled = true
            view.settings.allowFileAccess = false
            view.settings.allowContentAccess = false
            view.settings.mixedContentMode = WebSettings.MIXED_CONTENT_NEVER_ALLOW
            view.settings.javaScriptCanOpenWindowsAutomatically = false
            view.settings.setSupportMultipleWindows(false)
            view.addJavascriptInterface(object {
                @JavascriptInterface
                fun domChanged(markup: String) {
                    activity.runOnUiThread { loadCallback?.invoke(markup) }
                }

                @JavascriptInterface
                fun navigate(url: String) {
                    activity.runOnUiThread { navigationCallback?.invoke(url) }
                }
            }, "LiteHost")
            view.webViewClient = object : WebViewClient() {
                override fun onPageFinished(v: WebView, url: String) {
                    pageFinishedCallback?.invoke()
                }

                override fun shouldOverrideUrlLoading(
                    v: WebView,
                    request: WebResourceRequest
                ): Boolean {
                    val url = request.url.toString()
                    if (request.isForMainFrame && (url.startsWith("http://") || url.startsWith("https://"))) {
                        navigationCallback?.invoke(url)
                        return true
                    }
                    return false
                }
            }
            webView = view
            // Keep the JS host alive without using it as the visible renderer.
            val root = activity.window.decorView as? ViewGroup
            if (root != null && view.parent == null) {
                root.addView(
                    view,
                    ViewGroup.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.MATCH_PARENT
                    )
                )
                view.translationX = -10000f
                view.alpha = 0f
                view.isClickable = false
                view.isFocusable = false
            }
        }
    }

    suspend fun load(
        html: String,
        baseUrl: String,
        changed: (String) -> Unit,
        navigate: (String) -> Unit
    ): String = withContext(Dispatchers.Main) {
        withTimeoutOrNull(15000L) {
            suspendCancellableCoroutine { continuation ->
                val view = ensureView()
                val token = ++generation
                loadCallback = changed
                navigationCallback = navigate
                var finished = false
                val finish: (String) -> Unit = { snapshot ->
                    if (!finished && token == generation) {
                        finished = true
                        if (continuation.isActive) continuation.resume(snapshot)
                    }
                }
                pageFinishedCallback = {
                    if (token == generation) {
                        view.evaluateJavascript(INSTALL_OBSERVER) {
                            view.evaluateJavascript(SNAPSHOT) { encoded ->
                                val snapshot = decodeJsString(encoded) ?: html
                                finish(snapshot)
                            }
                        }
                    }
                }
                continuation.invokeOnCancellation {
                    if (token == generation) {
                        generation++
                        pageFinishedCallback = null
                    }
                }
                view.loadDataWithBaseURL(baseUrl, html, "text/html", "UTF-8", null)
            }
        } ?: html
    }

    fun dispatchTap(xCss: Float, yCss: Float) {
        val x = xCss.coerceAtLeast(0f).toString()
        val y = yCss.coerceAtLeast(0f).toString()
        webView?.evaluateJavascript(
            "(function(){window.scrollTo(0,Math.max(0,$y-window.innerHeight/2));" +
                "var e=document.elementFromPoint($x,$y-window.scrollY);if(!e)return;" +
                "var ev=new MouseEvent('click',{bubbles:true,cancelable:true,view:window});" +
                "var allowed=e.dispatchEvent(ev);if(allowed){var a=e.closest&&e.closest('a[href]');" +
                "if(a)LiteHost.navigate(a.href);}if(e.focus)e.focus();})();",
            null
        )
    }

    fun destroy() {
        generation++
        webView?.apply {
            stopLoading()
            removeJavascriptInterface("LiteHost")
            destroy()
        }
        webView = null
        loadCallback = null
        navigationCallback = null
        pageFinishedCallback = null
    }

    private fun decodeJsString(value: String?): String? = runCatching {
        value?.let { org.json.JSONTokener(it).nextValue() as? String }
    }.getOrNull()

    companion object {
        private const val SNAPSHOT =
            "window.__liteSnapshot ? window.__liteSnapshot() : (document.documentElement ? document.documentElement.outerHTML : '')"
        private const val INSTALL_OBSERVER = """(function(){
            if(window.__liteObserver)return;
            window.__liteObserver=true;
            window.__liteSnapshot=function(){
                if(!document.documentElement)return '';
                var source=document.documentElement, clone=source.cloneNode(true);
                var props=['display','position','top','right','bottom','left','inset','box-sizing','width','min-width','max-width','height','min-height','max-height','margin-top','margin-right','margin-bottom','margin-left','padding-top','padding-right','padding-bottom','padding-left','color','background','background-color','background-image','background-size','background-position','background-repeat','border-top-width','border-right-width','border-bottom-width','border-left-width','border-top-color','border-right-color','border-bottom-color','border-left-color','border-radius','border-width','border-color','box-shadow','opacity','overflow','overflow-x','overflow-y','font-family','font-size','font-weight','font-style','line-height','letter-spacing','text-align','text-transform','white-space','visibility','z-index','flex-direction','flex-wrap','flex-grow','flex-shrink','flex-basis','justify-content','align-items','align-self','gap','row-gap','column-gap','grid-template-columns','grid-template-rows','grid-column','grid-row','grid-column-start','grid-column-end','grid-row-start','grid-row-end','justify-items','align-content','place-items','font-variation-settings','grid-auto-flow','grid-auto-columns','grid-auto-rows','transform'];
                function walk(a,b){
                    var ac=Array.prototype.slice.call(a.childNodes),bc=Array.prototype.slice.call(b.childNodes);
                    if(a.nodeType===1){
                        var cs=getComputedStyle(a),pairs=[];
                        for(var i=0;i<props.length;i++){var v=cs.getPropertyValue(props[i]);if(v&&v!=='initial'&&v!=='normal')pairs.push(props[i]+':'+v);}
                        b.setAttribute('style',pairs.join(';'));
                        ['::before','::after'].forEach(function(pseudo){
                            var ps=getComputedStyle(a,pseudo),content=ps.content;
                            if(content&&content!=='none'&&content!=='normal'){
                                var value=content;if((value[0]==='\"'&&value[value.length-1]==='\"')||(value[0]==="'"&&value[value.length-1]==="'"))value=value.slice(1,-1);
                                var el=document.createElement('span'),st=[];
                                for(var j=0;j<props.length;j++){var pv=ps.getPropertyValue(props[j]);if(pv&&pv!=='initial'&&pv!=='normal')st.push(props[j]+':'+pv);}
                                el.setAttribute('style',st.join(';'));el.setAttribute('data-lite-pseudo',pseudo);el.textContent=value;
                                if(pseudo==='::before')b.insertBefore(el,b.firstChild);else b.appendChild(el);
                            }
                        });
                    }
                    var limit=Math.min(ac.length,bc.length);for(var k=0;k<limit;k++)walk(ac[k],bc[k]);
                }
                walk(source,clone);return clone.outerHTML;
            };
            var timer=0,send=function(){clearTimeout(timer);timer=setTimeout(function(){if(window.LiteHost&&document.documentElement)LiteHost.domChanged(window.__liteSnapshot());},80);};
            var start=function(){if(!document.documentElement)return;new MutationObserver(send).observe(document.documentElement,{subtree:true,childList:true,attributes:true,characterData:true});document.addEventListener('input',send,true);document.addEventListener('change',send,true);document.addEventListener('click',function(){setTimeout(send,0);},true);};
            if(document.documentElement)start();else document.addEventListener('DOMContentLoaded',start,{once:true});
        })();"""
    }
}

private fun readHomeConfig(context: Context): HomeConfig {
    val parser = context.resources.getXml(R.xml.homepage)
    var title = "LITE Browser"
    var subtitle = "A lightweight browsing experience"
    var background = 0xFFF7F7F7L
    var accent = 0xFF3867D6L
    try {
        var event = parser.eventType
        while (event != XmlPullParser.END_DOCUMENT) {
            if (event == XmlPullParser.START_TAG && parser.name == "homepage") {
                title = parser.getAttributeValue(null, "title") ?: title
                subtitle = parser.getAttributeValue(null, "subtitle") ?: subtitle
                background = parser.getAttributeValue(null, "backgroundColor")
                    ?.let { runCatching { android.graphics.Color.parseColor(it).toLong() }.getOrNull() }
                    ?: background
                accent = parser.getAttributeValue(null, "accentColor")
                    ?.let { runCatching { android.graphics.Color.parseColor(it).toLong() }.getOrNull() }
                    ?: accent
                break
            }
            event = parser.next()
        }
    } catch (_: Exception) {
    }
    return HomeConfig(title, subtitle, background, accent)
}

@Composable
private fun LiteTheme(darkMode: Boolean, accent: Long, content: @Composable () -> Unit) {
    val base = if (darkMode) darkColorScheme() else lightColorScheme()
    val scheme = base.copy(
        primary = Color(accent.toInt()),
        secondary = Color(accent.toInt()),
        tertiary = Color(accent.toInt())
    )
    MaterialTheme(colorScheme = scheme, content = content)
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun BrowserScreen(
    extract: (String) -> String,
    render: (String, Int, Int) -> Bitmap,
    measureHeight: (String, Int) -> Int,
    hasJavaScript: () -> Boolean,
    nativeEngineError: String?,
    executeJavaScript: suspend (String, String, (String) -> Unit, (String) -> Unit) -> String,
    dispatchTap: (Float, Float) -> Unit,
    darkMode: Boolean,
    accent: Long,
    onDarkModeChange: (Boolean) -> Unit,
    onAccentChange: (Long) -> Unit
) {
    val context = LocalContext.current
    val prefs = remember { context.getSharedPreferences("lite_browser", Context.MODE_PRIVATE) }
    val scope = rememberCoroutineScope()
    val home = remember { readHomeConfig(context) }

    var tabs by remember { mutableStateOf(listOf(TabState(1))) }
    var nextId by remember { mutableIntStateOf(2) }
    var activeId by remember { mutableIntStateOf(1) }
    var address by remember { mutableStateOf("") }
    var addressExpanded by remember { mutableStateOf(false) }
    var pageTitle by remember { mutableStateOf(home.title) }
    var pageText by remember { mutableStateOf(home.subtitle) }
    var pageHtml by remember { mutableStateOf("") }
    var pageImages by remember { mutableStateOf<List<Bitmap>>(emptyList()) }
    var loading by remember { mutableStateOf(false) }
    var currentUrl by remember { mutableStateOf("") }
    var navToken by remember { mutableIntStateOf(0) }
    var history by remember {
        mutableStateOf<List<String>>(
            prefs.getStringSet("history", emptySet())?.toList()?.reversed() ?: emptyList()
        )
    }
    var bookmarks by remember {
        mutableStateOf<List<String>>(
            prefs.getStringSet("bookmarks", emptySet())?.toList()?.sorted() ?: emptyList()
        )
    }
    var downloadEntries by remember { mutableStateOf(emptyList<DownloadEntry>()) }
    var incognito by remember { mutableStateOf(false) }
    var dialog by remember { mutableStateOf("") }
    val jsAvailable = remember { runCatching { hasJavaScript() }.getOrDefault(false) }

    fun saveHistory(items: List<String>) {
        history = items
        prefs.edit().putStringSet("history", items.toSet()).apply()
    }

    fun saveBookmarks(items: List<String>) {
        bookmarks = items
        prefs.edit().putStringSet("bookmarks", items.toSet()).apply()
    }

    fun addTab() {
        val tab = TabState(nextId++)
        tabs = tabs + tab
        activeId = tab.id
        navToken++
        currentUrl = ""
        address = ""
        pageTitle = home.title
        pageText = home.subtitle
        pageHtml = ""
        pageImages = emptyList()
        loading = false
    }

    fun navigate(raw: String, addToHistory: Boolean = true) {
        val input = raw.trim()
        if (input.isBlank()) return
        val target = if (input.startsWith("http://", true) || input.startsWith("https://", true)) input
        else if (input.contains(".") && !input.contains(" ")) "https://$input"
        else "https://www.google.com/search?q=" + java.net.URLEncoder.encode(input, "UTF-8")

        val token = ++navToken
        address = target
        loading = true
        scope.launch {
            try {
                val rawHtml = withContext(Dispatchers.IO) { fetchTextResource(target, 4 * 1024 * 1024) }
                if (token != navToken) return@launch
                val styledHtml = withContext(Dispatchers.IO) { inlineExternalStylesheets(rawHtml, target) }
                if (token != navToken) return@launch
                val html = runCatching {
                    executeJavaScript(
                        styledHtml,
                        target,
                        { changed ->
                            if (token == navToken && currentUrl == target) {
                                pageHtml = changed
                                pageTitle = Regex("(?is)<title[^>]*>(.*?)</title>")
                                    .find(changed)?.groupValues?.get(1)?.trim()?.take(180)
                                    ?: pageTitle
                            }
                        },
                        { destination -> navigate(destination) }
                    )
                }.getOrDefault(styledHtml)
                if (token != navToken) return@launch
                val images = loadPageImages(html, target)
                val text = withContext(Dispatchers.Default) {
                    runCatching { extract(html) }.getOrNull().orEmpty().ifBlank { "No readable text found." }
                }
                if (token != navToken) return@launch
                val title = Regex("(?is)<title[^>]*>(.*?)</title>")
                    .find(html)?.groupValues?.get(1)?.trim()?.take(180)
                    ?: target
                currentUrl = target
                pageTitle = title
                pageText = text
                pageHtml = html
                pageImages = images
                tabs = tabs.map {
                    if (it.id == activeId) it.copy(url = target, title = title, text = text) else it
                }
                if (addToHistory && !incognito) {
                    saveHistory((listOf(target) + history.filterNot { it == target }).take(500))
                }
            } catch (_: Exception) {
                if (token == navToken) {
                    pageHtml = ""
                    pageImages = emptyList()
                    pageTitle = "Unable to load page"
                    pageText = "Check your connection or URL, then try again.\n\n$target"
                }
            } finally {
                if (token == navToken) loading = false
            }
        }
    }

    fun selectTab(tab: TabState) {
        activeId = tab.id
        navToken++
        currentUrl = tab.url
        address = tab.url
        pageTitle = tab.title
        pageText = tab.text
        pageHtml = ""
        pageImages = emptyList()
        if (tab.url.isNotBlank()) navigate(tab.url, false)
        else {
            pageTitle = home.title
            pageText = home.subtitle
            loading = false
        }
    }

    fun refreshDownloads() {
        val manager = context.getSystemService(Context.DOWNLOAD_SERVICE) as DownloadManager
        val query = DownloadManager.Query().setFilterByStatus(
            DownloadManager.STATUS_PENDING or DownloadManager.STATUS_RUNNING or
                DownloadManager.STATUS_PAUSED or DownloadManager.STATUS_SUCCESSFUL or
                DownloadManager.STATUS_FAILED
        )
        val result = mutableListOf<DownloadEntry>()
        runCatching {
            manager.query(query)?.use { cursor ->
                val idCol = cursor.getColumnIndex(DownloadManager.COLUMN_ID)
                val titleCol = cursor.getColumnIndex(DownloadManager.COLUMN_TITLE)
                val uriCol = cursor.getColumnIndex(DownloadManager.COLUMN_URI)
                val statusCol = cursor.getColumnIndex(DownloadManager.COLUMN_STATUS)
                val downloadedCol = cursor.getColumnIndex(DownloadManager.COLUMN_BYTES_DOWNLOADED_SO_FAR)
                val totalCol = cursor.getColumnIndex(DownloadManager.COLUMN_TOTAL_SIZE_BYTES)
                val localCol = cursor.getColumnIndex(DownloadManager.COLUMN_LOCAL_URI)
                while (cursor.moveToNext()) {
                    result.add(
                        DownloadEntry(
                            cursor.getLong(idCol),
                            cursor.getString(titleCol) ?: "Download",
                            cursor.getString(uriCol) ?: "",
                            cursor.getInt(statusCol),
                            cursor.getLong(downloadedCol),
                            cursor.getLong(totalCol),
                            if (localCol >= 0 && !cursor.isNull(localCol)) cursor.getString(localCol) else null
                        )
                    )
                }
            }
        }
        downloadEntries = result.sortedByDescending { it.id }
    }

    fun downloadCurrent() {
        val url = currentUrl
        if (url.isBlank()) return
        runCatching {
            val request = DownloadManager.Request(Uri.parse(url))
                .setTitle(pageTitle)
                .setDescription("Downloading with LITE Browser")
                .setNotificationVisibility(DownloadManager.Request.VISIBILITY_VISIBLE_NOTIFY_COMPLETED)
                .setDestinationInExternalPublicDir(
                    Environment.DIRECTORY_DOWNLOADS,
                    Uri.parse(url).lastPathSegment?.take(100) ?: "lite-download"
                )
            (context.getSystemService(Context.DOWNLOAD_SERVICE) as DownloadManager).enqueue(request)
            refreshDownloads()
            dialog = "downloads"
        }.onFailure {
            android.widget.Toast.makeText(context, "Download could not be started", android.widget.Toast.LENGTH_SHORT).show()
        }
    }

    Scaffold(
        topBar = {
            TopAppBar(
                navigationIcon = {
                    if (addressExpanded) IconButton(onClick = { addressExpanded = false }) {
                        Icon(Icons.Default.ArrowBack, "Close address input")
                    }
                },
                title = {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(7.dp),
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        if (!addressExpanded) {
                            Text("LITE", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
                        }
                        OutlinedTextField(
                            value = address,
                            onValueChange = { address = it },
                            modifier = Modifier
                                .weight(1f)
                                .height(49.dp)
                                .onFocusChanged { if (it.isFocused) addressExpanded = true },
                            singleLine = true,
                            textStyle = MaterialTheme.typography.bodyMedium,
                            shape = RoundedCornerShape(16.dp),
                            placeholder = {
                                Text("Search or enter URL", style = MaterialTheme.typography.bodySmall, maxLines = 1)
                            },
                            leadingIcon = { Icon(Icons.Default.Search, null, modifier = Modifier.size(18.dp)) },
                            keyboardOptions = KeyboardOptions(imeAction = ImeAction.Go),
                            keyboardActions = KeyboardActions(onGo = {
                                navigate(address)
                                addressExpanded = false
                            })
                        )
                        FilledIconButton(
                            onClick = {
                                navigate(address)
                                addressExpanded = false
                            },
                            enabled = address.isNotBlank(),
                            modifier = Modifier.size(38.dp)
                        ) {
                            Icon(Icons.Default.ArrowForward, "Go", modifier = Modifier.size(19.dp))
                        }
                    }
                },
                actions = {
                    if (!addressExpanded) {
                        IconButton(onClick = { dialog = "tabs" }) { Icon(Icons.Default.Tab, "Tabs") }
                        IconButton(onClick = { dialog = "settings" }) { Icon(Icons.Default.MoreVert, "More") }
                    }
                }
            )
        },
        bottomBar = {
            BottomAppBar(containerColor = MaterialTheme.colorScheme.surface, tonalElevation = 1.dp) {
                IconButton(
                    onClick = { if (currentUrl.isNotBlank()) navigate(currentUrl, false) },
                    modifier = Modifier.weight(1f)
                ) { Icon(Icons.Default.Refresh, "Reload") }
                IconButton(
                    onClick = { if (currentUrl.isNotBlank()) saveBookmarks((bookmarks + currentUrl).distinct()) },
                    modifier = Modifier.weight(1f)
                ) { Icon(Icons.Default.BookmarkAdd, "Save bookmark") }
                IconButton(
                    onClick = { dialog = "history" },
                    modifier = Modifier.weight(1f)
                ) { Icon(Icons.Default.History, "History") }
                IconButton(
                    onClick = {
                        refreshDownloads()
                        dialog = "downloads"
                    },
                    modifier = Modifier.weight(1f)
                ) { Icon(Icons.Default.Download, "Downloads") }
                IconButton(
                    onClick = { incognito = !incognito },
                    modifier = Modifier.weight(1f)
                ) {
                    Icon(
                        if (incognito) Icons.Default.VisibilityOff else Icons.Default.Visibility,
                        "Private browsing",
                        tint = if (incognito) MaterialTheme.colorScheme.primary else LocalContentColor.current
                    )
                }
            }
        }
    ) { padding ->
        Column(
            Modifier
                .fillMaxSize()
                .padding(padding)
                .padding(horizontal = 6.dp)
        ) {
            if (incognito) {
                Text(
                    "Private browsing — pages won't be added to history",
                    color = MaterialTheme.colorScheme.primary,
                    style = MaterialTheme.typography.labelSmall
                )
            }
            if (loading) LinearProgressIndicator(Modifier.fillMaxWidth())

            if (currentUrl.isBlank()) {
                Column(
                    Modifier
                        .fillMaxSize()
                        .padding(top = 20.dp)
                        .background(Color(home.background.toInt()))
                        .padding(20.dp),
                    horizontalAlignment = Alignment.CenterHorizontally
                ) {
                    Text(
                        home.title,
                        style = MaterialTheme.typography.headlineMedium,
                        color = Color(accent.toInt()),
                        fontWeight = FontWeight.Bold
                    )
                    Spacer(Modifier.height(8.dp))
                    Text(home.subtitle, color = Color(accent.toInt()))
                    Spacer(Modifier.height(24.dp))
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        FilledTonalButton(onClick = { dialog = "bookmarks" }) {
                            Icon(Icons.Default.Bookmarks, null)
                            Spacer(Modifier.width(4.dp))
                            Text("Bookmarks")
                        }
                        FilledTonalButton(onClick = { dialog = "history" }) {
                            Icon(Icons.Default.History, null)
                            Spacer(Modifier.width(4.dp))
                            Text("History")
                        }
                    }
                    Spacer(Modifier.height(10.dp))
                    Text("Homepage is configured in res/xml/homepage.xml", style = MaterialTheme.typography.labelSmall)
                }
            } else {
                Text(
                    pageTitle,
                    style = MaterialTheme.typography.labelLarge,
                    maxLines = 1,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier.padding(start = 4.dp, bottom = 5.dp)
                )
                val density = LocalDensity.current
                BoxWithConstraints(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth()
                ) {
                    val viewportWidth = with(density) { maxWidth.roundToPx().coerceAtLeast(1) }
                    val renderedPage by produceState<Bitmap?>(
                        initialValue = null,
                        key1 = pageHtml,
                        key2 = viewportWidth
                    ) {
                        value = if (pageHtml.isBlank()) null else withContext(Dispatchers.Default) {
                            val h = runCatching {
                                measureHeight(pageHtml, viewportWidth).coerceIn(1, 8192)
                            }.getOrDefault(2048)
                            runCatching { render(pageHtml, viewportWidth, h) }.getOrNull()
                        }
                    }
                    val scrollState = rememberScrollState()
                    if (renderedPage != null) {
                        val imageHeight = with(density) {
                            (renderedPage!!.height.toFloat() / density.density).dp
                        }
                        Column(
                            Modifier
                                .fillMaxSize()
                                .verticalScroll(scrollState)
                                .pointerInput(pageHtml, viewportWidth) {
                                    detectTapGestures { offset ->
                                        val cssScale = density.density.coerceAtLeast(1f)
                                        dispatchTap(
                                            offset.x / cssScale,
                                            (offset.y + scrollState.value) / cssScale
                                        )
                                    }
                                }
                        ) {
                            Image(
                                bitmap = renderedPage!!.asImageBitmap(),
                                contentDescription = "Rendered webpage",
                                contentScale = ContentScale.FillBounds,
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .height(imageHeight)
                            )
                            pageImages.forEachIndexed { index, bitmap ->
                                Image(
                                    bitmap = bitmap.asImageBitmap(),
                                    contentDescription = "Page image ${index + 1}",
                                    contentScale = ContentScale.Fit,
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .wrapContentHeight()
                                )
                            }
                        }
                    } else if (pageHtml.isNotBlank()) {
                        Column(Modifier.padding(16.dp)) {
                            Text(
                                if (nativeEngineError == null) {
                                    "Unable to render this page with the native engine."
                                } else {
                                    "Unable to start the native engine."
                                }
                            )
                            nativeEngineError?.let {
                                Text(it, style = MaterialTheme.typography.bodySmall)
                            }
                        }
                    }
                }
            }
        }
    }

    if (dialog.isNotEmpty()) {
        AlertDialog(
            onDismissRequest = { dialog = "" },
            title = {
                Text(
                    when (dialog) {
                        "tabs" -> "Tabs (${tabs.size})"
                        "bookmarks" -> "Bookmarks"
                        "history" -> "History"
                        "downloads" -> "Downloads"
                        else -> "Settings & Privacy"
                    }
                )
            },
            text = {
                when (dialog) {
                    "tabs" -> LazyColumn(Modifier.heightIn(max = 360.dp)) {
                        items(tabs, key = { it.id }) { tab ->
                            Row(
                                Modifier
                                    .fillMaxWidth()
                                    .clickable {
                                        selectTab(tab)
                                        dialog = ""
                                    }
                                    .padding(vertical = 8.dp),
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                Text(tab.title, Modifier.weight(1f), maxLines = 1)
                                TextButton(onClick = {
                                    if (tabs.size > 1) {
                                        tabs = tabs.filterNot { it.id == tab.id }
                                        if (activeId == tab.id) selectTab(tabs.first())
                                    } else {
                                        tabs = listOf(TabState(nextId++))
                                        activeId = tabs.first().id
                                        navToken++
                                        currentUrl = ""
                                        address = ""
                                        pageTitle = home.title
                                        pageHtml = ""
                                        pageImages = emptyList()
                                    }
                                }) { Text("Close") }
                            }
                        }
                        item {
                            TextButton(onClick = {
                                addTab()
                                dialog = ""
                            }) { Text("+ New tab") }
                        }
                    }

                    "bookmarks", "history" -> {
                        val entries = if (dialog == "bookmarks") bookmarks else history
                        LazyColumn(Modifier.heightIn(max = 360.dp)) {
                            if (entries.isEmpty()) item { Text("Nothing saved yet.") }
                            items(entries) { item ->
                                Row(
                                    Modifier
                                        .fillMaxWidth()
                                        .clickable {
                                            dialog = ""
                                            navigate(item)
                                        }
                                        .padding(vertical = 7.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Text(item, Modifier.weight(1f), maxLines = 2, style = MaterialTheme.typography.bodySmall)
                                    if (dialog == "bookmarks") {
                                        TextButton(onClick = { saveBookmarks(bookmarks - item) }) { Text("Remove") }
                                    }
                                }
                            }
                        }
                    }

                    "downloads" -> {
                        Column(Modifier.heightIn(max = 460.dp)) {
                            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                                Text("${downloadEntries.size} items", Modifier.weight(1f), style = MaterialTheme.typography.labelMedium)
                                if (currentUrl.isNotBlank()) {
                                    TextButton(onClick = { downloadCurrent() }) { Text("Download page") }
                                }
                                TextButton(onClick = { refreshDownloads() }) {
                                    Icon(Icons.Default.Refresh, null)
                                    Text("Refresh")
                                }
                            }
                            if (downloadEntries.isEmpty()) {
                                Column(
                                    Modifier
                                        .fillMaxWidth()
                                        .padding(vertical = 32.dp),
                                    horizontalAlignment = Alignment.CenterHorizontally
                                ) {
                                    Icon(
                                        Icons.Default.DownloadForOffline,
                                        null,
                                        Modifier.size(42.dp),
                                        tint = MaterialTheme.colorScheme.onSurfaceVariant
                                    )
                                    Spacer(Modifier.height(8.dp))
                                    Text("No downloads yet", style = MaterialTheme.typography.titleMedium)
                                    Text(
                                        "Files you download will appear here.",
                                        style = MaterialTheme.typography.bodySmall,
                                        color = MaterialTheme.colorScheme.onSurfaceVariant
                                    )
                                }
                            } else {
                                LazyColumn {
                                    items(downloadEntries, key = { it.id }) { entry ->
                                        val statusText = when (entry.status) {
                                            DownloadManager.STATUS_PENDING -> "Queued"
                                            DownloadManager.STATUS_RUNNING -> "Downloading"
                                            DownloadManager.STATUS_PAUSED -> "Paused"
                                            DownloadManager.STATUS_SUCCESSFUL -> "Completed"
                                            DownloadManager.STATUS_FAILED -> "Failed"
                                            else -> "Unknown"
                                        }
                                        val progress = if (entry.total > 0) {
                                            (entry.downloaded.toFloat() / entry.total.toFloat()).coerceIn(0f, 1f)
                                        } else 0f
                                        Column(
                                            Modifier
                                                .fillMaxWidth()
                                                .padding(vertical = 10.dp)
                                        ) {
                                            Row(verticalAlignment = Alignment.CenterVertically) {
                                                Icon(
                                                    if (entry.status == DownloadManager.STATUS_SUCCESSFUL) Icons.Default.InsertDriveFile
                                                    else Icons.Default.Downloading,
                                                    null,
                                                    tint = MaterialTheme.colorScheme.primary
                                                )
                                                Spacer(Modifier.width(10.dp))
                                                Column(Modifier.weight(1f)) {
                                                    Text(entry.title, maxLines = 1, style = MaterialTheme.typography.titleSmall)
                                                    Text(
                                                        statusText,
                                                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                                                        style = MaterialTheme.typography.labelSmall
                                                    )
                                                }
                                                if (entry.status == DownloadManager.STATUS_SUCCESSFUL && !entry.localUri.isNullOrBlank()) {
                                                    IconButton(onClick = {
                                                        runCatching {
                                                            val uri = Uri.parse(entry.localUri)
                                                            val mime = context.contentResolver.getType(uri) ?: "*/*"
                                                            context.startActivity(
                                                                Intent(Intent.ACTION_VIEW)
                                                                    .setDataAndType(uri, mime)
                                                                    .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                                                            )
                                                        }.onFailure {
                                                            android.widget.Toast.makeText(
                                                                context,
                                                                "No app can open this file",
                                                                android.widget.Toast.LENGTH_SHORT
                                                            ).show()
                                                        }
                                                    }) { Icon(Icons.Default.OpenInNew, "Open file") }
                                                }
                                                IconButton(onClick = {
                                                    (context.getSystemService(Context.DOWNLOAD_SERVICE) as DownloadManager)
                                                        .remove(entry.id)
                                                    refreshDownloads()
                                                }) { Icon(Icons.Default.DeleteOutline, "Remove download") }
                                            }
                                            if (entry.status == DownloadManager.STATUS_RUNNING ||
                                                entry.status == DownloadManager.STATUS_PENDING ||
                                                entry.status == DownloadManager.STATUS_PAUSED
                                            ) {
                                                LinearProgressIndicator(
                                                    progress = { progress },
                                                    modifier = Modifier
                                                        .fillMaxWidth()
                                                        .padding(start = 34.dp, top = 8.dp)
                                                )
                                            }
                                            val sizeLabel = if (entry.total > 0) {
                                                "${android.text.format.Formatter.formatShortFileSize(context, entry.downloaded)} / ${android.text.format.Formatter.formatShortFileSize(context, entry.total)}"
                                            } else if (entry.downloaded > 0) {
                                                android.text.format.Formatter.formatShortFileSize(context, entry.downloaded)
                                            } else "Size unknown"
                                            Text(
                                                sizeLabel,
                                                Modifier.padding(start = 34.dp, top = 3.dp),
                                                style = MaterialTheme.typography.labelSmall,
                                                color = MaterialTheme.colorScheme.onSurfaceVariant
                                            )
                                            HorizontalDivider()
                                        }
                                    }
                                }
                            }
                        }
                    }

                    else -> Column(
                        Modifier
                            .heightIn(max = 420.dp)
                            .verticalScroll(rememberScrollState())
                    ) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text("Dark theme", Modifier.weight(1f))
                            Switch(checked = darkMode, onCheckedChange = onDarkModeChange)
                        }
                        Text("Homepage accent color", style = MaterialTheme.typography.titleSmall)
                        val colors = listOf(0xFF3867D6L, 0xFF00897BL, 0xFF8E44ADL, 0xFFE67E22L, 0xFFC0392BL, 0xFF263238L)
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            colors.forEach { color ->
                                Surface(
                                    Modifier
                                        .size(34.dp)
                                        .clickable { onAccentChange(color) },
                                    shape = RoundedCornerShape(50),
                                    color = Color(color),
                                    border = if (accent == color) {
                                        androidx.compose.foundation.BorderStroke(3.dp, MaterialTheme.colorScheme.onSurface)
                                    } else null
                                ) {}
                            }
                        }
                        Spacer(Modifier.height(12.dp))
                        Text("Privacy", style = MaterialTheme.typography.titleSmall)
                        Text(
                            "Private browsing prevents new pages from being added to local history. Bookmarks remain available.",
                            style = MaterialTheme.typography.bodySmall
                        )
                        TextButton(onClick = {
                            saveHistory(emptyList())
                            runCatching { context.cacheDir.deleteRecursively() }
                            android.widget.Toast.makeText(
                                context,
                                "History and app cache cleared",
                                android.widget.Toast.LENGTH_SHORT
                            ).show()
                        }) { Text("Clear history & cache") }
                        Text("Downloads are saved in the device Downloads folder.", style = MaterialTheme.typography.bodySmall)
                        Text(
                            "JavaScript runtime: ${if (jsAvailable) "available" else "not available"}",
                            style = MaterialTheme.typography.labelSmall
                        )
                    }
                }
            },
            confirmButton = { TextButton(onClick = { dialog = "" }) { Text("Done") } }
        )
    }
}

private suspend fun fetchTextResource(rawUrl: String, limit: Int): String = withContext(Dispatchers.IO) {
    val connection = (URL(rawUrl).openConnection() as HttpURLConnection).apply {
        connectTimeout = 10000
        readTimeout = 15000
        instanceFollowRedirects = true
        setRequestProperty("User-Agent", "LITE-Browser/0.1.0")
        setRequestProperty("Accept", "text/html,application/xhtml+xml,text/css,*/*")
    }
    try {
        connection.inputStream.bufferedReader(Charsets.UTF_8).use { reader ->
            val out = StringBuilder()
            val buffer = CharArray(8192)
            var total = 0
            while (true) {
                val n = reader.read(buffer)
                if (n < 0) break
                total += n
                if (total > limit) break
                out.append(buffer, 0, n)
            }
            out.toString()
        }
    } finally {
        connection.disconnect()
    }
}

private suspend fun inlineExternalStylesheets(html: String, baseUrl: String): String {
    val links = Regex("(?is)<link\\b(?=[^>]*\\brel\\s*=\\s*['\"]?stylesheet['\"]?)[^>]*>")
        .findAll(html).toList().take(12)
    if (links.isEmpty()) return html
    var result = html
    for (match in links) {
        val href = Regex("(?is)\\bhref\\s*=\\s*(['\"])(.*?)\\1")
            .find(match.value)?.groupValues?.get(2) ?: continue
        val css = runCatching {
            fetchTextResource(URL(URL(baseUrl), href).toString(), 512 * 1024)
        }.getOrNull() ?: continue
        val safeCss = css.replace("</style", "<\\/style", ignoreCase = true)
        result = result.replaceFirst(match.value, "<style>\n$safeCss\n</style>")
    }
    return result
}

private suspend fun loadPageImages(html: String, baseUrl: String): List<Bitmap> {
    val urls = Regex("(?is)<img\\b[^>]*?src\\s*=\\s*['\"]([^'\"]+)['\"]")
        .findAll(html).map { it.groupValues[1] }.distinct().take(8).toList()
    var decodedPixelBudget = 4_000_000L
    return urls.mapNotNull { raw ->
        runCatching {
            if (decodedPixelBudget <= 0L) return@runCatching null
            val url = URL(URL(baseUrl), raw)
            withContext(Dispatchers.IO) {
                val connection = url.openConnection().apply {
                    connectTimeout = 6000
                    readTimeout = 8000
                    setRequestProperty("User-Agent", "LITE-Browser/0.1.0")
                }
                connection.getInputStream().use { input ->
                    val out = java.io.ByteArrayOutputStream()
                    val buffer = ByteArray(8192)
                    var total = 0
                    while (true) {
                        val n = input.read(buffer)
                        if (n < 0) break
                        if (n == 0) continue
                        total += n
                        if (total > 5 * 1024 * 1024) throw java.io.IOException("Image exceeds memory limit")
                        out.write(buffer, 0, n)
                    }
                    val bytes = out.toByteArray()
                    val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
                    BitmapFactory.decodeByteArray(bytes, 0, bytes.size, bounds)
                    if (bounds.outWidth <= 0 || bounds.outHeight <= 0) return@use null
                    val budget = decodedPixelBudget.coerceAtMost(1_500_000L)
                    var sample = 1
                    while ((bounds.outWidth.toLong() / sample) * (bounds.outHeight.toLong() / sample) > budget) {
                        sample *= 2
                    }
                    val options = BitmapFactory.Options().apply { inSampleSize = sample }
                    val bitmap = BitmapFactory.decodeByteArray(bytes, 0, bytes.size, options)
                    if (bitmap != null) decodedPixelBudget -= bitmap.width.toLong() * bitmap.height.toLong()
                    bitmap
                }
            }
        }.getOrNull()
    }
}
