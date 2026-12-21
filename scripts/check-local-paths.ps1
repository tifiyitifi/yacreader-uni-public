# Checks that local, private material is not about to be committed.
#
# The repository is shared and may be published; the machine it is built on is
# not. Four shapes must never reach a tracked file or a commit message:
#
#   1. a local path        a drive letter with a separator, a UNC share, a home
#                          directory or a leading `~/`
#   2. local data          a measurement snapshot, a cut table, a sidecar
#   3. a private term      a real comic title, a library folder, a page's text;
#                          the list is .ai_tmp/local_text/deny-list.txt
#   4. a title with a page a non-Latin title, then the word page or U+9875, then
#                          a number
#
# Content is read as bytes, not as diff text. A file is decoded as UTF-8, then
# as the ANSI code page when that fails, and as UTF-16 as well when it holds NUL
# bytes, so a binary file is scanned too instead of only being named. In a
# binary only this machine's own roots - the worktree path, the user profile,
# the home directory, every root in YACREADER_PRIVATE_ROOTS - and the deny list
# are failures; a change also reports a path it carries as a warning, because a
# vendor library embeds its build machine's paths, which are not this machine's.
#
# Modes:
#
#   (default)   the staged change, file names included. With nothing staged,
#               the changed files of the working tree. A binary is read.
#   -All        every tracked file, read from the working tree. A local path
#               that is already committed is a warning, so the mode stays
#               usable as an audit; a private term or a machine root is still
#               a failure.
#   -Pushed     every commit about to leave the machine. The refs are the lines
#               git writes to the pre-push hook on stdin; run by hand, the
#               upstream (or every unpushed commit) is used instead. Every
#               commit is checked on its own, so a path added and removed again
#               inside the range is still seen, and commit and tag messages are
#               checked too.
#   -Message    a commit message. -MessageFile names it - the commit-msg hook
#               passes git's argument, which is MERGE_MSG for a merge - and
#               COMMIT_EDITMSG is read when it is not given.
#
# The deny list belongs to the machine, not to one checkout: it is looked up in
# every worktree of the clone. When none has it the check exits 2 instead of
# silently dropping shape 3, unless -AllowMissingDenyList is passed.
#
# A path inside `tests/` fails like any other: a tracked test is expected to use
# the stand-in roots listed below (`C:\work\library`, `C:/comics/a.cbz`,
# `D:\work\books`), and a real path there is still local material. A title with
# a page number fails everywhere, tests included.
#
# The script is deliberately plain ASCII: Windows PowerShell 5.1 reads a .ps1
# without a byte-order mark in the system code page, so a pattern written with a
# literal non-ASCII character silently becomes a different pattern there, and the
# check then passes on everything. A sample built at run time gets around it, and
# the self-test below fails loudly if a pattern ever stops matching what it is
# supposed to.
#
# Exit code 1 means something it must not. Exit code 2 means the check itself is
# broken (a pattern no longer answers its sample, git failed, the deny list is
# missing).

param(
    [switch]$All,
    [switch]$Pushed,
    [switch]$Message,
    [string]$MessageFile = "",
    [switch]$AllowMissingDenyList
)

$ErrorActionPreference = "Stop"

# Git writes paths and diff text as UTF-8; 5.1 reads native output with the
# console encoding, so name the encoding instead of hoping for the default.
try {
    [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false)
} catch {
    # No console attached; git output is then decoded with the default.
}

$root = Split-Path -Parent $PSScriptRoot

# Runs git and keeps its output apart from its failures. Windows PowerShell 5.1
# turns a native command's stderr into a terminating error while
# $ErrorActionPreference is Stop, so the preference is relaxed just for the
# call and the exit code decides instead. A caller that expects a failure
# (rev-parse of a branch with no upstream) passes -AllowFailure.
function Invoke-Git {
    param([string[]]$GitArgs, [switch]$AllowFailure)

    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $output = & git -C $root @GitArgs 2>&1
        $code = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $previous
    }
    if ($code -ne 0 -and -not $AllowFailure) {
        Write-Host ("FAIL: git {0} exited {1}" -f ($GitArgs -join ' '), $code)
        foreach ($line in @($output)) { Write-Host ("      {0}" -f "$line") }
        Write-Host "FAIL: the check itself is broken; nothing was verified"
        exit 2
    }
    return [pscustomobject]@{ Code = $code; Output = @($output | ForEach-Object { "$_" }) }
}

