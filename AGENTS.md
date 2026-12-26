# Agent Guidelines

## Upstream first

- Always use the original Rawr branch, `adityawarmanfw/rawr` (`upstream/main`),
  as the baseline for app behaviour. Keep X200 Ultra changes as additions on
  top of that baseline. `origin/main` is the fork's branch, not the original.
- During syncs, preserve independent fork features. Where implementations
  overlap, prefer upstream and adapt only the parts still needed for the X200
  Ultra. Retire workarounds that upstream has superseded.
- After each sync, update **Upstream baseline** in the root `README.md` with
  a link to the exact upstream commit integrated, not just the latest fetched
  commit. Document any remaining differences in **Changes in this fork**.

## General

- Update the project root `README.md` to reflect changes made in this work.
- Do not build any APK until the user explicitly instructs you to do so.
- Use `uv` whenever Python or its libraries are needed.
- Keep temporary work in `./tmp`, not in the root or system `/tmp`.
- For each app change, increment the fork revision (the fourth numeric component of
  `versionName` in `app/build.gradle.kts`), preserving the first three components.
  If the current version has only three components, add `.1` for the first fork
  change; for example, `0.5.2` becomes `0.5.2.1`, then `0.5.2.2`.

## Building APKs

- Build only the APK variant the user explicitly requests. From the repo root on Linux or macOS, use JDK 17, the pinned Android SDK tools, and `uv` on `PATH` (see [build and signing](docs/build.md)).
- For each new fork release, increment `forkRevision` in `app/build.gradle.kts` once. Do not bump it for rebuilds of the same version.
- **Debug:** Run `./gradlew :app:assembleDebug`. Output: `app/build/outputs/apk/debug/app-debug.apk` (`com.ashsii.rawr.debug`).
- **Release:** Run `./gradlew :app:assembleRelease`. Deliver `app/build/outputs/apk/release/app-release.apk` if release signing is configured. Otherwise, Gradle's `app-release-unsigned.apk` is an intermediate: sign a separate copy as `app-release-local.apk` with the existing local development key and deliver that installable copy unless the user explicitly requests an unsigned APK. Local signing does not change the release build type or let it update an install signed with a different key.
- **This Windows workspace:** Build in the `Rawr-Ethereal` WSL distro as `rawrbuild`, not with native Windows Gradle. The parent workspace's `rawr-build.cmd` builds **debug only**. For **release**, run `powershell -NoProfile -ExecutionPolicy Bypass -File .\rawr-release.ps1` from the parent workspace. It uses `rawr-wsl.sh release` to mirror the current checkout (including uncommitted changes), build, sign if needed, verify, and copy the APK back; a failed release artifact check produces a nonzero exit code even though the APK was copied.
- Verify signed APKs with the SDK's `apksigner verify`. For release, also run `uv run --no-project tools/release/release_artifact_check.py <apk>`. Report the output path, signing status, and any check failures.

To sign a local release in the WSL mirror, use the existing Android debug keystore
as `rawrbuild` (the password below is the standard development-keystore default):

```sh
apk_dir=app/build/outputs/apk/release
RAWR_LOCAL_APK_PASS=android "$ANDROID_HOME/build-tools/36.0.0/apksigner" sign \
  --ks /opt/rawr/home/.android/debug.keystore --ks-key-alias androiddebugkey \
  --ks-pass env:RAWR_LOCAL_APK_PASS --v4-signing-enabled false \
  --out "$apk_dir/app-release-local.apk" "$apk_dir/app-release-unsigned.apk"
```

## UI testing on device

- Drive the debug app with `scripts/ui`, not `uiautomator dump` + coordinates + screenshots.
  Debug builds publish every `testTag` as a resource-id; chain steps in one call:
  `scripts/ui seq "app" "tap capture_topbar_settings" "wait section:Image"`.
- Prefer `ui state` / `ui text <id>` over screenshots. `text:Foo` / `desc:Foo` selectors reach
  untagged controls and dialogs (popup windows get no resource-ids).
- `ui open <SettingsSection>` deep-links Settings; `ui audit` lists clickable nodes with no tag.
- The phone must be unlocked and awake; never enter credentials. End every run with `ui stop`.
- When adding a control, give it a `testTag` (see `CaptureTestTags`, `SettingsTestTags`).

## Git workflow

### Branches

- `origin/main` is the fork's PR trunk. The remote squash-merges every PR, so `main` only
  ever gains one flattened commit per change.
- `dev` is a long-lived local archive branch. It must contain the complete
  development history — every granular commit, kept forever. It is never the
  source of a PR and is never used as the PR head.
- PR branches are disposable and always derived fresh from `origin/main`.

### PR branch rule

- A PR branch must contain exactly `origin/main` plus the commits for the work
  being proposed.
- It must never carry any of `dev`'s local commit history.
- If `origin/main` advances before the PR merges, the PR branch is rebased onto
  the new `origin/main`.

### Why the two histories coexist

- Because the remote is squash-only, `main` (squashed snapshots) and `dev`
  (granular commits) share no commits naturally.
- After each PR squash-merges, `origin/main` is folded into `dev` with
  `git merge -s ours` so `dev` records main's new commit while keeping its own
  detailed tree and history.

### The loop

1. Cut a clean PR branch from `origin/main`.
2. Put only the work commits on it (cherry-picked/rebased out of `dev` if that is
   where the work was authored).
3. Push and open the PR against `main`.
4. Squash merge on the remote.
5. Fetch and absorb the new `origin/main` into `dev`; keep `dev` as the permanent
   full-history archive.

### Commands

Open a PR:

```sh
git stash -u                       # keep uncommitted WIP out of the PR
git push -u origin <pr-branch>     # branch already based on origin/main
```

After the squash merge, sync and maintain `dev`:

```sh
git fetch origin
git switch main && git pull --ff-only
git switch dev && git merge -s ours origin/main
git switch -
```
