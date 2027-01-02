package id.litebrowser

import android.app.DownloadManager
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.os.Bundle
import android.os.Environment
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.gestures.rememberTransformableState
import androidx.compose.foundation.gestures.transformable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.horizontalScroll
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
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ensureActive
import kotlin.coroutines.coroutineContext
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.xmlpull.v1.XmlPullParser
import java.net.HttpURLConnection
import java.net.URL
import kotlin.math.roundToInt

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
    external fun nativeRender(html: String, width: Int, height: Int, images: Array<Bitmap?>): Bitmap
    external fun nativeMeasureHeight(html: String, width: Int): Int
    external fun nativeHasJavaScript(): Boolean
    external fun nativeFindLinkAt(html: String, width: Int, x: Float, y: Float): String
    external fun nativeEvaluateJavaScriptForHtml(html: String, source: String): String
    external fun nativeDispatchJavaScriptEventForHtml(html: String, source: String, width: Int, x: Float, y: Float, eventType: String): String
    external fun nativeCopyBitmapPixels(bitmap: Bitmap, output: IntArray): Int

    suspend fun executePageJavaScript(
        html: String,
        baseUrl: String,
        onDomChanged: (String) -> Unit,
        onNavigate: (String) -> Unit
    ): String {
        if (nativeLoadError != null || !nativeHasJavaScript()) return html
        val scripts = Regex("(?is)<script\\b(?![^>]*\\bsrc\\s*=)[^>]*>(.*?)</script\\s*>")
            .findAll(html)
            .map { it.groupValues[1] }
            .filter { it.isNotBlank() }
            .joinToString("\n")
        if (scripts.isBlank()) return html
        return nativeEvaluateJavaScriptForHtml(html, scripts).ifBlank { html }
    }

    fun dispatchPageTap(html: String, width: Int, x: Float, y: Float): Pair<String, String> {
        if (nativeLoadError != null || !nativeHasJavaScript()) return html to nativeFindLinkAt(html, width, x, y)
        val scripts = Regex("(?is)<script\\b(?![^>]*\\bsrc\\s*=)[^>]*>(.*?)</script\\s*>")
            .findAll(html).map { it.groupValues[1] }.filter { it.isNotBlank() }.joinToString("\n")
        if (scripts.isBlank()) return html to nativeFindLinkAt(html, width, x, y)
        val changed = nativeDispatchJavaScriptEventForHtml(html, scripts, width, x, y, "click").ifBlank { html }
        return changed to nativeFindLinkAt(changed, width, x, y)
    }

    companion object {
        private val nativeLoadError: String? = runCatching {
            System.loadLibrary("liteengine")
            null
        }.getOrElse { error ->
            "${error.javaClass.simpleName}: ${error.message ?: "native library could not be loaded"}"
        }
    }

    override fun onDestroy() {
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
                    render = { html, width, height, images ->
                        if (nativeLoadError == null) nativeRender(html, width, height, images)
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
                    dispatchTap = { x, y, html, width -> dispatchPageTap(html, width, x, y) },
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
    render: (String, Int, Int, Array<Bitmap?>) -> Bitmap,
    measureHeight: (String, Int) -> Int,
    hasJavaScript: () -> Boolean,
    nativeEngineError: String?,
    executeJavaScript: suspend (String, String, (String) -> Unit, (String) -> Unit) -> String,
    dispatchTap: (Float, Float, String, Int) -> Pair<String, String>,
    darkMode: Boolean,
    accent: Long,
    onDarkModeChange: (Boolean) -> Unit,
    onAccentChange: (Long) -> Unit
) {
    val context = LocalContext.current
    val keyboard = LocalSoftwareKeyboardController.current
    val focusManager = LocalFocusManager.current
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
    var pageImages by remember { mutableStateOf<List<Bitmap?>>(emptyList()) }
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
    var desktopMode by remember { mutableStateOf(prefs.getBoolean("desktop_mode", false)) }
    var pageZoom by remember { mutableFloatStateOf(1f) }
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
        val hasWhitespace = input.any { it.isWhitespace() }
        val hasScheme = input.startsWith("http://", true) || input.startsWith("https://", true)
        val hostLike = !hasWhitespace && (
            hasScheme || input.equals("localhost", true) || input.startsWith("localhost:", true) ||
                Regex("^(?:[A-Za-z0-9-]+\\.)+[A-Za-z]{2,}(?::[0-9]{1,5})?(?:[/#?].*)?$").matches(input) ||
                Regex("^\\d{1,3}(?:\\.\\d{1,3}){3}(?::[0-9]{1,5})?(?:[/#?].*)?$").matches(input)
        )
        val target = when {
            input.startsWith("http://", true) || input.startsWith("https://", true) -> input
            hasScheme -> input
            hostLike -> "https://$input"
            else -> "https://www.google.com/search?q=" + java.net.URLEncoder.encode(input, "UTF-8")
        }
        if (!isAllowedWebUrl(target)) {
            pageTitle = "Unsupported address"
            pageText = "Only valid HTTP and HTTPS addresses are supported."
            return
        }

        keyboard?.hide()
        focusManager.clearFocus()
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
        if (!isAllowedWebUrl(url)) return
        runCatching {
            val rawName = Uri.parse(url).lastPathSegment.orEmpty()
            val fileName = rawName.replace(Regex("[^A-Za-z0-9._-]"), "_")
                .take(100).takeUnless { it.isBlank() || it == "." || it == ".." } ?: "lite-download"
            val request = DownloadManager.Request(Uri.parse(url))
                .setTitle(pageTitle)
                .setDescription("Downloading with LITE Browser")
                .setNotificationVisibility(DownloadManager.Request.VISIBILITY_VISIBLE_NOTIFY_COMPLETED)
                .setDestinationInExternalPublicDir(
                    Environment.DIRECTORY_DOWNLOADS,
                    fileName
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
                                keyboard?.hide()
                                focusManager.clearFocus()
                            })
                        )
                        FilledIconButton(
                            onClick = {
                                navigate(address)
                                addressExpanded = false
                                keyboard?.hide()
                                focusManager.clearFocus()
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
                        IconButton(onClick = {
                            desktopMode = !desktopMode
                            prefs.edit().putBoolean("desktop_mode", desktopMode).apply()
                        }) {
                            Icon(
                                if (desktopMode) Icons.Default.PhoneAndroid else Icons.Default.DesktopWindows,
                                if (desktopMode) "Switch to mobile mode" else "Switch to desktop mode"
                            )
                        }
                        IconButton(onClick = { dialog = "tabs" }) { Icon(Icons.Default.Tab, "Tabs") }
                        IconButton(onClick = { dialog = "settings" }) { Icon(Icons.Default.MoreVert, "More") }
                    }
                }
            )
        },
    ) { padding ->
        Column(
            Modifier
                .fillMaxSize()
                .padding(padding)
                .fillMaxWidth()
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
                    Modifier.fillMaxSize()
                        .background(MaterialTheme.colorScheme.background)
                        .verticalScroll(rememberScrollState())
                        .padding(horizontal = 22.dp, vertical = 28.dp),
                    horizontalAlignment = Alignment.Start
                ) {
                    Surface(shape = RoundedCornerShape(28.dp), color = MaterialTheme.colorScheme.surface,
                        tonalElevation = 2.dp, modifier = Modifier.fillMaxWidth()) {
                        Column(Modifier.padding(24.dp)) {
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                Surface(shape = RoundedCornerShape(14.dp), color = MaterialTheme.colorScheme.primaryContainer,
                                    modifier = Modifier.size(48.dp)) {
                                    Box(contentAlignment = Alignment.Center) {
                                        Icon(Icons.Default.Public, null, tint = MaterialTheme.colorScheme.onPrimaryContainer)
                                    }
                                }
                                Spacer(Modifier.width(12.dp))
                                Column {
                                    Text(home.title, style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.Bold)
                                    Text("Fast, simple, native browsing", style = MaterialTheme.typography.bodySmall,
                                        color = MaterialTheme.colorScheme.onSurfaceVariant)
                                }
                            }
                            Spacer(Modifier.height(24.dp))
                            Text("What would you like to explore?", style = MaterialTheme.typography.headlineSmall,
                                fontWeight = FontWeight.SemiBold)
                            Spacer(Modifier.height(8.dp))
                            Text(home.subtitle, style = MaterialTheme.typography.bodyMedium,
                                color = MaterialTheme.colorScheme.onSurfaceVariant)
                            Spacer(Modifier.height(22.dp))
                            OutlinedButton(onClick = { addressExpanded = true }, modifier = Modifier.fillMaxWidth(),
                                shape = RoundedCornerShape(14.dp)) {
                                Icon(Icons.Default.Search, null)
                                Spacer(Modifier.width(8.dp))
                                Text("Search or enter a website")
                            }
                        }
                    }
                    Spacer(Modifier.height(18.dp))
                    Text("Your library", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                    Spacer(Modifier.height(10.dp))
                    Row(horizontalArrangement = Arrangement.spacedBy(10.dp), modifier = Modifier.fillMaxWidth()) {
                        ElevatedCard(onClick = { dialog = "bookmarks" }, modifier = Modifier.weight(1f)) {
                            Column(Modifier.padding(16.dp)) {
                                Icon(Icons.Default.Bookmarks, null, tint = MaterialTheme.colorScheme.primary)
                                Spacer(Modifier.height(10.dp))
                                Text("Bookmarks", fontWeight = FontWeight.SemiBold)
                                Text("${bookmarks.size} saved", style = MaterialTheme.typography.bodySmall,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant)
                            }
                        }
                        ElevatedCard(onClick = { dialog = "history" }, modifier = Modifier.weight(1f)) {
                            Column(Modifier.padding(16.dp)) {
                                Icon(Icons.Default.History, null, tint = MaterialTheme.colorScheme.primary)
                                Spacer(Modifier.height(10.dp))
                                Text("History", fontWeight = FontWeight.SemiBold)
                                Text("${history.size} visited", style = MaterialTheme.typography.bodySmall,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant)
                            }
                        }
                    }
                    Spacer(Modifier.height(12.dp))
                    Row(horizontalArrangement = Arrangement.spacedBy(10.dp), modifier = Modifier.fillMaxWidth()) {
                        AssistChip(onClick = { incognito = !incognito },
                            label = { Text(if (incognito) "Private browsing on" else "Private browsing") },
                            leadingIcon = { Icon(Icons.Default.Visibility, null) })
                        AssistChip(onClick = {
                            desktopMode = !desktopMode
                            prefs.edit().putBoolean("desktop_mode", desktopMode).apply()
                        }, label = { Text(if (desktopMode) "Desktop mode" else "Mobile mode") },
                            leadingIcon = { Icon(if (desktopMode) Icons.Default.DesktopWindows else Icons.Default.PhoneAndroid, null) })
                    }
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
                    val viewportWidth = (if (desktopMode) 980.dp else maxWidth).value.roundToInt().coerceAtLeast(1)
                    val themedPageHtml = remember(pageHtml, darkMode) { applyBrowserPageTheme(pageHtml, darkMode) }
                    val renderedPage by produceState<Bitmap?>(
                        initialValue = null,
                        key1 = themedPageHtml,
                        key2 = viewportWidth,
                        key3 = pageImages
                    ) {
                        value = if (pageHtml.isBlank()) null else withContext(Dispatchers.Default) {
                            val h = runCatching {
                                measureHeight(themedPageHtml, viewportWidth).coerceIn(1, 8192)
                            }.getOrDefault(2048)
                            runCatching { render(themedPageHtml, viewportWidth, h, pageImages.toTypedArray()) }.getOrNull()
                        }
                    }
                    val scrollState = rememberScrollState()
                    val horizontalState = rememberScrollState()
                    val zoomState = rememberTransformableState { zoomChange, _, _ ->
                        pageZoom = (pageZoom * zoomChange).coerceIn(0.5f, 3f)
                    }
                    val currentZoom by rememberUpdatedState(pageZoom)
                    if (renderedPage != null) {
                        val imageHeight = renderedPage!!.height.dp * pageZoom
                        val imageWidth = viewportWidth.dp * pageZoom
                        Column(
                            Modifier
                                .fillMaxSize()
                                .transformable(zoomState)
                                .horizontalScroll(horizontalState)
                                .verticalScroll(scrollState)
                                .pointerInput(pageHtml, viewportWidth, desktopMode, currentUrl) {
                                    detectTapGestures(
                                        onDoubleTap = { pageZoom = 1f },
                                        onTap = { offset ->
                                            val cssScale = density.density.coerceAtLeast(1f) * currentZoom
                                            val (changedHtml, destination) = dispatchTap(
                                                (offset.x + horizontalState.value) / cssScale,
                                                (offset.y + scrollState.value) / cssScale,
                                                themedPageHtml,
                                                viewportWidth
                                            )
                                            if (changedHtml != pageHtml) pageHtml = changedHtml
                                            if (destination.isNotBlank()) {
                                                val resolved = runCatching {
                                                    URL(URL(currentUrl), destination).toString()
                                                }.getOrDefault(destination)
                                                navigate(resolved)
                                            }
                                        }
                                    )
                                }
                        ) {
                            Image(
                                bitmap = renderedPage!!.asImageBitmap(),
                                contentDescription = "Rendered webpage",
                                contentScale = ContentScale.FillBounds,
                                modifier = Modifier
                                    .width(imageWidth)
                                    .height(imageHeight)
                            )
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

private fun applyBrowserPageTheme(html: String, darkMode: Boolean): String {
    if (html.isBlank() || !darkMode) return html
    val style = """<style id="lite-browser-color-scheme">
        html, body { background-color: #121212 !important; color: #eeeeee !important; }
        body { color-scheme: dark; }
        a { color: #8ab4f8 !important; }
        input, textarea, select, button { background-color: #242424 !important; color: #eeeeee !important; border-color: #666666 !important; }
        </style>"""
    val headEnd = Regex("(?i)</head\\s*>")
    val match = headEnd.find(html)

    return if (match != null) {
        html.substring(0, match.range.first) +
        style +
		match.value +
		html.substring(match.range.last + 1)
    } else {
        style + html
    }
}

private fun isAllowedWebUrl(rawUrl: String): Boolean {
    return runCatching {
        val uri = java.net.URI(rawUrl).normalize()
        val scheme = uri.scheme?.lowercase()
        scheme in setOf("http", "https") &&
            !uri.host.isNullOrBlank() &&
            uri.rawUserInfo == null &&
            uri.host.length <= 253 &&
            (uri.port == -1 || uri.port in 1..65535)
    }.getOrDefault(false)
}

private suspend fun fetchResourceBytes(rawUrl: String, limit: Int, acceptedTypes: Set<String>): Pair<ByteArray, String> = withContext(Dispatchers.IO) {
    var current = URL(rawUrl)
    var redirects = 0
    while (true) {
        if (!isAllowedWebUrl(current.toString())) throw java.io.IOException("Unsupported resource URL")
        val connection = (current.openConnection() as? HttpURLConnection)
            ?: throw java.io.IOException("Unsupported connection type")
        connection.connectTimeout = 8000
        connection.readTimeout = 12000
        connection.instanceFollowRedirects = false
        connection.useCaches = false
        connection.setRequestProperty("User-Agent", "LITE-Browser/0.1.0")
        connection.setRequestProperty("Accept", acceptedTypes.joinToString(","))
        try {
            val status = connection.responseCode
            if (status in 300..399) {
                val location = connection.getHeaderField("Location")
                    ?: throw java.io.IOException("Redirect without destination")
                if (++redirects > 5) throw java.io.IOException("Too many redirects")
                val next = URL(current, location)
                if (!isAllowedWebUrl(next.toString())) throw java.io.IOException("Blocked redirect destination")
                if (current.protocol.equals("https", true) && next.protocol.equals("http", true)) {
                    throw java.io.IOException("Blocked HTTPS downgrade")
                }
                current = next
                continue
            }
            if (status !in 200..299) throw java.io.IOException("HTTP $status")
            val contentType = connection.contentType?.substringBefore(';')?.trim()?.lowercase().orEmpty()
            if (acceptedTypes.isNotEmpty() && contentType.isNotEmpty() && acceptedTypes.none { contentType == it || (it.endsWith("/*") && contentType.startsWith(it.removeSuffix("*"))) }) {
                throw java.io.IOException("Unexpected content type")
            }
            val declaredLength = connection.getHeaderField("Content-Length")?.toLongOrNull() ?: -1L
            if (declaredLength > limit) throw java.io.IOException("Resource exceeds size limit")
            val output = java.io.ByteArrayOutputStream(minOf(limit, declaredLength.coerceAtLeast(0).toInt().coerceAtLeast(8192)))
            connection.inputStream.use { input ->
                val buffer = ByteArray(8192)
                var total = 0
                while (true) {
                    coroutineContext.ensureActive()
                    val count = input.read(buffer)
                    if (count < 0) break
                    if (count == 0) continue
                    total += count
                    if (total > limit) throw java.io.IOException("Resource exceeds size limit")
                    output.write(buffer, 0, count)
                }
            }
            return@withContext output.toByteArray() to contentType
        } finally {
            connection.disconnect()
        }
    }
    @Suppress("UNREACHABLE_CODE")
    throw java.io.IOException("Unable to load resource")
}

private suspend fun fetchTextResource(rawUrl: String, limit: Int): String {
    val (bytes, _) = fetchResourceBytes(
        rawUrl,
        limit,
        setOf("text/html", "application/xhtml+xml", "text/css", "text/plain", "application/xml", "text/xml")
    )
    return bytes.toString(Charsets.UTF_8)
}

private suspend fun inlineExternalStylesheets(html: String, baseUrl: String): String {
    val links = Regex("(?is)<link\\b(?=[^>]*\\brel\\s*=\\s*['\"]?stylesheet['\"]?)[^>]*>")
        .findAll(html).toList().take(12)
    if (links.isEmpty()) return html
    var result = html
    var totalCssBytes = 0
    for (match in links) {
        val href = Regex("(?is)\\bhref\\s*=\\s*(['\"])(.*?)\\1")
            .find(match.value)?.groupValues?.get(2) ?: continue
        val resourceUrl = runCatching { URL(URL(baseUrl), href).toString() }.getOrNull() ?: continue
        if (!isAllowedWebUrl(resourceUrl)) continue
        val css = runCatching {
            fetchTextResource(resourceUrl, 256 * 1024)
        }.getOrNull() ?: continue
        totalCssBytes += css.length
        if (totalCssBytes > 1024 * 1024) break
        val safeCss = css.replace("</style", "<\\/style", ignoreCase = true)
        result = result.replaceFirst(match.value, "<style>\n$safeCss\n</style>")
    }
    return result
}

private suspend fun loadPageImages(html: String, baseUrl: String): List<Bitmap?> {
    val urls = Regex("(?is)<img\\b[^>]*?src\\s*=\\s*['\"]([^'\"]+)['\"]")
        .findAll(html).map { it.groupValues[1] }.take(8).toList()
    var decodedPixelBudget = 4_000_000L
    return urls.map { raw ->
        runCatching {
            if (decodedPixelBudget <= 0L) return@runCatching null
            val url = URL(URL(baseUrl), raw).toString()
            if (!isAllowedWebUrl(url)) return@runCatching null
            val (bytes, contentType) = fetchResourceBytes(url, 4 * 1024 * 1024, setOf("image/*"))
            if (!contentType.startsWith("image/")) return@runCatching null
            val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            BitmapFactory.decodeByteArray(bytes, 0, bytes.size, bounds)
            if (bounds.outWidth <= 0 || bounds.outHeight <= 0 || bounds.outWidth > 16384 || bounds.outHeight > 16384) return@runCatching null
            val sourcePixels = bounds.outWidth.toLong() * bounds.outHeight.toLong()
            if (sourcePixels > 100_000_000L) return@runCatching null
            val budget = decodedPixelBudget.coerceAtMost(1_000_000L)
            var sample = 1
            while ((bounds.outWidth.toLong() / sample) * (bounds.outHeight.toLong() / sample) > budget) sample *= 2
            val options = BitmapFactory.Options().apply { inSampleSize = sample }
            val bitmap = BitmapFactory.decodeByteArray(bytes, 0, bytes.size, options)
            if (bitmap != null) decodedPixelBudget -= bitmap.width.toLong() * bitmap.height.toLong()
            bitmap
        }.getOrNull()
    }
}
