package com.itechnika.hydroid.golden.trees

import android.content.Context
import android.content.res.ColorStateList
import android.content.res.Configuration
import android.content.res.Resources
import android.content.res.TypedArray
import android.icu.util.ULocale
import android.os.Build
import android.os.LocaleList
import android.text.Spanned
import android.util.Xml
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Test
import org.junit.runner.RunWith
import org.xmlpull.v1.XmlPullParser
import java.io.File
import java.lang.reflect.InvocationTargetException
import java.util.Locale

/**
 * Dumps what Android makes of the XML files of colors and fonts, of the app and of the framework,
 * and of plurals (#100): default.json and night.json have the colors and the fonts under each
 * theme, and plurals.json the text of each language and quantity. They land in files/golden/, from
 * where scripts/golden/pull_golden.py --app trees copies them to golden/trees/data/, which
 * GoldenTreeTest reads. It calls what is hidden from apps, so it needs
 * `am instrument --no-hidden-api-checks`.
 */
@RunWith(AndroidJUnit4::class)
class TreeDumpTest {

    /** The themes, by name: the style each is of, 0 for a theme with none, null for no theme. */
    private val themes = linkedMapOf(
        "Trees" to R.style.Theme_Trees,
        "Trees.Light" to R.style.Theme_Trees_Light,
        "none" to 0,
        "null" to null,
    )
    private val frameworkThemes = linkedMapOf(
        "Material" to android.R.style.Theme_Material,
        "Material.Light" to android.R.style.Theme_Material_Light,
        "Holo" to android.R.style.Theme_Holo,
        "Holo.Light" to android.R.style.Theme_Holo_Light,
        "Theme" to android.R.style.Theme,
        "DeviceDefault" to android.R.style.Theme_DeviceDefault,
        "DeviceDefault.Light" to android.R.style.Theme_DeviceDefault_Light,
        "null" to null,
    )

    // The states colors are asked for, as a view gives them.
    private val views = listOf(
        intArrayOf(),
        intArrayOf(android.R.attr.state_enabled),
        intArrayOf(android.R.attr.state_enabled, android.R.attr.state_pressed),
        intArrayOf(android.R.attr.state_enabled, android.R.attr.state_focused, android.R.attr.state_pressed),
        intArrayOf(android.R.attr.state_enabled, android.R.attr.state_focused, R.attr.state_tree),
        intArrayOf(android.R.attr.state_checked, android.R.attr.state_selected),
    )

    // Every language ICU has rules for (scripts/gen_plural_rules.py), those of Java and of ICU's own
    // data being added to them, and locales with more than a language.
    private val languages = """
        af ak am an ar ars as asa ast az bal be bem bez bg bho blo bm bn bo br brx bs ca ce
        ceb cgg chr ckb cs csw cv cy da de doi dsb dv dz ee el en eo es et eu fa ff fi fil
        fo fr fur fy ga gd gl gsw gu guw gv ha haw he hi hnj hr hsb hu hy ia id ie ig ii in
        io is it iu iw ja jbo jgo ji jmc jv jw ka kab kaj kcg kde kea kk kkj kl km kn ko
        kok ks ksb ksh ku kw ky lag lb lg lij lkt lld ln lo lt lv mas mg mgo mk ml mn mo mr
        ms mt my nah naq nb nd ne nl nn nnh no nqo nr nso ny nyn om or os osa pa pap pcm pl
        prg ps pt rm ro rof ru rwk sah saq sat sc scn sd sdh se seh ses sg sgs sh shi si sk
        sl sma smi smj smn sms sn so sq sr ss ssy st su sv sw syr ta te teo th ti tig tk tl
        tn to tpi tr ts tzm ug uk ur uz ve vec vi vo vun wa wae wo xh xog yi yo yue zh zu
    """.trim().split(Regex("\\s+"))
    private val locales = listOf(
        "pt-PT", "pt-BR", "pt-AO", "pt-Latn-PT", "pt-Latn-BR", "en-US", "en-XA", "ar-XB", "ar-EG", "fr-CA",
        "sr-Latn", "sr-Latn-RS", "zh-Hant-TW", "zh-CN", "kok-Latn", "kok-Latn-IN", "kok-IN", "ko-KR", "es-419",
        "es-MX", "ru-RU", "deu", "rus-RU", "por-BR", "por-PT", "twi-GH", "hbs", "swc", "tgl", "mol", "gom-Latn",
        "aa-saaho", "aa-ET-saaho", "hy-arevmda", "hy-AM-arevmda", "he-IL", "fil-PH", "nb-NO", "und", "und-KR", "qaa", "qaa-US", "cy,ar", "cy,fr,ar",
        "fr,ar",
    )
    private val quantities = (0..130).toList() + listOf(
        199, 200, 201, 202, 211, 1000, 1001, 1002, 1011, 1100, 2000, 10000, 20000, 21000, 40000, 60000,
        80000, 100000, 100001, 999999, 1000000, 1000001, 1100000, 2000000, 3000000, 10000000, 1000000000,
        Int.MAX_VALUE, -1, -2, -5, -11, -21, -1000000, Int.MIN_VALUE,
    )

