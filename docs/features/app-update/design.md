# App update - design

`rules.md` is the contract; this file is how the code meets it.

## Release source and version comparison

The one source is the public mirror:

- latest probe: `https://github.com/tifiyitifi/yacreader-uni-public/releases/latest`
- release page base: `https://github.com/tifiyitifi/yacreader-uni-public/releases/tag/`
  (the offered page is `.../tag/v<version>`, matching the release tag naming)

The probe is read without the GitHub API. GitHub answers `/releases/latest` with
a `302` whose `Location` ends in `/releases/tag/<tag>`, which needs no token and
spends none of the anonymous API quota. `UpdateChecker` sets
`QNetworkRequest::RedirectPolicyAttribute` to `ManualRedirectPolicy` explicitly
so the `302` and its `Location` are visible (Qt 6 otherwise follows redirects),
sends a `User-Agent`, and allows at most three same-origin probes whose path still
ends in `/releases/latest` (how a renamed repository answers). One timeout
covers the whole check and is not restarted for a redirect hop, so a slow
network cannot leave a button disabled longer than the timeout.

`interpretLatestResponse(status, location, askedUrl)` is the pure decision:

- `404` -> no release has been published;
- a same-origin (host, scheme and effective port) `3xx` whose `Location` contains `/releases/tag/<tag>` -> that raw
  tag;
- a `3xx` naming another same-origin `/releases/latest` address -> probe there
  again;
- any other `3xx` (including a tag on another host, scheme or port), a `200` page, a
  blocked page or an error status -> failure, never "up to date".

`classifyReleaseTag(currentVersion, rawTag)` then strips one leading `v`/`V`
and accepts only a strict `x.y.z`. A newer version is offered, an equal or older
one is up to date, and a malformed tag or running version is a failure. The
running version is `VERSION`; `YACREADER_DISPLAY_VERSION` carries the upstream
number and build metadata and is only shown in the dialog.

## Shared settings

`UpdatePreferences` lives in the shared `YACReaderCommon.ini`
(`YACReader::getCommonSettingsFilePath()`), so the reader and the library see
the same choice and the same daily record:

| Key | Default | Meaning |
| --- | --- | --- |
| `AUTO_CHECK_UPDATES` | true | offer a startup check |
| `LAST_UPDATE_CHECK` | empty | last date a startup check was started |
| `SKIPPED_UPDATE_VERSION` | empty | latest version the user chose to skip |

`shouldRunStartupCheck(preferences, today, testMode)` is true only when test
mode is off, automatic checking is on and `LAST_UPDATE_CHECK` is not `today`.
The date is written before the request starts: a failed or timed-out startup
attempt waits until the next calendar day instead of retrying on every launch.
`shouldOfferUpdate(preferences, latestVersion)` is false only when the offered
version equals `SKIPPED_UPDATE_VERSION`. Saving a preference keeps the other two
keys, and does not touch the per-app options files.

## Network and UI

`YACReader::AppUpdate::UpdateChecker` (in `common_gui`) owns one
`QNetworkAccessManager` request chain and emits `updateAvailable(version, url)`,
`upToDate()` or `failed(detail)`. It is independent of any dialog and is
exercisable against a loopback HTTP server by passing a `ReleaseSource`.

`UpdateCheckController` (in `custom_widgets`, shared by both apps) owns the UI
side for one host window:

- **Manual:** both About and Options groups create their controller with the
  dialog as host and pass their button to `checkManually(button)`. The button is
  disabled and shows `Checking for updates…` while the request is in flight. A
  newer release shows a modal result with **Open download page** / **Later**;
  up to date and failure each show their own dialog. **Later** records the
  offered version in `SKIPPED_UPDATE_VERSION`. **Open download page** calls
  `QDesktopServices::openUrl` with the release tag page.
- **Startup:** the reader and the library schedule `scheduleStartupCheck()` from
  their launch tasks, outside any "has libraries" condition. It ignores test
  mode, checks the daily rule, writes the date and checks silently. Only a newer
  version that is not skipped is shown; the notice is non-modal. If another
  modal window is open or the host is not visible, the notice waits and retries
  until the window is free, so it cannot cover the What's New dialog. Closing
  the notice without opening the page counts as **Later**. Failures log through
  `QLOG_WARN` and show nothing.

The Options group is `UpdateOptionsGroup`: a checkbox and a button in a
`QGroupBox` named **Updates**. Both Options dialogs read the checkbox from the
shared settings in `restoreOptions()` and when shown, and write it only in
`saveOptions()`, so Cancel leaves the common file untouched in both apps.

## Files

- `common/update_checker.h/.cpp` — `UpdateChecker`, the pure response/version
  decisions, `UpdatePreferences` read/save and the startup predicates.
- `custom_widgets/update_check_ui.h/.cpp` — `UpdateCheckController` and
  `UpdateOptionsGroup` (dialogs, buttons, startup notice).
- `custom_widgets/help_about_dialog.h/.cpp` — corner **Check for updates** button.
- `YACReader/options_dialog.*`, `YACReaderLibrary/options_dialog.*` — the
  **Updates** group on the General page.
- `YACReader/main_window_viewer.cpp`, `YACReaderLibrary/library_window.cpp` —
  startup schedule in `afterLaunchTasks()`.
- `YACReader/feature_guide.cpp` — the About and Options rows name the feature.
