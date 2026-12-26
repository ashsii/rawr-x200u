package com.rawr.camera.settings.ui

/**
 * Stable automation identifiers for Settings.
 *
 * Titles repeat across sections (`DCG`, `Exposure`, `Film Simulation`) and values embed
 * live state, so UI tests must match on these tags instead of text. Tags are constant
 * across state and navigation. Adding a tag never changes visuals.
 */
object SettingsTestTags {
    const val SCREEN_HOME = "settings_home"
    const val TOPBAR_BACK = "settings_topbar_back"
    const val CAMERA_SHORTCUT_DIALOG = "camera_shortcut_dialog"
    const val CAMERA_SHORTCUT_ACCESSIBILITY = "camera_shortcut_accessibility"
    const val CAMERA_SHORTCUT_CANCEL = "camera_shortcut_cancel"
    const val SHUTTER_KEY_DIALOG = "shutter_key_dialog"
    const val SHUTTER_KEY_DETECTED = "shutter_key_detected"
    const val SHUTTER_KEY_STATUS = "shutter_key_status"
    const val SHUTTER_KEY_SAVE = "shutter_key_save"
    const val SHUTTER_KEY_RESET = "shutter_key_reset"
    const val SHUTTER_KEY_CANCEL = "shutter_key_cancel"

    fun homeEntry(section: String): String = "settings_home_$section"

    fun sectionRoot(section: String): String = "settings_section_$section"

    fun row(section: String, slug: String): String = "settings_row_${section}_$slug"

    fun selectorRoot(kind: String): String = "settings_selector_$kind"

    fun selectorOption(kind: String, id: String): String = "settings_option_${kind}_$id"

    fun filmSubPage(section: String): String = "settings_filmsim_$section"

    fun filmDetail(detail: String): String = "settings_filmdetail_$detail"

    /** URL-safe slug for building tags from titles. Letters/digits only, lowercase. */
    fun slug(text: String): String {
        val s = text.lowercase().map { if (it.isLetterOrDigit()) it else '_' }.joinToString("")
        return s.trim('_').replace(Regex("_+"), "_").take(48).ifBlank { "row" }
    }
}
