package com.rawr.camera.settings.ui

import android.Manifest
import android.content.ActivityNotFoundException
import android.content.Intent
import android.content.pm.PackageManager
import android.provider.Settings
import android.view.KeyEvent
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.focusable
import androidx.compose.foundation.layout.*
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.LifecycleResumeEffect
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.rawr.camera.CameraButtonService
import com.rawr.camera.R
import com.rawr.camera.ShutterKey
import com.rawr.camera.i18n.tr
import com.rawr.camera.settings.architecture.*
import com.rawr.camera.settings.model.*
import com.rawr.camera.ui.exposeTestTags
import kotlin.math.roundToInt

@Composable
internal fun CaptureSettings(state: SettingsUiState, dispatch: SettingsDispatch) {
    val context = LocalContext.current
    var shutterKey by remember(context) { mutableStateOf(ShutterKey.load(context)) }
    val shortcutConnected by CameraButtonService.connected.collectAsStateWithLifecycle()
    var showShortcut by remember { mutableStateOf(false) }
    if (showShortcut) {
        AlertDialog(
            modifier = Modifier.exposeTestTags().testTag(SettingsTestTags.CAMERA_SHORTCUT_DIALOG),
            onDismissRequest = { showShortcut = false },
            title = { Text(tr("Press once to open Rawr")) },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    Text(context.getString(R.string.camera_button_description))
                    Text(tr("Turn Rawr camera button on or off in Android Accessibility. If needed, use Shutter button here to teach Rawr your camera key. Volume keys stay local to the viewfinder."))
                }
            },
            confirmButton = {
                TextButton(
                    modifier = Modifier.testTag(SettingsTestTags.CAMERA_SHORTCUT_ACCESSIBILITY),
                    onClick = {
                        showShortcut = false
                        try {
                            context.startActivity(Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS))
                        } catch (_: ActivityNotFoundException) {
                            Toast.makeText(context, tr("Open Accessibility in Android Settings."), Toast.LENGTH_LONG).show()
                        }
                    }
                ) { Text(tr("Open Accessibility")) }
            },
            dismissButton = {
                TextButton(onClick = { showShortcut = false }, modifier = Modifier.testTag(SettingsTestTags.CAMERA_SHORTCUT_CANCEL)) {
                    Text(tr("Cancel"))
                }
            }
        )
    }
    var learningShutter by remember { mutableStateOf(false) }
    if (learningShutter) {
        ShutterKeyDialog(
            onDismiss = { learningShutter = false },
            onSave = {
                ShutterKey.save(context, it)
                shutterKey = it
                learningShutter = false
            }
        )
    }
    fun locationPermitted() = listOf(Manifest.permission.ACCESS_FINE_LOCATION, Manifest.permission.ACCESS_COARSE_LOCATION)
        .any { context.checkSelfPermission(it) == PackageManager.PERMISSION_GRANTED }
    var locationGranted by remember(context) { mutableStateOf(locationPermitted()) }
    LifecycleResumeEffect(context) {
        locationGranted = locationPermitted()
        onPauseOrDispose { }
    }
    val locationPermission = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { granted ->
        locationGranted = granted.values.any { it }
        if (locationGranted) dispatch.invoke(SetLocationTagging(true))
    }
    val lenses = state.values.effectiveLensProfiles(LocalLensHardware.current.deviceDefaults)
    val enabledLenses = lenses.filter { it.enabled }
    SettingsPageContainer {
        SettingsGroup {
            SettingsRow(
                title = "Lens",
                value = enabledLenses.joinToString(" · ") { it.name }.ifEmpty { null },
                testTag = SettingsTestTags.row("Capture", "lens"),
                onClick = { dispatch.invoke(OpenSection(SettingsSection.Lens)) }
            )
            SettingDivider()
            SettingsRow(
                title = "Shutter button",
                value = shutterKey?.label() ?: "Camera and Volume Down",
                testTag = SettingsTestTags.row("Capture", "shutter_button"),
                onClick = { learningShutter = true }
            )
            SettingDivider()
            SettingsRow(
                title = "Press once to open Rawr",
                value = if (shortcutConnected) "Connected" else "Off",
                testTag = SettingsTestTags.row("Capture", "camera_shortcut"),
                onClick = { showShortcut = true }
            )
            SettingDivider()
            ToggleSubmenuRow(
                title = "Multiframe",
                checked = state.values.experimentalMultiframeEnabled,
                value =
                    if (state.values.experimentalMultiframeEnabled) {
                        state.values.multiframeTuning.mergeAlgorithm.label
                    } else {
                        "Off"
                    },
                testTag = SettingsTestTags.row("Capture", "multiframe"),
                onOpen = { dispatch.invoke(OpenSection(SettingsSection.Multiframe)) },
                onCheckedChange = { dispatch.invoke(SetExperimentalMultiframeEnabled(it)) }
            )
            SettingDivider()
            SettingsRow(
                title = "Auto Exposure",
                value = if (state.values.rawrAe.enabled) "Rawr" else "Device",
                testTag = SettingsTestTags.row("Capture", "exposure"),
                onClick = { dispatch.invoke(OpenSection(SettingsSection.Exposure)) }
            )
            SettingDivider()
            SettingsSwitchRow(
                title = "OIS",
                checked = state.values.oisEnabledPreference,
                enabled = state.capabilities.oisSupported
            ) { dispatch.invoke(SetOisPreference(it)) }
            SettingDivider()
            SettingsSwitchRow(
                title = "Face Detection",
                checked = state.values.faceDetectionEnabled,
                testTag = SettingsTestTags.row("Capture", "face_detection")
            ) { dispatch.invoke(SetFaceDetectionEnabled(it)) }
            SettingDivider()
            SettingsSwitchRow(
                title = "Location Tagging",
                checked = state.values.locationTagging && locationGranted,
                testTag = SettingsTestTags.row("Capture", "location_tagging")
            ) { enabled ->
                locationGranted = locationPermitted()
                if (!enabled || locationGranted) {
                    dispatch.invoke(SetLocationTagging(enabled))
                } else {
                    locationPermission.launch(arrayOf(Manifest.permission.ACCESS_COARSE_LOCATION, Manifest.permission.ACCESS_FINE_LOCATION))
                }
            }
        }
    }
}

