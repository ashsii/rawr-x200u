package com.rawr.camera.settings.architecture

import com.rawr.camera.architecture.CaptureReducer
import com.rawr.camera.architecture.CycleVideoFps
import com.rawr.camera.architecture.SetScreenFlash
import com.rawr.camera.fixtures.CaptureFixtures
import com.rawr.camera.model.CaptureMode
import com.rawr.camera.model.CaptureUiState
import com.rawr.camera.model.ToneParameter
import com.rawr.camera.model.withToneParameter
import com.rawr.camera.model.RenderProfileSelection
import com.rawr.camera.settings.model.*
import com.rawr.camera.video.VideoAspect
import com.rawr.camera.video.VideoResolutionMode
import kotlin.test.*

class SettingsEditsTest {
    private val defaults = SettingsCatalog.initialState().values

    @Test fun flashChoicesAreIndependentAcrossFacingAndMode() {
        val initial = CaptureUiState(CaptureFixtures.baseline(), frontFacing = true)
        val photo = CaptureReducer.reduce(initial, SetScreenFlash(true))
        assertTrue(photo.screenFlashEnabled)
        val video = photo.copy(captureMode = CaptureMode.Video)
        assertFalse(video.screenFlashEnabled)
        val both = CaptureReducer.reduce(video, SetScreenFlash(true))
        assertTrue(both.screenFlashEnabled)
        val videoOnly = CaptureReducer.reduce(both.copy(captureMode = CaptureMode.Photo), SetScreenFlash(false))
        val saved = defaults.copy(flashMode = FlashMode.Auto, videoTorch = true)
            .withCapturePreferenceChanges(initial, videoOnly)
        val restored = CaptureReducer.reduce(initial, saved.capturePreferences())
        assertFalse(restored.screenFlashEnabled)
        assertTrue(restored.copy(captureMode = CaptureMode.Video).screenFlashEnabled)
        assertEquals(0, restored.hardwareFlashMode)
        assertEquals(0, restored.copy(captureMode = CaptureMode.Video).hardwareFlashMode)
        val rear = restored.copy(frontFacing = false)
        assertEquals(FlashMode.Auto.ordinal, rear.hardwareFlashMode)
        assertEquals(3, rear.copy(captureMode = CaptureMode.Video).hardwareFlashMode)
        assertFalse(rear.copy(captureMode = CaptureMode.Video).screenFlashEnabled)
    }

    @Test fun toneEditsOnlyAffectTheSelectedRenderProfile() {
        val profile = ImportedLutProfile("lut", "LUT", emptyList())
        val other = ImportedLutProfile("other", "Other", emptyList())
        val original = defaults.copy(
            colorRenderProfile = ColorRenderProfile.UserLut,
            selectedUserLutProfileId = profile.id,
            userLutProfiles = listOf(profile, other)
        )
        val edited = original.editActiveProfileTone { it.withToneParameter(ToneParameter.Contrast, 30f) }
        assertEquals(30f, edited.userLutProfiles.first().tone.contrast)
        assertEquals(other, edited.userLutProfiles.last())
        assertEquals(original.rawrBaseTone, edited.rawrBaseTone)
    }

    @Test fun neutralProfileEditsLeaveLutToneAlone() {
        val profile = ImportedLutProfile("lut", "LUT", emptyList())
        val edited = defaults.copy(userLutProfiles = listOf(profile)).editActiveProfileTone {
            it.withToneParameter(ToneParameter.Shadows, -20f)
        }
        assertEquals(-20f, edited.rawrBaseTone.shadows)
        assertEquals(profile, edited.userLutProfiles.single())
    }

    @Test fun captureScrubClampsQuantizesAndKeepsPresetIdentity() {
        val initial = defaults.copy(selectedFilmPresetId = "origin")
        val edited = initial.withFilmNumeric(
            SetFilmSimNumericValue(FilmSimNumericParameter.GrainAmount, 0.726f),
            quantize = true, enableGrain = true
        )
        assertEquals(0.73f, edited.filmSimLook.grainAmount)
        assertTrue(edited.filmSimLook.grainEnabled)
        assertEquals("origin", edited.selectedFilmPresetId)
        val clamped = initial.withFilmNumeric(
            SetFilmSimNumericValue(FilmSimNumericParameter.GrainAmount, 100f), quantize = true
        )
        assertEquals(FilmSimSpecs.forParameter(FilmSimNumericParameter.GrainAmount).maximum, clamped.filmSimLook.grainAmount)
    }

    @Test fun capturePreferenceEditPreservesNewerValuesFromOtherScreens() {
        val before = com.rawr.camera.model.CaptureUiState(com.rawr.camera.fixtures.CaptureFixtures.baseline())
        val latest = defaults.copy(filmSimEnabled = true, videoFps = 24)
        val edited = latest.withCapturePreferenceChanges(before, before.copy(jpegEnabled = false))
        assertFalse(edited.jpegEnabled)
        assertTrue(edited.filmSimEnabled)
        assertEquals(24, edited.videoFps)
    }

