# Runs scripts/check-local-paths.ps1 against throwaway repositories and asserts
# its exit codes. The gate is the last thing between the machine and a shared
# repository, so a change to it is not done until this passes:
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts/test-check-local-paths.ps1
#
# The sandboxes live under the system temp directory and are removed at the end.

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$gateSource = Join-Path $root 'scripts/check-local-paths.ps1'
$failures = 0
$sandboxes = New-Object System.Collections.Generic.List[string]

# The local path is assembled so that this file contains no such shape itself:
# the gate scans every tracked file, this one included.
$localPath = ([string][char]69) + ':' + ([string][char]92) + 'books' + ([string][char]92) + 'a.cbz'
$ansi = try {
    [System.Text.Encoding]::GetEncoding([System.Globalization.CultureInfo]::CurrentCulture.TextInfo.ANSICodePage)
} catch {
    $null
}

Remove-Item Env:YACREADER_DENY_LIST -ErrorAction SilentlyContinue

function Assert-Exit {
    param([int]$Expected, [int]$Actual, [string]$What)

    if ($Expected -eq $Actual) {
        Write-Host ("ok   {0}" -f $What)
    } else {
        Write-Host ("FAIL {0}: expected exit {1}, got {2}" -f $What, $Expected, $Actual)
        $script:failures++
    }
}

