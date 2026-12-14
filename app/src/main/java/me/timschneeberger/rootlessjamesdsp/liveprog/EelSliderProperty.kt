package me.timschneeberger.rootlessjamesdsp.liveprog

import timber.log.Timber

/**
 * A JSFX style slider declaration: `slider1:0.5<0,1>Mix`.
 *
 * The value lives in the declaration line itself, so changing the value is a
 * text edit of that line. The label is the preference title.
 */
class EelSliderProperty(
    val index: Int,
    label: String,
    default: Float?,
    value: Float,
    minimum: Float,
    maximum: Float,
    step: Float
) : EelNumberRangeProperty<Float>("slider$index", label, default, value, minimum, maximum, step) {

    override fun manipulateProperty(contents: String): String? {
        return replaceValue(index, valueAsString(), contents)
    }

    override fun toString(): String {
        return "${super.toString()}; sliderIndex=$index"
    }

    companion object : IPropertyCompanion {
        /** Must match LIVEPROG_SLIDERS in jdsp_header.h. */
        const val MAX_SLIDERS = 8

        /** `slider2:0.5<0,1,0.01>Gain (dB)`, range and step are optional. */
        override val definitionRegex =
            """^\s*slider\s*(?<idx>[1-8])\s*:\s*(?<def>-?\d*\.?\d*)?\s*(?:<\s*(?<min>-?\d*\.?\d*)\s*,\s*(?<max>-?\d*\.?\d*)\s*(?:,\s*(?<step>-?\d*\.?\d*)\s*)?>)?(?<desc>[^\n]*)$""".toRegex()

        @Suppress("UNUSED_VARIABLE")
        override fun parse(line: String, contents: String): EelBaseProperty? {
            val match = definitionRegex.matchEntire(line) ?: return null
            val groups = match.groups

            val idx = groups["idx"]?.value?.toIntOrNull() ?: return null
            if (idx < 1 || idx > MAX_SLIDERS) {
                return null
            }

            val def = groups["def"]?.value?.takeIf { it.isNotBlank() }?.toFloatOrNull()
            val min = groups["min"]?.value?.toFloatOrNull()
            val max = groups["max"]?.value?.toFloatOrNull()
            val step = groups["step"]?.value?.toFloatOrNull()
            val desc = groups["desc"]?.value?.trim().orEmpty()

            val low = min ?: 0f
            val high = max ?: 1f
            if (low >= high) {
                Timber.e("Invalid slider range (slider$idx, min=$low, max=$high)")
                return null
            }

            try {
                return EelSliderProperty(
                    idx,
                    desc.ifBlank { "Slider $idx" },
                    def,
                    def ?: 0f,
                    low,
                    high,
                    step?.takeIf { it > 0f } ?: 0.01f
                ).also { Timber.d("Found slider property: $it") }
            } catch (ex: NumberFormatException) {
                Timber.e("Failed to parse slider declaration (slider$idx)")
                Timber.e(ex)
            }
            return null
        }

        /** Replaces the value that follows `sliderN:` in the script text. */
        fun replaceValue(index: Int, replacement: String, contents: String): String? {
            if (index < 1 || index > MAX_SLIDERS)
                return null
            val regex = """^(\s*slider\s*$index\s*:\s*)(-?\d*\.?\d*)""".toRegex(RegexOption.MULTILINE)
            val match = regex.find(contents) ?: return null
            val range = match.groups[2]?.range ?: return null
            return contents.replaceRange(range, replacement)
        }
    }
}
