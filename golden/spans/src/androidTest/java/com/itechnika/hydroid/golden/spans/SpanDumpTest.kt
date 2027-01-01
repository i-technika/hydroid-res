package com.itechnika.hydroid.golden.spans

import android.content.Context
import android.content.res.Configuration
import android.content.res.TypedArray
import android.os.Build
import android.os.LocaleList
import android.text.Annotation
import android.text.Spanned
import android.text.TextUtils
import android.text.style.AbsoluteSizeSpan
import android.text.style.BackgroundColorSpan
import android.text.style.BulletSpan
import android.text.style.ForegroundColorSpan
import android.text.style.LineBreakConfigSpan
import android.text.style.RelativeSizeSpan
import android.text.style.StrikethroughSpan
import android.text.style.StyleSpan
import android.text.style.SubscriptSpan
import android.text.style.SuperscriptSpan
import android.text.style.TextAppearanceSpan
import android.text.style.TypefaceSpan
import android.text.style.URLSpan
import android.text.style.UnderlineSpan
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
 * Dumps the spans Android makes of the tags of a text (StringBlock.applyStyles), read in every way
 * an app reads one: getText, getQuantityText, getTextArray and TypedArray.getText. They land in
 * files/golden/spans.json, which scripts/golden/pull_golden.py --app spans copies to
 * golden/spans/data/, where GoldenSpanTest compares hydroid-res, by its C and C++ API, against it.
 * It reads the height of a <font>, which is hidden from apps, so it needs
 * `am instrument --no-hidden-api-checks`.
 */
@RunWith(AndroidJUnit4::class)
class SpanDumpTest {

    private val quantities = listOf(0, 1, 2)

    @Test
    fun dumpAll() {
        check(Build.VERSION.SDK_INT >= 36) { "needs API 36, which has SDK_INT_FULL" }
        val target = InstrumentationRegistry.getInstrumentation().targetContext
        val outDir = File(target.filesDir, "golden").apply {
            deleteRecursively()
            mkdirs()
        }
        File(outDir, "spans.json").writeText(dump(target).toString(1))
    }

    private fun dump(base: Context): JSONObject {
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
        }
        val res = base.createConfigurationContext(config).resources
        val theme = res.newTheme()
        return JSONObject().apply {
            put("condition", conditionJson(res, config))
            put("getText", JSONObject().apply {
                for ((name, id) in ids(R.string::class.java)) put(name, text { res.getText(id) })
            })
            put("quantities", JSONArray(quantities))
            put("getQuantityText", JSONObject().apply {
                for ((name, id) in ids(R.plurals::class.java)) {
                    put(name, JSONArray(quantities.map { text { res.getQuantityText(id, it) } }))
                }
            })
            put("getTextArray", JSONObject().apply {
                for ((name, id) in ids(R.array::class.java)) {
                    put(name, JSONArray(res.getTextArray(id).map { text { it } }))
                }
            })
            // TypedArray.getText: of an array, of a style and of an element.
            put("array", JSONObject().apply {
                for ((name, id) in ids(R.array::class.java)) put(name, texts(res.obtainTypedArray(id)))
            })
            put("style", texts(theme.obtainStyledAttributes(R.style.Spans, R.styleable.SpanView)))
            res.getXml(R.xml.span_view).use { parser ->
                while (parser.next() != XmlPullParser.START_TAG) Unit
                val set = Xml.asAttributeSet(parser)
                put("element", texts(theme.obtainStyledAttributes(set, R.styleable.SpanView, 0, 0)))
            }
        }
    }

    private fun ids(type: Class<*>) = type.fields.sortedBy { it.name }.map { it.name to it.getInt(null) }

    private fun texts(array: TypedArray) = array.use {
        JSONArray((0 until it.length()).map { i -> text { it.getText(i) } })
    }

    /**
     * A text and its spans, in the order Android has them, or the name of the exception. A span is
     * one line, `start end flags class`, and then what it is made of, `name=value`.
     */
    private fun text(read: () -> CharSequence): JSONObject = JSONObject().apply {
        val text = try {
            read()
        } catch (e: RuntimeException) {
            put("throws", e.javaClass.simpleName)
            return@apply
        }
        put("text", text.toString())
        if (text !is Spanned) return@apply
        put("spans", JSONArray(text.getSpans(0, text.length, Any::class.java).map {
            "${text.getSpanStart(it)} ${text.getSpanEnd(it)} ${text.getSpanFlags(it)} ${describe(it)}"
        }))
    }

    private fun describe(span: Any): String {
        val of = when (span) {
            is StyleSpan -> " style=${span.style}"
            is RelativeSizeSpan -> " size=${span.sizeChange}"
            is AbsoluteSizeSpan -> " size=${span.size} dip=${span.dip}"
            is TypefaceSpan -> " family=${span.family}"
            is ForegroundColorSpan -> " color=${hex(span.foregroundColor)}"
            is BackgroundColorSpan -> " color=${hex(span.backgroundColor)}"
            is TextAppearanceSpan -> " color=${hex(span.textColor.defaultColor)}"
            is BulletSpan -> " gap=${span.gapWidth}"
            is URLSpan -> " url=${span.url}"
            is Annotation -> " ${span.key}=${span.value}"
            is LineBreakConfigSpan -> span.lineBreakConfig.run {
                " style=$lineBreakStyle word=$lineBreakWordStyle hyphenation=$hyphenation"
            }
            is TextUtils.TruncateAt -> " $span"
            is UnderlineSpan, is StrikethroughSpan, is SubscriptSpan, is SuperscriptSpan -> ""
            else -> {
                check(span.javaClass.name == "android.content.res.StringBlock\$Height") { span.javaClass.name }
                val size = span.javaClass.getDeclaredField("mSize").apply { isAccessible = true }
                " size=${size.getInt(span)}"
            }
        }
        return span.javaClass.simpleName + of
    }

    private fun hex(color: Int) = "%08x".format(color)
}