    @Test fun cycledRatesRoundTripWithEveryVideoFraming() {
        val initial = CaptureUiState(CaptureFixtures.baseline())
        for (resolution in VideoResolutionMode.entries) for (aspect in VideoAspect.entries) {
            val selected = initial.copy(captureMode = CaptureMode.Video, videoResolution = resolution, videoAspect = aspect)
            var cycled = selected
            for (fps in listOf(60, 24)) {
                cycled = CaptureReducer.reduce(cycled, CycleVideoFps)
                val saved = defaults.withCapturePreferenceChanges(initial, cycled)
                val restored = CaptureReducer.reduce(initial, saved.capturePreferences())
                assertEquals(fps, restored.videoFps)
                assertEquals(resolution, restored.videoResolution)
                assertEquals(aspect, restored.videoAspect)
            }
        }
        assertEquals(30, defaults.copy(videoFps = 120).capturePreferences().videoFps)
    }

    @Test fun aSavedRateOf48ContinuesAt60() {
        val saved = defaults.copy(videoFps = 48, videoFrontFps = 48).capturePreferences()
        assertEquals(60, saved.videoFps)
        assertEquals(60, saved.videoFrontFps)
        val state = CaptureReducer.reduce(CaptureUiState(CaptureFixtures.baseline(), captureMode = CaptureMode.Video), saved)
        assertEquals(24, CaptureReducer.reduce(state, CycleVideoFps).videoFps)
    }

    @Test fun ratesAreSharedWithinEachFacingAndSurviveRestore() {
        val initial = CaptureUiState(CaptureFixtures.baseline(), captureMode = CaptureMode.Video)
        val rear = initial.copy(selectedLensId = "14", videoRearFps = 60)
        val saved = defaults.withCapturePreferenceChanges(initial, rear)
        val selfie = rear.copy(selectedLensId = "SELF", frontFacing = true)
        assertEquals(30, selfie.videoFps)
        assertEquals(saved, saved.withCapturePreferenceChanges(rear, selfie))
        val changed = CaptureReducer.reduce(CaptureReducer.reduce(selfie, CycleVideoFps), CycleVideoFps)
        val both = saved.withCapturePreferenceChanges(selfie, changed)
        val restored = CaptureReducer.reduce(initial.copy(frontFacing = true), both.capturePreferences())
        assertEquals(24, restored.videoFps)
        for (lens in listOf("14", "35", "85")) {
            assertEquals(60, restored.copy(selectedLensId = lens, frontFacing = false).videoFps)
        }
        assertEquals(30, defaults.copy(videoFrontFps = 120).capturePreferences().videoFrontFps)
    }

    @Test fun toneOnlyEditsDoNotTriggerACapturePreferenceRestore() {
        val edited = defaults.editActiveProfileTone { it.copy(contrast = 20f) }
        assertEquals(defaults.capturePreferences(), edited.capturePreferences())
    }

    @Test fun resetPreservesDisabledGrain() {
        val initial = defaults.copy(filmSimLook = defaults.filmSimLook.copy(grainEnabled = false))
        val edited = initial.withFilmNumeric(SetFilmSimNumericValue(
            FilmSimNumericParameter.GrainAmount,
            FilmSimSpecs.forParameter(FilmSimNumericParameter.GrainAmount).defaultValue
        ))
        assertFalse(edited.filmSimLook.grainEnabled)
        assertSame(initial, initial.withFilmPreset("missing"))
    }
}

class AgxLookReducerTest {
    private val state = SettingsCatalog.initialState().let {
        it.copy(values = it.values.copy(colorRenderProfile = ColorRenderProfile.AgX, agxPreset = AgxPreset.Smooth))
    }

    @Test fun savedLookReappliesItsBaseAndValues() {
        val edited = state.withValues(state.values.withAgxValue(AgxParameter.Contrast, 2f))
        val saved = reduceAgxLooks(edited, SaveAgxLook(" Mine "))
        val look = saved.values.agxLooks.single()
        assertEquals("Mine", look.name)
        assertEquals(look, saved.values.matchingAgxLook())
        val elsewhere = saved.withValues(saved.values.copy(agxPreset = AgxPreset.Default,
            agxValues = emptyMap()))
        val applied = reduceAgxLooks(elsewhere, ApplyAgxLook(look.id))
        assertEquals(AgxPreset.Smooth, applied.values.agxPreset)
        assertEquals(2f, applied.values.activeAgxValues().valueOf(AgxParameter.Contrast))
    }

