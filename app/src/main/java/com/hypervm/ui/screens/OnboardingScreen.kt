package com.hypervm.ui.screens

import android.Manifest
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.provider.Settings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedContent
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.Language
import androidx.compose.material.icons.rounded.Layers
import androidx.compose.material.icons.rounded.Security
import androidx.compose.material.icons.rounded.Storage
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.hypervm.R
import com.hypervm.model.AppLanguage
import com.hypervm.model.HostResources
import com.hypervm.model.RomImportState
import com.hypervm.ui.theme.HyperAmber
import com.hypervm.ui.theme.HyperBlue
import com.hypervm.ui.theme.HyperBlueSoft
import com.hypervm.ui.theme.HyperGlassCard
import com.hypervm.ui.theme.HyperGreen
import com.hypervm.ui.theme.str

@Composable
fun OnboardingScreen(
    darkMode: Boolean,
    currentLanguage: AppLanguage,
    hostResources: HostResources,
    importState: RomImportState,
    onSelectLanguage: (AppLanguage) -> Unit,
    onRefreshPermissions: () -> Unit,
    onPickRomUri: (Uri) -> Unit,
    onFinish: () -> Unit
) {
    var step by remember { mutableIntStateOf(1) }
    val context = LocalContext.current

    val legacyStorageLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) { onRefreshPermissions() }

    val romPickerLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) {
            onPickRomUri(uri)
        }
    }

    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(
                Brush.verticalGradient(
                    colors = if (darkMode) {
                        listOf(Color(0xFF0D0E12), Color(0xFF131826), Color(0xFF0D0E12))
                    } else {
                        listOf(Color(0xFFF5F6FA), Color(0xFFE7EEFF), Color(0xFFF5F6FA))
                    }
                )
            )
            .statusBarsPadding()
            .padding(20.dp)
    ) {
        Column(modifier = Modifier.fillMaxSize()) {
            // Top step indicator pills
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = str(R.string.onboard_step_counter, step),
                    style = MaterialTheme.typography.labelLarge,
                    color = HyperBlue
                )
                TextButton(onClick = onFinish) {
                    Text(str(R.string.btn_skip_to_home))
                }
            }

            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(vertical = 8.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                for (i in 1..3) {
                    Box(
                        modifier = Modifier
                            .weight(1f)
                            .height(5.dp)
                            .clip(CircleShape)
                            .background(
                                if (i <= step) HyperBlue else MaterialTheme.colorScheme.outline
                            )
                    )
                }
            }

            Spacer(modifier = Modifier.height(20.dp))

            AnimatedContent(
                targetState = step,
                modifier = Modifier.weight(1f),
                label = "onboarding_steps"
            ) { curStep ->
                when (curStep) {
                    1 -> OnboardingLanguageStep(
                        darkMode = darkMode,
                        currentLanguage = currentLanguage,
                        onSelectLanguage = onSelectLanguage
                    )
                    2 -> OnboardingPermissionsStep(
                        darkMode = darkMode,
                        hostResources = hostResources,
                        onGrantStorage = {
                            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                                val intent = Intent(
                                    Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                                    Uri.parse("package:${context.packageName}")
                                )
                                runCatching { context.startActivity(intent) }.onFailure {
                                    runCatching {
                                        context.startActivity(
                                            Intent(
                                                Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                                                Uri.parse("package:${context.packageName}")
                                            )
                                        )
                                    }
                                }
                            } else {
                                legacyStorageLauncher.launch(
                                    arrayOf(
                                        Manifest.permission.READ_EXTERNAL_STORAGE,
                                        Manifest.permission.WRITE_EXTERNAL_STORAGE
                                    )
                                )
                            }
                        },
                        onGrantOverlay = {
                            val intent = Intent(
                                Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                                Uri.parse("package:${context.packageName}")
                            )
                            runCatching { context.startActivity(intent) }.onFailure {
                                runCatching {
                                    context.startActivity(
                                        Intent(
                                            Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                                            Uri.parse("package:${context.packageName}")
                                        )
                                    )
                                }
                            }
                        },
                        onRefresh = onRefreshPermissions
                    )
                    else -> OnboardingRomStep(
                        darkMode = darkMode,
                        importState = importState,
                        onPickFile = {
                            romPickerLauncher.launch(arrayOf("*/*"))
                        }
                    )
                }
            }

            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(top = 12.dp),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                if (step > 1) {
                    OutlinedButton(
                        onClick = { step -= 1 },
                        modifier = Modifier
                            .weight(1f)
                            .height(54.dp),
                        shape = RoundedCornerShape(18.dp)
                    ) {
                        Text(str(R.string.btn_back))
                    }
                }
                Button(
                    onClick = {
                        if (step < 3) step += 1 else onFinish()
                    },
                    modifier = Modifier
                        .weight(1f)
                        .height(54.dp),
                    shape = RoundedCornerShape(18.dp),
                    colors = ButtonDefaults.buttonColors(containerColor = HyperBlue)
                ) {
                    Text(
                        text = str(R.string.btn_continue),
                        style = MaterialTheme.typography.labelLarge
                    )
                }
            }
        }
    }
}

