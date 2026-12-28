# App update - testing

## Automated

`update_checker_test` holds the pure response and version decisions, the shared
preferences and the network checker against a loopback HTTP server:

```
ctest --test-dir build-debug -R update_checker_test --output-on-failure
```

It covers `classifyReleaseTag`, `interpretLatestResponse` (including
`aCrossHostTagRedirectIsNotAccepted` for a tag redirect on another host or
scheme), the daily and test mode rules, preservation of the other shared keys,
skipped-version suppression, and `UpdateChecker` against a local `QTcpServer`
that answers with the release redirect, a redirect naming the current version,
an unreadable `200` page, and a chain of slow redirects
(`theTimeoutCoversAllRedirectHops`) that must share one timeout.

`library_window_test` holds the Options group in the real library window: the
**Updates** group starts checked, saving the dialog writes
`AUTO_CHECK_UPDATES=false` to the shared common ini, and reopening reads it
back. The shared test-mode guard keeps the window's startup schedule off the
network.

```
ctest --test-dir build-debug -R library_window_test --output-on-failure
```

## Manual

Use the release launcher for this machine (named in the local build knowledge):

1. Open the reader, press F1, go to **About** and click **Check for updates**.
   With the network working, the result is either the available release or
   "already using the latest version"; it must never show the release page as a
   downloaded installer.
2. Click **Open download page** on a newer-version result and confirm the
   browser opens the public fork's release tag page for that version, listing
   the installer and the portable zip, and that the portable zip extracts to the
   single `YACReader Uni` folder. Click **Later** instead and confirm no download
   or file is written.
3. Repeat from the library's **Help > About** and from both apps'
   **Options > General > Updates > Check for updates now**.
4. Uncheck **Check for updates at startup** in the library Options, click
   **Save**, reopen and confirm it stays off in the reader's Options too. Toggle
   it back with **Cancel** and confirm the saved value is unchanged.
5. With the network disconnected, run a manual check and confirm it reports
   that the check failed rather than saying the app is up to date.
6. On a second launch in the same day with the option on, confirm no startup
   request or notice appears; on a fresh date, confirm the startup notice is
   non-modal and does not cover the What's New dialog.