    @Test
    fun dumpAll() {
        check(Build.VERSION.SDK_INT >= 36) { "needs API 36, which has SDK_INT_FULL" }
        val target = InstrumentationRegistry.getInstrumentation().targetContext
        val outDir = File(target.filesDir, "golden").apply {
            deleteRecursively()
            mkdirs()
        }
        for ((name, night) in listOf("default" to false, "night" to true)) {
            val config = configuration(target, "en-US", night)
            val res = target.createConfigurationContext(config).resources
            File(outDir, "$name.json").writeText(dumpFiles(res, config).toString(1))
        }
        File(outDir, "plurals.json").writeText(dumpPlurals(target).toString(1))
    }

    private fun configuration(base: Context, tags: String, night: Boolean = false) =
        Configuration(base.resources.configuration).apply {
            densityDpi = 320
            setLocales(LocaleList.forLanguageTags(tags))
            uiMode = (uiMode and Configuration.UI_MODE_NIGHT_MASK.inv()) or
                if (night) Configuration.UI_MODE_NIGHT_YES else Configuration.UI_MODE_NIGHT_NO
            orientation = Configuration.ORIENTATION_PORTRAIT
            smallestScreenWidthDp = 320
            screenWidthDp = 320
            screenHeightDp = 568
            navigation = Configuration.NAVIGATION_NONAV
            navigationHidden = Configuration.NAVIGATIONHIDDEN_YES
        }

    private fun dumpFiles(res: Resources, config: Configuration) = JSONObject().apply {
        put("condition", conditionJson(res, config))
        put("views", JSONArray(views.map { it.joinToString(" ") { state -> res.getResourceName(state) } }))
        // Every color of the app, and what is no color.
        val colors = ids(R.color::class.java) + ids(R.integer::class.java) + ids(R.bool::class.java) +
            ids(R.dimen::class.java) + listOf(R.string.color_text, R.string.app_name, R.xml.tree_views)
        put("themes", JSONObject().apply {
            for ((name, style) in themes) put(name, dumpColors(res, res.theme(style), colors).apply {
                if (style != null) put("elements", dumpElements(res, res.theme(style)!!))
            })
        })
        val frameworkColors = frameworkColors(res)
        val files = frameworkColors.filter { it.value.type == android.util.TypedValue.TYPE_STRING }.keys
        // Its other colors, which those are of: the emulator has its own of some (pull_golden.py).
        put("plain", JSONObject().apply {
            for ((id, value) in frameworkColors) if (id !in files) put(res.getResourceName(id), hex(value.data))
        })
        put("framework", JSONObject().apply {
            for ((name, style) in frameworkThemes) put(name, dumpColors(res, res.theme(style), files))
        })
        put("fonts", JSONObject().apply {
            for (id in ids(R.font::class.java)) put(res.getResourceName(id), dumpFont(res, id))
        })
    }

    private fun ids(type: Class<*>) = type.fields.sortedBy { it.name }.map { it.getInt(null) }

    private fun Resources.theme(style: Int?): Resources.Theme? =
        style?.let { newTheme().apply { if (it != 0) applyStyle(it, true) } }

    /** The colors of the framework, its private ones too, with their values. */
    private fun frameworkColors(res: Resources): Map<Int, android.util.TypedValue> {
        val out = mutableMapOf<Int, android.util.TypedValue>()
        for (type in 1..0xff) {
            var missing = 0
            var entry = 0
            while (missing < 256 && entry <= 0xffff) {
                val id = 0x01000000 or (type shl 16) or entry++
                val typeName = runCatching { res.getResourceTypeName(id) }.getOrNull()
                if (typeName == null) {
                    missing++
                    continue
                }
                missing = 0
                if (typeName != "color") break
                val value = android.util.TypedValue()
                if (runCatching { res.getValue(id, value, true) }.isFailure) continue
                out[id] = value
            }
        }
        return out.toSortedMap(compareBy { res.getResourceName(it) })
    }

    private fun dumpColors(res: Resources, theme: Resources.Theme?, ids: Collection<Int>) = JSONObject().apply {
        // Android keeps a list it has read, and gives it the theme again when it is next asked for,
        // which is not always what it gave first: `first` has those.
        val first = JSONObject()
        put("lists", JSONObject().apply {
            for (id in ids) {
                val read = list(res) { res.getColorStateList(id, theme) }
                val kept = list(res) { res.getColorStateList(id, theme) }
                put(res.getResourceName(id), kept)
                if (read != kept) first.put(res.getResourceName(id), read)
            }
        })
        put("first", first)
        put("colors", JSONObject().apply {
            for (id in ids) put(res.getResourceName(id), attempt { hex(res.getColor(id, theme)) })
        })
    }

    private fun attempt(of: () -> String?): String = try {
        of() ?: "null"
    } catch (e: Exception) {
        "throws"
    }

    private fun hex(color: Int) = "%08x".format(color)

