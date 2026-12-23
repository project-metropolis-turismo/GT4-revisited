<#
.SYNOPSIS
    Updates a git clone of GT4 Revisited and builds it again (Windows, Visual Studio 2022 or its Build Tools).

.DESCRIPTION
    In the clone this script is in: pulls the checked-out branch from its remote (git pull --ff-only), lists what
    changed, brings the engine submodule to the commit the branch names, configures the build folder if there is
    none (Visual Studio 2022 generator, x64) and builds gt4r and gt4tool (Release) into build\Release.

    Local changes to tracked files stop the update; -Force throws them away and also takes a branch that was
    rebased on the remote as it is there (git reset --hard to its remote branch). Saves, settings and mods live in
    the game's own data folder and are never touched.

    CMake 3.21 or newer is needed: the one on the PATH when it is new enough, else Python's (py -m pip install cmake).

.EXAMPLE
    .\tools\windows\update.ps1
.EXAMPLE
    .\tools\windows\update.ps1 -Force
.EXAMPLE
    .\tools\windows\update.ps1 -NoBuild
#>
param(
    [switch]$Force,    # throw away local changes, and follow a rebased branch
    [switch]$NoBuild,  # update the sources only
    [switch]$Clean,    # build from an empty build folder
    [string]$Config = "Release",
    [string]$Targets = "gt4r gt4tool"
)
$ErrorActionPreference = "Stop"

if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    throw "git is not on the PATH: winget install Git.Git, then open a new PowerShell window."
}
$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
Push-Location $repo
try {
    if (-not (Test-Path (Join-Path $repo ".git"))) { throw "$repo is not a git clone of GT4 Revisited." }

    # The sources.
    $changed = git status --porcelain --untracked-files=no --ignore-submodules
    if ($changed -and -not $Force) {
        Write-Host "Local changes in ${repo}:" -ForegroundColor Yellow
        $changed | ForEach-Object { Write-Host "  $_" }
        throw "Commit or move them first, or run with -Force to throw them away."
    }
    $before = git rev-parse HEAD
    Write-Host "Updating $repo ($(git rev-parse --abbrev-ref HEAD)) ..."
    if ($Force) {
        git fetch
        if ($LASTEXITCODE -ne 0) { throw "git fetch failed (see above)." }
        git reset --hard --quiet "@{u}"
        if ($LASTEXITCODE -ne 0) { throw "git reset failed: does the branch follow a remote branch?" }
    } else {
        git pull --ff-only
        if ($LASTEXITCODE -ne 0) { throw "git pull failed (see above). If the branch was rebased on the remote, run with -Force." }
    }
    git submodule update --init --recursive
    if ($LASTEXITCODE -ne 0) { throw "The engine submodule could not be updated (see above)." }
    $after = git rev-parse HEAD
    if ($before -eq $after) {
        Write-Host "Already up to date ($(git log -1 --format='%h %s'))." -ForegroundColor Green
    } else {
        Write-Host "`nWhat changed:" -ForegroundColor Green
        git log --format="  %h %s" "$before..$after"
    }
    if ($NoBuild) { return }

    # CMake 3.21 or newer: the PATH's, else Python's.
    $cmake = $null
    if (Get-Command cmake -ErrorAction SilentlyContinue) {
        $v = ((cmake --version) | Select-Object -First 1) -replace '^cmake version ([0-9]+\.[0-9]+).*$', '$1'
        if ([version]$v -ge [version]"3.21") { $cmake = @("cmake") }
    }
    if (-not $cmake -and (Get-Command py -ErrorAction SilentlyContinue)) {
        # (the check's error kept from the console without stopping the script: Windows PowerShell 5 makes a native
        # command's redirected error output a stopping error)
        $was = $ErrorActionPreference; $ErrorActionPreference = "Continue"
        & py -m cmake --version 2>$null | Out-Null
        $ok = $LASTEXITCODE -eq 0
        $ErrorActionPreference = $was
        if ($ok) { $cmake = @("py", "-m", "cmake") }
    }
    if (-not $cmake) { throw "CMake 3.21 or newer is needed: py -m pip install cmake (or winget install Kitware.CMake)." }
    $exe = $cmake[0]; $pre = @($cmake | Select-Object -Skip 1)

    # The build.
    $build = Join-Path $repo "build"
    if ($Clean -and (Test-Path $build)) { Remove-Item -Recurse -Force $build }
    if (-not (Test-Path (Join-Path $build "CMakeCache.txt"))) {
        Write-Host "`nConfiguring $build ..."
        & $exe @pre -S $repo -B $build -G "Visual Studio 17 2022" -A x64
        if ($LASTEXITCODE -ne 0) {
            throw "Configure failed (see above). `"could not find any instance of Visual Studio`": add Desktop development with C++ to Build Tools 2022 (Visual Studio Installer, Modify), then run with -Clean."
        }
    }
    Write-Host "`nBuilding $Targets ($Config) ..."
    $t = @($Targets -split ' ' | Where-Object { $_ } | ForEach-Object { "--target"; $_ })
    & $exe @pre --build $build --config $Config --parallel @t
    if ($LASTEXITCODE -ne 0) { throw "The build failed (see above). After a large update, -Clean builds from scratch." }
    Write-Host "`nBuilt:" -ForegroundColor Green
    Get-ChildItem (Join-Path $build "$Config\*.exe") | ForEach-Object { Write-Host "  $($_.FullName)" }
} finally {
    Pop-Location
}
