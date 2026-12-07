package com.hypervm.ui.screens

import android.Manifest
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.provider.Settings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.animateColorAsState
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
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Archive
import androidx.compose.material.icons.rounded.ArrowBack
import androidx.compose.material.icons.rounded.ArrowForward
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.Language
import androidx.compose.material.icons.rounded.Layers
import androidx.compose.material.icons.rounded.PhoneAndroid
import androidx.compose.material.icons.rounded.Security
import androidx.compose.material.icons.rounded.Storage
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
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.hypervm.R
import com.hypervm.model.AppLanguage
import com.hypervm.model.HostResources
import com.hypervm.model.RomImportState
import com.hypervm.ui.theme.HyperAmber
import com.hypervm.ui.theme.HyperBlue
import com.hypervm.ui.theme.HyperBlueGradient
import com.hypervm.ui.theme.HyperCyan
import com.hypervm.ui.theme.HyperGlassCard
import com.hypervm.ui.theme.HyperGradientButton
import com.hypervm.ui.theme.HyperGreen
import com.hypervm.ui.theme.HyperIconBadge
import com.hypervm.ui.theme.HyperTagBadge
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
            .background(MaterialTheme.colorScheme.background)
    ) {
        // Soft ambient top HyperOS aura
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .height(300.dp)
                .background(
                    Brush.verticalGradient(
                        colors = listOf(
                            HyperBlue.copy(alpha = if (darkMode) 0.22f else 0.14f),
                            Color.Transparent
                        )
                    )
                )
        )

        Column(
            modifier = Modifier
                .fillMaxSize()
                .statusBarsPadding()
                .navigationBarsPadding()
                .padding(horizontal = 20.dp, vertical = 14.dp)
        ) {
            // Top bar: step indicator + Skip
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                HyperTagBadge(
                    text = str(R.string.onboard_step_counter, step),
                    color = HyperBlue
                )
                TextButton(onClick = onFinish) {
                    Text(
                        text = str(R.string.btn_skip_to_home),
                        style = MaterialTheme.typography.labelLarge,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }

            Spacer(modifier = Modifier.height(8.dp))

            // Interactive 3-step HyperOS track
            OnboardingStepTrack(
                currentStep = step,
                darkMode = darkMode,
                onSelectStep = { target ->
                    if (!importState.isImporting) step = target
                }
            )

            Spacer(modifier = Modifier.height(22.dp))

            Box(
                modifier = Modifier
                    .weight(1f)
                    .verticalScroll(rememberScrollState())
            ) {
                AnimatedContent(
                    targetState = step,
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
                            onPickFile = { romPickerLauncher.launch(arrayOf("*/*")) }
                        )
                    }
                }
            }

            Spacer(modifier = Modifier.height(14.dp))

            // Bottom action bar
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                if (step > 1) {
                    OutlinedButton(
                        onClick = { step -= 1 },
                        enabled = !importState.isImporting,
                        modifier = Modifier.height(52.dp),
                        shape = RoundedCornerShape(18.dp),
                        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outline)
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.ArrowBack,
                            contentDescription = null,
                            modifier = Modifier.size(18.dp)
                        )
                        Spacer(modifier = Modifier.width(6.dp))
                        Text(str(R.string.btn_back))
                    }
                }
                HyperGradientButton(
                    onClick = {
                        if (step < 3) step += 1 else onFinish()
                    },
                    enabled = !importState.isImporting,
                    modifier = Modifier.weight(1f)
                ) {
                    Text(
                        text = str(if (step == 3) R.string.btn_get_started else R.string.btn_continue),
                        style = MaterialTheme.typography.labelLarge,
                        color = Color.White
                    )
                    Spacer(modifier = Modifier.width(8.dp))
                    Icon(
                        imageVector = Icons.Rounded.ArrowForward,
                        contentDescription = null,
                        tint = Color.White,
                        modifier = Modifier.size(18.dp)
                    )
                }
            }
        }
    }
}

