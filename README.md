<p align="center">
  <img src="docs/assets/rawr-logo.png" alt="Rawr logo" width="200">
</p>

# Rawr

An Android RAW based camera application with GPU image processing, film simulation, JPEG/DNG
capture, video recording, and DNG renderer.

Requires RAW camera access and compatible Vulkan hardware. General device compatibility is not yet established.

## Build

For current development work, do not build an APK until explicitly instructed by the user.
Agents must update this README to reflect their changes; see [agent guidelines](AGENTS.md).
For each app change, the fork revision is incremented as the fourth component of
the release `versionName` (for example, `0.5.2.1`, then `0.5.2.2`).
See the [APK build workflow](AGENTS.md#building-apks) for debug and release builds in the Windows/WSL workspace.

Use JDK 17, an Android SDK, and `uv` on macOS or Linux. Install the pinned components:

```sh
sdkmanager 'platforms;android-36' 'build-tools;36.0.0' 'ndk;29.0.14206865' 'cmake;3.31.6'
export ANDROID_HOME=/path/to/android-sdk
./gradlew :app:assembleDebug
```

Debug APK: `app/build/outputs/apk/debug/app-debug.apk`.
Install explicitly with `adb install -r <apk>`. The ashsii fork uses
`com.ashsii.rawr` for release and `com.ashsii.rawr.debug` for debug. These
install alongside stock Rawr, with separate settings and permissions. Enable
the camera button service for the new install if you use the shortcut.
The fourth version number tracks fork releases (e.g. `0.5.2.1`, `0.5.2.2`).

For an optimized release APK, run `./gradlew :app:assembleRelease`. Without
release signing configured, Gradle writes
`app/build/outputs/apk/release/app-release-unsigned.apk` as an intermediate.
For local installation, follow the [APK build workflow](AGENTS.md#building-apks)
to produce `app-release-local.apk`.

On the configured Windows workspace, from the parent `rawr-app` folder, run
`powershell -NoProfile -ExecutionPolicy Bypass -File .\rawr-release.ps1` to mirror
the current checkout, build and sign the release, and verify it. The command copies
the signed APK into `app/build/outputs/apk/release/` before running the release
artifact check; a failed check returns a nonzero exit code and reports the failure.

See [build and signing](docs/build.md), [native architecture](app/src/main/cpp/ARCHITECTURE.md),
and [native modules](native/README.md).

## Upstream baseline

This fork is based on [adityawarmanfw/rawr `main`](https://github.com/adityawarmanfw/rawr/tree/main)
through [`882e113`](https://github.com/adityawarmanfw/rawr/commit/882e1132663afb75d0b76c4aa2c560cbb482e6ad)
(#235, still capture colour handling and swapchain pipeline caching).

### Changes in this fork

- **Rawr AE anti-flicker (0.5.2.19):** Where mains is 50 Hz, **Anti-flicker**
  on **Auto** now looks for flicker instead of always assuming it. Rawr AE limits
  the shutter to whole flicker periods only while it sees lights flicker, so
  without flicker it can reach 360° at 60 fps. At 24 and 30 fps it still uses 40
  and 30 ms, which cost almost no light. In the viewfinder it briefly checks again
  after 4 s, then less often (every 32 s at most) or when the light changes; while
  recording, anti-flicker can turn on but stays on until the clip ends. **50 Hz**,
  **60 Hz**, **Off** and 60 Hz countries work as before. Changing Anti-flicker, the
  frame rate or the ISO limits now also takes effect at once in steady light.
- **Device AE at 60 fps (0.5.2.18):** Rawr no longer retries anti-flicker modes
  when Device AE uses a very short shutter. On the X200 Ultra's **14** and
  **35**, the phone usually stays near 1/600 s (36°, shown as 45°) at 60 fps and
  raises ISO instead. For a longer shutter, use **S** at 360°, or Rawr AE with
  **Anti-flicker** off.
- **48 fps removed (0.5.2.17):** Video offers **24**, **30** and **60** fps. Saved
  settings and backups that use 48 continue at 60.
- **360° video shutter timing (0.5.2.16):** In **S**, Manual and Rawr AE, a 360°
  video shutter is now 0.2 ms shorter than the frame at every rate (16.47 ms at
  60 fps). On the X200 Ultra a full-length shutter slowed the sensor to
  59.44 fps and dropped about one frame every 1.8 seconds.
- **X200 Ultra 14 mm ISO (0.5.2.15):** Photo and Video can now request up to
  **ISO 12,800** on the **14** and **H14** ultrawide profiles in Device AE
  shutter priority, Manual and Rawr AE. Device Auto already reports 12,800
  despite Camera2 advertising a 3,200 limit. The phone may still clamp manual
  requests. Existing saved ultrawide lenses get the new default once, without
  replacing custom ISO limits or changing shutter limits. To use the advertised
  limit again, set **Exposure range → Highest ISO** to **0** in the lens editor.
- **Device AE shutter priority (0.5.2.14):** From Auto, adjust **SS** or select
  **S** to hold a shutter speed in Photo or a shutter angle in Video. ISO stays
  automatic and EV compensation remains available. Rawr uses the camera's
  shutter priority when supported. On manual sensors without it, Rawr meters
  ISO for S only. Auto/On flash temporarily uses the camera's flash metering.
  Double-tap **SS** to return to Device Auto. If locking SS goes straight to M,
  turn off **Full Manual Instead of Priority** in Exposure settings.
- **Upstream sync (0.5.2.11):** Adds the Face Detection setting, regional
  anti-flicker for Rawr AE, GPU Ultra HDR gainmap fitting and DNG fixes.
  This fork keeps its UTC video timestamps instead of upstream's local-offset format.
- **Video capture dates (0.5.2.5):** New MP4 and MOV files write the embedded
  creation date in UTC so gallery apps that assume UTC don't apply the local
  time-zone offset twice. Filenames still use the capture's local time, and
  photo timestamps are unchanged. Existing videos are not rewritten.
- **Video rates (0.5.2.8):** Tap **FPS** to cycle **24 → 30 → 60 → 24**.
  Rear lenses share one rate and front lenses share another. Both start from
  the previous saved rate on upgrade and persist across resolutions (1080p,
  4K and Open Gate), aspect ratios, restarts and video settings backups.
  On the X200 Ultra, Rawr tries the requested fixed sensor rate even if it
  isn't advertised. It never duplicates frames. A slower sensor fails the
  startup check before a file is created. In the 0.5.2.5 diagnostics the rear sensors reached 60 but the
  front RAW stream remained at 30.
  At 60 fps, the Adreno path writes 8-bit NV12 or 10-bit P010 directly
  into HEVC input buffers. An empty release fence no longer triggers RGB
  fallback. Incompatible buffers still use RGBA. Large high-rate recordings
  use a half-width, half-height monitor, with preview and metering limited
  to about 30 updates/s. File dimensions and bit depth are unchanged.
  Actual file rate depends on GPU and encoder throughput. Check
  `VIDEO_60_PIPELINE` for drops and GPU timings and `VIDEO_60_ENCODED` in
  logcat for file rate and gaps.
  Device AE and the front camera try a separate video recording request.
  As in upstream, the Video shutter control shows the nearest available
  angle preset (for example, 360° for a measured 324°). The exposure monitor
  shows the actual shutter speed. Rawr AE can use up to 360° at every video
  rate, subject to camera limits, anti-flicker and the Longest Shutter setting.
- **Front screen flash:** On a front lens, tap the lightning bolt to switch
  between **OFF** and **SCREEN**, or use **Screen flash** in quick controls.
  The display stays lit in the front-camera viewfinder, even before taking a
  photo or starting a video. The top bar and the screen around the
  front camera stay black to reduce reflections from screen protectors.
  The preview and controls below the bar still provide light, and the overlay
  is never written to photos or video.
  Rawr restores window brightness when you turn the light off, switch to a
  rear lens, or leave the viewfinder. Front Photo and
  Video remember their own choices, separate from the rear flash and video
  torch. Multiframe capture uses only lit frames, or a fresh single frame
  when the camera cannot provide enough timestamped frames.
- Exposure mode, shutter speed (angle in Video), ISO and EV compensation are
  saved separately for **rear Photo, rear Video, front Photo and front Video**.
  All lenses on the same side share that mode's settings. For example, a rear
  Photo shutter of 1/128 s stays locked when you switch lenses, visit Video,
  use the front camera or reopen Rawr. Auto frames while a lens starts no
  longer cancel the lock. Double-tap SS to release it in the current group
  only. A lens with tighter limits uses a supported value without overwriting
  the saved choice.
- **White balance** also remembers Auto, a preset, or manual temperature and
  tint separately for rear Photo, rear Video, front Photo, and front Video.
  Lenses on the same side share the setting, and it survives reopening Rawr.
  A lens that cannot use the saved setting falls back to Auto without erasing it.
- **Press once to open Rawr:** In **Settings → Capture → Press once to open
  Rawr**, tap **Open Accessibility** and enable **Rawr camera button**. Return
  to Capture and check that the shortcut says **Connected**. To disable it,
  turn off the same Android service.
- From another app, press the camera button fully once to open Rawr without
  taking a photo. Holding the button as Rawr opens won't fire the shutter.
  Press again in the viewfinder to take a photo or start/stop video.
  The shortcut does not override volume keys or bypass the lock screen.
- In the viewfinder, Android's Camera key and Volume Down take a photo or
  start/stop video. Held-key repeats and focus half-presses don't fire the shutter.
  If the vivo X200 Ultra camera control sends a different key, open **Settings →
  Capture → Shutter button**, fully press it and tap **Save**. **Reset** clears
  the extra binding. With the service enabled, the detector can also see keys
  delivered only to Accessibility. Look for **Detected by Accessibility** before
  saving a custom shortcut. If no camera key appears, try Volume Down
  as a check. If Vivo's own camera opens, disable its camera button shortcut
  if available. OriginOS may reserve the button or restrict background launches;
  screen-off operation is not guaranteed.
- The optional service checks hardware key events locally. It does not read
  window contents or log keystrokes. Only a binding you save is persisted.
  Detection needs no polling, timers or wake locks.

## Checks

On an unlocked phone with the debug app installed, check both camera button
dialogs without changing the binding or enabling the service:

```sh
scripts/ui seq "open Capture" "tap settings_row_Capture_camera_shortcut" "wait camera_shortcut_accessibility" "tap camera_shortcut_cancel" "tap settings_row_Capture_shutter_button" "wait shutter_key_status" "tap shutter_key_cancel"
scripts/ui stop
```

```sh
./gradlew :app:testDebugUnitTest :app:testReleaseUnitTest :app:lintDebug :app:lintRelease
cmake -S tests -B tmp/host-tests -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build tmp/host-tests --parallel 4
ctest --test-dir tmp/host-tests --output-on-failure
uv run --no-project tools/release/repository_hygiene.py
```

See [host tests](tests/README.md) for dependencies and sanitizers, and
[offline replay](docs/replay.md) for the retained MoltenVK tools and limitations.


## License

See [LICENSE](LICENSE), [NOTICE](NOTICE), and [third-party notices](THIRD_PARTY_NOTICES.md).
