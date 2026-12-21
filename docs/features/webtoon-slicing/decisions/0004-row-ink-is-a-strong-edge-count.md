# 0004 — Row ink is a strong-edge count, not a share of the row

Status: accepted (2026-11-16)

## Context

The first per-row ink value was a percentage: the share of the row's pixels that
differed from the row's own tone. The threshold that worked for type was 6 %,
and JPEG ringing after a stroke reaches 2–6 %. The two ranges overlap, so the
value could not be made both sensitive to a hairline and blind to compression
noise.

Measured on a 192-pixel-wide page, one pixel of line is 0.5 % of the row: below
any share threshold that survives ringing.

## Decision

Store, per analysis row, the **count of strong edges** across the row: columns
whose grey changes by `|Δ| >= ~30` from the neighbouring column. Observed
ranges: blank 0–1, a single line 2, type 5–94.

The count is stored as one byte per analysis row, with the page's `scale`, so
the pad in rows is `ceil(scale)`.

## Consequences

- `kInkRowShare` is retired. Any stored percentage (`kContentVersion` before
  the change) must be discarded: feeding 0–100 into a count threshold marks
  every page as inked, which is exactly what happened to old state.
- Storage grows by one byte per analysis row; a book is a few hundred KB.
- The value is no longer proportional to the row's length, so a rule may not
  read it as "how much of the row is ink" — only as "does this row carry ink".
