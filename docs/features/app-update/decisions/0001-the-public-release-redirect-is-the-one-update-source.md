# 0001 - The public release redirect is the one update source

Date: 2026-12-24

## Context

The fork stopped calling the old upstream update check: it read
`YACReader/yacreader`'s `VERSION` and offered the official build from
yacreader.com. This fork publishes Windows x64 releases to the public mirror
`tifiyitifi/yacreader-uni-public` (its releases carry the installer and
portable archive and are updated with the fork's releases), while `origin` is
private. Users needed a way to ask for updates from both apps' About and
Options dialogs, and the request kept the check simple: report the release and
open its download page, not download or install it.

The constraints that decide the shape:

- The check must work without a GitHub token and without spending the anonymous
  API quota, so it reads the `/releases/latest` redirect instead of the REST
  API.
- The reader and the library are separate processes sharing the common ini; a
  daily startup check and the skipped version have to be shared so both do not
  announce the same release.
- The window tests build the real reader and library windows, so an automatic
  startup check that reaches the live network would make the suite hang or
  depend on the network.
- Qt 6 follows HTTP redirects by default, so the tag is only visible with
  `ManualRedirectPolicy`.
- The old `common/check_new_version.*` is upstream code; the fork leaves it in
  place and simply keeps it unused instead of deleting upstream files and
  inviting merge conflicts.

## Decision

Add an additive `common/update_checker.*` and `custom_widgets/update_check_ui.*`
under a new `app-update` feature document. Read the public mirror's
`/releases/latest` redirect with manual redirect handling, a `User-Agent`, one
timeout covering the whole check and at most three same-host `/releases/latest`
hops; accept only same-host `/releases/tag/<tag>` redirects and strict `x.y.z`
tags after one optional `v`. Compare against `VERSION`; treat unreadable
answers, malformed tags and error statuses as failures, never as "up to date".

Store `AUTO_CHECK_UPDATES` (default on), `LAST_UPDATE_CHECK` and
`SKIPPED_UPDATE_VERSION` in `YACReaderCommon.ini`. Write the check date before
the request, run the automatic check only outside Qt test mode and at most once
per calendar day, and suppress the startup notice for a skipped version. Show
the startup notice non-modally and defer it while another modal window is open.
Offer a manual **Check for updates** button in both About dialogs and a
**Check for updates at startup** / **Check for updates now** group on both
General Options pages; save the checkbox only through the dialog's Save, and
open the release tag page in the browser from the result dialog. Leave the dead
upstream update-check files and `Configuration` accessors untouched.

## Alternatives rejected

- **GitHub REST API.** Needs a `User-Agent` and an anonymous quota shared per
  address, and returns 403 when the quota is spent; the redirect answers the
  same question without spending it. The checksum/index from the public mirror
  is irrelevant until the app downloads packages itself.
- **Automatic download and self-update.** The portable archive and installer
  need different hand-offs, replacing a running executable and verifying the
  package; that is a much larger, riskier feature. Opening the release page lets
  the user choose the package they installed.
- **Keep the per-app settings.** The reader and the library would each check and
  each announce the same release on first launch of a day.
- **Delete the old upstream check.** It is upstream-owned code; leaving it
  unused keeps future upstream merges clean.
- **Prompt on a background timer with no daily record.** It would contact GitHub
  on every launch and nag the user repeatedly when they choose not to update.
