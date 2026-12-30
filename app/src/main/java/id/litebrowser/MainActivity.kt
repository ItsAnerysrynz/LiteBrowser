package id.litebrowser

import android.os.Bundle
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.Image
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.ArrowBack
import androidx.compose.material.icons.filled.ArrowForward
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Search
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.net.HttpURLConnection
import java.net.URL

class MainActivity : ComponentActivity() {
    external fun nativeExtractText(html: String): String
    external fun nativeRender(html: String, width: Int, height: Int): Bitmap
    external fun nativeHasJavaScript(): Boolean
    external fun nativeEvaluateJavaScript(source: String): String
    external fun nativeCopyBitmapPixels(bitmap: Bitmap, output: IntArray): Int
    companion object { init { System.loadLibrary("liteengine") } }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        runCatching {
            android.net.http.HttpResponseCache.install(cacheDir.resolve("http-cache"), 20L * 1024L * 1024L)
        }
        setContent {
            LiteTheme {
                BrowserScreen(::nativeExtractText, ::nativeRender, ::nativeHasJavaScript)
            }
        }
    }
}

private suspend fun loadPageImages(html: String, baseUrl: String): List<Bitmap> {
    val urls = Regex("""(?is)<img\b[^>]*?src\s*=\s*['"]([^'"]+)['"]""")
        .findAll(html).map { it.groupValues[1] }.distinct().take(12).toList()
    return urls.mapNotNull { raw ->
        runCatching {
            val url = java.net.URL(java.net.URL(baseUrl), raw)
            withContext(Dispatchers.IO) {
                val connection = url.openConnection().apply {
                    connectTimeout = 7000; readTimeout = 9000
                    setRequestProperty("User-Agent", "LITE-Browser/0.2")
                }
                connection.getInputStream().use { input ->
                    val out = java.io.ByteArrayOutputStream()
                    val buffer = ByteArray(8192)
                    var total = 0
                    while (true) {
                        val n = input.read(buffer)
                        if (n <= 0) break
                        total += n
                        if (total > 8 * 1024 * 1024) return@use null
                        out.write(buffer, 0, n)
                    }
                    val bytes = out.toByteArray()
                    BitmapFactory.decodeByteArray(bytes, 0, bytes.size)
                }
            }
        }.getOrNull()
    }
}