@Composable
private fun OnboardingStepTrack(
    currentStep: Int,
    darkMode: Boolean,
    onSelectStep: (Int) -> Unit
) {
    val steps = listOf(
        1 to str(R.string.onboard_step_lang_tab),
        2 to str(R.string.onboard_step_check_tab),
        3 to str(R.string.onboard_step_rom_tab)
    )
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        steps.forEach { (idx, label) ->
            val active = idx == currentStep
            val completed = idx < currentStep
            val barColor by animateColorAsState(
                targetValue = when {
                    active -> HyperBlue
                    completed -> HyperGreen
                    darkMode -> Color(0xFF1F2433)
                    else -> Color(0xFFDCE3F0)
                },
                label = "step_bar"
            )
            Column(
                modifier = Modifier
                    .weight(1f)
                    .clip(RoundedCornerShape(12.dp))
                    .clickable { onSelectStep(idx) }
                    .padding(vertical = 4.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                Box(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(5.dp)
                        .clip(CircleShape)
                        .background(barColor)
                )
                Text(
                    text = "$idx. $label",
                    style = MaterialTheme.typography.labelSmall,
                    color = if (active) HyperBlue else MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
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
    Column(verticalArrangement = Arrangement.spacedBy(18.dp)) {
        // Hero HyperOS spatial badge + title
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(58.dp)
                    .clip(RoundedCornerShape(18.dp))
                    .background(HyperBlueGradient),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = Icons.Rounded.PhoneAndroid,
                    contentDescription = null,
                    tint = Color.White,
                    modifier = Modifier.size(30.dp)
                )
            }
            Column {
                Text(
                    text = str(R.string.app_name),
                    style = MaterialTheme.typography.labelLarge,
                    color = HyperBlue
                )
                Text(
                    text = str(R.string.app_tagline),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        }

        Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Text(
                text = str(R.string.onboard_welcome_title),
                style = MaterialTheme.typography.headlineLarge
            )
            Text(
                text = str(R.string.onboard_welcome_desc),
                style = MaterialTheme.typography.bodyLarge,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }

        Spacer(modifier = Modifier.height(4.dp))

        LanguageOptionCard(
            darkMode = darkMode,
            codeBadge = "VI",
            title = str(R.string.lang_vietnamese),
            subtitle = str(R.string.lang_vietnamese_sub),
            selected = currentLanguage == AppLanguage.VI,
            onClick = { onSelectLanguage(AppLanguage.VI) }
        )

        LanguageOptionCard(
            darkMode = darkMode,
            codeBadge = "EN",
            title = str(R.string.lang_english),
            subtitle = str(R.string.lang_english_sub),
            selected = currentLanguage == AppLanguage.EN,
            onClick = { onSelectLanguage(AppLanguage.EN) }
        )
    }
}

@Composable
private fun LanguageOptionCard(
    darkMode: Boolean,
    codeBadge: String,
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
        color = if (selected) HyperBlue.copy(alpha = if (darkMode) 0.16f else 0.10f)
        else MaterialTheme.colorScheme.surface,
        border = BorderStroke(
            width = if (selected) 2.dp else 1.dp,
            color = if (selected) HyperBlue else MaterialTheme.colorScheme.outline
        )
    ) {
        Row(
            modifier = Modifier.padding(18.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box(
                modifier = Modifier
                    .size(48.dp)
                    .clip(RoundedCornerShape(15.dp))
                    .background(
                        if (selected) HyperBlue else MaterialTheme.colorScheme.surfaceVariant
                    ),
                contentAlignment = Alignment.Center
            ) {
                Text(
                    text = codeBadge,
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.Bold,
                    color = if (selected) Color.White else MaterialTheme.colorScheme.onSurface
                )
            }
            Spacer(modifier = Modifier.width(14.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(text = title, style = MaterialTheme.typography.titleLarge)
                Spacer(modifier = Modifier.height(2.dp))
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
                    modifier = Modifier.size(26.dp)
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
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            HyperIconBadge(icon = Icons.Rounded.Security, tint = HyperBlue, size = 50.dp, iconSize = 26.dp)
            Column {
                Text(
                    text = str(R.string.onboard_perm_title),
                    style = MaterialTheme.typography.headlineMedium
                )
            }
        }
        Text(
            text = str(R.string.onboard_perm_desc),
            style = MaterialTheme.typography.bodyLarge,
            color = MaterialTheme.colorScheme.onSurfaceVariant
        )

        PermissionStatusCard(
            darkMode = darkMode,
            icon = Icons.Rounded.Storage,
            title = str(R.string.perm_storage_title),
            subtitle = str(
                if (hostResources.hasStoragePermission) R.string.perm_storage_granted else R.string.perm_storage_missing
            ),
            tagText = str(R.string.tag_required),
            tagColor = HyperAmber,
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
            tagText = str(R.string.tag_recommended),
            tagColor = HyperCyan,
            granted = hostResources.hasOverlayPermission,
            actionLabel = str(R.string.btn_grant_one_tap),
            onAction = onGrantOverlay
        )

        PermissionStatusCard(
            darkMode = darkMode,
            icon = Icons.Rounded.Security,
            title = str(R.string.perm_root_title),
            subtitle = str(
                if (hostResources.hasRoot) R.string.perm_root_granted else R.string.perm_root_missing
            ),
            tagText = str(R.string.tag_optional),
            tagColor = HyperBlue,
            granted = hostResources.hasRoot,
            actionLabel = str(R.string.btn_recheck),
            onAction = onRefresh
        )
    }
}

@Composable
private fun PermissionStatusCard(
    darkMode: Boolean,
    icon: ImageVector,
    title: String,
    subtitle: String,
    tagText: String,
    tagColor: Color,
    granted: Boolean,
    actionLabel: String,
    onAction: () -> Unit
) {
    HyperGlassCard(
        darkMode = darkMode,
        modifier = Modifier.fillMaxWidth(),
        borderColor = if (granted) HyperGreen.copy(alpha = 0.4f) else null
    ) {
        Row(
            modifier = Modifier.padding(16.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            HyperIconBadge(
                icon = icon,
                tint = if (granted) HyperGreen else tagColor,
                size = 46.dp,
                iconSize = 22.dp
            )
            Spacer(modifier = Modifier.width(14.dp))
            Column(
                modifier = Modifier.weight(1f),
                verticalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    Text(
                        text = title,
                        style = MaterialTheme.typography.titleMedium,
                        modifier = Modifier.weight(1f, fill = false)
                    )
                    if (!granted) {
                        HyperTagBadge(text = tagText, color = tagColor)
                    }
                }
                Text(
                    text = subtitle,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            Spacer(modifier = Modifier.width(8.dp))
            if (!granted) {
                Surface(
                    shape = RoundedCornerShape(12.dp),
                    color = HyperBlue.copy(alpha = 0.14f),
                    modifier = Modifier
                        .clip(RoundedCornerShape(12.dp))
                        .clickable(onClick = onAction)
                ) {
                    Text(
                        text = actionLabel,
                        style = MaterialTheme.typography.labelLarge,
                        color = HyperBlue,
                        modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp)
                    )
                }
            } else {
                Icon(
                    imageVector = Icons.Rounded.CheckCircle,
                    contentDescription = null,
                    tint = HyperGreen,
                    modifier = Modifier.size(26.dp)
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
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            HyperIconBadge(icon = Icons.Rounded.Archive, tint = HyperBlue, size = 50.dp, iconSize = 26.dp)
            Text(
                text = str(R.string.onboard_rom_title),
                style = MaterialTheme.typography.headlineMedium
            )
        }
        Text(
            text = str(R.string.onboard_rom_desc),
            style = MaterialTheme.typography.bodyLarge,
            color = MaterialTheme.colorScheme.onSurfaceVariant
        )

        HyperGlassCard(
            darkMode = darkMode,
            modifier = Modifier.fillMaxWidth(),
            borderColor = when {
                importState.completedVmId != null -> HyperGreen.copy(alpha = 0.6f)
                importState.isImporting -> HyperBlue.copy(alpha = 0.6f)
                else -> HyperBlue.copy(alpha = 0.25f)
            }
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(24.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(14.dp)
            ) {
                Box(
                    modifier = Modifier
                        .size(72.dp)
                        .clip(RoundedCornerShape(22.dp))
                        .background(
                            if (importState.completedVmId != null) HyperGreen.copy(alpha = 0.15f)
                            else HyperBlue.copy(alpha = 0.15f)
                        ),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = if (importState.completedVmId != null) Icons.Rounded.CheckCircle else Icons.Rounded.FolderOpen,
                        contentDescription = null,
                        tint = if (importState.completedVmId != null) HyperGreen else HyperBlue,
                        modifier = Modifier.size(36.dp)
                    )
                }

                Text(
                    text = str(R.string.rom_dropzone_hint),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    textAlign = TextAlign.Center
                )

                HyperGradientButton(
                    onClick = onPickFile,
                    enabled = !importState.isImporting,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Icon(
                        imageVector = Icons.Rounded.FolderOpen,
                        contentDescription = null,
                        tint = Color.White,
                        modifier = Modifier.size(20.dp)
                    )
                    Spacer(modifier = Modifier.width(8.dp))
                    Text(
                        text = str(R.string.btn_pick_local_rom),
                        style = MaterialTheme.typography.labelLarge,
                        color = Color.White
                    )
                }

                if (importState.isImporting) {
                    Spacer(modifier = Modifier.height(4.dp))
                    LinearProgressIndicator(
                        progress = { importState.progressPercent / 100f },
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(8.dp)
                            .clip(CircleShape),
                        color = HyperBlue,
                        trackColor = MaterialTheme.colorScheme.surfaceVariant
                    )
                    Text(
                        text = str(R.string.rom_extracting_status, importState.progressPercent),
                        style = MaterialTheme.typography.titleMedium,
                        color = HyperBlue,
                        fontSize = 14.sp
                    )
                } else if (importState.completedVmId != null) {
                    HyperTagBadge(
                        text = str(R.string.rom_extract_done),
                        color = HyperGreen,
                        showDot = true
                    )
                } else if (importState.errorMessage != null) {
                    Text(
                        text = importState.errorMessage,
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.error,
                        textAlign = TextAlign.Center
                    )
                }
            }
        }
    }
}