    @Test fun importsGetDistinctIds() {
        val a = reduceAgxLooks(state, ImportAgxLook("A", AgxPreset.Default, AgxPreset.Default.defaults))
        val b = reduceAgxLooks(a, ImportAgxLook("B", AgxPreset.Default, AgxPreset.Default.defaults))
        assertEquals(2, b.values.agxLooks.map { it.id }.distinct().size)
    }

    @Test fun savedLookRemainsSelectedThroughEditRenameUpdateAndDelete() {
        val saved = reduceAgxLooks(state.withValues(state.values.withAgxValue(AgxParameter.Contrast, 2f)), SaveAgxLook("Mine"))
        val look = saved.values.agxLooks.single()
        assertEquals(look, saved.values.selectedAgxLook())
        assertFalse(saved.values.isAgxModified())
        val edited = saved.withValues(saved.values.withAgxValue(AgxParameter.Contrast, 2.4f))
        assertEquals(look, edited.values.selectedAgxLook())
        assertTrue(edited.values.isAgxModified())
        val renamed = reduceAgxLooks(edited, RenameAgxLook(look.id, "Renamed"))
        assertEquals("Renamed", renamed.values.activeProfileLabel())
        assertTrue(renamed.values.isAgxModified())
        val updated = reduceAgxLooks(renamed, UpdateAgxLook(look.id))
        assertFalse(updated.values.isAgxModified())
        assertEquals(2.4f, updated.values.activeAgxDefaults().valueOf(AgxParameter.Contrast))
        val editedAgain = updated.values.withAgxValue(AgxParameter.Contrast, 3f)
        assertEquals(2.4f, editedAgain.withAgxDefault(AgxParameter.Contrast).activeAgxValues().valueOf(AgxParameter.Contrast))
        val bothModes = updated.withValues(updated.values.copy(videoAgxPreset = look.base, videoAgxLookId = look.id))
        val deleted = reduceAgxLooks(bothModes, DeleteAgxLook(look.id)).values
        assertNull(deleted.selectedAgxLookId)
        assertNull(deleted.videoAgxLookId)
        assertEquals(updated.values.activeAgxValues(), deleted.activeAgxValues())
        assertEquals(look.base.defaults, deleted.activeAgxDefaults())
    }
}

class LookDraftTest {
    private val defaults = SettingsCatalog.initialState().values
    private val factory = FilmFactoryPresets.all.let { it[0].id to it[1].id }

    private fun SettingsValues.grain(v: Float) = withFilmNumeric(SetFilmSimNumericValue(FilmSimNumericParameter.GrainAmount, v))

    @Test fun filmEditSurvivesSwitchingAwayAndBack() {
        val (a, b) = factory
        val onA = defaults.withFilmPreset(a)
        val edited = onA.grain(0.9f)
        val onB = edited.withFilmPreset(b)
        assertEquals(FilmFactoryPresets.all[1].look, onB.filmSimLook)
        val back = onB.withFilmPreset(a)
        assertEquals(0.9f, back.filmSimLook.grainAmount)
        assertTrue(back.isFilmPresetModified())
        assertTrue(back.filmDrafts.isEmpty())
    }

    @Test fun filmRevertAndUntouchedSwitchLeaveNoDraft() {
        val (a, b) = factory
        val onB = defaults.withFilmPreset(a).withFilmPreset(b)
        assertTrue(onB.filmDrafts.isEmpty())
        val reverted = defaults.withFilmPreset(a).grain(0.9f).withFilmPreset(a)
        assertFalse(reverted.isFilmPresetModified())
        assertTrue(reverted.filmDrafts.isEmpty())
    }

    @Test fun deletingAFilmPresetDropsItsDraft() {
        val saved = reduceFilmSettings(SettingsCatalog.initialState().let { it.withValues(it.values.withFilmPreset(factory.first).grain(0.8f)) }, SaveFilmPreset("Mine"))
        val mine = saved.values.selectedFilmPresetId!!
        val away = saved.values.grain(0.5f).withFilmPreset(factory.second)
        assertEquals(0.5f, away.filmDrafts.getValue(mine).grainAmount)
        val deleted = reduceFilmSettings(saved.withValues(away), DeleteFilmPreset(mine)).values
        assertTrue(deleted.filmDrafts.isEmpty())
    }

    @Test fun savingAndUpdatingFilmPresetsFromTheLiveEditStillWork() {
        val start = SettingsCatalog.initialState().let { it.withValues(it.values.withFilmPreset(factory.first).grain(0.8f)) }
        val saved = reduceFilmSettings(start, SaveFilmPreset("Mine"))
        val mine = saved.values.filmPresets.single()
        assertEquals(0.8f, mine.look.grainAmount)
        assertFalse(saved.values.isFilmPresetModified())
        val edited = saved.withValues(saved.values.grain(0.4f).withFilmPreset(factory.second).withFilmPreset(mine.id))
        assertTrue(edited.values.isFilmPresetModified())
        val updated = reduceFilmSettings(edited, UpdateFilmPreset(mine.id)).values
        assertEquals(0.4f, updated.filmPresets.single().look.grainAmount)
        assertFalse(updated.isFilmPresetModified())
        assertTrue(updated.filmDrafts.isEmpty())
    }

