package com.itechnika.hydroid.golden

import android.content.Context
import android.content.res.Configuration
import android.content.res.Resources
import android.util.DisplayMetrics
import android.util.SparseArray
import android.util.TypedValue
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Test
import org.junit.runner.RunWith
import java.io.File

/**
 * Dumps what TypedValue makes of sizes in sp, and of pixels, under font scales, which Android scales
 * sp by a curve for from 1.03 up. One JSON file per density lands in files/golden-fontscale/;
 * scripts/golden/pull_golden.py copies them to golden/fontscale/data/, where GoldenFontScaleTest
 * compares hydroid-res against them. It reads what is hidden from apps, so it needs
 * `am instrument --no-hidden-api-checks`.
 */
@RunWith(AndroidJUnit4::class)
class FontScaleDumpTest {

    private val densities = listOf(160, 213, 420)

    // The scales of Android's tables, 1.05 to 2, those just below and above the first curve, some
    // between two tables, some that differ from a table in the third decimal alone, which take that
    // table or not, and some past the last.
    private val scales = listOf(
        0.85f, 1f, 1.02f, 1.0299999f, 1.03f, 1.035f, 1.04f, 1.045f, 1.05f, 1.07f, 1.1f, 1.12f, 1.15f,
        1.155f, 1.2f, 1.25f, 1.3f, 1.4f, 1.409f, 1.5f, 1.65f, 1.7999f, 1.8f, 1.9f, 1.999f, 2f, 2.005f,
        2.01f, 2.5f, 3.2f,
    )

    // Taken as sp to turn into pixels, and as pixels to turn into each unit.
    private val sizes = listOf(
        0f, 0.1f, 0.5f, 1f, 2.5f, 4f, 7.9f, 8f, 8.1f, 9f, 10f, 10.5f, 11f, 12f, 13f, 13.7f, 14f, 15f,
        16f, 17f, 18f, 19f, 20f, 21f, 22f, 24f, 25f, 27f, 28f, 30f, 31f, 34f, 36f, 45f, 48f, 57f, 60f,
        72f, 96f, 99.9f, 100f, 100.1f, 112f, 250f, 1000f, 12345.678f, -0.5f, -1f, -8f, -14f, -16f,
        -57f, -100f, -200f,
    )

    private val units = listOf(
        "px" to TypedValue.COMPLEX_UNIT_PX, "dp" to TypedValue.COMPLEX_UNIT_DIP,
        "pt" to TypedValue.COMPLEX_UNIT_PT, "in" to TypedValue.COMPLEX_UNIT_IN,
        "mm" to TypedValue.COMPLEX_UNIT_MM,
    )

    private val dimens = listOf("text_body" to R.dimen.text_body, "complex_sp" to R.dimen.complex_sp)

    // Android keeps the converters it makes, in FontScaleConverterFactory.sLookupTables with those it
    // has from the start, and makes later ones of those next to them. So each scale is dumped with
    // the tables of the start alone, as the first an app is given.
    private val lookupTables = Class.forName("android.content.res.FontScaleConverterFactory")
        .getDeclaredField("sLookupTables").apply { isAccessible = true }
    private val converter = DisplayMetrics::class.java.getField("fontScaleConverter")

    @Test
    fun dumpAll() {
        val target = InstrumentationRegistry.getInstrumentation().targetContext
        val outDir = File(target.filesDir, "golden-fontscale").apply {
            deleteRecursively()
            mkdirs()
        }
        val atStart = lookupTables.get(null) as SparseArray<*>
        check(atStart.size() == 8) { "a scale was used before: ${atStart.size()} tables" }
        try {
            for (density in densities) {
                // A line for each scale.
                val lines = scales.map { scale ->
                    lookupTables.set(null, atStart.clone())
                    dump(resources(target, density, scale), scale).toString().also {
                        val kept = (lookupTables.get(null) as SparseArray<*>).size()
                        val made = scale >= 1.03f && atStart.indexOfKey((scale * 100f).toInt()) < 0
                        check(kept == if (made) 9 else 8) { "$scale leaves $kept tables" }
                    }
                }
                val res = resources(target, density, 1f)
                val head = JSONObject().apply {
                    put("condition", conditionJson(res, res.configuration))
                    put("metrics", metricsJson(res))
                    put("sizes", numbers(sizes))
                    put("derived", JSONObject().apply {
                        for ((name, unit) in units) put(name, numbers(sizes.map {
                            TypedValue.deriveDimension(unit, it, res.displayMetrics)
                        }))
                    })
                }
                File(outDir, "${density}dpi.json").writeText(
                    "[\n" + (listOf(head.toString()) + lines).joinToString(",\n") + "\n]\n",
                )
            }
        } finally {
            lookupTables.set(null, atStart)
        }
    }

    private fun resources(base: Context, density: Int, scale: Float): Resources {
        val config = Configuration(base.resources.configuration).apply {
            densityDpi = density
            fontScale = scale
        }
        return base.createConfigurationContext(config).resources.also {
            check(it.configuration.fontScale == scale) { "$scale became ${it.configuration.fontScale}" }
        }
    }

    private fun dump(res: Resources, scale: Float) = JSONObject().apply {
        val metrics = res.displayMetrics
        put("fontScale", scale.toDouble())
        put("scaledDensity", metrics.scaledDensity.toDouble())
        put("curve", converter.get(metrics) != null)
        // applyDimension of each size in sp, and deriveDimension of as many pixels to sp.
        put("px", numbers(sizes.map {
            TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, it, metrics)
        }))
        put("sp", numbers(sizes.map {
            TypedValue.deriveDimension(TypedValue.COMPLEX_UNIT_SP, it, metrics)
        }))
        // Of each dimen: its data, getDimension, getDimensionPixelOffset and getDimensionPixelSize.
        put("dimens", JSONObject().apply {
            for ((name, id) in dimens) {
                val tv = TypedValue()
                res.getValue(id, tv, true)
                put(name, JSONArray().apply {
                    put(tv.data)
                    put(res.getDimension(id).toDouble())
                    put(res.getDimensionPixelOffset(id))
                    put(res.getDimensionPixelSize(id))
                })
            }
        })
    }

    private fun numbers(values: List<Float>) = JSONArray(values.map { it.toDouble() })
}