@Composable
private fun LiteTheme(content: @Composable () -> Unit) {
    val colorScheme = if (androidx.compose.foundation.isSystemInDarkTheme())
        dynamicDarkColorScheme(LocalContext.current) else dynamicLightColorScheme(LocalContext.current)
    MaterialTheme(colorScheme = colorScheme, content = content)
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun BrowserScreen(
    extract: (String) -> String,
    render: (String, Int, Int) -> Bitmap,
    hasJavaScript: () -> Boolean
) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var address by remember { mutableStateOf("") }
    var pageTitle by remember { mutableStateOf(context.getString(R.string.welcome)) }
    var pageText by remember { mutableStateOf(context.getString(R.string.engine_note)) }
    var loading by remember { mutableStateOf(false) }
    var currentUrl by remember { mutableStateOf("") }
    var history by remember { mutableStateOf(listOf<String>()) }
    var pageBitmap by remember { mutableStateOf<Bitmap?>(null) }
    var pageImages by remember { mutableStateOf<List<Bitmap>>(emptyList()) }
    val jsAvailable = remember { runCatching { hasJavaScript() }.getOrDefault(false) }

    fun navigate(raw: String) {
        val target = if (raw.startsWith("http://") || raw.startsWith("https://")) raw
                     else if (raw.contains(".") && !raw.contains(" ")) "https://$raw"
                     else "https://google.com" + java.net.URLEncoder.encode(raw, "UTF-8")
        address = target
        loading = true
        scope.launch {
            try {
                val html = withContext(Dispatchers.IO) {
                    val conn = (URL(target).openConnection() as HttpURLConnection).apply {
                        connectTimeout = 10000; readTimeout = 15000
                        instanceFollowRedirects = true
                        setRequestProperty("User-Agent", "LITE-Browser/0.2")
                        setRequestProperty("Accept", "text/html,application/xhtml+xml,image/webp,image/apng,*/*")
                    }
                    try { conn.inputStream.bufferedReader(Charsets.UTF_8).use { reader ->
                        val out = StringBuilder(); val buf = CharArray(8192); var total = 0
                        while (true) {
                            val n = reader.read(buf)
                            if (n <= 0 || total >= 4 * 1024 * 1024) break
                            val take = minOf(n, 4 * 1024 * 1024 - total)
                            out.append(buf, 0, take); total += take
                        }
                        out.toString()
                    } }
                    finally { conn.disconnect() }
                }
                pageText = withContext(Dispatchers.Default) { extract(html).ifBlank { "No readable text found." } }
                pageBitmap = withContext(Dispatchers.Default) { render(html, context.resources.displayMetrics.widthPixels.coerceAtLeast(320), 2400) }
                pageImages = withContext(Dispatchers.IO) { loadPageImages(html, target) }
                pageTitle = Regex("(?is)<title[^>]*>(.*?)</title>").find(html)?.groupValues?.get(1)?.trim() ?: target
                currentUrl = target
                history = history + target
            } catch (_: Exception) {
                pageBitmap = null
                pageImages = emptyList()
                pageTitle = context.getString(R.string.error)
                pageText = context.getString(R.string.error) + "\n\n" + target
            } finally { loading = false }
        }
    }

    Scaffold(
        topBar = {
            TopAppBar(
                title = { Text("LITE Browser", fontWeight = FontWeight.SemiBold) },
                actions = {
                    IconButton(onClick = { if (currentUrl.isNotBlank()) navigate(currentUrl) }) {
                        Icon(Icons.Default.Refresh, contentDescription = stringResource(R.string.refresh))
                    }
                    IconButton(onClick = { address = ""; pageTitle = context.getString(R.string.welcome); pageText = context.getString(R.string.engine_note); pageBitmap = null }) {
                        Icon(Icons.Default.Home, contentDescription = stringResource(R.string.home))
                    }
                }
            )
        },
        bottomBar = {
            NavigationBar {
                NavigationBarItem(selected = true, onClick = { }, icon = { Icon(Icons.Default.Search, null) }, label = { Text(stringResource(R.string.home)) })
                NavigationBarItem(selected = false, onClick = { if (history.isNotEmpty()) navigate(history.last()) }, icon = { Icon(Icons.Default.ArrowBack, null) }, label = { Text(stringResource(R.string.back)) })
                NavigationBarItem(selected = false, onClick = { if (history.size > 1) navigate(history[history.size - 2]) }, icon = { Icon(Icons.Default.ArrowForward, null) }, label = { Text(stringResource(R.string.forward)) })
            }
        }
    ) { padding ->
        Column(Modifier.fillMaxSize().padding(padding).padding(horizontal = 16.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(
                    value = address, onValueChange = { address = it },
                    modifier = Modifier.weight(1f), singleLine = true,
                    shape = RoundedCornerShape(28.dp),
                    placeholder = { Text(stringResource(R.string.search_hint)) },
                    leadingIcon = { Icon(Icons.Default.Search, null) },
                    keyboardOptions = KeyboardOptions(imeAction = ImeAction.Go),
                    keyboardActions = KeyboardActions(onGo = { navigate(address) })
                )
                FilledIconButton(onClick = { navigate(address) }, enabled = address.isNotBlank()) {
                    Icon(Icons.Default.ArrowForward, contentDescription = stringResource(R.string.go))
                }
            }
            Spacer(Modifier.height(16.dp))
            if (loading) LinearProgressIndicator(Modifier.fillMaxWidth())
            Text(pageTitle, style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.Bold)
            Spacer(Modifier.height(8.dp))
            Surface(color = MaterialTheme.colorScheme.secondaryContainer, shape = RoundedCornerShape(12.dp)) {
                Text(
                    stringResource(R.string.engine_note) + if (jsAvailable) " • JS runtime: enabled" else " • JS runtime: unavailable",
                    modifier = Modifier.padding(12.dp), style = MaterialTheme.typography.bodySmall
                )
            }
            Spacer(Modifier.height(12.dp))
            Column(Modifier.weight(1f).fillMaxWidth().verticalScroll(rememberScrollState())) {
                val bitmap = pageBitmap
                if (bitmap != null) {
                    Image(
                        bitmap = bitmap.asImageBitmap(),
                        contentDescription = pageTitle,
                        modifier = Modifier.fillMaxWidth().aspectRatio(bitmap.width.toFloat() / bitmap.height.toFloat()),
                        contentScale = ContentScale.FillBounds
                    )
                } else {
                    Text(pageText, style = MaterialTheme.typography.bodyMedium)
                }
                pageImages.forEachIndexed { index, image ->
                    Spacer(Modifier.height(10.dp))
                    Image(
                        bitmap = image.asImageBitmap(),
                        contentDescription = context.getString(R.string.page_image, index + 1),
                        modifier = Modifier.fillMaxWidth().heightIn(max = 360.dp),
                        contentScale = ContentScale.Fit
                    )
                }
            }
        }
    }
}
