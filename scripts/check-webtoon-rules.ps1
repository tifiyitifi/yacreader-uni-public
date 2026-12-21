# Checks that the feature documents and their registers agree with the code:
#
#   1. every `F:<suite>:<slot>` (or legacy `F:<slot>`) a rule claims is a slot
#      registered in a `private slots:` (or `public` / `protected`) section of
#      that suite under tests/;
#   2. every `golden:<id>` resolves to an entry in the local golden set;
#   3. every `decisions/0NNN` a document names is a file beside that document,
#      and every `D:0NNN` token names a record of the register's own directory;
#   4. a rule id is used once per register, and a rule id a `recurrences.md`
#      names in its `Held by` column exists in that register;
#   5. the version numbers `README.md` quotes equal the constants.
#
# Every register under docs/features/*/rules.md is checked. `-Rules` checks the
# given files instead, which is how the checker is tried on a copy.
#
# A rule row may carry several coverage tokens. Only `F:<suite>:<slot>`,
# `F:<slot>` and `D:<nnnn>` are verifiable from the sources: `C` (corpus),
# `M` (manual) and `-:<reason>` (deliberately unheld) are taken at face value.
#
# A slot name is only unique inside its suite: `page_edit_test` and
# `webtoon_edit_history_test` both have `undoAndRedoWalkTheSteps`. A qualified
# token resolves against that one suite; a bare token is accepted when the name
# is registered once, and reported as AMBIGUOUS when several suites carry it.
#
# Exit code 1 means the document claims something that is not there, uses an id
# twice, or quotes a version the code does not have. Unclaimed slots are
# reported and never fail the run: the fixtures predate the rule ids, and the
# register is filled in as rules are touched.

param(
    [string[]]$Rules,
    [switch]$SelfTest
)

$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$tests = Join-Path $root "tests"

if (-not (Test-Path $tests)) {
    Write-Error "missing $tests"
    exit 2
}

# Slots are the cases Qt Test runs. A `void Foo()` outside a slots: section is a
# helper, not a fixture, and naming it must not turn a rule green.
#
# `$slots` is keyed by "<suite>/<slot>", where the suite is the directory under
# tests/ that CMake builds into one executable. `$slotSuites` keeps the reverse
# view, so a bare token can still be resolved and an ambiguous one reported.
$slots = @{}
$slotSuites = @{}
$suiteNames = @{}
# A suite is a directory CMake registers with add_test, not merely a folder
# under tests/: server_test_support and spread_calibration are helpers, and a
# rule must not be able to name one as if it were an executable.
Get-ChildItem -Path $tests -Directory | ForEach-Object {
    $cmake = Join-Path $_.FullName "CMakeLists.txt"
    if (Test-Path $cmake) {
        $cmakeText = Get-Content -Path $cmake -Raw -Encoding UTF8
        if ($cmakeText -match '(?m)^\s*add_test\s*\(') {
            $suiteNames[$_.Name] = $true
        }
    }
}
Get-ChildItem -Path $tests -Recurse -Filter *.cpp -File | ForEach-Object {
    $relative = $_.FullName.Substring($tests.Length).TrimStart([IO.Path]::DirectorySeparatorChar, [IO.Path]::AltDirectorySeparatorChar)
    $suite = ($relative -split '[\\/]')[0]
    if (-not $suiteNames.ContainsKey($suite)) {
        return
    }
    $inSlots = $false
    foreach ($line in Get-Content -Path $_.FullName -Encoding UTF8) {
        if ($line -match '^\s*(public|protected|private)\s+(Q_)?slots\s*:') { $inSlots = $true; continue }
        if ($line -match '^\s*(public|protected|private)\s*:') { $inSlots = $false; continue }
        if (-not $inSlots) { continue }
        $match = [regex]::Match($line, 'void\s+(?:\w+::)?(\w+)\s*\(\s*\)')
        if (-not $match.Success) { continue }
        $name = $match.Groups[1].Value
        $slots["$suite/$name"] = $true
        if (-not $slotSuites.ContainsKey($name)) {
            $slotSuites[$name] = New-Object 'System.Collections.Generic.HashSet[string]'
        }
        [void]$slotSuites[$name].Add($suite)
    }
}