private fun ShutterKey.label() = "${KeyEvent.keyCodeToString(code).removePrefix("KEYCODE_")} · $code / $scan"

@Composable
private fun ShutterKeyDialog(onDismiss: () -> Unit, onSave: (ShutterKey?) -> Unit) {
    val focus = remember { FocusRequester() }
    var detected by remember { mutableStateOf<ShutterKey?>(null) }
    var servicePress by remember { mutableStateOf<Long?>(null) }
    val connected by CameraButtonService.connected.collectAsStateWithLifecycle()
    var status by remember { mutableStateOf("No key detected yet.") }
    fun detect(event: KeyEvent, fromService: Boolean = false) {
        if (event.action != KeyEvent.ACTION_DOWN || event.repeatCount != 0) return
        if (event.keyCode == KeyEvent.KEYCODE_BACK || event.keyCode == KeyEvent.KEYCODE_ESCAPE) return
        detected = ShutterKey.candidate(event.keyCode, event.scanCode)
        // The same press can arrive first via Accessibility, then through the dialog.
        if (fromService) servicePress = event.downTime
        status = when {
            event.keyCode == KeyEvent.KEYCODE_FOCUS -> "Focus only. Press all the way down."
            detected == null -> "No usable key code."
            !ShutterKey.matchesShortcut(event.keyCode, event.scanCode, detected) || event.isPrintingKey ->
                "Viewfinder only. This key cannot open Rawr."
            servicePress == event.downTime -> "Detected by Accessibility."
            connected -> "Detected in Rawr only. Accessibility did not receive this press."
            else -> "Turn on “Press once to open Rawr” to use this key outside the app."
        }
    }
    AlertDialog(
        modifier = Modifier.exposeTestTags().testTag(SettingsTestTags.SHUTTER_KEY_DIALOG)
            .onPreviewKeyEvent {
                val event = it.nativeKeyEvent
                if (event.keyCode == KeyEvent.KEYCODE_BACK || event.keyCode == KeyEvent.KEYCODE_ESCAPE) {
                    return@onPreviewKeyEvent false
                }
                detect(event)
                true
            }
            .focusRequester(focus)
            .focusable(),
        onDismissRequest = onDismiss,
        title = { Text(tr("Shutter button")) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                LaunchedEffect(focus) { focus.requestFocus() }
                val dialogView = LocalView.current
                LifecycleResumeEffect(dialogView) {
                    CameraButtonService.learning = { event ->
                        val focused = dialogView.hasWindowFocus()
                        if (focused) detect(event, fromService = true)
                        focused
                    }
                    onPauseOrDispose { CameraButtonService.learning = null }
                }
                Text(tr("Fully press the camera button, then tap Save."))
                detected?.let { Text(it.label(), modifier = Modifier.testTag(SettingsTestTags.SHUTTER_KEY_DETECTED)) }
                Text(tr(status), modifier = Modifier.testTag(SettingsTestTags.SHUTTER_KEY_STATUS))
                if (detected == null) {
                    Text(tr("Try Volume Down to check detection. If only that works, Android may not be passing the camera button to Rawr."))
                }
            }
        },
        confirmButton = {
            TextButton(
                onClick = { onSave(detected) },
                enabled = detected != null,
                modifier = Modifier.testTag(SettingsTestTags.SHUTTER_KEY_SAVE)
            ) { Text(tr("Save")) }
        },
        dismissButton = {
            TextButton(onClick = { onSave(null) }, modifier = Modifier.testTag(SettingsTestTags.SHUTTER_KEY_RESET)) { Text(tr("Reset")) }
            TextButton(onClick = onDismiss, modifier = Modifier.testTag(SettingsTestTags.SHUTTER_KEY_CANCEL)) { Text(tr("Cancel")) }
        }
    )
}