    private val agx = SettingsCatalog.initialState().let {
        it.copy(values = it.values.copy(colorRenderProfile = ColorRenderProfile.AgX, agxPreset = AgxPreset.Smooth))
    }

    @Test fun savedAgxLookDraftSurvivesSwitchingBetweenLooksOfOneBase() {
        val one = reduceAgxLooks(agx.withValues(agx.values.withAgxValue(AgxParameter.Contrast, 2f)), SaveAgxLook("One"))
        val a = one.values.agxLooks.single()
        val two = reduceAgxLooks(one.withValues(one.values.withAgxLook(a.base, null).withAgxValue(AgxParameter.Contrast, 3f)), SaveAgxLook("Two"))
        val b = two.values.agxLooks.single { it.id != a.id }
        var v = two.values.withRenderProfile(RenderProfileSelection.SavedAgx(a.id))
        assertEquals(2f, v.activeAgxValues().valueOf(AgxParameter.Contrast))
        v = v.withAgxValue(AgxParameter.Contrast, 2.6f)
        v = v.withRenderProfile(RenderProfileSelection.SavedAgx(b.id))
        assertEquals(3f, v.activeAgxValues().valueOf(AgxParameter.Contrast))
        assertFalse(v.isAgxModified())
        v = v.withRenderProfile(RenderProfileSelection.SavedAgx(a.id))
        assertEquals(2.6f, v.activeAgxValues().valueOf(AgxParameter.Contrast))
        assertTrue(v.isAgxModified())
        assertEquals(a, v.selectedAgxLook())
    }

    @Test fun builtInEditSurvivesSelectingASavedLookOnTheSameBase() {
        val saved = reduceAgxLooks(agx.withValues(agx.values.withAgxValue(AgxParameter.Contrast, 2f)), SaveAgxLook("Mine"))
        val look = saved.values.agxLooks.single()
        var v = saved.values.withRenderProfile(RenderProfileSelection.Agx(look.base)).withAgxValue(AgxParameter.Contrast, 1.5f)
        v = v.withRenderProfile(RenderProfileSelection.SavedAgx(look.id))
        assertEquals(2f, v.activeAgxValues().valueOf(AgxParameter.Contrast))
        v = v.withRenderProfile(RenderProfileSelection.Agx(look.base))
        assertEquals(1.5f, v.activeAgxValues().valueOf(AgxParameter.Contrast))
        assertNull(v.selectedAgxLook())
    }

    @Test fun reselectingTheActiveSavedLookReverts_andBuiltInReselectKeepsEdits() {
        val saved = reduceAgxLooks(agx.withValues(agx.values.withAgxValue(AgxParameter.Contrast, 2f)), SaveAgxLook("Mine"))
        val look = saved.values.agxLooks.single()
        val edited = saved.values.withAgxValue(AgxParameter.Contrast, 2.5f)
        assertFalse(edited.withRenderProfile(RenderProfileSelection.SavedAgx(look.id)).isAgxModified())
        val builtIn = saved.values.withRenderProfile(RenderProfileSelection.Agx(look.base)).withAgxValue(AgxParameter.Contrast, 1.2f)
        assertEquals(1.2f, builtIn.withRenderProfile(RenderProfileSelection.Agx(look.base)).activeAgxValues().valueOf(AgxParameter.Contrast))
    }

    @Test fun savingOrUpdatingClearsTheDraftAndDeletingDropsIt() {
        val saved = reduceAgxLooks(agx.withValues(agx.values.withAgxValue(AgxParameter.Contrast, 2f)), SaveAgxLook("Mine"))
        val look = saved.values.agxLooks.single()
        val away = saved.values.withAgxValue(AgxParameter.Contrast, 2.5f).withRenderProfile(RenderProfileSelection.Agx(look.base))
        assertEquals(2.5f, away.agxDrafts.getValue(look.id).valueOf(AgxParameter.Contrast))
        val deleted = reduceAgxLooks(saved.withValues(away), DeleteAgxLook(look.id)).values
        assertTrue(deleted.agxDrafts.isEmpty())
        val back = away.withRenderProfile(RenderProfileSelection.SavedAgx(look.id))
        val updated = reduceAgxLooks(saved.withValues(back), UpdateAgxLook(look.id)).values
        assertTrue(updated.agxDrafts.isEmpty())
        assertEquals(2.5f, updated.agxLooks.single().values.valueOf(AgxParameter.Contrast))
    }
}
