package com.hypervm.ui.theme

import android.content.res.Resources
import androidx.annotation.StringRes
import androidx.compose.runtime.Composable
import androidx.compose.runtime.ReadOnlyComposable
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.platform.LocalContext

val LocalAppResources = staticCompositionLocalOf<Resources?> { null }

@Composable
@ReadOnlyComposable
fun str(@StringRes id: Int): String {
    val res = LocalAppResources.current ?: LocalContext.current.resources
    return res.getString(id)
}

@Composable
@ReadOnlyComposable
fun str(@StringRes id: Int, vararg formatArgs: Any): String {
    val res = LocalAppResources.current ?: LocalContext.current.resources
    return res.getString(id, *formatArgs)
}