@Composable
internal fun OisSettings(state: SettingsUiState, dispatch: SettingsDispatch) {
    SettingsPageContainer {
        SettingsGroup {
            SettingsSwitchRow(
                title = "OIS",
                checked = state.values.oisEnabledPreference
            ) { dispatch.invoke(SetOisPreference(it)) }
        }
    }
}

@Composable
internal fun ExposureSettings(state: SettingsUiState, dispatch: SettingsDispatch) {
    // Optimistic until probed so a supporting camera never flashes disabled.
    val hardware = LocalLensHardware.current
    val prioritySupported by produceState(true, hardware) { value = hardware.aePrioritySupported() }
    val boostLimited = state.values.maxPostGainId != "gain.100"
    val mainsRegion = com.rawr.camera.integration.MainsRegion.current(LocalContext.current)
    SettingsPageContainer {
        val ae = state.values.rawrAe
        val setAe: (RawrAeSettings) -> Unit = { dispatch.invoke(SetRawrAeSettings(it)) }
        SettingsGroup(
            title = "Auto Exposure",
            description =
                if (ae.enabled) {
                    "Rawr picks shutter and ISO in Auto, shutter priority and ISO priority, for photo and video."
                } else {
                    "Auto uses the camera's own exposure."
                }
        ) {
            SegmentedOptionRow(
                options = listOf("Device AE", "Rawr AE"),
                selected = if (ae.enabled) 1 else 0,
                onSelect = { setAe(ae.copy(enabled = it == 1)) }
            )
            if (ae.enabled) {
                RawrAeChoice(
                    "Metering", RawrMetering.entries, ae.metering, { it.label },
                    "Long-press the viewfinder to meter a spot. Matrix also leans toward the focus area",
                    {
                        when (it) {
                            RawrMetering.Matrix ->
                                "Whole frame, centre counts more. Darkens a little to save highlights; lets windows and very bright skies clip"
                            RawrMetering.CenterWeighted ->
                                "Average weighted to the centre. Bright areas pull it darker; no highlight protection"
                            RawrMetering.Average ->
                                "Whole-frame average. Bright areas pull it darker; no highlight protection"
                            RawrMetering.Highlight -> "Keeps the brightest areas just below white; the rest may go dark"
                        }
                    }
                ) { setAe(ae.copy(metering = it)) }
                RawrAeChoice(
                    "Night Look", RawrNightLook.entries, ae.nightLook, { it.label }, null,
                    {
                        when (it) {
                            RawrNightLook.Natural -> "Dim scenes stay dark, like they look"
                            RawrNightLook.Bright -> "Dim scenes only slightly darker than day"
                            RawrNightLook.Off -> "Every scene at day brightness"
                        }
                    }
                ) { setAe(ae.copy(nightLook = it)) }
                SettingDivider()
                StandaloneNumericSliderRow(
                    identity = "rawr_ae_slowest_shutter",
                    label = "Slowest Shutter",
                    supportingText = "In dim light the shutter never goes slower than this; ISO makes up the rest. " +
                        "Auto is 1/15 s for photo and the frame time for video",
                    minimum = 0f,
                    maximum = RawrShutterLimit.MAX_POSITION.toFloat(),
                    step = 1f,
                    decimals = 0,
                    value = RawrShutterLimit.positionOf(ae.maxShutterNs).toFloat(),
                    defaultValue = 0f,
                    valueFormatter = { RawrShutterLimit.label(it.roundToInt()) },
                    textEntry = SliderTextEntry(
                        prefix = "1/", hint = "Whole number, 5 to 125. Empty or 0 is Auto",
                        toText = { position -> RawrShutterLimit.denominatorAt(position.roundToInt()).takeIf { position >= 1f }?.toString().orEmpty() },
                        parse = { text ->
                            val t = text.trim()
                            if (t.isEmpty() || t == "0") 0f
                            else t.toIntOrNull()?.let(RawrShutterLimit::positionOfDenominator)?.toFloat()
                        }
                    )
                ) { setAe(ae.copy(maxShutterNs = RawrShutterLimit.nsAt(it.roundToInt()))) }
                RawrAeChoice(
                    "Shutter / ISO Balance", RawrBalance.entries, ae.balance, { it.label },
                    "Shifts the shutter by whole stops and ISO makes up the difference, so brightness stays the same. " +
                        "No effect in bright light",
                    {
                        when (it) {
                            RawrBalance.LowIso -> "Shutter 1 stop slower, half the ISO: cleaner, more blur"
                            RawrBalance.Balanced -> "Shutter and ISO as the light needs"
                            RawrBalance.Faster -> "Shutter 1 stop faster, double the ISO"
                            RawrBalance.Fastest -> "Shutter 2 stops faster, four times the ISO"
                        }
                    }
                ) { setAe(ae.copy(balance = it)) }
                RawrAeChoice(
                    "Digital Gain",
                    RawrDigitalGain.entries,
                    ae.digitalGain,
                    { it.label },
                    "Brightening past the sensor's highest real ISO, applied after RAW; DNGs carry it as BaselineExposure. " +
                        "Maximum has no limit and gets noisy in the dark"
                ) { setAe(ae.copy(digitalGain = it)) }
                RawrAeChoice("Adaptation Speed", RawrAeSpeed.entries, ae.speed, { it.label }, null) {
                    setAe(ae.copy(speed = it))
                }
            }
            if (!ae.enabled) {
                // The camera's own AE ceiling; rawr AE uses Longest Shutter instead.
                SettingDivider()
                SelectorDropdownRow(state, ChoiceSelectorKind.AutoMinFps, dispatch)
            }
            SettingDivider()
            DropdownChoiceRow(
                title = "Anti-flicker",
                selected = state.values.antiFlicker,
                values = AntiFlicker.entries,
                // With rawr AE, Auto keeps to 60 Hz where the mains is; on 50 Hz it looks for flicker.
                label = { value ->
                    val fixed = value == AntiFlicker.Auto && ae.enabled && mainsHzForRegion(mainsRegion) == 60
                    if (fixed) "${value.label} (60 Hz)" else value.label
                },
                supportingText = "Keeps shutter speeds in step with mains lighting so it doesn't band. " +
                    "Applies to both auto exposures; no effect in Manual. With rawr AE in a 50 Hz country, Auto " +
                    "limits the shutter only while it sees lights flicker; pick 50 Hz if bands still show."
            ) { dispatch.invoke(SetAntiFlicker(it)) }
        }
        // Device AE only: rawr AE has its own Digital Gain and runs S/I itself.
        if (!ae.enabled) {
            SettingsGroup(
                title = "Brightness Boost",
                description = "Digital gain the camera adds in low light, applied evenly to the whole image."
            ) {
                SelectorDropdownRow(state, ChoiceSelectorKind.MaxPostGain, dispatch)
                if (boostLimited) {
                    SettingDivider()
                    DropdownChoiceRow(
                        title = "Above the Limit",
                        selected = state.values.highlightProtection,
                        values = HighlightProtection.entries,
                        label = { it.label },
                        optionText = { it.kneeSummary }
                    ) { dispatch.invoke(SetHighlightProtection(it)) }
                }
            }
            SettingsGroup(
                description =
                    if (prioritySupported) {
                        "Turn on to lock both shutter and ISO together. When off, locking the shutter keeps ISO " +
                            "automatic in Photo and Video. Rawr adjusts ISO if the camera lacks shutter priority. " +
                            "ISO priority requires camera support."
                    } else {
                        "This camera has no shutter/ISO priority; locking shutter or ISO always enters full Manual."
                    }
            ) {
                SettingsSwitchRow(
                    title = "Full Manual Instead of Priority",
                    checked = state.values.aePriorityDisabled || !prioritySupported,
                    enabled = prioritySupported
                ) { dispatch.invoke(SetAePriorityDisabled(it)) }
            }
        }
    }
}

