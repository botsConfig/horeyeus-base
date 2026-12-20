// Prowseir for Android — colour palettes, ported 1:1 from the desktop build (config.hpp, 2.4.0). by roman a. s. arco
package com.prowseir.browser.ui

/** One theme. Field names and meaning match the desktop ThemePalette; colours are ARGB ints. */
class Palette(
    val key: String,
    val label: String,
    val bg: Int,
    val bar: Int,
    val panel: Int,
    val card: Int,
    val fg: Int,
    val muted: Int,
    val border: Int,
    val strong: Int,
    val accent: Int,
    val accentFg: Int,
    val ok: Int,
    val info: Int,
    val danger: Int,
    val isLight: Boolean,
) {
    // Derived exactly like desktop with_derived_colors().
    val tor: Int = if (isLight) 0xFF7C3AED.toInt() else 0xFFA855F7.toInt()
    val onOk: Int = if (isLightColor(ok)) 0xFF0E0E14.toInt() else 0xFFFFFFFF.toInt()
    val onDanger: Int = if (isLightColor(danger)) 0xFF0E0E14.toInt() else 0xFFFFFFFF.toInt()

    /** The fixed dark look of private tabs: Velvet Night surfaces, the user's accent. */
    fun incognito(): Palette {
        val o = Themes.byKey("oled")
        return Palette(key, label, o.bg, o.bar, o.panel, o.card, o.fg, o.muted, o.border, o.strong,
            if (isLight) o.accent else accent, if (isLight) o.accentFg else accentFg, o.ok, o.info, o.danger, false)
    }

    companion object {
        fun hex(s: String): Int = (0xFF000000 or s.removePrefix("#").toLong(16)).toInt()

        /** Same perceived-luminance test as desktop is_hex_light(). */
        fun isLightColor(c: Int): Boolean {
            val r = (c shr 16) and 0xFF
            val g = (c shr 8) and 0xFF
            val b = c and 0xFF
            return (r * 299 + g * 587 + b * 114) / 1000 >= 150
        }

        fun alpha(c: Int, a: Float): Int = (c and 0x00FFFFFF) or ((a * 255f + 0.5f).toInt().coerceIn(0, 255) shl 24)

        /** `over` drawn on `base` with opacity `a`, as an opaque colour. */
        fun mix(base: Int, over: Int, a: Float): Int {
            fun ch(shift: Int): Int {
                val x = (base shr shift) and 0xFF
                val y = (over shr shift) and 0xFF
                return (x + (y - x) * a + 0.5f).toInt().coerceIn(0, 255)
            }
            return (0xFF shl 24) or (ch(16) shl 16) or (ch(8) shl 8) or ch(0)
        }
    }
}

object Themes {
    private fun p(key: String, label: String, light: Boolean, vararg c: String) = Palette(
        key, label, Palette.hex(c[0]), Palette.hex(c[1]), Palette.hex(c[2]), Palette.hex(c[3]), Palette.hex(c[4]),
        Palette.hex(c[5]), Palette.hex(c[6]), Palette.hex(c[7]), Palette.hex(c[8]), Palette.hex(c[9]),
        Palette.hex(c[10]), Palette.hex(c[11]), Palette.hex(c[12]), light)

    // Order and labels: desktop UserConfig::all_themes(); colours: palette_preset().
    val all: List<Palette> = listOf(
        p("obsidian", "Playful Violet", false, "#121216", "#1A1A20", "#202028", "#26262F", "#ECECF2", "#A0A0B0",
            "#30303A", "#F4F4FA", "#8B8BFF", "#0E0E14", "#4ADE80", "#60A5FA", "#F87171"),
        p("oled", "Velvet Night", false, "#08040F", "#130B22", "#1B1030", "#160D28", "#FFFFFF", "#CBBBE0",
            "#3C2859", "#A77EE0", "#FFF066", "#160D2B", "#52F7C4", "#C084FC", "#FF6685"),
        p("light", "Lavender Day", true, "#F7F7FA", "#FFFFFF", "#FFFFFF", "#F0F0F5", "#16161C", "#5E5E6E",
            "#E2E2EA", "#0E0E14", "#5B5BF0", "#FFFFFF", "#1E9E5A", "#2E7FD9", "#D93A3A"),
        p("cyberpunk", "Sunset Pop", false, "#221036", "#33184F", "#3F1E61", "#381B57", "#FFF6FB", "#E6C5DE",
            "#6E3B8F", "#FF85B3", "#FFB84D", "#261038", "#6CF0C8", "#FF85B3", "#FF5E84"),
        p("solarized", "Ocean Drift", false, "#0F1C2E", "#162942", "#1D3454", "#182E4A", "#F5F9FF", "#B8CAE0",
            "#31517A", "#7EE8FA", "#7EE8FA", "#0B1929", "#5EF2C2", "#93C5FD", "#FF758F"),
        p("emerald", "Mint Meadow", false, "#0E1F1C", "#152E29", "#1C3B35", "#17332D", "#F4FFFB", "#B7DED4",
            "#2F5C52", "#6BF5C5", "#F2E75A", "#122621", "#6BF5C5", "#5EEAD4", "#FF758F"),
        p("crimson", "Berry Glow", false, "#260F21", "#381731", "#471E3F", "#3F1A37", "#FFF7FB", "#E6BFD8",
            "#703561", "#FF85B3", "#FFE66D", "#2B1025", "#64F0C4", "#F472B6", "#FF6B8B"),
    )

    fun byKey(key: String): Palette = all.firstOrNull { it.key == key } ?: all[0]
}
