package com.hypervm.ui.screens

import android.annotation.SuppressLint
import android.app.Activity
import android.content.pm.ActivityInfo
import android.net.Uri
import android.view.MotionEvent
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
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ArrowBack
import androidx.compose.material.icons.rounded.CameraAlt
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.FileUpload
import androidx.compose.material.icons.rounded.Home
import androidx.compose.material.icons.rounded.PictureInPictureAlt
import androidx.compose.material.icons.rounded.PowerSettingsNew
import androidx.compose.material.icons.rounded.ScreenLockRotation
import androidx.compose.material.icons.rounded.ViewCarousel
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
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
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import com.hypervm.R
import com.hypervm.core.NativeEngine
import com.hypervm.model.VmInstance
import com.hypervm.model.VmSettings
import com.hypervm.ui.theme.HyperBlue
import com.hypervm.ui.theme.HyperRed
import kotlin.math.roundToInt

// Linux input keycodes from linux/input-event-codes.h
private const val LINUX_KEY_BACK = 158
private const val LINUX_KEY_HOME = 172
private const val LINUX_KEY_APPSELECT = 580

@SuppressLint("ClickableViewAccessibility")
@Composable
fun VmRunnerScreen(
    vm: VmInstance,
    settings: VmSettings,
    onCaptureScreenshot: () -> Unit,
    onPushOrInstallUri: (Uri) -> Unit,
    onFloatingWindow: () -> Unit,
    onPowerOff: () -> Unit
) {
    val context = LocalContext.current
    var sidebarOpen by remember { mutableStateOf(false) }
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
            .background(Color.Black)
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

        // Movable MIUI Game Turbo Floating Ball
        if (!sidebarOpen) {
            Box(
                modifier = Modifier
                    .offset { IntOffset(ballX.roundToInt(), ballY.roundToInt()) }
                    .alpha(settings.floatingBallOpacity)
                    .size(54.dp)
                    .clip(CircleShape)
                    .background(
                        Brush.linearGradient(listOf(Color(0xE62B68FF), Color(0xCC1B3E9E)))
                    )
                    .pointerInput(Unit) {
                        detectDragGestures { change, dragAmount ->
                            change.consume()
                            ballX = (ballX + dragAmount.x).coerceAtLeast(0f)
                            ballY = (ballY + dragAmount.y).coerceAtLeast(60f)
                        }
                    }
                    .clickable { sidebarOpen = true },
                contentAlignment = Alignment.Center
            ) {
                Text(
                    text = "HV",
                    color = Color.White,
                    fontWeight = FontWeight.Bold
                )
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
                    .background(Color(0x66000000))
                    .clickable { sidebarOpen = false }
            ) {
                Surface(
                    modifier = Modifier
                        .width(290.dp)
                        .fillMaxHeight()
                        .padding(14.dp)
                        .clickable(enabled = false) {},
                    shape = RoundedCornerShape(28.dp),
                    color = Color(0xE6141722),
                    border = BorderStroke(1.dp, Color(0x33FFFFFF))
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
                            Column {
                                Text(
                                    text = stringResource(R.string.sidebar_title),
                                    style = MaterialTheme.typography.titleLarge,
                                    color = Color.White
                                )
                                Text(
                                    text = vm.name,
                                    style = MaterialTheme.typography.bodyMedium,
                                    color = Color(0xFFA2A8BC)
                                )
                            }
                            IconButton(onClick = { sidebarOpen = false }) {
                                Icon(Icons.Rounded.Close, contentDescription = null, tint = Color.White)
                            }
                        }

                        // Virtual Android Navigation Row
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            NavQuickButton(
                                icon = Icons.Rounded.ArrowBack,
                                label = stringResource(R.string.sidebar_nav_back),
                                modifier = Modifier.weight(1f),
                                onClick = {
                                    NativeEngine.nativeSendKey(LINUX_KEY_BACK, true)
                                    NativeEngine.nativeSendKey(LINUX_KEY_BACK, false)
                                }
                            )
                            NavQuickButton(
                                icon = Icons.Rounded.Home,
                                label = stringResource(R.string.sidebar_nav_home),
                                modifier = Modifier.weight(1f),
                                onClick = {
                                    NativeEngine.nativeSendKey(LINUX_KEY_HOME, true)
                                    NativeEngine.nativeSendKey(LINUX_KEY_HOME, false)
                                }
                            )
                            NavQuickButton(
                                icon = Icons.Rounded.ViewCarousel,
                                label = stringResource(R.string.sidebar_nav_recents),
                                modifier = Modifier.weight(1f),
                                onClick = {
                                    NativeEngine.nativeSendKey(LINUX_KEY_APPSELECT, true)
                                    NativeEngine.nativeSendKey(LINUX_KEY_APPSELECT, false)
                                }
                            )
                        }

                        SidebarToolItem(
                            icon = Icons.Rounded.CameraAlt,
                            label = stringResource(R.string.sidebar_screenshot),
                            onClick = {
                                onCaptureScreenshot()
                                sidebarOpen = false
                            }
                        )

                        SidebarToolItem(
                            icon = Icons.Rounded.FileUpload,
                            label = stringResource(R.string.sidebar_install_apk),
                            onClick = { fileOrApkLauncher.launch(arrayOf("*/*")) }
                        )

                        SidebarToolItem(
                            icon = Icons.Rounded.ScreenLockRotation,
                            label = stringResource(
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
                            label = stringResource(R.string.sidebar_floating_mode),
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
                            Text(stringResource(R.string.sidebar_power_off))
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
            .clip(RoundedCornerShape(16.dp))
            .clickable(onClick = onClick),
        color = Color(0x26FFFFFF),
        shape = RoundedCornerShape(16.dp)
    ) {
        Column(
            modifier = Modifier.padding(vertical = 10.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(4.dp)
        ) {
            Icon(icon, contentDescription = label, tint = Color.White, modifier = Modifier.size(20.dp))
            Text(text = label, style = MaterialTheme.typography.bodyMedium, color = Color.White)
        }
    }
}

@Composable
private fun SidebarToolItem(
    icon: ImageVector,
    label: String,
    onClick: () -> Unit
) {
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(16.dp))
            .clickable(onClick = onClick),
        color = Color(0x18FFFFFF),
        shape = RoundedCornerShape(16.dp)
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Icon(icon, contentDescription = null, tint = HyperBlue, modifier = Modifier.size(22.dp))
            Spacer(modifier = Modifier.width(12.dp))
            Text(text = label, style = MaterialTheme.typography.titleMedium, color = Color.White)
        }
    }
}