# Resolve one coverage token. With a suite, the suite and the slot both have to
# exist. Without one, the name has to be registered at least once; the caller
# reports it when several suites carry it.
function Resolve-FixtureToken {
    param([string]$Suite, [string]$Slot)

    $result = @{ Ok = $false; Key = $Slot; Error = ""; Suites = @() }
    if ($Suite) {
        $key = "$Suite/$Slot"
        $result.Key = $key
        if (-not $suiteNames.ContainsKey($Suite)) {
            $result.Error = "no such test suite"
            return $result
        }
        if (-not $slots.ContainsKey($key)) {
            $result.Error = "no such test slot in suite"
            return $result
        }
        $result.Ok = $true
        return $result
    }

    if (-not $slotSuites.ContainsKey($Slot)) {
        $result.Error = "no such test slot"
        return $result
    }
    $result.Ok = $true
    $result.Suites = @($slotSuites[$Slot] | Sort-Object)
    return $result
}

if ($SelfTest) {
    $sample = @($slots.Keys | Sort-Object | Select-Object -First 1)
    if ($sample.Count -eq 0) {
        Write-Host "SELFTEST FAIL: no slot registered"
        exit 2
    }
    $parts = $sample[0] -split '/', 2
    $good = Resolve-FixtureToken -Suite $parts[0] -Slot $parts[1]
    if (-not $good.Ok) {
        Write-Host "SELFTEST FAIL: a registered suite/slot pair was rejected"
        exit 2
    }
    $bad = Resolve-FixtureToken -Suite "__no_such_suite__" -Slot $parts[1]
    if ($bad.Ok) {
        Write-Host "SELFTEST FAIL: an unknown suite was accepted"
        exit 2
    }

    # A slot that exists in one suite must not resolve when another suite is named.
    $wrongSuite = @($suiteNames.Keys | Where-Object { $_ -ne $parts[0] } | Sort-Object | Select-Object -First 1)
    if ($wrongSuite.Count -gt 0) {
        $wrong = Resolve-FixtureToken -Suite $wrongSuite[0] -Slot $parts[1]
        if ($wrong.Ok) {
            Write-Host "SELFTEST FAIL: a slot was accepted in the wrong suite"
            exit 2
        }
    }

    # A bare name carried by several suites must be reported as ambiguous.
    $ambiguous = $slotSuites.GetEnumerator() | Where-Object { $_.Value.Count -gt 1 } | Select-Object -First 1
    if ($null -ne $ambiguous) {
        $bare = Resolve-FixtureToken -Suite "" -Slot $ambiguous.Key
        if (-not $bare.Ok -or $bare.Suites.Count -lt 2) {
            Write-Host "SELFTEST FAIL: an ambiguous bare slot was not reported"
            exit 2
        }
    }
    Write-Host "SELFTEST OK: suite-qualified tokens resolve, unknown and wrong suites fail, ambiguous names are reported"
    exit 0
}

# The golden set is local: when it is absent the `golden:` tokens are reported
# as unchecked rather than as failures, so the check still runs on a clone.
$goldenFile = Join-Path $root ".ai_tmp/webtoon-data/index.json"
$goldenIds = $null
if (Test-Path $goldenFile) {
    $goldenIds = @{}
    foreach ($entry in (Get-Content -Path $goldenFile -Raw -Encoding UTF8 | ConvertFrom-Json).golden) {
        $goldenIds[$entry.id] = $true
    }
}