@Composable
private fun OnboardingLanguageStep(
    darkMode: Boolean,
    currentLanguage: AppLanguage,
    onSelectLanguage: (AppLanguage) -> Unit
) {
    Column(verticalArrangement = Arrangement.spacedBy(16.dp)) {
        Box(
            modifier = Modifier
                .size(64.dp)
                .clip(RoundedCornerShape(20.dp))
                .background(Brush.linearGradient(listOf(HyperBlue, HyperBlueSoft))),
            contentAlignment = Alignment.Center
        ) {
            Icon(
                imageVector = Icons.Rounded.Language,
                contentDescription = null,
                tint = Color.White,
                modifier = Modifier.size(34.dp)
            )
        }

        Text(
            text = str(R.string.onboard_welcome_title),
            style = MaterialTheme.typography.headlineLarge
        )
        Text(
            text = str(R.string.onboard_welcome_desc),
            style = MaterialTheme.typography.bodyLarge,
            color = MaterialTheme.colorScheme.onSurfaceVariant
        )

        Spacer(modifier = Modifier.height(8.dp))

        LanguageOptionCard(
            darkMode = darkMode,
            title = str(R.string.lang_vietnamese),
            subtitle = "Giao diện tiếng Việt tự nhiên, dễ sử dụng",
            selected = currentLanguage == AppLanguage.VI,
            onClick = { onSelectLanguage(AppLanguage.VI) }
        )

        LanguageOptionCard(
            darkMode = darkMode,
            title = str(R.string.lang_english),
            subtitle = "Clean, everyday English interface",
            selected = currentLanguage == AppLanguage.EN,
            onClick = { onSelectLanguage(AppLanguage.EN) }
        )
    }
}

