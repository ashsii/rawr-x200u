package com.rawr.camera.settings.preferences

import android.content.Context
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.test.core.app.ApplicationProvider
import com.rawr.camera.settings.model.*
import java.io.File
import kotlin.test.*
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class UltrawideIsoTest {
    private val settings = SettingsCatalog.initialState().values
    private val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), settings)
    private val defaults = LensProfileCodec.decode(File("src/main/cpp/camera/profiles/vivo_x200_ultra.json").readText())!!
    private val extended = LensExposure(extended = true, isoMax = 12_800)

    @Test fun onlyUltrawideRoutesExtendIsoAndFreshInstallsStillFollowDeviceDefaults() {
        assertEquals(setOf("14", "H14"), defaults.filter { it.camera == LensCamera("4") }.map { it.name }.toSet())
        defaults.forEach { lens ->
            assertEquals(if (lens.camera == LensCamera("4")) extended else LensExposure(), lens.image.exposure)
        }
        val prefs = repository.encodeForBackup(settings.copy(lensProfiles = null)).toMutablePreferences()
        repository.seedUltrawideIso(prefs, defaults)
        assertNull(repository.decodeBackup(prefs)!!.lensProfiles)
    }

    @Test fun upgradePreservesCustomRangesAndLaterOptOut() {
        val wide = LensProfile("Renamed", "4").copy(enabled = false)
        val highRes = LensProfile("H14", "4").image { copy(exposure = LensExposure(true, 0, 2_000_000_000L)) }
        val unchanged = listOf(
            LensProfile("Main", "3"),
            LensProfile("Physical", "4", "3"),
            LensProfile("Custom", "4").image { copy(exposure = LensExposure(true, 6400)) },
            LensProfile("Disabled", "4").image { copy(exposure = LensExposure(false, 6400)) }
        )
        val before = listOf(wide, highRes) + unchanged
        val prefs = repository.encodeForBackup(settings.copy(lensProfiles = before)).toMutablePreferences()
        repository.seedUltrawideIso(prefs, defaults)
        assertEquals(listOf(
            wide.image { copy(exposure = extended) },
            highRes.image { copy(exposure = extended.copy(shutterMaxNs = 2_000_000_000L)) }
        ) + unchanged, repository.decodeBackup(prefs)!!.lensProfiles)

        prefs[stringPreferencesKey("lens_profiles")] = LensProfileCodec.encode(before)
        repository.seedUltrawideIso(prefs, defaults)
        assertEquals(before, repository.decodeBackup(prefs)!!.lensProfiles)
    }
}