    /**
     * A list as one line: the default color, `stateful` and `opaque` if it is, the color for each of
     * the views, or - for none, and after each | the color and the states of an item.
     */
    private fun list(res: Resources, of: () -> ColorStateList?): String = attempt {
        of()?.let { list ->
            val out = mutableListOf(hex(list.defaultColor))
            if (list.isStateful) out.add("stateful")
            if (list.isOpaque) out.add("opaque")
            for (view in views) {
                val first = list.getColorForState(view, 1)
                out.add(if (first == list.getColorForState(view, 2)) hex(first) else "-")
            }
            @Suppress("UNCHECKED_CAST")
            val states = ColorStateList::class.java.getMethod("getStates").invoke(list) as Array<IntArray>
            val colors = ColorStateList::class.java.getMethod("getColors").invoke(list) as IntArray
            for ((i, color) in colors.withIndex()) {
                out.add("|")
                out.add(hex(color))
                for (state in states[i]) {
                    // 0 of an attribute with no id, as style="".
                    val name = if (state == 0) "0" else res.getResourceName(kotlin.math.abs(state))
                    out.add(if (state < 0) "-$name" else name)
                }
            }
            out.joinToString(" ")
        }
    }

    /** TypedArray.getColorStateList and getColor of the attributes of each element. */
    private fun dumpElements(res: Resources, theme: Resources.Theme) = JSONObject().apply {
        res.getXml(R.xml.tree_views).use { parser ->
            while (parser.next() != XmlPullParser.END_DOCUMENT) {
                if (parser.eventType != XmlPullParser.START_TAG || parser.depth != 2) continue
                val attrs = R.styleable.TreeView
                theme.obtainStyledAttributes(Xml.asAttributeSet(parser), attrs, 0, 0).use { array ->
                    put(parser.name, JSONObject().apply {
                        for ((i, attr) in attrs.withIndex()) {
                            put(res.getResourceName(attr), JSONArray(listOf(
                                list(res) { array.getColorStateList(i) }, color(array, i),
                            )))
                        }
                    })
                }
            }
        }
    }

    private fun color(array: TypedArray, i: Int) = attempt {
        val first = array.getColor(i, 1)
        if (first == array.getColor(i, 2)) hex(first) else "null"
    }

    /** What FontResourcesParser reads of the file, which is what Resources.getFont makes a font of. */
    private fun dumpFont(res: Resources, id: Int): Any {
        val value = android.util.TypedValue()
        res.getValue(id, value, true)
        if (!value.string.endsWith(".xml")) return "file ${value.string}"
        val parser = Class.forName("android.content.res.FontResourcesParser")
        val parse = parser.getMethod("parse", XmlPullParser::class.java, Resources::class.java)
        val family = try {
            res.getXml(id).use { parse.invoke(null, it, res) } ?: return "null"
        } catch (e: InvocationTargetException) {
            return "throws" // which getFont makes a font that is not found of, as of null
        }
        fun Any.get(name: String): Any? = javaClass.getMethod(name).invoke(this)
        return JSONObject().apply {
            if (family.javaClass.simpleName == "ProviderResourceEntry") {
                for (name in listOf("Authority", "Package", "Query", "SystemFontFamilyName", "Certs")) {
                    put(name, family.get("get$name")?.toString() ?: JSONObject.NULL)
                }
            } else put("fonts", JSONArray((family.get("getEntries") as Array<*>).map { font ->
                JSONObject().apply {
                    for (name in listOf("FileName", "Weight", "Italic", "TtcIndex", "VariationSettings")) {
                        put(name, font!!.get("get$name") ?: JSONObject.NULL)
                    }
                }
            }))
        }
    }

    /**
     * `all`: the first letter of the text of plurals/all for each of the quantities, by locale; and
     * `texts`: the texts of the other plurals for the first of them.
     */
    private fun dumpPlurals(base: Context) = JSONObject().apply {
        val tags = (languages + Locale.getISOLanguages() + ULocale.getAvailableLocales().map { it.language })
            .distinct().sorted() + locales
        put("quantities", JSONArray(quantities).toString())
        put("all", JSONObject().apply {
            for (tag in tags) {
                val config = configuration(base, tag)
                val res = base.createConfigurationContext(config).resources
                put(tag, quantities.joinToString("") { res.getQuantityText(R.plurals.all, it) })
            }
        })
        put("texts", JSONObject().apply {
            for (tag in listOf("en-US", "ko-KR", "ar-EG", "ru-RU", "cy,ar")) put(tag, JSONObject().apply {
                val config = configuration(base, tag)
                val res = base.createConfigurationContext(config).resources
                put("condition", conditionJson(res, config))
                for (id in ids(R.plurals::class.java) + R.string.things) {
                    put(res.getResourceName(id), JSONArray((0..12).map { n ->
                        attempt {
                            val text = res.getQuantityText(id, n)
                            (if (text is Spanned) "styled:" else "text:") + text
                        }
                    }))
                }
            })
        })
    }
}
