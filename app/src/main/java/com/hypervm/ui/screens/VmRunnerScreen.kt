package com.hypervm.ui.screens

import android.annotation.SuppressLint
import android.app.Activity
import android.content.pm.ActivityInfo
import android.net.Uri
import android.view.SurfaceHolder
import android.view.SurfaceView
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ArrowBack
import androidx.compose.material.icons.rounded.CameraAlt
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.Description
import androidx.compose.material.icons.rounded.FileUpload
import androidx.compose.material.icons.rounded.Home
import androidx.compose.material.icons.rounded.PhoneAndroid
import androidx.compose.material.icons.rounded.PictureInPictureAlt
import androidx.compose.material.icons.rounded.PowerSettingsNew
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.ScreenLockRotation
import androidx.compose.material.icons.rounded.Share
import androidx.compose.material.icons.rounded.ViewCarousel
import androidx.compose.material.icons.rounded.WarningAmber
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import com.hypervm.R
import com.hypervm.core.BootLogParser
import com.hypervm.core.LogSeverity
import com.hypervm.core.NativeEngine
import com.hypervm.model.VmInstance
import com.hypervm.model.VmSettings
import com.hypervm.ui.theme.HyperAmber
import com.hypervm.ui.theme.HyperBlue
import com.hypervm.ui.theme.HyperBlueGradient
import com.hypervm.ui.theme.HyperCyan
import com.hypervm.ui.theme.HyperGreen
import com.hypervm.ui.theme.HyperRed
import com.hypervm.ui.theme.HyperTagBadge
import com.hypervm.ui.theme.str
import kotlin.math.roundToInt

private const val LINUX_KEY_BACK = 158
private const val LINUX_KEY_HOME = 172
private const val LINUX_KEY_APPSELECT = 580