@Composable
internal fun JpegSettings(state: SettingsUiState, dispatch: SettingsDispatch) {
    val tone = state.values.imageTone
    SettingsPageContainer {
        SettingsGroup {
            NumericSliderRow(ImageToneSpecs.jpegQuality, tone.jpegQuality) {
                dispatch.invoke(SetNumericValue(ImageToneNumericParameter.JpegQuality, it))
            }
            SettingDivider()
            SelectorDropdownRow(state, ChoiceSelectorKind.JpegChromaSubsampling, dispatch)
            SettingDivider()
            SelectorDropdownRow(state, ChoiceSelectorKind.OutputColorSpace, dispatch, title = "Color Space")
            SettingDivider()
            SettingsSwitchRow(
                title = "Ultra HDR",
                checked = state.values.ultraHdrEnabled,
                onCheckedChange = { dispatch.invoke(SetUltraHdrEnabled(it)) }
            )
        }
    }
}

@Composable
internal fun DngSettings(state: SettingsUiState, dispatch: SettingsDispatch) {
    SettingsPageContainer {
        SettingsGroup(
            description = "Lossless writes compressed DNGs at roughly half the size. Uncompressed keeps the legacy byte layout."
        ) {
            SelectorDropdownRow(state, ChoiceSelectorKind.DngCompression, dispatch, title = "Compression")
        }
    }
}

@Composable
private fun <T> RawrAeChoice(
    title: String,
    values: List<T>,
    selected: T,
    label: (T) -> String,
    summary: String?,
    optionText: ((T) -> String?)? = null,
    onSelected: (T) -> Unit
) {
    SettingDivider()
    DropdownChoiceRow(
        title = title,
        selected = selected,
        values = values,
        label = label,
        supportingText = summary,
        optionText = optionText,
        onSelect = onSelected
    )
}
