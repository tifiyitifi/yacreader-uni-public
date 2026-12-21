# 0002 - The go-to window opens on the page field and remembers three answers

Date: 2026-12-11

## The question

Which field should `G` open on, and how much should the window remember?

## Options

1. **Keep the step field first** (the old behaviour), no memory.
2. **Open on the page field**, with an Options default, a *Remember the focused
   jump* checkbox, a *Keep this window open after a jump* checkbox and a
   remembered help fold.

## Decision

2.

## Why

A reader who presses `G` usually has a page in mind; the relative jump is the
second question. The step field was first because it was the only field that
worked without a number, not because it was the common one.

The three answers have different owners, so they are three settings instead of
one mode:

- the **default field** is the reader's general preference and belongs in
  Options;
- the **remembered field** is what the last use says, and is only read while the
  checkbox is on. Unchecking keeps the stored answer: turning it back on
  restores it instead of starting from nothing;
- **keep open** and the **help fold** describe the window, not one jump, so they
  are saved too. A fold that reopened every time would be no fold at all.

The two direction buttons are named by page number (`Lower page number` /
`Higher page number`) in both go-to windows. The webtoon window used `To smaller
pages` / `To larger pages` for the same two directions, and a reader should not
have to translate between two windows of the same reader. That window keeps its
own unit memory and still closes on a jump; only the wording is shared.

An empty page field on Enter is the higher-page jump. Without it the default
field would do nothing on Enter, which reads as a broken window.
