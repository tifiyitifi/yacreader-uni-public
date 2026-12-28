# App update - recurrences

The symptoms that have come back and the couplings that let them back in.

| Symptom | Why it returns | Held by |
| --- | --- | --- |
| The update check offers the official YACReader or queries the private repository | The source URL is copied from the old upstream check or the private remote instead of the public fork mirror | A2, A3 |
| A release redirect is followed by Qt, and a network answer looks like "up to date" | `QNetworkAccessManager` follows redirects by default, and a `200` page or failure status is collapsed into "no newer version" | A2, A3 |
| The display version is compared with the release tag | `YACREADER_DISPLAY_VERSION` contains `-upstream-...` and build text while the tag is only `x.y.z` | A1 |
| Both apps announce the same release on every launch | The date is written only after a successful check, or stored per app instead of in the shared common ini | A4 |
| Tests hit the live release feed | The startup check is scheduled unconditionally in the window constructor; the window suites construct the real windows | A5 |
| The startup notice covers What's New or repeats after the user declined | The notice is shown with `exec()` while another modal dialog is open, or the skipped version is not recorded | A6 |
| Cancel in Options changes the startup check setting | The checkbox writes the shared ini on toggle instead of in the dialog's save path | A7 |
