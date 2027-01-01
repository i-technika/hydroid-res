package com.itechnika.hydroid.golden.libraries

import android.content.Context
import android.content.res.Configuration
import android.content.res.Resources
import android.os.LocaleList
import android.util.AttributeSet
import android.util.TypedValue
import android.util.Xml
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Test
import org.junit.runner.RunWith
import org.xmlpull.v1.XmlPullParser
import java.io.File

/**
 * Dumps what Android's themes and Theme.obtainStyledAttributes give the buttons and texts of
 * AppCompat and Material Components under the themes of the two, as StyleDumpTest of golden/app does
 * for the framework's. One JSON file per condition lands in files/golden/;
 * scripts/golden/pull_golden.py --app libraries copies them to golden/libraries/data/, where
 * GoldenStyleTest compares hydroid-res against them, with the res/ of the libraries merged into the
 * app's. It reads com.android.internal.R.styleable, so it needs
 * `am instrument --no-hidden-api-checks`.
 */
@RunWith(AndroidJUnit4::class)
class StyleDumpTest {

    /**
     * What a view reads: the attributes of `styleables`, with its default style. All are names, as
     * the R class of the app has only what is its own.
     */
    private class View(
        val name: String,
        val styleables: List<String>,
        val defStyleAttr: String = "",
        val defStyleRes: String = "",
    )

    // Of a <style>, and whether all the attributes of the app and the libraries are dumped of it.
    private val themes = listOf(
        "Theme.AppCompat" to false,
        "Theme.AppCompat.Light" to false,
        "Theme.AppCompat.DayNight" to true,
        "Theme.MaterialComponents.DayNight" to true,
        "Theme.Material3.Dark" to false,
        "Theme.Material3.Light" to false,
        "Theme.Material3.DayNight" to true,
        "Theme.Golden.Material3" to true,
    )

    private val text = listOf("android:View", "android:TextView", "appcompat:AppCompatTextView")
    private val button = listOf("android:View", "android:TextView", "material:MaterialButton")
    private val appearance = listOf("android:TextAppearance", "appcompat:TextAppearance")
    private val buttonDefault = "style/Widget.MaterialComponents.Button"
    private val views = listOf(
        // AppCompatTextView and MaterialTextView, and AppCompatButton.
        View("TextView", text, "android:attr/textViewStyle"),
        View("Button", text, "attr/buttonStyle"),
        // MaterialButton, as an app that names no style has it and with each that it may name.
        View("MaterialButton", button, "attr/materialButtonStyle", buttonDefault),
        View("MaterialButton, outlined", button, "attr/materialButtonOutlinedStyle", buttonDefault),
        View("MaterialButton, tonal", button, "attr/materialButtonTonalStyle", buttonDefault),
        View("MaterialButton, text", button, "attr/borderlessButtonStyle", buttonDefault),
        // A view of the app's own, whose styleable names an attribute of a library.
        View("GoldenButton", listOf("GoldenButton"), "attr/materialButtonStyle"),
        View("text, body", appearance, "attr/textAppearanceBodyLarge"),
        View("text, title", appearance, "attr/textAppearanceTitleMedium"),
        View("text, label", appearance, "attr/textAppearanceLabelLarge"),
    )

    private val conditions = listOf<Pair<String, Configuration.() -> Unit>>(
        "default" to {},
        "night" to {
            uiMode = (uiMode and Configuration.UI_MODE_NIGHT_MASK.inv()) or Configuration.UI_MODE_NIGHT_YES
        },
        "sw600dp_land" to {
            orientation = Configuration.ORIENTATION_LANDSCAPE
            smallestScreenWidthDp = 600
            screenWidthDp = 1066
            screenHeightDp = 600
        },
    )

    @Test
    fun dumpAll() {
        val target = InstrumentationRegistry.getInstrumentation().targetContext
        val outDir = File(target.filesDir, "golden").apply {
            deleteRecursively()
            mkdirs()
        }
        for ((name, change) in conditions) {
            File(outDir, "$name.json").writeText(dump(target, change).toString(1))
        }
    }

    private fun dump(base: Context, change: Configuration.() -> Unit): JSONObject {
        val config = Configuration(base.resources.configuration).apply {
            densityDpi = 320
            setLocales(LocaleList.forLanguageTags("en-US"))
            uiMode = (uiMode and Configuration.UI_MODE_NIGHT_MASK.inv()) or Configuration.UI_MODE_NIGHT_NO
            orientation = Configuration.ORIENTATION_PORTRAIT
            smallestScreenWidthDp = 320
            screenWidthDp = 320
            screenHeightDp = 568
            navigation = Configuration.NAVIGATION_NONAV
            navigationHidden = Configuration.NAVIGATIONHIDDEN_YES
            change()
        }
        val res = base.createConfigurationContext(config).resources
        return JSONObject().apply {
            put("condition", conditionJson(res, config))
            put("styleables", JSONObject().apply {
                for (name in views.flatMap { it.styleables }.toSortedSet()) {
                    put(name, JSONArray(styleable(name).map { res.name(it) }))
                }
            })
            put("themes", JSONObject().apply {
                for ((name, whole) in themes) put(name, dumpTheme(res, name, whole))
            })
        }
    }