function Get-DecisionIds {
    param([string]$Directory)

    $ids = @{}
    if (Test-Path $Directory) {
        Get-ChildItem -Path $Directory -Filter *.md -File | ForEach-Object {
            if ($_.Name -match '^(\d{4})-') { $ids[$Matches[1]] = $true }
        }
    }
    return $ids
}

# The version table in the slicing `README.md` is the one place a reader trusts
# without opening the headers. It drifts the moment a bump forgets it, so read
# both. No other register quotes a version table, so none is required to.
$versionSources = @(
    @{ Name = "kAnalysisVersion"; File = "YACReader/webtoon/webtoon_detector.h"; Pattern = "kAnalysisVersion\s*=\s*(\d+)" },
    @{ Name = "kContentVersion"; File = "YACReader/webtoon/webtoon_state.h"; Pattern = "kContentVersion\s*=\s*(\d+)" },
    @{ Name = "kBackgroundVersion"; File = "YACReader/webtoon/webtoon_state.cpp"; Pattern = "kBackgroundVersion\s*=\s*(\d+)" },
    @{ Name = "kSlicingVersion"; File = "YACReader/webtoon/webtoon_state.h"; Pattern = "kSlicingVersion\s*=\s*(\d+)" },
    @{ Name = "kUserCutVersion"; File = "YACReader/webtoon/webtoon_user_layer.h"; Pattern = "kUserCutVersion\s*=\s*(\d+)" },
    @{ Name = "DB_VERSION"; File = "common/yacreader_global.h"; Pattern = 'DB_VERSION\s+"([0-9.]+)"' }
)

$missing = New-Object System.Collections.Generic.List[string]
$ambiguous = New-Object System.Collections.Generic.List[string]

$versions = @{}
foreach ($source in $versionSources) {
    $path = Join-Path $root $source.File
    if (-not (Test-Path $path)) {
        $missing.Add("version source missing: $($source.File)")
        continue
    }
    $text = Get-Content -Path $path -Raw -Encoding UTF8
    $match = [regex]::Match($text, $source.Pattern)
    if (-not $match.Success) {
        $missing.Add("cannot read $($source.Name) from $($source.File)")
        continue
    }
    $versions[$source.Name] = $match.Groups[1].Value
}

$versionReadme = Join-Path $root "docs/features/webtoon-slicing/README.md"
if (Test-Path $versionReadme) {
    $readmeText = Get-Content -Path $versionReadme -Raw -Encoding UTF8
    foreach ($name in $versions.Keys) {
        $match = [regex]::Match($readmeText, '`' + $name + '`\s+([0-9][0-9.]*)')
        if (-not $match.Success) {
            $missing.Add("webtoon-slicing/README.md quotes no value for $name")
        } elseif ($match.Groups[1].Value -ne $versions[$name]) {
            $missing.Add("webtoon-slicing/README.md says $name $($match.Groups[1].Value), the code says $($versions[$name])")
        }
    }
}

if ($Rules) {
    $registers = $Rules
} else {
    $registerRoot = Join-Path $root "docs/features"
    $registers = @(Get-ChildItem -Path $registerRoot -Directory |
            ForEach-Object { Join-Path $_.FullName "rules.md" } |
            Where-Object { Test-Path $_ } |
            Sort-Object)
}

if ($registers.Count -eq 0) {
    Write-Error "no register found under docs/features/"
    exit 2
}

$claimed = @{}
$grandRows = 0

