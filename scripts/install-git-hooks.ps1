# Installs the local commit checks for this clone.
#
# The deny list that scripts/check-local-paths.ps1 reads is gitignored, so CI
# cannot run the check: the only place it can run is a hook on this machine.
# This writes four:
#
#   pre-commit        checks the staged change and the feature registers before
#                     git builds the commit
#   commit-msg        checks the message git is about to use
#   pre-merge-commit  the same staged check for a merge that commits by itself;
#                     git runs pre-commit only for `git commit`, so without this
#                     a conflict-free merge is checked for its message only
#   pre-push          checks the commits about to leave the machine, which is
#                     what catches a commit made with --no-verify: the last gate
#                     before the content reaches the remote
#
# Hooks live in .git/hooks and are not tracked. Worktrees share the hooks
# directory of the main repository, so one install covers every worktree of
# this clone, and a fresh clone has none until this script runs. The bootstrap
# fails open: when no PowerShell is found it prints a note and lets the commit
# through, which is why the pre-push audit matters.
#
# Re-running is safe: only a hook carrying this script's marker is replaced.
#
#   -Force    replace a hook this script did not write
#   -Remove   delete the four hooks and stop checking

param(
    [switch]$Force,
    [switch]$Remove
)

$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$hooks = git -C $root rev-parse --git-path hooks
if (-not [IO.Path]::IsPathRooted($hooks)) {
    $hooks = Join-Path $root $hooks
}
$hooks = [IO.Path]::GetFullPath($hooks)

$marker = "yacreader-local-gate"

$bootstrap = @'
root=$(git rev-parse --show-toplevel) || exit 0
cd "$root" || exit 0

if command -v powershell >/dev/null 2>&1; then
    shell=powershell
elif command -v pwsh >/dev/null 2>&1; then
    shell=pwsh
else
    echo "local gate: no PowerShell found, the change was not checked" >&2
    exit 0
fi

"$shell" -NoProfile -ExecutionPolicy Bypass -File scripts/check-local-paths.ps1%ARGS% || exit 1
%EXTRA%
'@

# The registers are checked on a commit, not on a message: they read the tree.
$registerCheck = @'
"$shell" -NoProfile -ExecutionPolicy Bypass -File scripts/check-webtoon-rules.ps1 || exit 1
'@

function Get-HookText {
    param([string]$Name)

    # commit-msg gets the file git wrote ($1, which is MERGE_MSG for a merge);
    # the push reads the refs git writes to its stdin; the two staged modes take
    # no argument.
    $arguments = switch ($Name) {
        "commit-msg" { ' -Message "$1"' }
        "pre-push" { " -Pushed" }
        default { "" }
    }
    $extra = if ($Name -eq "pre-commit") { $registerCheck.Trim() } else { "" }
    $body = $bootstrap.Replace("%ARGS%", $arguments).Replace("%EXTRA%", $extra)
    $header = "#!/bin/sh`n" +
        "# $marker`: written by scripts/install-git-hooks.ps1, not by git.`n" +
        "# Remove this file, or run that script with -Remove, to stop the check.`n`n"
    return ($header + $body).Replace("`r`n", "`n")
}

$hookNames = @("pre-commit", "commit-msg", "pre-merge-commit", "pre-push")

if ($Remove) {
    foreach ($name in $hookNames) {
        $path = Join-Path $hooks $name
        if ((Test-Path -LiteralPath $path) -and
            ((Get-Content -LiteralPath $path -Raw) -match [regex]::Escape($marker))) {
            Remove-Item -LiteralPath $path -Force
            Write-Host "removed: $path"
        } else {
            Write-Host "kept: $path (not written by this script)"
        }
    }
    exit 0
}

if (-not (Test-Path -LiteralPath $hooks)) {
    New-Item -ItemType Directory -Path $hooks -Force | Out-Null
}

foreach ($name in $hookNames) {
    $path = Join-Path $hooks $name
    if (Test-Path -LiteralPath $path) {
        $existing = Get-Content -LiteralPath $path -Raw
        if (($existing -notmatch [regex]::Escape($marker)) -and (-not $Force)) {
            Write-Host "kept: $path (not written by this script; pass -Force to replace)"
            continue
        }
    }
    [IO.File]::WriteAllText($path, (Get-HookText -Name $name),
        (New-Object System.Text.UTF8Encoding($false)))
    Write-Host "wrote: $path"
}