    private fun dumpTheme(res: Resources, name: String, whole: Boolean) = JSONObject().apply {
        val theme = res.newTheme().apply { applyStyle(res.id("style/$name"), true) }
        put("views", JSONObject().apply {
            for (view in views) {
                put(view.name, dumpView(res, theme, null, view))
                if ("material:MaterialButton" !in view.styleables) continue
                // As the constructor of TextView reads the textAppearance it was given.
                val style = theme.obtainStyledAttributes(
                    null, intArrayOf(android.R.attr.textAppearance), res.id(view.defStyleAttr),
                    res.id(view.defStyleRes),
                ).use { it.getResourceId(0, 0) }
                put("${view.name}: text", dumpView(
                    res, theme, null, View("", appearance, "", if (style == 0) "" else res.name(style)),
                ))
            }
            // The button of a layout, whose style="" and attributes name what the libraries have.
            res.getLayout(R.layout.golden_button).use { parser ->
                while (parser.next() != XmlPullParser.START_TAG) Unit
                put("layout", dumpView(
                    res, theme, Xml.asAttributeSet(parser),
                    View("", button, "attr/materialButtonStyle", buttonDefault),
                ))
            }
        })
        if (whole) put("attributes", dumpAttributes(res, theme))
    }

    /** Theme.resolveAttribute of each attribute of the app, with references followed and not. */
    private fun dumpAttributes(res: Resources, theme: Resources.Theme) = JSONObject().apply {
        // R.attr has only those the app itself defines; the ids of all go on from 0.
        var id = R.attr.goldenBadge and 0xffff.inv()
        while (true) {
            val name = try {
                res.getResourceEntryName(id)
            } catch (_: Resources.NotFoundException) {
                break
            }
            put(name, JSONArray(listOf(true, false).map { follow ->
                val tv = TypedValue()
                if (theme.resolveAttribute(id, tv, follow)) res.show(tv) else JSONObject.NULL
            }))
            id++
        }
    }

    private fun dumpView(
        res: Resources, theme: Resources.Theme, set: AttributeSet?, view: View,
    ): JSONObject {
        // In the order of their ids, as obtainStyledAttributes needs them.
        val attrs = view.styleables.flatMap { styleable(it).asList() }.toSortedSet().toIntArray()
        val defStyleAttr = res.id(view.defStyleAttr)
        val defStyleRes = res.id(view.defStyleRes)
        return theme.obtainStyledAttributes(set, attrs, defStyleAttr, defStyleRes).use { array ->
            JSONObject().apply {
                put("styleables", JSONArray(view.styleables))
                put("defStyleAttr", if (defStyleAttr != 0) res.name(defStyleAttr) else "")
                put("defStyleRes", if (defStyleRes != 0) res.name(defStyleRes) else "")
                put("indices", JSONArray(List(array.indexCount) { array.getIndex(it) }).toString())
                put("values", JSONObject().apply {
                    for (i in attrs.indices) {
                        val tv = TypedValue()
                        if (!array.getValue(i, tv)) {
                            // @null and @empty, which getValue does not tell from no value at all.
                            tv.type = TypedValue.TYPE_NULL
                            tv.data = if (array.hasValueOrEmpty(i)) {
                                TypedValue.DATA_NULL_EMPTY
                            } else {
                                TypedValue.DATA_NULL_UNDEFINED
                            }
                            tv.resourceId = 0
                            tv.density = 0
                            tv.sourceResourceId = array.getSourceResourceId(i, 0)
                            if (tv.data == TypedValue.DATA_NULL_UNDEFINED && tv.sourceResourceId == 0) continue
                        }
                        put(res.name(attrs[i]), res.show(tv))
                    }
                })
            }
        }
    }

    /**
     * A value as one line, `type resource source density value`: the names of the resource it is of
     * and of the style or file it is written in, or -, the density of its configuration, and what it
     * is: the text of a string, the name of what a reference or an attribute names, or the data.
     */
    private fun Resources.show(tv: TypedValue): String {
        val value = when (tv.type) {
            TypedValue.TYPE_STRING -> tv.string.toString()
            TypedValue.TYPE_REFERENCE, TypedValue.TYPE_ATTRIBUTE -> name(tv.data)
            else -> "0x%08x".format(tv.data)
        }
        return "${tv.type} ${name(tv.resourceId)} ${name(tv.sourceResourceId)} ${tv.density} $value"
    }

    private fun Resources.name(id: Int): String = if (id == 0) "-" else getResourceName(id)

    /** Of "attr/x", the app's or a library's, "android:attr/x", or "" for 0. */
    @Suppress("DiscouragedApi")
    private fun Resources.id(name: String): Int {
        if (name.isEmpty()) return 0
        val id = getIdentifier(name, null, "com.itechnika.hydroid.golden.libraries")
        check(id != 0) { "no $name" }
        return id
    }

    /** The attributes of a styleable: the app's, or of the R class the prefix is of. */
    private fun styleable(name: String): IntArray {
        val of = when (name.substringBefore(':', "")) {
            "" -> "com.itechnika.hydroid.golden.libraries.R"
            "android" -> "com.android.internal.R"
            "appcompat" -> "androidx.appcompat.R"
            else -> "com.google.android.material.R"
        }
        return Class.forName("$of\$styleable").getField(name.substringAfter(':')).get(null) as IntArray
    }
}
