package com.itechnika.hydroid.golden

import android.content.Context
import android.content.res.Configuration
import android.content.res.Resources
import android.content.res.TypedArray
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
 * Dumps what Android's themes and Theme.obtainStyledAttributes give: the attributes of the
 * framework's own views under its themes, and those of the elements of xml/golden_views.xml under
 * the app's. One JSON file per condition lands in files/golden-styles/, and one for each change of
 * condition that themes are made again for; scripts/golden/pull_golden.py copies them to
 * golden/styles/data/, where GoldenStyleTest compares hydroid-res against them. It reads
 * com.android.internal.R.styleable, so it needs `am instrument --no-hidden-api-checks`.
 */
@RunWith(AndroidJUnit4::class)
class StyleDumpTest {

    /** A theme: its name, and the styles applied to it, each with whether it was forced. */
    private class ThemeCase(val name: String, vararg val styles: Pair<Int, Boolean>)

    /** What a view reads: the attributes of `styleables`, with its default style. */
    private class View(
        val name: String,
        val styleables: List<String>,
        val defStyleAttr: Int = 0,
        val defStyleRes: Int = 0,
    )

    private val frameworkThemes = listOf(
        ThemeCase("Material", android.R.style.Theme_Material to true),
        ThemeCase("Material.Light", android.R.style.Theme_Material_Light to true),
        ThemeCase("DeviceDefault", android.R.style.Theme_DeviceDefault to true),
        ThemeCase("DeviceDefault.Light", android.R.style.Theme_DeviceDefault_Light to true),
        ThemeCase("DeviceDefault.DayNight", android.R.style.Theme_DeviceDefault_DayNight to true),
        ThemeCase("Holo.Light", android.R.style.Theme_Holo_Light to true),
        ThemeCase("Theme", android.R.style.Theme to true),
        ThemeCase(
            "Material+Dialog", android.R.style.Theme_Material to true,
            android.R.style.ThemeOverlay_Material_Dialog to true,
        ),
    )
    private val appThemes = listOf(
        ThemeCase("Golden", R.style.Theme_Golden to true),
        // Overlay.Land is a style only in landscape.
        ThemeCase(
            "Golden, overlaid", R.style.Theme_Golden to true, R.style.Overlay_Golden to false,
            R.style.Overlay_Land to false,
        ),
        ThemeCase(
            "Golden, overlaid by force", R.style.Theme_Golden to true, R.style.Overlay_Golden to true,
            R.style.Overlay_Land to true,
        ),
        ThemeCase("none"),
    )

    // The themes that are made under one condition and made again under another: one whose parent is
    // another by night, those with styles over others, of which Overlay.Land is there on one side of
    // a turn alone, and one with a style applied twice, which Theme.rebase applies only where it was
    // applied last (Resources.ThemeKey.append), so that the overlay comes before it.
    private val remadeFrameworkThemes = frameworkThemes.filter { it.name == "DeviceDefault.DayNight" }
    private val remadeAppThemes = appThemes.filter { it.name.startsWith("Golden, ") } + ThemeCase(
        "Golden, overlaid, Golden again", R.style.Theme_Golden to false,
        R.style.Overlay_Golden to false, R.style.Theme_Golden to false,
    )

    private val views = listOf(
        View("TextView", listOf("View", "TextView"), android.R.attr.textViewStyle),
        View("Button", listOf("View", "TextView"), android.R.attr.buttonStyle),
        View("EditText", listOf("View", "TextView"), android.R.attr.editTextStyle),
        View("CheckBox", listOf("View", "TextView"), android.R.attr.checkboxStyle),
        View("the theme", listOf("Theme")),
    )

    // The attributes of an element: by the default style of the theme, or, as golden_missing is in
    // no theme, that of the code.
    private val elements = listOf(
        View("golden_style", listOf("GoldenView"), R.attr.golden_style, R.style.Golden_Default),
        View("golden_missing", listOf("GoldenView"), R.attr.golden_missing, R.style.Golden_Default),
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
        "160dpi" to { densityDpi = 160 },
        "480dpi" to { densityDpi = 480 },
        "ko-KR" to { setLocales(LocaleList.forLanguageTags("ko-KR")) },
    )

