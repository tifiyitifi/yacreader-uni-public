# 0009 — Evidence is a mask of overlapping facts, not one kind per row

Status: accepted (2026-11-15)

## Context

The first evidence layer gave every row exactly one `rowKind`, chosen by an
`else if` chain. That cannot express the ordinary page: a measured blank can
contain a balloon, a white band can carry unframed type, and a balloon can sit
on top of a drawing. Whichever branch came first won, and the other fact was
lost.

It got worse when rules started correcting the layer: `raiseRow(row, price)`
took the maximum price, so a rule could raise a row's cost but never lower it,
and after one such correction the balloon layer could no longer influence
anything. The "price" of a row was being rewritten by the rules that were
supposed to read it.

## Decision

A row carries a **mask of facts**: measured gap, uniform, quiet, page paper,
flat tone, gutter edge, picture texture, text glyph, balloon fill, balloon ring,
kept colour, seam. Facts overlap by design.

The mask is written once, by the evidence layer, and is read-only afterwards. A
rule may ask questions of it (`pageEdge`, `droppable`, `protectedRow`); a rule
may not change a row's facts or its price.

## Consequences

- `rowKind` is gone. Any new rule has to state which facts it needs instead of
  slotting itself into a chain.
- Ordering inside the evidence layer is now the only place where "which fact
  wins" can be expressed, and `0003` fixes that order for ink.
- The layer is the natural home for the `owner` map (text block per row), which
  is what makes balloon ownership decidable at all.
- Rules that used to "fix up" the layer now have to reject instead, which is the
  intended trade: a rejected cut is visible in the diagnostics, a silently
  rewritten price is not.
