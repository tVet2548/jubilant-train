package com.hypervm.ui.theme

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

val HyperDarkBg = Color(0xFF0D0E12)
val HyperDarkSurface = Color(0xFF171923)
val HyperDarkCardGlass = Color(0xCC1C1F2B)
val HyperLightBg = Color(0xFFF5F6FA)
val HyperLightSurface = Color(0xFFFFFFFF)
val HyperLightCardGlass = Color(0xEBFFFFFF)
val HyperBlue = Color(0xFF2B68FF)
val HyperBlueSoft = Color(0xFF5D8EFF)
val HyperGreen = Color(0xFF22C55E)
val HyperAmber = Color(0xFFF59E0B)
val HyperRed = Color(0xFFEF4444)

private val HyperDarkColors = darkColorScheme(
    primary = HyperBlue,
    onPrimary = Color.White,
    secondary = HyperBlueSoft,
    background = HyperDarkBg,
    onBackground = Color(0xFFF3F4F8),
    surface = HyperDarkSurface,
    onSurface = Color(0xFFF3F4F8),
    surfaceVariant = Color(0xFF232635),
    onSurfaceVariant = Color(0xFFA2A8BC),
    outline = Color(0x33FFFFFF),
    error = HyperRed
)

private val HyperLightColors = lightColorScheme(
    primary = HyperBlue,
    onPrimary = Color.White,
    secondary = HyperBlueSoft,
    background = HyperLightBg,
    onBackground = Color(0xFF14161F),
    surface = HyperLightSurface,
    onSurface = Color(0xFF14161F),
    surfaceVariant = Color(0xFFE8ECF5),
    onSurfaceVariant = Color(0xFF5A6275),
    outline = Color(0x1A14161F),
    error = HyperRed
)

private val HyperTypography = Typography(
    headlineLarge = TextStyle(fontSize = 28.sp, fontWeight = FontWeight.Bold, letterSpacing = (-0.5).sp),
    headlineMedium = TextStyle(fontSize = 22.sp, fontWeight = FontWeight.SemiBold),
    titleLarge = TextStyle(fontSize = 18.sp, fontWeight = FontWeight.SemiBold),
    titleMedium = TextStyle(fontSize = 16.sp, fontWeight = FontWeight.Medium),
    bodyLarge = TextStyle(fontSize = 15.sp, fontWeight = FontWeight.Normal, lineHeight = 22.sp),
    bodyMedium = TextStyle(fontSize = 13.sp, fontWeight = FontWeight.Normal, lineHeight = 19.sp),
    labelLarge = TextStyle(fontSize = 14.sp, fontWeight = FontWeight.SemiBold)
)

@Composable
fun HyperVmTheme(
    darkMode: Boolean,
    content: @Composable () -> Unit
) {
    MaterialTheme(
        colorScheme = if (darkMode) HyperDarkColors else HyperLightColors,
        typography = HyperTypography,
        content = content
    )
}

@Composable
fun HyperGlassCard(
    darkMode: Boolean,
    modifier: Modifier = Modifier,
    content: @Composable () -> Unit
) {
    Card(
        modifier = modifier,
        shape = RoundedCornerShape(24.dp),
        colors = CardDefaults.cardColors(
            containerColor = if (darkMode) HyperDarkCardGlass else HyperLightCardGlass
        ),
        border = BorderStroke(
            width = 1.dp,
            color = if (darkMode) Color(0x22FFFFFF) else Color(0x14000000)
        ),
        elevation = CardDefaults.cardElevation(defaultElevation = if (darkMode) 0.dp else 4.dp)
    ) {
        content()
    }
}