foreach ($register in $registers) {
    if (-not (Test-Path $register)) {
        Write-Error "missing $register"
        exit 2
    }
    $register = [IO.Path]::GetFullPath($register)
    $featureDir = Split-Path -Parent $register
    if ($featureDir.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) {
        $label = $featureDir.Substring($root.Length).TrimStart('\', '/')
    } else {
        $label = Split-Path -Leaf $featureDir
    }

    $localDecisions = Join-Path $featureDir "decisions"
    $decisionFiles = Get-DecisionIds -Directory $localDecisions

    # `decisions/0NNN` links. A link to a record nobody wrote is the same class
    # of claim as an `F:` with no fixture. Only the explicit form is checked: a
    # bare `0005` next to another record is a reader's shorthand, not a path. A
    # link that climbs out of the directory is resolved where it points, so one
    # register can cite another's record.
    $decisionRefs = 0
    foreach ($name in @("README.md", "design.md", "rules.md", "recurrences.md", "testing.md")) {
        $path = Join-Path $featureDir $name
        if (-not (Test-Path $path)) { continue }
        $text = Get-Content -Path $path -Raw -Encoding UTF8
        foreach ($match in [regex]::Matches($text, '(?<rel>(?:\.\./)+(?:[\w.-]+/)*)?decisions/(?<id>\d{4})')) {
            $id = $match.Groups["id"].Value
            $decisionRefs++
            if ($match.Groups["rel"].Success) {
                $target = [IO.Path]::GetFullPath((Join-Path $featureDir ($match.Groups["rel"].Value + "decisions")))
                $records = Get-DecisionIds -Directory $target
            } else {
                $records = $decisionFiles
            }
            if (-not $records.ContainsKey($id)) {
                $missing.Add("${label}: $name -> decisions/$id")
            }
        }
    }

    $rows = 0
    $withFixture = 0
    $corpusOnly = 0
    $manualOnly = 0
    $unheld = 0
    $goldenRefs = 0
    $decisionTokens = 0
    $ids = @{}
    $decisionsMissing = $false

    foreach ($line in Get-Content -Path $register -Encoding UTF8) {
        if ($line -notmatch '^\|') { continue }
        $cells = $line.Trim().Trim('|').Split('|')
        if ($cells.Count -lt 3) { continue }
        $id = $cells[0].Trim()
        if ($id -notmatch '^[A-Z]\d+$') { continue }

        $rows++
        if ($ids.ContainsKey($id)) {
            $missing.Add("${label}: duplicate rule id $id")
        } else {
            $ids[$id] = $true
        }

        $coverage = $cells[$cells.Count - 1].Trim()
        $plain = $coverage -replace '`', ''
        $fixtures = [regex]::Matches($plain, 'F:([A-Za-z0-9_]+)(?::([A-Za-z0-9_]+))?')

        # A bare `F` names no fixture: it reads like coverage and holds nothing.
        if ($plain -match '(^|\s)F(\s|$)') {
            $missing.Add("${label}: $id -> F without a slot name")
        }

        foreach ($golden in [regex]::Matches($plain, 'golden:([A-Za-z0-9_]+)')) {
            $goldenRefs++
            $goldenId = $golden.Groups[1].Value
            if ($goldenIds -ne $null -and -not $goldenIds.ContainsKey($goldenId)) {
                $missing.Add("${label}: $id -> golden:$goldenId")
            }
        }

        # `D:<nnnn>` is the record that governs the row, in this register's own
        # directory: a rule cites its own feature, and a cross-feature record is
        # named by path in the prose instead.
        foreach ($decision in [regex]::Matches($plain, 'D:(\d{4})')) {
            $decisionTokens++
            $decisionId = $decision.Groups[1].Value
            if (-not (Test-Path $localDecisions)) {
                if (-not $decisionsMissing) {
                    $missing.Add("${label}: no decisions/ next to the register, but a rule cites D:$decisionId")
                    $decisionsMissing = $true
                }
                continue
            }
            if (-not $decisionFiles.ContainsKey($decisionId)) {
                $missing.Add("${label}: $id -> D:$decisionId")
            }
        }

        if ($fixtures.Count -eq 0) {
            if ($plain -match '(^|\s)C(\s|$)') { $corpusOnly++ }
            elseif ($plain -match '(^|\s)M(\s|$)') { $manualOnly++ }
            else { $unheld++ }
            continue
        }

        $withFixture++
        foreach ($fixture in $fixtures) {
            $qualified = $fixture.Groups[2].Success
            if ($qualified) {
                $token = "F:$($fixture.Groups[1].Value):$($fixture.Groups[2].Value)"
                $resolved = Resolve-FixtureToken -Suite $fixture.Groups[1].Value -Slot $fixture.Groups[2].Value
            } else {
                $token = "F:$($fixture.Groups[1].Value)"
                $resolved = Resolve-FixtureToken -Slot $fixture.Groups[1].Value
            }
            $claimed[$resolved.Key] = $true
            if (-not $resolved.Ok) {
                $missing.Add("${label}: $id -> $token ($($resolved.Error))")
            } elseif (-not $qualified -and $resolved.Suites.Count -gt 1) {
                $ambiguous.Add("${label}: $id -> $token is registered in " + ($resolved.Suites -join ", ") + "; use F:<suite>:$($fixture.Groups[1].Value)")
            }
        }
    }

    $grandRows += $rows

    # `recurrences.md` names the rules that hold each symptom. An id nobody
    # wrote is the same class of claim as an `F:` with no fixture, so the
    # `Held by` column is resolved against the register beside it.
    $recurrences = Join-Path $featureDir "recurrences.md"
    if (Test-Path $recurrences) {
        $heldColumn = -1
        $recurrenceRefs = 0
        $recurrenceRows = 0
        foreach ($line in Get-Content -Path $recurrences -Encoding UTF8) {
            if ($line -notmatch '^\|') { $heldColumn = -1; continue }
            $cells = $line.Trim().Trim('|').Split('|')
            for ($i = 0; $i -lt $cells.Count; $i++) { $cells[$i] = $cells[$i].Trim() }
            $held = $cells.IndexOf("Held by")
            if ($held -ge 0) { $heldColumn = $held; continue }
            if ($heldColumn -lt 0 -or $cells[0] -match '^-+$') { continue }
            if ($cells.Count -le $heldColumn) { continue }
            $recurrenceRows++
            foreach ($match in [regex]::Matches($cells[$heldColumn], '\b[A-Z]\d+\b')) {
                $recurrenceRefs++
                if (-not $ids.ContainsKey($match.Value)) {
                    $missing.Add("${label}: recurrences.md $($cells[0]) -> $($match.Value)")
                }
            }
        }
        Write-Host ("{0}: recurrences={1} rule refs={2}" -f $label, $recurrenceRows, $recurrenceRefs)
    }

    Write-Host ("{0}: rows={1} F={2} golden={3} C={4} M={5} D={6} unheld={7}" -f `
            $label, $rows, $withFixture, $goldenRefs, $corpusOnly, $manualOnly, $decisionTokens, $unheld)
}

if ($goldenIds -eq $null) {
    Write-Host "golden: unchecked (no .ai_tmp/webtoon-data/index.json on this machine)"
} else {
    Write-Host ("golden: {0} entries" -f $goldenIds.Count)
}
Write-Host ("versions: {0} checked against the slicing README.md" -f $versions.Count)
Write-Host ("slots: {0} suite/slot pairs registered, {1} fixture tokens named by a rule" -f $slots.Count, $claimed.Count)

if ($ambiguous.Count -gt 0) {
    foreach ($entry in $ambiguous) { Write-Host "AMBIGUOUS: $entry" }
    Write-Host ("note: {0} bare F: token(s) name a slot several suites carry; they are accepted, but prefer F:<suite>:<slot>" -f $ambiguous.Count)
}

if ($missing.Count -gt 0) {
    foreach ($entry in $missing) { Write-Host "MISSING: $entry" }
    Write-Host ("FAIL: {0} claim(s) in the registers do not hold ({1} rule rows checked)" -f $missing.Count, $grandRows)
    exit 1
}

Write-Host ("OK: every claimed fixture, decision, rule id and version exists ({0} rule rows checked)" -f $grandRows)
exit 0