@SuppressLint("ClickableViewAccessibility")
@Composable
fun VmRunnerScreen(
    vm: VmInstance,
    settings: VmSettings,
    guestFramesReady: Boolean,
    vmUptimeSec: Long,
    showBootErrorBanner: Boolean,
    bootLogPath: String,
    bootLogText: String,
    onRefreshBootLog: () -> Unit,
    onCopyBootLogToast: () -> Unit,
    onShareBootLog: () -> Unit,
    onCaptureScreenshot: () -> Unit,
    onPushOrInstallUri: (Uri) -> Unit,
    onFloatingWindow: () -> Unit,
    onPowerOff: () -> Unit
) {
    val context = LocalContext.current
    val clipboard = LocalClipboardManager.current

    var sidebarOpen by remember { mutableStateOf(false) }
    var logViewerOpen by remember { mutableStateOf(false) }
    var rotationLocked by remember { mutableStateOf(false) }
    var ballX by remember { mutableFloatStateOf(24f) }
    var ballY by remember { mutableFloatStateOf(320f) }

    val fileOrApkLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) {
            onPushOrInstallUri(uri)
            sidebarOpen = false
        }
    }

    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(Color(0xFF06080D))
    ) {
        // Fullscreen Hardware-Accelerated Guest SurfaceView
        AndroidView(
            modifier = Modifier.fillMaxSize(),
            factory = { ctx ->
                SurfaceView(ctx).apply {
                    holder.addCallback(object : SurfaceHolder.Callback {
                        override fun surfaceCreated(holder: SurfaceHolder) {
                            NativeEngine.nativeAttachSurface(holder.surface)
                        }

                        override fun surfaceChanged(
                            holder: SurfaceHolder,
                            format: Int,
                            width: Int,
                            height: Int
                        ) {
                            NativeEngine.nativeAttachSurface(holder.surface)
                        }

                        override fun surfaceDestroyed(holder: SurfaceHolder) {
                            NativeEngine.nativeDetachSurface()
                        }
                    })
                    setOnTouchListener { v, ev ->
                        val action = ev.actionMasked
                        val idx = ev.actionIndex
                        val w = v.width.coerceAtLeast(1)
                        val h = v.height.coerceAtLeast(1)
                        val tx = ((ev.getX(idx) / w) * settings.resolution.width).toInt()
                        val ty = ((ev.getY(idx) / h) * settings.resolution.height).toInt()
                        val pressure = (ev.getPressure(idx) * 100f).toInt().coerceIn(1, 255)
                        NativeEngine.nativeSendTouch(action, ev.getPointerId(idx), tx, ty, pressure)
                        true
                    }
                }
            }
        )

        // Sleek HyperOS Booting HUD overlay while waiting for guest first frame
        AnimatedVisibility(
            visible = !guestFramesReady && !logViewerOpen,
            enter = fadeIn(),
            exit = fadeOut(),
            modifier = Modifier.align(Alignment.Center)
        ) {
            Column(
                modifier = Modifier
                    .padding(horizontal = 28.dp)
                    .fillMaxWidth(),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(16.dp)
            ) {
                Box(
                    modifier = Modifier
                        .size(76.dp)
                        .clip(RoundedCornerShape(24.dp))
                        .background(HyperBlueGradient),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = Icons.Rounded.PhoneAndroid,
                        contentDescription = null,
                        tint = Color.White,
                        modifier = Modifier.size(38.dp)
                    )
                }

                Text(
                    text = vm.name,
                    style = MaterialTheme.typography.headlineMedium,
                    color = Color.White
                )

                Row(
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    HyperTagBadge(text = vm.androidVersion, color = HyperCyan)
                    HyperTagBadge(
                        text = "${settings.resolution.width}×${settings.resolution.height} • ${settings.targetFps} FPS",
                        color = HyperBlue
                    )
                }

                CircularProgressIndicator(
                    modifier = Modifier.size(30.dp),
                    color = HyperBlue,
                    strokeWidth = 3.dp
                )

                Text(
                    text = str(R.string.vm_booting_hint),
                    style = MaterialTheme.typography.titleMedium,
                    color = Color.White,
                    textAlign = TextAlign.Center
                )
                Text(
                    text = str(R.string.vm_booting_sub, vmUptimeSec.toInt()),
                    style = MaterialTheme.typography.bodyMedium,
                    color = Color(0xFF9AA3BA),
                    textAlign = TextAlign.Center
                )

                Surface(
                    shape = RoundedCornerShape(14.dp),
                    color = Color(0x22FFFFFF),
                    border = BorderStroke(1.dp, Color(0x33FFFFFF)),
                    onClick = {
                        onRefreshBootLog()
                        logViewerOpen = true
                    }
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 14.dp, vertical = 9.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(6.dp)
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Description,
                            contentDescription = null,
                            tint = Color.White,
                            modifier = Modifier.size(16.dp)
                        )
                        Text(
                            text = str(R.string.sidebar_view_boot_log),
                            style = MaterialTheme.typography.labelLarge,
                            color = Color.White
                        )
                    }
                }
            }
        }

        // Alert Banner shown automatically if boot exceeds 45s without frames or exits unexpectedly
        if (showBootErrorBanner && !logViewerOpen) {
            Surface(
                modifier = Modifier
                    .align(Alignment.BottomCenter)
                    .navigationBarsPadding()
                    .fillMaxWidth()
                    .padding(16.dp),
                shape = RoundedCornerShape(24.dp),
                color = Color(0xF2121622),
                border = BorderStroke(1.dp, HyperAmber.copy(alpha = 0.65f))
            ) {
                Column(
                    modifier = Modifier.padding(18.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(
                            imageVector = Icons.Rounded.WarningAmber,
                            contentDescription = null,
                            tint = HyperAmber
                        )
                        Spacer(modifier = Modifier.width(8.dp))
                        Text(
                            text = str(R.string.boot_stuck_title),
                            style = MaterialTheme.typography.titleMedium,
                            color = Color.White,
                            fontWeight = FontWeight.SemiBold
                        )
                    }
                    Text(
                        text = if (!NativeEngine.isLoaded && !NativeEngine.loadError.isNullOrBlank()) {
                            "${str(R.string.boot_stuck_desc)}\n[Native: ${NativeEngine.loadError}]"
                        } else {
                            str(R.string.boot_stuck_desc)
                        },
                        style = MaterialTheme.typography.bodyMedium,
                        color = Color(0xFFC4C9D9)
                    )
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                    ) {
                        OutlinedButton(
                            onClick = {
                                onRefreshBootLog()
                                logViewerOpen = true
                            },
                            modifier = Modifier.weight(1f),
                            shape = RoundedCornerShape(14.dp),
                            border = BorderStroke(1.dp, Color(0x44FFFFFF))
                        ) {
                            Text(str(R.string.sidebar_view_boot_log), color = Color.White)
                        }
                        Button(
                            onClick = onShareBootLog,
                            modifier = Modifier.weight(1f),
                            shape = RoundedCornerShape(14.dp),
                            colors = ButtonDefaults.buttonColors(containerColor = HyperBlue)
                        ) {
                            Text(str(R.string.btn_export_error_log))
                        }
                    }
                }
            }
        }

        // Movable HyperOS Game Turbo Floating Ball
        if (!sidebarOpen && !logViewerOpen) {
            Surface(
                modifier = Modifier
                    .offset { IntOffset(ballX.roundToInt(), ballY.roundToInt()) }
                    .alpha(settings.floatingBallOpacity)
                    .size(54.dp)
                    .pointerInput(Unit) {
                        detectDragGestures { change, dragAmount ->
                            change.consume()
                            ballX = (ballX + dragAmount.x).coerceAtLeast(0f)
                            ballY = (ballY + dragAmount.y).coerceAtLeast(60f)
                        }
                    },
                shape = CircleShape,
                color = Color.Transparent,
                border = BorderStroke(1.5.dp, Color(0x88FFFFFF)),
                onClick = { sidebarOpen = true }
            ) {
                Box(
                    modifier = Modifier
                        .fillMaxSize()
                        .background(
                            Brush.linearGradient(listOf(Color(0xEB2962FF), Color(0xDD06B6D4)))
                        ),
                    contentAlignment = Alignment.Center
                ) {
                    Text(
                        text = "HV",
                        color = Color.White,
                        fontWeight = FontWeight.Bold,
                        fontSize = 15.sp
                    )
                }
            }
        }

        // Glassmorphism Game Turbo Sidebar
        AnimatedVisibility(
            visible = sidebarOpen,
            enter = fadeIn() + slideInHorizontally(initialOffsetX = { -it }),
            exit = fadeOut() + slideOutHorizontally(targetOffsetX = { -it })
        ) {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .background(Color(0x77000000))
                    .clickable { sidebarOpen = false }
            ) {
                Surface(
                    modifier = Modifier
                        .width(304.dp)
                        .fillMaxHeight()
                        .statusBarsPadding()
                        .navigationBarsPadding()
                        .padding(14.dp)
                        .clickable(enabled = false) {},
                    shape = RoundedCornerShape(28.dp),
                    color = Color(0xF010141F),
                    border = BorderStroke(1.dp, Color(0x2EFFFFFF))
                ) {
                    Column(
                        modifier = Modifier
                            .fillMaxSize()
                            .padding(18.dp),
                        verticalArrangement = Arrangement.spacedBy(12.dp)
                    ) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Column(modifier = Modifier.weight(1f)) {
                                Text(
                                    text = str(R.string.sidebar_title),
                                    style = MaterialTheme.typography.titleLarge,
                                    color = Color.White
                                )
                                Text(
                                    text = "${vm.name} • ${settings.cpuCores} CPU • ${settings.ramMb / 1024f}GB",
                                    style = MaterialTheme.typography.bodyMedium,
                                    color = Color(0xFF9AA3BA),
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis
                                )
                            }
                            IconButton(onClick = { sidebarOpen = false }) {
                                Icon(Icons.Rounded.Close, contentDescription = null, tint = Color.White)
                            }
                        }

                        // Virtual Android Navigation Bar
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            NavQuickButton(
                                icon = Icons.Rounded.ArrowBack,
                                label = str(R.string.sidebar_nav_back),
                                modifier = Modifier.weight(1f),
                                onClick = {
                                    NativeEngine.nativeSendKey(LINUX_KEY_BACK, true)
                                    NativeEngine.nativeSendKey(LINUX_KEY_BACK, false)
                                }
                            )
                            NavQuickButton(
                                icon = Icons.Rounded.Home,
                                label = str(R.string.sidebar_nav_home),
                                modifier = Modifier.weight(1f),
                                onClick = {
                                    NativeEngine.nativeSendKey(LINUX_KEY_HOME, true)
                                    NativeEngine.nativeSendKey(LINUX_KEY_HOME, false)
                                }
                            )
                            NavQuickButton(
                                icon = Icons.Rounded.ViewCarousel,
                                label = str(R.string.sidebar_nav_recents),
                                modifier = Modifier.weight(1f),
                                onClick = {
                                    NativeEngine.nativeSendKey(LINUX_KEY_APPSELECT, true)
                                    NativeEngine.nativeSendKey(LINUX_KEY_APPSELECT, false)
                                }
                            )
                        }

                        // Quick tool tiles
                        SidebarToolItem(
                            icon = Icons.Rounded.Description,
                            accent = HyperCyan,
                            label = str(R.string.sidebar_view_boot_log),
                            onClick = {
                                sidebarOpen = false
                                onRefreshBootLog()
                                logViewerOpen = true
                            }
                        )

                        SidebarToolItem(
                            icon = Icons.Rounded.CameraAlt,
                            accent = HyperBlue,
                            label = str(R.string.sidebar_screenshot),
                            onClick = {
                                onCaptureScreenshot()
                                sidebarOpen = false
                            }
                        )

                        SidebarToolItem(
                            icon = Icons.Rounded.FileUpload,
                            accent = HyperGreen,
                            label = str(R.string.sidebar_install_apk),
                            onClick = { fileOrApkLauncher.launch(arrayOf("*/*")) }
                        )

                        SidebarToolItem(
                            icon = Icons.Rounded.ScreenLockRotation,
                            accent = HyperAmber,
                            label = str(
                                if (rotationLocked) R.string.sidebar_unlock_rotation else R.string.sidebar_lock_rotation
                            ),
                            onClick = {
                                rotationLocked = !rotationLocked
                                (context as? Activity)?.requestedOrientation = if (rotationLocked) {
                                    ActivityInfo.SCREEN_ORIENTATION_LOCKED
                                } else {
                                    ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
                                }
                            }
                        )

                        SidebarToolItem(
                            icon = Icons.Rounded.PictureInPictureAlt,
                            accent = HyperBlue,
                            label = str(R.string.sidebar_floating_mode),
                            onClick = {
                                sidebarOpen = false
                                onFloatingWindow()
                            }
                        )

                        Spacer(modifier = Modifier.weight(1f))

                        Button(
                            onClick = onPowerOff,
                            modifier = Modifier
                                .fillMaxWidth()
                                .height(48.dp),
                            shape = RoundedCornerShape(16.dp),
                            colors = ButtonDefaults.buttonColors(containerColor = HyperRed)
                        ) {
                            Icon(Icons.Rounded.PowerSettingsNew, contentDescription = null)
                            Spacer(modifier = Modifier.width(8.dp))
                            Text(str(R.string.sidebar_power_off))
                        }
                    }
                }
            }
        }

        // Terminal-style In-App Boot Debug Log Viewer Overlay
        if (logViewerOpen) {
            val scrollState = rememberScrollState()
            val displayLog = bootLogText.ifBlank { str(R.string.msg_log_empty) }
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .background(Color(0xE607090E))
                    .statusBarsPadding()
                    .navigationBarsPadding()
                    .padding(16.dp)
            ) {
                Surface(
                    modifier = Modifier.fillMaxSize(),
                    shape = RoundedCornerShape(26.dp),
                    color = Color(0xFF10141F),
                    border = BorderStroke(1.dp, Color(0x2EFFFFFF))
                ) {
                    Column(
                        modifier = Modifier
                            .fillMaxSize()
                            .padding(18.dp),
                        verticalArrangement = Arrangement.spacedBy(12.dp)
                    ) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Column(modifier = Modifier.weight(1f)) {
                                Text(
                                    text = str(R.string.boot_log_title),
                                    style = MaterialTheme.typography.titleLarge,
                                    color = Color.White
                                )
                                if (bootLogPath.isNotBlank()) {
                                    Text(
                                        text = bootLogPath,
                                        style = MaterialTheme.typography.bodyMedium,
                                        color = Color(0xFF9AA3BA),
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis
                                    )
                                }
                            }
                            IconButton(onClick = onRefreshBootLog) {
                                Icon(Icons.Rounded.Refresh, contentDescription = str(R.string.btn_refresh_log), tint = HyperCyan)
                            }
                            IconButton(onClick = { logViewerOpen = false }) {
                                Icon(Icons.Rounded.Close, contentDescription = null, tint = Color.White)
                            }
                        }

                        val parsedSummary = remember(bootLogText, bootLogPath) {
                            BootLogParser.parseBootLog(
                                bootLogText,
                                bootLogPath.substringAfterLast('/', "boot_vm_latest.log")
                            )
                        }
                        if (bootLogText.isNotBlank()) {
                            Surface(
                                modifier = Modifier.fillMaxWidth(),
                                shape = RoundedCornerShape(14.dp),
                                color = Color(0xFF171C2B),
                                border = BorderStroke(
                                    1.dp,
                                    if (parsedSummary.primaryFinding != null) HyperRed.copy(alpha = 0.55f)
                                    else Color(0x28FFFFFF)
                                )
                            ) {
                                Column(
                                    modifier = Modifier.padding(12.dp),
                                    verticalArrangement = Arrangement.spacedBy(6.dp)
                                ) {
                                    Text(
                                        text = str(
                                            R.string.boot_log_summary_counts,
                                            parsedSummary.totalLines,
                                            parsedSummary.fatalCount,
                                            parsedSummary.errorCount,
                                            parsedSummary.warningCount
                                        ),
                                        style = MaterialTheme.typography.labelLarge,
                                        color = HyperCyan
                                    )
                                    parsedSummary.primaryFinding?.let { pf ->
                                        Text(
                                            text = "L${pf.lineNumber}: ${pf.title}",
                                            style = MaterialTheme.typography.bodyMedium,
                                            fontWeight = FontWeight.SemiBold,
                                            color = if (pf.severity == LogSeverity.FATAL) HyperRed else HyperAmber
                                        )
                                        Surface(
                                            modifier = Modifier.fillMaxWidth(),
                                            shape = RoundedCornerShape(8.dp),
                                            color = HyperRed.copy(alpha = 0.16f),
                                            border = BorderStroke(1.dp, HyperRed.copy(alpha = 0.45f))
                                        ) {
                                            Text(
                                                text = pf.lineText.trim(),
                                                fontFamily = FontFamily.Monospace,
                                                fontSize = 11.sp,
                                                color = Color.White,
                                                modifier = Modifier.padding(8.dp)
                                            )
                                        }
                                        Text(
                                            text = pf.remediation,
                                            style = MaterialTheme.typography.bodySmall,
                                            color = Color(0xFFB6C2DC)
                                        )
                                    }
                                }
                            }
                        }

                        Surface(
                            modifier = Modifier
                                .weight(1f)
                                .fillMaxWidth(),
                            shape = RoundedCornerShape(16.dp),
                            color = Color(0xFF07090E),
                            border = BorderStroke(1.dp, Color(0x1EFFFFFF))
                        ) {
                            SelectionContainer {
                                Text(
                                    text = displayLog,
                                    color = Color(0xFFD9E2F5),
                                    fontFamily = FontFamily.Monospace,
                                    fontSize = 11.sp,
                                    lineHeight = 16.sp,
                                    modifier = Modifier
                                        .fillMaxSize()
                                        .verticalScroll(scrollState)
                                        .padding(12.dp)
                                )
                            }
                        }

                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(10.dp)
                        ) {
                            OutlinedButton(
                                onClick = {
                                    clipboard.setText(AnnotatedString(displayLog))
                                    onCopyBootLogToast()
                                },
                                modifier = Modifier
                                    .weight(1f)
                                    .height(48.dp),
                                shape = RoundedCornerShape(16.dp),
                                border = BorderStroke(1.dp, Color(0x38FFFFFF))
                            ) {
                                Icon(Icons.Rounded.ContentCopy, contentDescription = null, tint = Color.White, modifier = Modifier.size(18.dp))
                                Spacer(modifier = Modifier.width(6.dp))
                                Text(str(R.string.btn_copy_log), color = Color.White)
                            }
                            Button(
                                onClick = onShareBootLog,
                                modifier = Modifier
                                    .weight(1f)
                                    .height(48.dp),
                                shape = RoundedCornerShape(16.dp),
                                colors = ButtonDefaults.buttonColors(containerColor = HyperBlue)
                            ) {
                                Icon(Icons.Rounded.Share, contentDescription = null, modifier = Modifier.size(18.dp))
                                Spacer(modifier = Modifier.width(6.dp))
                                Text(str(R.string.btn_share_log))
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun NavQuickButton(
    icon: ImageVector,
    label: String,
    modifier: Modifier = Modifier,
    onClick: () -> Unit
) {
    Surface(
        modifier = modifier
            .clip(RoundedCornerShape(15.dp))
            .clickable(onClick = onClick),
        color = Color(0x22FFFFFF),
        shape = RoundedCornerShape(15.dp)
    ) {
        Column(
            modifier = Modifier.padding(vertical = 10.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(4.dp)
        ) {
            Icon(icon, contentDescription = label, tint = Color.White, modifier = Modifier.size(20.dp))
            Text(
                text = label,
                style = MaterialTheme.typography.labelSmall,
                color = Color.White,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
        }
    }
}

@Composable
private fun SidebarToolItem(
    icon: ImageVector,
    accent: Color,
    label: String,
    onClick: () -> Unit
) {
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(16.dp))
            .clickable(onClick = onClick),
        color = Color(0x16FFFFFF),
        shape = RoundedCornerShape(16.dp)
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 11.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box(
                modifier = Modifier
                    .size(34.dp)
                    .clip(RoundedCornerShape(10.dp))
                    .background(accent.copy(alpha = 0.18f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(icon, contentDescription = null, tint = accent, modifier = Modifier.size(19.dp))
            }
            Spacer(modifier = Modifier.width(12.dp))
            Text(text = label, style = MaterialTheme.typography.titleMedium, color = Color.White)
        }
    }
}