# Quotes one argument for the command line a Windows process receives.
function ConvertTo-CommandLineArgument {
    param([string]$Value)

    if ($Value -notmatch '[\s"]') { return $Value }
    $builder = New-Object System.Text.StringBuilder
    [void]$builder.Append('"')
    $backslashes = 0
    foreach ($character in $Value.ToCharArray()) {
        if ($character -eq '\') {
            $backslashes++
            continue
        }
        if ($character -eq '"') {
            [void]$builder.Append(('\' * (2 * $backslashes + 1)))
            [void]$builder.Append('"')
        } else {
            [void]$builder.Append(('\' * $backslashes))
            [void]$builder.Append($character)
        }
        $backslashes = 0
    }
    [void]$builder.Append(('\' * (2 * $backslashes)))
    [void]$builder.Append('"')
    return $builder.ToString()
}

# Reads a blob exactly as stored: the bytes of a binary are never valid UTF-8
# text, so they must not travel through PowerShell's string pipeline.
function Get-BlobBytes {
    param([string]$Revision, [switch]$AllowFailure)

    $startInfo = New-Object System.Diagnostics.ProcessStartInfo
    $startInfo.FileName = 'git'
    $startInfo.Arguments = (@('-C', $root, 'cat-file', 'blob', $Revision) |
        ForEach-Object { ConvertTo-CommandLineArgument $_ }) -join ' '
    $startInfo.UseShellExecute = $false
    $startInfo.CreateNoWindow = $true
    $startInfo.RedirectStandardOutput = $true
    $startInfo.RedirectStandardError = $true
    $process = [System.Diagnostics.Process]::Start($startInfo)
    $errorTask = $process.StandardError.ReadToEndAsync()
    $memory = New-Object System.IO.MemoryStream
    $buffer = New-Object byte[] 81920
    $stream = $process.StandardOutput.BaseStream
    while (($read = $stream.Read($buffer, 0, $buffer.Length)) -gt 0) {
        $memory.Write($buffer, 0, $read)
    }
    $errorText = $errorTask.Result
    $process.WaitForExit()
    $bytes = $memory.ToArray()
    $memory.Dispose()
    if ($process.ExitCode -ne 0) {
        if ($AllowFailure) { return $null }
        Write-Host ("FAIL: git cat-file blob {0} exited {1}: {2}" -f $Revision, $process.ExitCode, $errorText.Trim())
        Write-Host "FAIL: the check itself is broken; nothing was verified"
        exit 2
    }
    return ,$bytes
}

# The deny list is per machine, and a linked worktree starts without one: look
# in every worktree before giving up.
function Find-DenyList {
    $candidates = New-Object System.Collections.Generic.List[string]
    if ($env:YACREADER_DENY_LIST) { $candidates.Add($env:YACREADER_DENY_LIST) }
    $candidates.Add((Join-Path $root '.ai_tmp/local_text/deny-list.txt'))
    $worktrees = Invoke-Git -GitArgs @('worktree', 'list', '--porcelain') -AllowFailure
    if ($worktrees.Code -eq 0) {
        foreach ($line in $worktrees.Output) {
            if ($line -match '^worktree (.+)$') {
                $candidates.Add((Join-Path $Matches[1] '.ai_tmp/local_text/deny-list.txt'))
            }
        }
    }
    foreach ($candidate in $candidates) {
        if (Test-Path -LiteralPath $candidate) { return $candidate }
    }
    return $null
}

$denyList = Find-DenyList
if (-not $denyList -and -not $AllowMissingDenyList) {
    Write-Host "FAIL: no deny list found (.ai_tmp/local_text/deny-list.txt in any worktree)"
    Write-Host "      the private-term check cannot run; create it, or pass -AllowMissingDenyList"
    exit 2
}
if (-not $denyList) {
    Write-Host "warning: no deny list found; private terms are not checked"
}
$deny = @()
if ($denyList) {
    $deny = @(Get-Content -LiteralPath $denyList -Encoding UTF8 |
        ForEach-Object { $_.Trim() } |
        Where-Object { $_ -ne "" -and -not $_.StartsWith("#") })
}
# One compiled alternation instead of one search per term and line.
function New-TermRegex {
    param([string[]]$Terms)

    if ($Terms.Count -eq 0) { return $null }
    $pattern = ($Terms | ForEach-Object { [regex]::Escape($_) }) -join '|'
    return New-Object System.Text.RegularExpressions.Regex -ArgumentList $pattern, ([System.Text.RegularExpressions.RegexOptions]::IgnoreCase)
}
$denyRegex = New-TermRegex -Terms $deny
$binaryDenyRegex = New-TermRegex -Terms @($deny | Where-Object { $_.Length -ge 3 })

# A drive letter followed by a separator, a UNC share, a home directory or a
# leading `~/`. A bare `C:` in prose is not matched. The POSIX roots are built
# from $slash so that this file does not match itself.
$slash = [string][char]47
$backslash = [string][char]92
$pathPattern = ('\b[A-Za-z]:[\\/][^\s"''`)>]+' +
    '|\\\\[A-Za-z0-9._$-]{2,}[\\/][^\s"''`)>]*' +
    '|(^|[\s"''(])~[A-Za-z0-9._-]*[\\/][^\s"''`)>]*' +
    '|' + $slash + 'Users/[A-Za-z0-9._-]+' +
    '|' + $slash + 'home/[A-Za-z0-9._-]+' +
    '|' + $slash + 'root/[^\s"''`)>]+' +
    '|' + $slash + 'Volumes/[^\s"''`)>]+' +
    '|' + $slash + 'mnt/[A-Za-z]/[^\s"''`)>]+' +
    '|' + $slash + 'media/[^\s"''`)>]+')

# A non-Latin title, then "page", "p." or U+9875, then a number; or the Chinese
# order, title, U+7B2C, number, U+9875/U+8BDD/U+5377/U+7AE0/U+56DE.
$titlePagePattern = ('[\u3400-\u4dbf\u4e00-\u9fff]+\s*(page|[Pp]\.|[\u9875\u9801])\s*\d+' +
    '|[\u3400-\u4dbf\u4e00-\u9fff]+\s*\u7b2c\s*\d+\s*[\u9875\u9801\u8bdd\u8a71\u5377\u7ae0\u56de]')

# Files whose very presence in a commit is the leak.
$dataPattern = '(\.state\.bin$|\.cuts\.txt$|\.ywc\.json$|(^|/)\.ai_tmp(/|$))'

# The stand-in roots. They are exactly the ones the tests and the Local Files
# rule use, with either separator, so a real folder that merely shares a first
# component is still local.
$standInRoots = @(
    'C:\work\library',
    'D:\work\books',
    'C:\comics'
)
$fixtureRoots = @(
    'C:\tmp',
    'C:\temp',
    'C:\out',
    'C:\another'
)
# A tool, not a machine: these install locations are public whatever the drive.
$publicRoot = '(Program Files|Qt|Windows)'

function Test-StandIn {
    param([string]$Value, [string[]]$Roots)

    $normalized = $Value.Replace('/', '\')
    foreach ($standIn in $Roots) {
        if (-not $normalized.StartsWith($standIn, [StringComparison]::OrdinalIgnoreCase)) { continue }
        if ($normalized.Length -eq $standIn.Length) { return $true }
        if ($normalized[$standIn.Length] -match '[^\w]') { return $true }
    }
    return $false
}

# A local path is any path shape the public roots do not explain. Returns the
# path or $null.
function Find-LocalPath {
    param([string]$Text)

    foreach ($match in [regex]::Matches($Text, $pathPattern)) {
        $value = $match.Value.TrimEnd([char[]]',.;:)')
        if ($value -match ('^[A-Za-z]:[\\/](' + $publicRoot + ')([\\/]|$|[^\w])')) { continue }
        if (Test-StandIn -Value $value -Roots $standInRoots) { continue }
        if (Test-StandIn -Value $value -Roots $fixtureRoots) { continue }
        # "Program Files" has a space, so the match stops at `C:\Program`.
        if ($value -match '^[A-Za-z]:[\\/]Program$') { continue }
        if ($value) { return $value }
    }
    return $null
}

# Returns @{ Kind = 'path' | 'title' | 'private'; Message = '...' } or $null.
function Find-Problem {
    param([string]$Where, [string]$Text, [switch]$SkipTitle)

    if ($denyRegex -and $denyRegex.IsMatch($Text)) {
        return @{ Kind = 'private'; Message = "private term at ${Where}" }
    }
    if ($markerRegex -and $markerRegex.IsMatch($Text)) {
        return @{ Kind = 'private'; Message = "this machine's root at ${Where}" }
    }
    if (-not $SkipTitle -and $Text -match $titlePagePattern) {
        return @{ Kind = 'title'; Message = "real title and page at ${Where}" }
    }
    $path = Find-LocalPath -Text $Text
    if ($path -ne $null) {
        return @{ Kind = 'path'; Message = "local path at ${Where}" }
    }
    return $null
}

# A binary is opaque: a vendor library carries its build machine's paths, which
# are not this machine's. Only this machine's roots and the deny list are
# trusted there; a change also reports a path it carries, as a warning. A one-
# or two-character term matches by chance in a multi-megabyte file, so only
# longer terms are looked for in a binary.
function Find-BinaryProblem {
    param([string]$Where, [string]$Text, [switch]$IncludePath)

    if ($binaryDenyRegex -and $binaryDenyRegex.IsMatch($Text)) {
        return @{ Kind = 'private'; Message = "private term at ${Where}" }
    }
    if ($markerRegex -and $markerRegex.IsMatch($Text)) {
        return @{ Kind = 'private'; Message = "this machine's root at ${Where}" }
    }
    if ($IncludePath -and (Find-LocalPath -Text $Text) -ne $null) {
        return @{ Kind = 'binary-path'; Message = "local path in a binary at ${Where}" }
    }
    return $null
}

# A file whose name is the leak never reaches Find-Problem: only its content
# does. Returns a message or $null.
function Find-NameProblem {
    param([string]$Name)

    if ($Name -match $dataPattern) { return "local data in a file name: $Name" }
    if ($Name -match $titlePagePattern) { return "real title and page in a file name: $Name" }
    if ($Name -match $pathPattern) { return "local path in a file name: $Name" }
    foreach ($term in $deny) {
        if ($Name.IndexOf($term, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
            return "private term in a file name: $Name"
        }
    }
    return $null
}

# The machine's own roots: a binary that names one of them was built here or
# copied from here, whatever the path around it looks like. The parent of the
# worktree is included when it is more than a drive, so a build beside the
# repository is still recognised, and YACREADER_PRIVATE_ROOTS adds any other
# build or scratch root (semicolon-separated).
$homePath = $null
if ($env:HOMEDRIVE -and $env:HOMEPATH) { $homePath = $env:HOMEDRIVE + $env:HOMEPATH }
$rootParent = Split-Path -Parent $root
if ($rootParent -match '^[A-Za-z]:\\?$') { $rootParent = $null }
$extraRoots = @()
if ($env:YACREADER_PRIVATE_ROOTS) {
    $extraRoots = @($env:YACREADER_PRIVATE_ROOTS -split ';' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
}
$machineMarkers = @(@($root, $rootParent, $env:USERPROFILE, $homePath) + $extraRoots |
    Where-Object { $_ -and $_.Length -ge 6 } |
    Select-Object -Unique)
$markerRegex = New-TermRegex -Terms $machineMarkers

$strictUtf8 = New-Object System.Text.UTF8Encoding($false, $true)
$lenientUtf8 = New-Object System.Text.UTF8Encoding($false)
$utf16Little = [System.Text.Encoding]::Unicode
$latin1 = [System.Text.Encoding]::GetEncoding(28591)
$ansi = try {
    [System.Text.Encoding]::GetEncoding([System.Globalization.CultureInfo]::CurrentCulture.TextInfo.ANSICodePage)
} catch {
    $latin1
}

# Git calls a file binary when NUL appears early; that is also what decides
# whether the UTF-16 decodings are worth a scan.
function Test-IsBinary {
    param([byte[]]$Bytes)

    $limit = [Math]::Min($Bytes.Length, 8000)
    for ($index = 0; $index -lt $limit; $index++) {
        if ($Bytes[$index] -eq 0) { return $true }
    }
    return $false
}

function Get-ScanTexts {
    param([byte[]]$Bytes, [bool]$Binary)

    $texts = New-Object System.Collections.Generic.List[string]
    $utf8 = $null
    try { $utf8 = $strictUtf8.GetString($Bytes) } catch { }
    if ($utf8 -ne $null) {
        $texts.Add($utf8)
    } else {
        $texts.Add($lenientUtf8.GetString($Bytes))
        # A text file that is not UTF-8 is usually in the ANSI code page; in a
        # binary the UTF-16 decoding below is the one that finds wide strings.
        if (-not $Binary) { $texts.Add($ansi.GetString($Bytes)) }
    }
    if ($Binary) { $texts.Add($utf16Little.GetString($Bytes)) }
    return ,$texts
}

$problems = New-Object 'System.Collections.Generic.HashSet[string]'
$warnings = New-Object 'System.Collections.Generic.HashSet[string]'

# A text is scanned line by line for a location, and once as a whole for a
# title: a page number may sit on the next line, and the whole-text scan also
# keeps the expensive title pattern out of the per-line loop.
function Get-LineNumber {
    param([string]$Text, [int]$Index)

    $line = 1
    $position = -1
    while (($position = $Text.IndexOf("`n", $position + 1)) -ge 0 -and $position -lt $Index) { $line++ }
    return $line
}

function Scan-Text {
    param([string]$Label, [string]$Text, [string]$Mode)

    $number = 0
    foreach ($line in ($Text -split "`n")) {
        $number++
        $problem = Find-Problem -Where ("{0}:{1}" -f $Label, $number) -Text $line -SkipTitle
        if ($problem -eq $null) { continue }
        if ($problem.Kind -eq 'path' -and $Mode -eq 'Audit') {
            [void]$warnings.Add($problem.Message)
        } else {
            [void]$problems.Add($problem.Message)
        }
    }
    foreach ($match in [regex]::Matches($Text, $titlePagePattern)) {
        [void]$problems.Add(("real title and page at {0}:{1}" -f $Label, (Get-LineNumber -Text $Text -Index $match.Index)))
    }
}

function Scan-Bytes {
    param([string]$Label, [byte[]]$Bytes, [string]$Mode)

    $binary = Test-IsBinary -Bytes $Bytes
    foreach ($text in (Get-ScanTexts -Bytes $Bytes -Binary $binary)) {
        if ($binary) {
            $problem = Find-BinaryProblem -Where $Label -Text $text -IncludePath:($Mode -eq 'Change')
            if ($problem -eq $null) { continue }
            if ($problem.Kind -eq 'binary-path') { [void]$warnings.Add($problem.Message) }
            else { [void]$problems.Add($problem.Message) }
        } else {
            Scan-Text -Label $Label -Text $text -Mode $Mode
        }
    }
}

# The added lines of a unified diff, with their new-file line numbers. Binary
# files have no added line and are handled through their blob instead.
function Scan-Diff {
    param([string[]]$Lines)

    $file = ""
    $number = 0
    foreach ($line in $Lines) {
        if ($line -match '^\+\+\+ b/(.+?)\s*$') {
            $file = $Matches[1]
            $number = 0
            continue
        }
        if ($line -match '^@@ .* \+(\d+)') {
            $number = [int]$Matches[1]
            continue
        }
        if ($line -notmatch '^\+' -or $line -match '^\+\+\+') { continue }
        $problem = Find-Problem -Where ("{0}:{1}" -f $file, $number) -Text $line.Substring(1)
        if ($problem -ne $null) { [void]$problems.Add($problem.Message) }
        $number++
    }
}

# A commit log with a patch: the sha is the format line, the file comes from
# the `+++ b/` header, and every added line is checked inside its commit.
function Scan-LogDiff {
    param([string[]]$Lines)

    $commit = ""
    $file = ""
    $number = 0
    $named = New-Object 'System.Collections.Generic.HashSet[string]'
    foreach ($line in $Lines) {
        if ($line -match '^([0-9a-f]{40})$') {
            $commit = $Matches[1]
            $file = ""
            $number = 0
            continue
        }
        $short = if ($commit) { $commit.Substring(0, 7) } else { '?' }
        if ($line -match '^\+\+\+ b/(.+?)\s*$') {
            $file = $Matches[1]
            $number = 0
            if ($named.Add($commit + ':' + $file)) {
                $nameProblem = Find-NameProblem -Name $file
                if ($nameProblem -ne $null) { [void]$problems.Add(("commit {0}: {1}" -f $short, $nameProblem)) }
            }
            continue
        }
        if ($line -match '^@@ .* \+(\d+)') {
            $number = [int]$Matches[1]
            continue
        }
        if ($line -notmatch '^\+' -or $line -match '^\+\+\+') { continue }
        $problem = Find-Problem -Where ("{0} at {1}:{2}" -f $file, $short, $number) -Text $line.Substring(1)
        if ($problem -ne $null) { [void]$problems.Add($problem.Message) }
        $number++
    }
}

# Commit messages come as %H%n%B%x00, so each chunk names its commit.
function Scan-Messages {
    param([string[]]$Output)

    $raw = (@($Output) -join "`n")
    foreach ($chunk in $raw.Split([char]0)) {
        if (-not $chunk.Trim()) { continue }
        $lines = $chunk -split "`n"
        $sha = $lines[0].Trim()
        $short = if ($sha.Length -gt 7) { $sha.Substring(0, 7) } else { $sha }
        $message = if ($lines.Count -gt 1) { ($lines[1..($lines.Count - 1)] -join "`n") } else { "" }
        Scan-Text -Label ("commit {0} message" -f $short) -Text $message -Mode 'Change'
    }
}

# A binary appears in numstat as `-\t-\t<path>`; read that blob and scan it.
function Scan-BinaryLog {
    param([string[]]$Output)

    $commit = ""
    $seen = New-Object 'System.Collections.Generic.HashSet[string]'
    foreach ($line in $Output) {
        if ($line -match '^([0-9a-f]{40})$') {
            $commit = $Matches[1]
            continue
        }
        if (-not $commit -or $line -notmatch "^-\t-\t(.+)$") { continue }
        $path = $Matches[1]
        $key = $commit + ':' + $path
        if (-not $seen.Add($key)) { continue }
        $bytes = Get-BlobBytes -Revision $key -AllowFailure
        if ($bytes -eq $null) {
            [void]$warnings.Add(("could not read the binary {0} at {1}" -f $path, $commit.Substring(0, 7)))
            continue
        }
        Scan-Bytes -Label ("{0} at {1}" -f $path, $commit.Substring(0, 7)) -Bytes $bytes -Mode 'Change'
    }
}

function Split-NulList {
    param($Output)

    $raw = (@($Output) -join "`n")
    return @($raw.Split([char]0) | Where-Object { $_ -ne "" })
}

# `git diff --name-status -z` is `<status> NUL <path> NUL`; a rename or copy
# carries two paths.
function ConvertFrom-NameStatus {
    param([string[]]$Tokens)

    $entries = New-Object System.Collections.Generic.List[object]
    $index = 0
    while ($index -lt $Tokens.Count) {
        $status = $Tokens[$index]
        $index++
        if ($status -match '^[RC]') {
            if ($index + 1 -ge $Tokens.Count) { break }
            $index += 2
            $entries.Add([pscustomobject]@{ Status = $status; Path = $Tokens[$index - 1] })
        } else {
            if ($index -ge $Tokens.Count) { break }
            $entries.Add([pscustomobject]@{ Status = $status; Path = $Tokens[$index] })
            $index++
        }
    }
    return $entries.ToArray()
}

# The refs git hands the pre-push hook, or the upstream range when run by hand.
function Get-PushRefs {
    $refs = New-Object System.Collections.Generic.List[object]
    if ([Console]::IsInputRedirected) {
        while ($true) {
            $line = [Console]::In.ReadLine()
            if ($line -eq $null) { break }
            if ($line -match '^(\S+) (\S+) (\S+) (\S+)$') {
                $refs.Add([pscustomobject]@{
                    LocalRef = $Matches[1]; LocalSha = $Matches[2]
                    RemoteRef = $Matches[3]; RemoteSha = $Matches[4]
                })
            }
        }
    }
    if ($refs.Count -eq 0) {
        $upstream = Invoke-Git -GitArgs @('rev-parse', '--abbrev-ref', '--symbolic-full-name', '@{u}') -AllowFailure
        $upstreamName = ($upstream.Output -join '').Trim()
        if ($upstream.Code -eq 0 -and $upstreamName) {
            $base = Invoke-Git -GitArgs @('merge-base', $upstreamName, 'HEAD') -AllowFailure
            $baseSha = ($base.Output -join '').Trim()
            if ($base.Code -eq 0 -and $baseSha) {
                $refs.Add([pscustomobject]@{ LocalRef = 'HEAD'; LocalSha = 'HEAD'; RemoteRef = $upstreamName; RemoteSha = $baseSha })
            }
        }
        if ($refs.Count -eq 0) {
            $refs.Add([pscustomobject]@{ LocalRef = 'HEAD'; LocalSha = 'HEAD'; RemoteRef = '(all unpushed)'; RemoteSha = '' })
        }
    }
    return ,$refs.ToArray()
}

function Get-PushRangeArgs {
    param($Ref)

    if ($Ref.RemoteSha -and $Ref.RemoteSha -notmatch '^0+$') {
        $known = Invoke-Git -GitArgs @('rev-parse', '--verify', '--quiet', $Ref.RemoteSha) -AllowFailure
        if ($known.Code -eq 0) { return @(($Ref.RemoteSha + '..' + $Ref.LocalSha)) }
    }
    return @($Ref.LocalSha, '--not', '--remotes')
}

# Samples are assembled here so that this file contains none of the shapes it
# refuses. Each entry says what the two patterns must answer.
$selfTests = @(
    @{ what = 'a drive letter with a backslash'; text = ([char]67) + ':' + $backslash + 'work\a.cbz'; path = $true; title = $false },
    @{ what = 'a drive letter with a slash'; text = ([char]67) + ':' + $slash + 'work/a.cbz'; path = $true; title = $false },
    @{ what = 'a UNC share'; text = $backslash + $backslash + 'server\share\a.cbz'; path = $true; title = $false },
    @{ what = 'a home directory'; text = $slash + 'home/someone/a.cbz'; path = $true; title = $false },
    @{ what = 'a Mac home directory'; text = $slash + 'Users/someone/a.cbz'; path = $true; title = $false },
    @{ what = 'a tilde path'; text = '~' + $slash + 'Library/Frameworks/a.framework'; path = $true; title = $false },
    @{ what = 'a title and a page'; text = ([string][char]0x6d4b) + ([string][char]0x8bd5) + ' page 25'; path = $false; title = $true },
    @{ what = 'a title and a page in Chinese order'; text = ([string][char]0x6d4b) + ([string][char]0x8bd5) + ' ' + ([string][char]0x7b2c) + '25' + ([string][char]0x9875); path = $false; title = $true },
    @{ what = 'a page number alone'; text = 'the page 25 of the book'; path = $false; title = $false },
    @{ what = 'a drive letter in prose'; text = 'the C: drive'; path = $false; title = $false },
    @{ what = 'a relative path'; text = 'docs/features/a.md'; path = $false; title = $false }
)

foreach ($case in $selfTests) {
    $hitPath = [bool]($case.text -match $pathPattern)
    $hitTitle = [bool]($case.text -match $titlePagePattern)
    if ($hitPath -ne $case.path -or $hitTitle -ne $case.title) {
        Write-Host ("FAIL: self-test, {0}: path={1} title={2}" -f $case.what, $hitPath, $hitTitle)
        Write-Host "FAIL: the check itself is broken; fix the patterns before trusting a green run"
        exit 2
    }
}

# The public roots are a filter, not a pattern, so they get their own samples.
$filterTests = @(
    @{ what = 'a documented tool root'; text = ([char]67) + ':' + $slash + 'Program Files/Qt/bin'; local = $false },
    @{ what = 'a Visual Studio root'; text = ([char]67) + ':' + $backslash + 'Program Files' + $backslash + 'Microsoft Visual Studio'; local = $false },
    @{ what = 'a stand-in library root'; text = ([char]67) + ':' + $slash + 'work/library/a.cbz'; local = $false },
    @{ what = 'a stand-in books root'; text = ([char]68) + ':' + $backslash + 'work' + $backslash + 'books' + $backslash + 'a.cbz'; local = $false },
    @{ what = 'a stand-in comics root'; text = ([char]67) + ':' + $slash + 'comics/a.cbz'; local = $false },
    @{ what = 'a fixture root spelled with a slash'; text = ([char]67) + ':' + $slash + 'tmp/a.png'; local = $false },
    @{ what = 'a fixture root with a backslash'; text = ([char]67) + ':' + $backslash + 'out' + $backslash + 'a.png'; local = $false },
    @{ what = 'a real folder whose name is a fixture root'; text = ([char]68) + ':' + $backslash + 'tmp' + $backslash + 'a.png'; local = $true },
    @{ what = 'a real library root'; text = ([char]68) + ':' + $slash + 'books/a.cbz'; local = $true },
    @{ what = 'a root that only starts with a public word'; text = ([char]68) + ':' + $slash + 'workshop/a.cbz'; local = $true },
    @{ what = 'a comics folder outside the stand-in'; text = ([char]69) + ':' + $slash + 'comics/a.cbz'; local = $true }
)

foreach ($case in $filterTests) {
    $hit = Find-LocalPath -Text $case.text
    if ([bool]$hit -ne $case.local) {
        Write-Host ("FAIL: self-test, {0}: local={1}" -f $case.what, (-not $case.local))
        Write-Host "FAIL: the check itself is broken; fix the public roots before trusting a green run"
        exit 2
    }
}

if ($Message -or $MessageFile) {
    $path = $MessageFile
    if (-not $path) {
        # `git rev-parse --git-path` is the only reliable way to find this: in a
        # linked worktree the file lives under the main repository's .git.
        $gitPath = Invoke-Git -GitArgs @('rev-parse', '--git-path', 'COMMIT_EDITMSG')
        $path = ($gitPath.Output -join "`n").Trim()
    }
    if ($path -and -not [System.IO.Path]::IsPathRooted($path)) { $path = Join-Path $root $path }
    if (-not $path -or -not (Test-Path -LiteralPath $path)) {
        Write-Host "OK: no commit message to check"
        exit 0
    }
    Scan-Bytes -Label 'the commit message' -Bytes ([System.IO.File]::ReadAllBytes($path)) -Mode 'Change'
    Write-Host ("message: {0} byte(s) of the commit message" -f (Get-Item -LiteralPath $path).Length)
} elseif ($All) {
    $tracked = @(Split-NulList -Output (Invoke-Git -GitArgs @('ls-files', '-z')).Output)
    foreach ($file in $tracked) {
        $nameProblem = Find-NameProblem -Name $file
        if ($nameProblem -ne $null) { [void]$problems.Add($nameProblem) }
        $full = Join-Path $root $file
        if (-not (Test-Path -LiteralPath $full)) { continue }
        Scan-Bytes -Label $file -Bytes ([System.IO.File]::ReadAllBytes($full)) -Mode 'Audit'
    }
    Write-Host ("audit: {0} tracked files, {1} warning(s)" -f $tracked.Count, $warnings.Count)
} elseif ($Pushed) {
    foreach ($ref in (Get-PushRefs)) {
        if ($ref.LocalSha -match '^0+$') { continue }
        $nameProblem = Find-NameProblem -Name $ref.LocalRef
        if ($nameProblem -ne $null) { [void]$problems.Add($nameProblem) }
        if ($ref.LocalRef -match '^refs/tags/') {
            $tag = Invoke-Git -GitArgs @('cat-file', '-p', $ref.LocalSha) -AllowFailure
            if ($tag.Code -eq 0) {
                Scan-Text -Label ("the tag " + $ref.LocalRef) -Text ($tag.Output -join "`n") -Mode 'Change'
            }
        }
        $range = Get-PushRangeArgs -Ref $ref
        Write-Host ("push: checking {0}" -f ($range -join ' '))
        $log = Invoke-Git -GitArgs (@('log', '-p', '--root', '--no-color', '--no-ext-diff', '--format=%H') + $range)
        Scan-LogDiff -Lines $log.Output
        $messages = Invoke-Git -GitArgs (@('log', '--format=%H%n%B%x00') + $range)
        Scan-Messages -Output $messages.Output
        $numstat = Invoke-Git -GitArgs (@('log', '--numstat', '--format=%H', '--diff-filter=ACMR') + $range)
        Scan-BinaryLog -Output $numstat.Output
    }
} else {
    $status = Invoke-Git -GitArgs @('diff', '--cached', '--name-status', '-z', '--diff-filter=ACMR')
    $entries = @(ConvertFrom-NameStatus -Tokens (Split-NulList -Output $status.Output))
    if ($entries.Count -eq 0) {
        $names = @(Split-NulList -Output (Invoke-Git -GitArgs @('diff', '--name-only', '-z', '--diff-filter=ACMR')).Output)
        foreach ($name in $names) {
            $nameProblem = Find-NameProblem -Name $name
            if ($nameProblem -ne $null) { [void]$problems.Add($nameProblem) }
            $full = Join-Path $root $name
            if (Test-Path -LiteralPath $full) {
                Scan-Bytes -Label $name -Bytes ([System.IO.File]::ReadAllBytes($full)) -Mode 'Change'
            }
        }
        Write-Host ("worktree: {0} changed file(s)" -f $names.Count)
    } else {
        foreach ($entry in $entries) {
            $nameProblem = Find-NameProblem -Name $entry.Path
            if ($nameProblem -ne $null) { [void]$problems.Add($nameProblem) }
        }
        # A new file has no earlier content to excuse: read all of it.
        foreach ($entry in $entries) {
            if ($entry.Status -notmatch '^[AC]') { continue }
            Scan-Bytes -Label $entry.Path -Bytes (Get-BlobBytes -Revision (':' + $entry.Path)) -Mode 'Change'
        }
        # A modified text file is checked on its added lines only, so an old
        # placeholder in it does not block an unrelated edit.
        $diff = Invoke-Git -GitArgs @('diff', '--cached', '-U0', '--no-color', '--no-ext-diff', '--diff-filter=MR')
        Scan-Diff -Lines $diff.Output
        # A modified binary has no added line: read the new blob.
        $numstat = Invoke-Git -GitArgs @('diff', '--cached', '--numstat', '--diff-filter=MR')
        foreach ($line in $numstat.Output) {
            if ($line -match "^-\t-\t(.+)$") {
                $path = $Matches[1]
                $bytes = Get-BlobBytes -Revision (':' + $path) -AllowFailure
                if ($bytes -eq $null) {
                    [void]$warnings.Add("could not read the binary $path")
                } else {
                    Scan-Bytes -Label $path -Bytes $bytes -Mode 'Change'
                }
            }
        }
        Write-Host ("staged: {0} file(s)" -f $entries.Count)
    }
}

foreach ($warning in ($warnings | Sort-Object)) { Write-Host "warning: $warning" }

if ($problems.Count -gt 0) {
    foreach ($problem in ($problems | Sort-Object)) { Write-Host "FAIL: $problem" }
    Write-Host ("FAIL: {0} local or private item(s) would be committed" -f $problems.Count)
    exit 1
}

Write-Host "OK: nothing local in the change"
exit 0