@Composable
private fun LanguageOptionCard(
    darkMode: Boolean,
    title: String,
    subtitle: String,
    selected: Boolean,
    onClick: () -> Unit
) {
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(24.dp))
            .clickable(onClick = onClick),
        shape = RoundedCornerShape(24.dp),
        color = if (selected) HyperBlue.copy(alpha = 0.14f) else MaterialTheme.colorScheme.surface,
        border = BorderStroke(
            width = if (selected) 2.dp else 1.dp,
            color = if (selected) HyperBlue else MaterialTheme.colorScheme.outline
        )
    ) {
        Row(
            modifier = Modifier.padding(20.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(text = title, style = MaterialTheme.typography.titleLarge)
                Spacer(modifier = Modifier.height(4.dp))
                Text(
                    text = subtitle,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            if (selected) {
                Icon(
                    imageVector = Icons.Rounded.CheckCircle,
                    contentDescription = null,
                    tint = HyperBlue,
                    modifier = Modifier.size(28.dp)
                )
            }
        }
    }
}

@Composable
private fun OnboardingPermissionsStep(
    darkMode: Boolean,
    hostResources: HostResources,
    onGrantStorage: () -> Unit,
    onGrantOverlay: () -> Unit,
    onRefresh: () -> Unit
) {
    Column(verticalArrangement = Arrangement.spacedBy(14.dp)) {
        Text(
            text = str(R.string.onboard_perm_title),
            style = MaterialTheme.typography.headlineLarge
        )
        Text(
            text = str(R.string.onboard_perm_desc),
            style = MaterialTheme.typography.bodyLarge,
            color = MaterialTheme.colorScheme.onSurfaceVariant
        )

        PermissionStatusCard(
            darkMode = darkMode,
            icon = Icons.Rounded.Security,
            title = str(R.string.perm_root_title),
            subtitle = str(
                if (hostResources.hasRoot) R.string.perm_root_granted else R.string.perm_root_missing
            ),
            granted = hostResources.hasRoot,
            actionLabel = str(R.string.btn_recheck),
            onAction = onRefresh
        )

        PermissionStatusCard(
            darkMode = darkMode,
            icon = Icons.Rounded.Storage,
            title = str(R.string.perm_storage_title),
            subtitle = str(
                if (hostResources.hasStoragePermission) R.string.perm_storage_granted else R.string.perm_storage_missing
            ),
            granted = hostResources.hasStoragePermission,
            actionLabel = str(R.string.btn_grant_one_tap),
            onAction = onGrantStorage
        )

        PermissionStatusCard(
            darkMode = darkMode,
            icon = Icons.Rounded.Layers,
            title = str(R.string.perm_overlay_title),
            subtitle = str(
                if (hostResources.hasOverlayPermission) R.string.perm_overlay_granted else R.string.perm_overlay_missing
            ),
            granted = hostResources.hasOverlayPermission,
            actionLabel = str(R.string.btn_grant_one_tap),
            onAction = onGrantOverlay
        )
    }
}

@Composable
private fun PermissionStatusCard(
    darkMode: Boolean,
    icon: ImageVector,
    title: String,
    subtitle: String,
    granted: Boolean,
    actionLabel: String,
    onAction: () -> Unit
) {
    HyperGlassCard(darkMode = darkMode, modifier = Modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier.padding(18.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box(
                modifier = Modifier
                    .size(46.dp)
                    .clip(RoundedCornerShape(14.dp))
                    .background((if (granted) HyperGreen else HyperAmber).copy(alpha = 0.16f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = icon,
                    contentDescription = null,
                    tint = if (granted) HyperGreen else HyperAmber
                )
            }
            Spacer(modifier = Modifier.width(14.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(text = title, style = MaterialTheme.typography.titleMedium)
                Text(
                    text = subtitle,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            if (!granted) {
                TextButton(onClick = onAction) {
                    Text(text = actionLabel, fontWeight = FontWeight.SemiBold)
                }
            } else {
                Icon(
                    imageVector = Icons.Rounded.CheckCircle,
                    contentDescription = null,
                    tint = HyperGreen
                )
            }
        }
    }
}

@Composable
private fun OnboardingRomStep(
    darkMode: Boolean,
    importState: RomImportState,
    onPickFile: () -> Unit
) {
    Column(verticalArrangement = Arrangement.spacedBy(16.dp)) {
        Text(
            text = str(R.string.onboard_rom_title),
            style = MaterialTheme.typography.headlineLarge
        )
        Text(
            text = str(R.string.onboard_rom_desc),
            style = MaterialTheme.typography.bodyLarge,
            color = MaterialTheme.colorScheme.onSurfaceVariant
        )

        HyperGlassCard(darkMode = darkMode, modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier.padding(24.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(16.dp)
            ) {
                Icon(
                    imageVector = Icons.Rounded.FolderOpen,
                    contentDescription = null,
                    tint = HyperBlue,
                    modifier = Modifier.size(52.dp)
                )

                Button(
                    onClick = onPickFile,
                    enabled = !importState.isImporting,
                    shape = RoundedCornerShape(16.dp),
                    colors = ButtonDefaults.buttonColors(containerColor = HyperBlue),
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(52.dp)
                ) {
                    Text(str(R.string.btn_pick_local_rom))
                }

                if (importState.isImporting) {
                    LinearProgressIndicator(
                        progress = { importState.progressPercent / 100f },
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(8.dp)
                            .clip(CircleShape),
                        color = HyperBlue
                    )
                    Text(
                        text = str(R.string.rom_extracting_status, importState.progressPercent),
                        style = MaterialTheme.typography.bodyMedium
                    )
                } else if (importState.completedVmId != null) {
                    Text(
                        text = str(R.string.rom_extract_done),
                        style = MaterialTheme.typography.titleMedium,
                        color = HyperGreen
                    )
                } else if (importState.errorMessage != null) {
                    Text(
                        text = importState.errorMessage,
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.error
                    )
                }
            }
        }
    }
}