function New-Sandbox {
    $directory = Join-Path $env:TEMP ('gate-test-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path (Join-Path $directory 'scripts'), (Join-Path $directory '.ai_tmp/local_text') -Force | Out-Null
    Copy-Item -LiteralPath $gateSource -Destination (Join-Path $directory 'scripts/check-local-paths.ps1')
    Set-Content -LiteralPath (Join-Path $directory '.ai_tmp/local_text/deny-list.txt') -Value 'privterm' -Encoding UTF8
    & git -C $directory init -q -b main
    & git -C $directory config user.email gate@example.invalid
    & git -C $directory config user.name gate
    $sandboxes.Add($directory)
    return $directory
}

function Invoke-Gate {
    param([string]$Directory, [string[]]$GateArgs = @(), [string]$Stdin = $null)

    $gate = Join-Path $Directory 'scripts/check-local-paths.ps1'
    if ($Stdin -ne $null) {
        $Stdin | powershell -NoProfile -ExecutionPolicy Bypass -File $gate @GateArgs | Out-Null
    } else {
        powershell -NoProfile -ExecutionPolicy Bypass -File $gate @GateArgs | Out-Null
    }
    return $LASTEXITCODE
}

function Remove-TestFile {
    param([string]$Directory, [string]$Name)

    & git -C $Directory reset -q
    Remove-Item -LiteralPath (Join-Path $Directory $Name) -Force -ErrorAction SilentlyContinue
}

Write-Host '--- staged content ---'
$staged = New-Sandbox
Set-Content -LiteralPath (Join-Path $staged 'a.txt') -Value 'clean content'
& git -C $staged add a.txt
Assert-Exit 0 (Invoke-Gate $staged) 'a clean staged file passes'

Set-Content -LiteralPath (Join-Path $staged 'b.txt') -Value ('see ' + $localPath)
& git -C $staged add b.txt
Assert-Exit 1 (Invoke-Gate $staged) 'a staged local path fails'
Remove-TestFile $staged 'b.txt'

Set-Content -LiteralPath (Join-Path $staged 'c.txt') -Value 'privterm'
& git -C $staged add c.txt
Assert-Exit 1 (Invoke-Gate $staged) 'a staged private term fails'
Remove-TestFile $staged 'c.txt'

$binary = Join-Path $staged 'd.bin'
[System.IO.File]::WriteAllBytes($binary, [System.Text.Encoding]::ASCII.GetBytes('xx' + $staged + 'yy' + [char]0))
& git -C $staged add d.bin
Assert-Exit 1 (Invoke-Gate $staged) 'a binary naming this machine root fails'
Remove-TestFile $staged 'd.bin'

$privateRoot = ([string][char]70) + ':' + ([string][char]92) + 'gate-build'
$binary = Join-Path $staged 'd2.bin'
[System.IO.File]::WriteAllBytes($binary, [System.Text.Encoding]::ASCII.GetBytes('xx' + $privateRoot + 'yy' + [char]0))
& git -C $staged add d2.bin
Assert-Exit 0 (Invoke-Gate $staged) 'a binary with an unlisted root passes'
$env:YACREADER_PRIVATE_ROOTS = $privateRoot
Assert-Exit 1 (Invoke-Gate $staged) 'a root from YACREADER_PRIVATE_ROOTS fails'
Remove-Item Env:YACREADER_PRIVATE_ROOTS
Remove-TestFile $staged 'd2.bin'

if ($ansi -ne $null) {
    $sample = 'x ' + ([char]0x6d4b) + ([char]0x8bd5) + ([char]0x9875) + '25 x'
    if ($ansi.GetString($ansi.GetBytes($sample)) -eq $sample) {
        [System.IO.File]::WriteAllBytes((Join-Path $staged 'e.txt'), $ansi.GetBytes($sample))
        & git -C $staged add e.txt
        Assert-Exit 1 (Invoke-Gate $staged) 'an ANSI-encoded title with a page fails'
        Remove-TestFile $staged 'e.txt'
    } else {
        Write-Host 'skip an ANSI-encoded title: the code page cannot spell it'
    }
}

Write-Host '--- commit messages ---'
$message = Join-Path $staged 'msg.txt'
Set-Content -LiteralPath $message -Value 'a clean message' -Encoding UTF8
Assert-Exit 0 (Invoke-Gate $staged @('-MessageFile', $message)) 'a clean message passes'
Set-Content -LiteralPath $message -Value ('see ' + $localPath) -Encoding UTF8
Assert-Exit 1 (Invoke-Gate $staged @('-MessageFile', $message)) 'a local path in a message fails'
Remove-Item -LiteralPath $message -Force

Write-Host '--- the deny list ---'
$missing = New-Sandbox
Set-Content -LiteralPath (Join-Path $missing 'f.txt') -Value ('see ' + $localPath)
& git -C $missing add f.txt
Remove-Item -LiteralPath (Join-Path $missing '.ai_tmp/local_text/deny-list.txt') -Force
Assert-Exit 2 (Invoke-Gate $missing) 'a missing deny list is a broken check, not a pass'
Assert-Exit 1 (Invoke-Gate $missing @('-AllowMissingDenyList')) 'the override still checks paths'

Write-Host '--- -All ---'
$audit = New-Sandbox
[System.IO.File]::WriteAllBytes((Join-Path $audit 'g.bin'), [System.Text.Encoding]::ASCII.GetBytes('x' + $audit + 'y' + [char]0))
& git -C $audit add g.bin
Assert-Exit 1 (Invoke-Gate $audit @('-All')) '-All fails on a tracked binary naming this machine root'

$auditPath = New-Sandbox
Set-Content -LiteralPath (Join-Path $auditPath 'h.txt') -Value ('see ' + $localPath)
& git -C $auditPath add h.txt
Assert-Exit 0 (Invoke-Gate $auditPath @('-All')) '-All only warns on an already committed local path'

Write-Host '--- -Pushed ---'
$push = New-Sandbox
Set-Content -LiteralPath (Join-Path $push 'base.txt') -Value 'base'
& git -C $push add base.txt
& git -C $push commit -q -m 'base'
$base = (& git -C $push rev-parse HEAD).Trim()
Set-Content -LiteralPath (Join-Path $push 'leak.txt') -Value $localPath
& git -C $push add leak.txt
& git -C $push commit -q -m 'add leak'
Set-Content -LiteralPath (Join-Path $push 'tail.txt') -Value 'tail'
& git -C $push add tail.txt
& git -C $push commit -q -m 'tail'
& git -C $push rm -q leak.txt
& git -C $push commit -q -m 'remove leak'
$head = (& git -C $push rev-parse HEAD).Trim()
$refLine = 'refs/heads/main ' + $head + ' refs/heads/main ' + $base
Assert-Exit 1 (Invoke-Gate $push @('-Pushed') $refLine) 'a pushed leak added and removed again fails'

& git -C $push commit -q --allow-empty -m 'refs privterm'
$messageHead = (& git -C $push rev-parse HEAD).Trim()
$messageRef = 'refs/heads/main ' + $messageHead + ' refs/heads/main ' + $head
Assert-Exit 1 (Invoke-Gate $push @('-Pushed') $messageRef) 'a pushed commit message fails'

& git -C $push checkout -q -b other $base
Assert-Exit 1 (Invoke-Gate $push @('-Pushed') $refLine) 'the pushed ref is checked, not HEAD'

$cleanPush = New-Sandbox
Set-Content -LiteralPath (Join-Path $cleanPush 'base.txt') -Value 'base'
& git -C $cleanPush add base.txt
& git -C $cleanPush commit -q -m 'base'
$cleanBase = (& git -C $cleanPush rev-parse HEAD).Trim()
Set-Content -LiteralPath (Join-Path $cleanPush 'next.txt') -Value 'next'
& git -C $cleanPush add next.txt
& git -C $cleanPush commit -q -m 'next'
$cleanHead = (& git -C $cleanPush rev-parse HEAD).Trim()
$cleanRef = 'refs/heads/main ' + $cleanHead + ' refs/heads/main ' + $cleanBase
Assert-Exit 0 (Invoke-Gate $cleanPush @('-Pushed') $cleanRef) 'a clean pushed range passes'

foreach ($directory in $sandboxes) {
    Remove-Item -LiteralPath $directory -Recurse -Force -ErrorAction SilentlyContinue
}

if ($failures -gt 0) {
    Write-Host ("FAILED: {0} assertion(s)" -f $failures)
    exit 1
}
Write-Host 'OK: the gate answered every sample'
exit 0