    // From which condition to which the configuration changes under a theme: remade_<to>.json.
    private val changes = listOf(
        "default" to "night", "night" to "default", "default" to "sw600dp_land",
    )

    @Test
    fun dumpAll() {
        val target = InstrumentationRegistry.getInstrumentation().targetContext
        val outDir = File(target.filesDir, "golden-styles").apply {
            deleteRecursively()
            mkdirs()
        }
        for ((name, change) in conditions) {
            File(outDir, "$name.json").writeText(dump(target, change).toString(1))
        }
        val changeOf = conditions.toMap()
        for ((index, names) in changes.withIndex()) {
            val (from, to) = names
            // Each its own scale, so that ResourcesManager, which keeps a ResourcesImpl for each
            // configuration it is asked for, makes one for it that no other dump is given after it is
            // updated. Below 1.03, from where Android scales sp by a curve.
            val scale = 1f + (index + 1) / 128f
            File(outDir, "remade_$to.json").writeText(
                dumpRemade(target, scale, changeOf.getValue(from), changeOf.getValue(to)).toString(1),
            )
        }
    }

    private fun configuration(base: Context, change: Configuration.() -> Unit) =
        Configuration(base.resources.configuration).apply {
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

    private fun dump(base: Context, change: Configuration.() -> Unit): JSONObject {
        val config = configuration(base, change)
        val res = base.createConfigurationContext(config).resources
        return dumpDevice(res, config).put("themes", JSONObject().apply {
            for (case in frameworkThemes) put(case.name, dumpTheme(res, res.newTheme(case), case, false))
            for (case in appThemes) put(case.name, dumpTheme(res, res.newTheme(case), case, true))
        })
    }

    /**
     * What themes made for the configuration `from` give after it is changed to `to` and they are
     * made again, by Theme.rebase, as Android makes those of an activity that is kept. `from` in the
     * JSON is the condition before, and `before` of a theme of the app what its attributes were then.
     */
    private fun dumpRemade(
        base: Context, scale: Float, from: Configuration.() -> Unit, to: Configuration.() -> Unit,
    ): JSONObject {
        val first = configuration(base, from).apply { fontScale = scale }
        val res = base.createConfigurationContext(first).resources
        val before = conditionJson(res, first)
        val themes = (remadeFrameworkThemes + remadeAppThemes).map { it to res.newTheme(it) }
        val attributes = themes.map { (_, theme) -> dumpAttributes(res, theme) }

        val second = configuration(base, to).apply { fontScale = scale }
        @Suppress("DEPRECATION")
        res.updateConfiguration(second, res.displayMetrics)
        return dumpDevice(res, second).put("from", before).put("themes", JSONObject().apply {
            for ((i, made) in themes.withIndex()) {
                val (case, theme) = made
                theme.rebase()
                val ofApp = case in remadeAppThemes
                put(case.name, dumpTheme(res, theme, case, ofApp).apply {
                    if (ofApp) put("before", attributes[i])
                })
            }
        })
    }

    private fun dumpDevice(res: Resources, config: Configuration) = JSONObject().apply {
        put("condition", conditionJson(res, config))
        put("metrics", metricsJson(res))
        put("styleables", JSONObject().apply {
            for (name in (views + elements).flatMap { it.styleables }.toSortedSet() + "TextAppearance") {
                put(name, JSONArray(styleable(name).map { res.name(it) }))
            }
        })
    }

    private fun Resources.newTheme(case: ThemeCase): Resources.Theme = newTheme().apply {
        for ((style, force) in case.styles) applyStyle(style, force)
    }

    private fun dumpTheme(
        res: Resources, theme: Resources.Theme, case: ThemeCase, ofApp: Boolean,
    ): JSONObject {
        val out = JSONObject()
        out.put("styles", JSONArray(case.styles.map { (id, force) ->
            (if (force) "!" else "") + res.name(id)
        }))
        out.put("views", JSONObject().apply {
            for (view in views) {
                put(view.name, dumpView(res, theme, null, view))
                if (view.name != "Button") continue
                // As the constructor of TextView reads the textAppearance it was given.
                val appearance = theme.obtainStyledAttributes(
                    null, intArrayOf(android.R.attr.textAppearance), view.defStyleAttr, 0,
                ).use { it.getResourceId(0, 0) }
                put("Button's text", dumpView(
                    res, theme, null, View("", listOf("TextAppearance"), 0, appearance),
                ))
            }
        })
        if (!ofApp) return out

        out.put("attributes", dumpAttributes(res, theme))
        out.put("elements", JSONObject().apply {
            for (view in elements) put(view.name, JSONObject().apply {
                res.getXml(R.xml.golden_views).use { parser ->
                    while (parser.next() != XmlPullParser.END_DOCUMENT) {
                        if (parser.eventType != XmlPullParser.START_TAG || parser.depth != 2) continue
                        put(parser.name, dumpView(res, theme, Xml.asAttributeSet(parser), view, true))
                    }
                }
            })
        })
        return out
    }

    /** Theme.resolveAttribute of each of the app's attributes, with references followed and not. */
    private fun dumpAttributes(res: Resources, theme: Resources.Theme) = JSONObject().apply {
        for (field in R.attr::class.java.fields.sortedBy { it.name }) {
            put(field.name, JSONArray(listOf(true, false).map { follow ->
                val tv = TypedValue()
                if (theme.resolveAttribute(field.getInt(null), tv, follow)) res.show(tv) else JSONObject.NULL
            }))
        }
    }

    private fun dumpView(
        res: Resources, theme: Resources.Theme, set: AttributeSet?, view: View, convert: Boolean = false,
    ): JSONObject {
        // In the order of their ids, as obtainStyledAttributes needs them.
        val attrs = view.styleables.flatMap { styleable(it).asList() }.toSortedSet().toIntArray()
        return theme.obtainStyledAttributes(set, attrs, view.defStyleAttr, view.defStyleRes).use { array ->
            JSONObject().apply {
                put("styleables", JSONArray(view.styleables))
                put("defStyleAttr", if (view.defStyleAttr != 0) res.name(view.defStyleAttr) else "")
                put("defStyleRes", if (view.defStyleRes != 0) res.name(view.defStyleRes) else "")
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
                if (convert) put("converted", JSONObject().apply {
                    for (i in attrs.indices) {
                        if (array.hasValueOrEmpty(i)) put(res.name(attrs[i]), convert(res, array, i))
                    }
                })
            }
        }
    }

    /**
     * What each get function of TypedArray makes of the value: `name=value`, but for those that give
     * their default and those that throw. `resource`, of getResourceId, is the name of what it gives.
     */
    private fun convert(res: Resources, array: TypedArray, i: Int): String {
        val out = mutableListOf<String>()
        fun <T> get(name: String, a: T, b: T, of: (T) -> T) {
            val value = runCatching { of(a) to of(b) }.getOrNull() ?: return
            if (value.first == value.second) out.add("$name=${value.first}")
        }
        get("boolean", true, false) { array.getBoolean(i, it) }
        get("int", 1234567, 7654321) { array.getInt(i, it) }
        get("integer", 1234567, 7654321) { array.getInteger(i, it) }
        get("float", 0.123f, 0.321f) { array.getFloat(i, it) }
        get("color", 1234567, 7654321) { array.getColor(i, it) }
        get("dimension", 0.123f, 0.321f) { array.getDimension(i, it) }
        get("offset", 1234567, 7654321) { array.getDimensionPixelOffset(i, it) }
        get("size", 1234567, 7654321) { array.getDimensionPixelSize(i, it) }
        get("layout", 1234567, 7654321) { array.getLayoutDimension(i, it) }
        get("fraction", 0.123f, 0.321f) { array.getFraction(i, 360, 1234, it) }
        array.getResourceId(i, 0).let { if (it != 0) out.add("resource=${res.name(it)}") }
        array.getString(i)?.let { out.add("string=$it") }
        return out.joinToString(" ")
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

    /** The attributes of a styleable: the app's, or else the framework's own. */
    private fun styleable(name: String): IntArray {
        if (name == "GoldenView") return R.styleable.GoldenView
        return Class.forName("com.android.internal.R\$styleable").getField(name).get(null) as IntArray
    }
}
