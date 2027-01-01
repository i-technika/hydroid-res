package com.itechnika.hydroid.golden.libraries

import android.content.res.Configuration
import android.content.res.Resources
import org.json.JSONObject

/**
 * What `res` was resolved for, which is not quite the `asked` Configuration: of several locales
 * Android puts the one it reads the resources in first.
 */
internal fun conditionJson(res: Resources, asked: Configuration): JSONObject {
    val used = res.configuration
    return JSONObject().apply {
        put("densityDpi", used.densityDpi)
        put("locale", asked.locales.get(0).toLanguageTag())
        put("night", (used.uiMode and Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES)
        put("orientation", if (used.orientation == Configuration.ORIENTATION_LANDSCAPE) "land" else "port")
        put("smallestWidthDp", used.smallestScreenWidthDp)
        put("screenWidthDp", used.screenWidthDp)
        put("screenHeightDp", used.screenHeightDp)
        put("sdkInt", android.os.Build.VERSION.SDK_INT)
        // major * 100000 + minor, so 37.0 and 37.2 differ; only there from API 36.
        if (android.os.Build.VERSION.SDK_INT >= 36) {
            put("sdkIntFull", android.os.Build.VERSION.SDK_INT_FULL)
        }
        // The locales that were asked for, and the whole Configuration of the resources, as
        // android.content.res.Configuration holds it, with the size of the display that
        // ResourcesImpl gives the native side as the screen in pixels.
        put("requestedLocales", asked.locales.toLanguageTags())
        put("configuration", JSONObject().apply {
            put("locales", used.locales.toLanguageTags())
            put("mcc", used.mcc)
            put("mnc", used.mnc)
            put("grammaticalGender", used.grammaticalGender)
            put("screenLayout", used.screenLayout)
            put("smallestScreenWidthDp", used.smallestScreenWidthDp)
            put("screenWidthDp", used.screenWidthDp)
            put("screenHeightDp", used.screenHeightDp)
            put("colorMode", used.colorMode)
            put("orientation", used.orientation)
            put("uiMode", used.uiMode)
            put("densityDpi", used.densityDpi)
            put("touchscreen", used.touchscreen)
            put("keyboardHidden", used.keyboardHidden)
            put("hardKeyboardHidden", used.hardKeyboardHidden)
            put("keyboard", used.keyboard)
            put("navigationHidden", used.navigationHidden)
            put("navigation", used.navigation)
            put("widthPixels", res.displayMetrics.widthPixels)
            put("heightPixels", res.displayMetrics.heightPixels)
        })
    }
}

/** What getDimension multiplied by. xdpi comes from the physical display, not densityDpi. */
internal fun metricsJson(res: Resources): JSONObject = JSONObject().apply {
    put("density", res.displayMetrics.density.toDouble())
    put("scaledDensity", res.displayMetrics.scaledDensity.toDouble())
    put("xdpi", res.displayMetrics.xdpi.toDouble())
    put("fontScale", res.configuration.fontScale.toDouble())
}
