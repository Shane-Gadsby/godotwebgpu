<#
.SYNOPSIS
    Native Windows build script for Godot WebGPU: installs prerequisites
    (Visual Studio Build Tools, Python, SCons, D3D12/ANGLE/AccessKit deps,
    Emscripten) then builds the editor, the native Windows export templates,
    and the web/WebGPU export templates.

.DESCRIPTION
    Mirrors this repo's own CI pipeline (.github/workflows/windows_builds.yml):
    Python + SCons via pip, then misc/scripts/install_d3d12_sdk_windows.py,
    install_angle.py, install_winrt.py, install_accesskit.py to fetch
    pre-built dependencies, then scons platform=windows for editor,
    template_debug, and template_release. Also installs Emscripten (emsdk)
    and builds scons platform=web webgpu=yes template_debug/template_release
    (threads=no, without then with GDExtension support), since that's this
    fork's actual export target. The no-GDExtension web pair, the one most
    exports use, is built and installed right after the editor with a "Ready to
    export" line, so you can export while the Windows templates and the rest build. Run this FROM the repo
    root, in PowerShell, ON Windows (this is not for cross-compiling from
    Linux -- see build.sh for that).

.PARAMETER SkipInstall
    Skip all dependency installation (winget packages, pip, fetch scripts,
    emsdk) and go straight to building. Use this on a machine already set up.

.PARAMETER SkipWeb
    Skip installing Emscripten and building the web/WebGPU export template;
    only build the native Windows editor + templates.

.PARAMETER SkipWebGL
    Leave out the WebGL 2 web templates (web_webgl_*, built with webgpu=no
    opengl3=yes), which the Web export's "WebGL 2 (Compatibility)" and "WebGPU
    with WebGL 2 fallback" renderers use. The WebGPU templates are unaffected.

.PARAMETER NoLto
    Build the release templates (Windows and web) without link-time optimisation. They are built with it by default
    (production=yes, plus lto=full on Windows, where production=yes leaves MSVC's /GL off), as upstream's release
    templates are (board task 529: a native template is smaller and a game uses about 10 MB less memory; a web one
    grows about 3%), but a slow link. Debug
    templates and the editor never use it.

.PARAMETER DlssTemplates
    Also build Windows x86_64 export templates with NVIDIA DLSS (windows_{debug,release}_x86_64.dlss.exe, beside the
    ordinary ones) for your own games: an export preset uses them when "dlss/enabled" is on. Needs NVIDIA's SDK:
    read its licence, then run `python misc\scripts\install_dlss.py --accept-nvidia-license`. Never in the .tpz or
    a release. The same switch as `build-linux.sh --dlss-templates`.

.PARAMETER NoDlss
    Build the editor without NVIDIA DLSS even when its SDK was fetched.

.PARAMETER Jobs
    Parallel build jobs for scons (-j). Defaults to the logical processor count.

.PARAMETER SconsVersion
    pip-installed SCons version. Defaults to 4.10.1 (matches this repo's CI).

.PARAMETER EmsdkDir
    Emscripten SDK location. Defaults to "$HOME\emsdk".

.PARAMETER EmsdkVersion
    Emscripten version to install/activate. Defaults to 6.0.12.

.EXAMPLE
    .\build-windows.ps1
    Installs everything needed, then builds editor + native templates + web/WebGPU templates.

.EXAMPLE
    .\build-windows.ps1 -SkipInstall -Jobs 16
    Skips dependency setup (already done) and just builds.
#>

[CmdletBinding()]
param(
    [switch]$SkipInstall,
    [switch]$SkipWeb,
    [switch]$SkipWebGL,
    [switch]$NoLto,
    [switch]$DlssTemplates,
    [switch]$NoDlss,
    [int]$Jobs = 0,
    [string]$SconsVersion = "4.10.1",
    [string]$EmsdkDir = (Join-Path $HOME "emsdk"),
    [string]$EmsdkVersion = "6.0.12"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $RepoRoot

# NVIDIA DLSS: where misc/scripts/install_dlss.py puts the SDK (never part of the repository).
$dlssSdk = if ($env:LOCALAPPDATA -and -not $env:MSYSTEM) { Join-Path $env:LOCALAPPDATA "Godot\build_deps\dlss" } else { Join-Path $RepoRoot "bin\build_deps\dlss" }
$dlssInstalled = Test-Path (Join-Path $dlssSdk "version_windows")
if ($DlssTemplates -and ($NoDlss -or -not $dlssInstalled)) {
    Write-Host "-DlssTemplates needs NVIDIA's SDK (and no -NoDlss): read its licence, then run 'python misc\scripts\install_dlss.py --accept-nvidia-license'." -ForegroundColor Red
    exit 1
}
$dlssArg = if ($dlssInstalled -and -not $NoDlss) { "dlss=yes" } else { "dlss=no" }

# Added to every template_release scons call (never to a debug template or the editor). platform/web/detect.py turns
# production=yes into ThinLTO; platform/windows/detect.py leaves MSVC's LTO off under it ("doesn't help"), so ask for it.
$ReleaseLtoArgs = if ($NoLto) { @() } else { @("production=yes") }
$WindowsReleaseLtoArgs = if ($NoLto) { @() } else { @("production=yes", "lto=full") }

function Write-Step($msg) { Write-Host "`n==> $msg" -ForegroundColor Cyan }
function Write-Ok($msg) { Write-Host $msg -ForegroundColor Green }
function Write-Warn($msg) { Write-Host $msg -ForegroundColor Yellow }
function Write-ErrAndExit($msg) {
    Write-Host $msg -ForegroundColor Red
    exit 1
}

function Invoke-Native {
    # Runs a native command and throws if it exits non-zero -- PowerShell
    # does not do this on its own for external executables.
    param(
        [Parameter(Mandatory)][string]$Exe,
        [Parameter(ValueFromRemainingArguments)][string[]]$ArgList
    )
    & $Exe @ArgList
    if ($LASTEXITCODE -ne 0) {
        throw "'$Exe $($ArgList -join ' ')' exited with code $LASTEXITCODE"
    }
}

function Test-Cmd($name) {
    return [bool](Get-Command $name -ErrorAction SilentlyContinue)
}

function Install-Emsdk {
    Write-Step "Setting up Emscripten SDK ($EmsdkVersion) at $EmsdkDir..."
    try {
        if (-not (Test-Path $EmsdkDir)) {
            Invoke-Native git clone https://github.com/emscripten-core/emsdk.git $EmsdkDir
        } else {
            Push-Location $EmsdkDir
            try { Invoke-Native git pull --ff-only } catch { Write-Warn "Could not update existing emsdk checkout at $EmsdkDir, using it as-is." }
            Pop-Location
        }
        Push-Location $EmsdkDir
        try {
            Invoke-Native .\emsdk install $EmsdkVersion
            Invoke-Native .\emsdk activate $EmsdkVersion
        } finally {
            Pop-Location
        }
    } catch {
        Write-Warn "emsdk install/activate failed ($_) -- skipping the web/WebGPU template build."
        $script:SkipWeb = $true
    }
}

# --- Step 0: winget itself ---------------------------------------------

if (-not $SkipInstall -and -not (Test-Cmd "winget")) {
    Write-ErrAndExit "winget not found. Install 'App Installer' from the Microsoft Store or https://aka.ms/getwinget, then re-run this script."
}

function Install-WingetPackage {
    param(
        [Parameter(Mandatory)][string]$Id,
        [string]$Override
    )
    Write-Step "Installing $Id via winget..."
    $wingetArgs = @("install", "--id", $Id, "-e", "--silent", "--accept-package-agreements", "--accept-source-agreements")
    if ($Override) {
        $wingetArgs += @("--override", $Override)
    }
    & winget @wingetArgs
    # winget returns non-zero (APPINSTALLER_CLI_ERROR_NO_APPLICABLE_UPGRADE,
    # roughly -1978335212) when the package is already installed at the
    # latest version -- that's success, not failure, for our purposes.
    if ($LASTEXITCODE -ne 0 -and $LASTEXITCODE -ne -1978335212) {
        throw "winget install failed for $Id (exit code $LASTEXITCODE). If this is Visual Studio Build Tools, try re-running from an elevated (Administrator) PowerShell."
    }
}

if (-not $SkipInstall) {
    # --- Step 1: git + submodules ---------------------------------------

    Write-Step "Checking for git..."
    if (-not (Test-Cmd "git")) {
        Install-WingetPackage -Id "Git.Git"
        $env:Path = [System.Environment]::GetEnvironmentVariable("Path", "Machine") + ";" + [System.Environment]::GetEnvironmentVariable("Path", "User")
    }
    if (Test-Path (Join-Path $RepoRoot ".git")) {
        Write-Step "Updating git submodules..."
        Invoke-Native git submodule update --init --recursive
    }

    # --- Step 2: Python ---------------------------------------------------

    Write-Step "Checking for Python..."
    $needPython = $true
    if (Test-Cmd "python") {
        try {
            $verOut = (python --version 2>&1).ToString()
            if ($verOut -match "Python (\d+)\.(\d+)") {
                $maj = [int]$Matches[1]; $min = [int]$Matches[2]
                if ($maj -gt 3 -or ($maj -eq 3 -and $min -ge 8)) {
                    $needPython = $false
                }
            }
        } catch {
            # `python --version` failed or gave unparsable output -- fall
            # through with $needPython still true and reinstall.
            Write-Verbose "Could not parse python version: $_"
        }
    }
    if ($needPython) {
        Install-WingetPackage -Id "Python.Python.3.12"
        $env:Path = [System.Environment]::GetEnvironmentVariable("Path", "Machine") + ";" + [System.Environment]::GetEnvironmentVariable("Path", "User")
        if (-not (Test-Cmd "python")) {
            Write-ErrAndExit "Python was installed but isn't on PATH yet. Open a new PowerShell window and re-run this script."
        }
    }
    Write-Ok "Python OK: $(python --version)"

    # --- LLVM (clang++ for wgsl_convert_cli) -------------------------------

    Write-Step "Checking for LLVM clang++..."
    if (-not (Test-Cmd "clang++") -and -not (Test-Path (Join-Path $env:ProgramFiles "LLVM\bin\clang++.exe"))) {
        Install-WingetPackage -Id "LLVM.LLVM"
    }

    Write-Step "Installing SCons $SconsVersion..."
    Invoke-Native python -m pip install --upgrade pip
    Invoke-Native python -m pip install "scons==$SconsVersion"
    if (-not (Test-Cmd "scons")) {
        # pip falls back to a --user install when normal site-packages isn't
        # writable, which drops scons.exe in the per-user Scripts dir --
        # that dir isn't guaranteed to be on PATH (pip warns about this).
        # `site --user-base` omits the version subdir (e.g. Python314) that
        # pip actually installs scripts into, so ask sysconfig directly.
        $userScriptsDir = python -c "import sysconfig, os; print(sysconfig.get_path('scripts', f'{os.name}_user'))"
        if (Test-Path $userScriptsDir) {
            Write-Warn "scons not on PATH after pip install -- adding $userScriptsDir for this session."
            $env:Path = "$userScriptsDir;$env:Path"
        }
    }
    Invoke-Native scons --version

    # --- Step 3: MSVC Build Tools (C++ workload) --------------------------

    Write-Step "Checking for MSVC C++ build tools..."
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $hasVCTools = $false
    if (Test-Path $vswhere) {
        $vsPath = & $vswhere -latest -products * `
            -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
            -property installationPath
        if ($vsPath) { $hasVCTools = $true }
    }
    if (-not $hasVCTools) {
        Write-Warn "MSVC C++ build tools not found -- installing Visual Studio 2022 Build Tools."
        Write-Warn "This is a multi-GB download and may prompt for elevation (UAC)."
        Install-WingetPackage -Id "Microsoft.VisualStudio.2022.BuildTools" `
            -Override "--quiet --wait --norestart --nocache --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
    } else {
        Write-Ok "MSVC C++ build tools found at $vsPath"
    }

    # --- Step 4: pre-built dependencies (D3D12 / ANGLE / WinRT / AccessKit) --

    Write-Step "Fetching Direct3D 12 SDK components..."
    python misc\scripts\install_d3d12_sdk_windows.py
    $d3d12Enabled = if ($LASTEXITCODE -eq 0) { "yes" } else { Write-Warn "D3D12 SDK install failed, building with d3d12=no."; "no" }

    Write-Step "Fetching pre-built ANGLE..."
    python misc\scripts\install_angle.py
    $angleEnabled = if ($LASTEXITCODE -eq 0) { "yes" } else { Write-Warn "ANGLE install failed, building with angle=no."; "no" }

    Write-Step "Fetching WinRT components..."
    python misc\scripts\install_winrt.py
    if ($LASTEXITCODE -ne 0) { Write-Warn "WinRT component install failed (non-fatal, continuing)." }

    Write-Step "Fetching pre-built AccessKit..."
    python misc\scripts\install_accesskit.py
    $accesskitEnabled = if ($LASTEXITCODE -eq 0) { "yes" } else { Write-Warn "AccessKit install failed, building with accesskit=no."; "no" }

    if (-not $SkipWeb) {
        Install-Emsdk
    }
} else {
    Write-Warn "Skipping dependency installation (-SkipInstall). Assuming scons/MSVC/D3D12/ANGLE/AccessKit/Emscripten are already set up."
    $d3d12Enabled = "yes"
    $angleEnabled = "yes"
    $accesskitEnabled = "yes"
    if (-not $SkipWeb -and -not (Test-Path (Join-Path $EmsdkDir "emsdk_env.ps1"))) {
        Write-ErrAndExit "Emscripten not found at $EmsdkDir (pass -EmsdkDir, or -SkipWeb to skip the web template build)."
    }
}

# --- Step 5: figure out -j and the output version string -----------------

if ($Jobs -le 0) {
    $Jobs = [Environment]::ProcessorCount
}

# <x.y[.z]>.<status>.webgpu: version_fork.py, the one place that spells it.
$Version = (python (Join-Path $RepoRoot "version_fork.py")).Trim()
$OutDir = Join-Path $RepoRoot "builds\$Version"

# Packages $OutDir\templates\, where every platform's templates go (a shared
# builds\ dir collects build.sh's cross-builds there too), into a
# single .tpz -- the format Godot's Export Template Manager
# (editor/export/export_template_manager.cpp's _tpz_file_selected) expects:
# a zip containing one "templates\" directory holding version.txt (the raw
# version string) alongside every template file, flattened.
function New-TpzPackage {
    $staging = Join-Path $OutDir ".tpz_staging"
    if (Test-Path $staging) { Remove-Item $staging -Recurse -Force }
    $templatesDir = Join-Path $staging "templates"
    New-Item -ItemType Directory -Force -Path $templatesDir | Out-Null

    $found = $false
    foreach ($sub in @("templates")) {
        $srcDir = Join-Path $OutDir $sub
        if (Test-Path $srcDir) {
            # DLSS templates are this machine's only (-DlssTemplates): the package is something that gets handed on.
            Get-ChildItem -Path $srcDir -File | Where-Object { $_.Name -notmatch '\.dlss(_console)?\.exe$' -and $_.Name -notmatch '^godot_dlss_ngx' } | ForEach-Object {
                Copy-Item $_.FullName (Join-Path $templatesDir $_.Name) -Force
                $found = $true
            }
        }
    }

    if (-not $found) {
        Remove-Item $staging -Recurse -Force
        return
    }

    Set-Content -Path (Join-Path $templatesDir "version.txt") -Value $Version -NoNewline

    $tpz = Join-Path $OutDir "godot-webgpu-export-templates-$Version.tpz"
    $zipTemp = "$tpz.zip"
    if (Test-Path $tpz) { Remove-Item $tpz -Force }
    if (Test-Path $zipTemp) { Remove-Item $zipTemp -Force }
    Compress-Archive -Path $templatesDir -DestinationPath $zipTemp
    Move-Item $zipTemp $tpz
    Remove-Item $staging -Recurse -Force
    python -I (Join-Path $RepoRoot "misc\scripts\check_no_nvidia.py") $tpz
    if ($LASTEXITCODE -ne 0) {
        Remove-Item $tpz -Force
        Write-ErrAndExit "The export template package held something of NVIDIA's, so it was deleted."
    }
    Write-Ok "Export template package -> $tpz"
}

Write-Step "Godot WebGPU Windows build -- version $Version, -j$Jobs"

# --- Step 6: build editor + both templates --------------------------------

function Copy-BuiltExe {
    param(
        [Parameter(Mandatory)][string]$Pattern,
        [Parameter(Mandatory)][string]$Dest,
        [hashtable]$Rename
    )
    New-Item -ItemType Directory -Force -Path $Dest | Out-Null
    $found = Get-ChildItem -Path (Join-Path $RepoRoot "bin") -Filter $Pattern -File -ErrorAction SilentlyContinue
    if (-not $found) {
        throw "Build succeeded but no file matching '$Pattern' was found in bin\."
    }
    foreach ($f in $found) {
        $destName = $f.Name
        if ($Rename -and $Rename.ContainsKey($f.Name)) {
            $destName = $Rename[$f.Name]
        }
        Copy-Item $f.FullName (Join-Path $Dest $destName) -Force
    }
}

# Git for Windows' bash, not WSL's System32\bash.exe: wgsl_cli/build.sh picks
# its platform sources from `uname -s`, so it must see MINGW64 to build a
# Windows binary.
function Find-GitBash {
    $candidates = @(
        (Join-Path $env:ProgramFiles "Git\bin\bash.exe"),
        (Join-Path ${env:ProgramFiles(x86)} "Git\bin\bash.exe")
    )
    $git = Get-Command git -ErrorAction SilentlyContinue
    if ($git) {
        # git.exe lives in <Git>\cmd\; bash.exe in <Git>\bin\.
        $candidates += Join-Path (Split-Path (Split-Path $git.Source)) "bin\bash.exe"
    }
    foreach ($c in $candidates) {
        if ($c -and (Test-Path $c)) {
            return $c
        }
    }
    return $null
}

# webgpu=yes builds in the WebGPU shader baker (export-time WGSL baking + the
# shader capture toolbar toggle), which needs wgsl_convert_cli.exe next to the
# editor executable.
Write-Step "Building editor (platform=windows, dev_build=yes, webgpu=yes)..."
Invoke-Native scons platform=windows target=editor dev_build=yes webgpu=yes $dlssArg `
    d3d12=$d3d12Enabled accesskit=$accesskitEnabled angle=$angleEnabled -j $Jobs
Copy-BuiltExe -Pattern "godot.windows.editor.dev.x86_64*.exe" -Dest (Join-Path $OutDir "editor_windows")
if ($dlssArg -eq "dlss=yes") {
    # NGX loads its model from beside the editor; the "rel" libraries and NVIDIA's licence are what an export ships.
    $editorDir = Join-Path $OutDir "editor_windows"
    New-Item -ItemType Directory -Force -Path (Join-Path $editorDir "dlss\rel") | Out-Null
    Copy-Item (Join-Path $RepoRoot "bin\nvngx_dlss*.dll") $editorDir -Force
    Copy-Item (Join-Path $RepoRoot "bin\dlss\rel\nvngx_dlss*.dll") (Join-Path $editorDir "dlss\rel") -Force
    Copy-Item (Join-Path $RepoRoot "bin\dlss\NVIDIA-DLSS-LICENSE.txt") (Join-Path $editorDir "dlss") -Force
}
Write-Ok "Editor -> $OutDir\editor_windows"

Write-Step "Building wgsl_convert_cli (WebGPU shader baker helper)..."
$gitBash = Find-GitBash
if (-not $gitBash) {
    Write-ErrAndExit "Git Bash not found (needed to run drivers/webgpu/wgsl_cli/build.sh). Install Git for Windows and re-run."
}
Invoke-Native $gitBash drivers/webgpu/wgsl_cli/build.sh
Copy-BuiltExe -Pattern "wgsl_convert_cli.exe" -Dest (Join-Path $OutDir "editor_windows")
Write-Ok "wgsl_convert_cli -> $OutDir\editor_windows"

# Builds one threads=no web/WebGPU template, with or without GDExtension
# support (dlink), and installs it into builds\<version>\templates under the
# name Godot's export templates folder expects (export_plugin.h's
# _get_template_name(): "web" + ["_dlink"] + "_nothreads" + "_debug.zip"/
# "_release.zip"). The scons output name is spelled out rather than taken as
# the newest bin\ zip, which would pick up whichever variant was built last.
function Build-WebTemplate {
    param(
        [Parameter(Mandatory)][ValidateSet("yes", "no")][string]$Dlink,
        [Parameter(Mandatory)][ValidateSet("template_debug", "template_release")][string]$Target,
        [ValidateSet("webgpu", "webgl")][string]$Renderer = "webgpu"
    )
    $label = if ($Target -eq "template_release") { "release" } else { "debug" }
    # The WebGL 2 templates are builds of their own (webgpu=no opengl3=yes): platform/web/detect.py gives them a
    # ".webgl" suffix, and the editor looks for "web_webgl*" names (WebRenderer::get_template_name()).
    $rendererArgs = if ($Renderer -eq "webgl") { @("webgpu=no", "opengl3=yes") } else { @("webgpu=yes", "opengl3=no") }
    Write-Step "Building web/$Renderer export template ($label, dlink=$Dlink, threads=no)..."
    $ltoArgs = if ($Target -eq "template_release") { $ReleaseLtoArgs } else { @() }
    Invoke-Native scons platform=web target=$Target dlink_enabled=$Dlink @rendererArgs @ltoArgs threads=no -j $Jobs

    $sconsZip = "godot.web.$Target.wasm32.nothreads"
    if ($Dlink -eq "yes") { $sconsZip += ".dlink" }
    if ($Renderer -eq "webgl") { $sconsZip += ".webgl" }
    $sconsZip += ".zip"
    $sconsZipPath = Join-Path (Join-Path $RepoRoot "bin") $sconsZip
    if (-not (Test-Path $sconsZipPath)) {
        throw "Web template build succeeded but bin\$sconsZip wasn't found."
    }
    $destName = if ($Renderer -eq "webgl") { "web_webgl" } else { "web" }
    if ($Dlink -eq "yes") { $destName += "_dlink" }
    $destName += "_nothreads_$label.zip"
    Copy-Item $sconsZipPath (Join-Path $webDest $destName) -Force
    Write-Ok "Web template -> $webDest\$destName"
}

$webDest = Join-Path $OutDir "templates"
# Where the editor looks for this version's export templates when exporting.
$editorTemplatesDir = Join-Path $env:APPDATA "Godot\export_templates\$Version"

# The native template builds run with the PATH this script had before
# emsdk_env.ps1 (dot-sourced below for the web builds) prepended Emscripten's own
# tools, Python among them, so they resolve the same Python, SCons and compilers
# as when they ran before any web build.
$nativePath = $env:Path
$webPath = $null

if (-not $SkipWeb) {
    Write-Step "Activating Emscripten environment..."
    . (Join-Path $EmsdkDir "emsdk_env.ps1")
    $webPath = $env:Path

    # Half the web templates below are dlink_enabled=yes. This applies whatever
    # Emscripten patch this version still needs (none on 6.0.12), and `emsdk install`
    # above overwrites the toolchain tree -- so run it here, after the environment is activated, on
    # every run. Idempotent; refuses rather than fuzzily applying if upstream has
    # moved any of the text it pins.
    #
    # Called as Python rather than through misc/emsdk_patches/apply.sh because that
    # is bash and this is the one build helper that cannot assume a shell. The
    # module locates the toolchain itself and is the same code apply.sh runs.
    #
    # Only a threads=yes dlink build actually breaks without the patches, and these
    # builds are threads=no, so warn and keep going rather than failing the run.
    Write-Step "Applying Emscripten toolchain patches..."
    python -I (Join-Path $RepoRoot "misc\emsdk_patches\emsdk_patch.py") apply
    if ($LASTEXITCODE -eq 0) {
        Write-Ok "Emscripten toolchain ready."
    } else {
        Write-Warn "Could not patch the Emscripten toolchain. These threads=no templates are fine"
        Write-Warn "without it, but a threads=yes dlink build would not boot. See"
        Write-Warn "misc/emsdk_patches/README.md."
    }

    # The no-threads, no-dlink pair first (webgpu_notes/TASKS.md 2.50): it is what
    # most exports use, so it is installed right after the editor and the user can
    # export while the Windows templates and the GDExtension (dlink) pair build.
    New-Item -ItemType Directory -Force -Path $webDest | Out-Null
    Build-WebTemplate -Dlink no -Target template_debug
    Build-WebTemplate -Dlink no -Target template_release
    if (-not $SkipWebGL) {
        Build-WebTemplate -Dlink no -Target template_debug -Renderer webgl
        Build-WebTemplate -Dlink no -Target template_release -Renderer webgl
    }
    Write-Host ""
    Write-Ok "==> Ready to export: web_nothreads_debug.zip + web_nothreads_release.zip installed in $webDest"
    $resolvedDest = (Get-Item $webDest).FullName
    $resolvedEditor = if (Test-Path $editorTemplatesDir) { (Get-Item $editorTemplatesDir).FullName } else { $editorTemplatesDir }
    $destTarget = (Get-Item $webDest).Target
    if ($destTarget) { $resolvedDest = [string]$destTarget }
    if ($resolvedDest.TrimEnd('\') -ne $resolvedEditor.TrimEnd('\')) {
        Write-Warn "    That is not the editor's export templates folder ($editorTemplatesDir):"
        Write-Warn "    copy the two there, or make that folder a junction to $webDest, to export with them now."
    }
    Write-Ok "    The rest of the templates build next; exporting with these two is safe meanwhile."
    $env:Path = $nativePath
} else {
    Write-Warn "Skipping web/WebGPU template build (-SkipWeb)."
}

Write-Step "Building export template (debug)..."
Invoke-Native scons platform=windows target=template_debug `
    d3d12=$d3d12Enabled accesskit=$accesskitEnabled angle=$angleEnabled -j $Jobs

Write-Step "Building export template (release)..."
Invoke-Native scons platform=windows target=template_release `
    d3d12=$d3d12Enabled accesskit=$accesskitEnabled angle=$angleEnabled @WindowsReleaseLtoArgs -j $Jobs

# Renamed to match the filenames Godot's export_templates directory expects
# (~\AppData\Roaming\Godot\export_templates\$Version\), same convention as
# build.sh's web/macOS/Windows template output.
Copy-BuiltExe -Pattern "godot.windows.template_debug.x86_64.exe" -Dest (Join-Path $OutDir "templates") `
    -Rename @{ "godot.windows.template_debug.x86_64.exe" = "windows_debug_x86_64.exe" }
Copy-BuiltExe -Pattern "godot.windows.template_debug.x86_64.console.exe" -Dest (Join-Path $OutDir "templates") `
    -Rename @{ "godot.windows.template_debug.x86_64.console.exe" = "windows_debug_x86_64_console.exe" }
Copy-BuiltExe -Pattern "godot.windows.template_release.x86_64.exe" -Dest (Join-Path $OutDir "templates") `
    -Rename @{ "godot.windows.template_release.x86_64.exe" = "windows_release_x86_64.exe" }
Copy-BuiltExe -Pattern "godot.windows.template_release.x86_64.console.exe" -Dest (Join-Path $OutDir "templates") `
    -Rename @{ "godot.windows.template_release.x86_64.console.exe" = "windows_release_x86_64_console.exe" }
Write-Ok "Templates -> $OutDir\templates"

$templatesDest = Join-Path $OutDir "templates"
if ($DlssTemplates) {
    # Built beside the ordinary ones under a suffix of their own, so neither build undoes the other and an ordinary
    # template never picks up a DLSS object.
    foreach ($target in @("template_debug", "template_release")) {
        $label = $target -replace "template_", ""
        Write-Step "Building DLSS export template ($label)..."
        $ltoArgs = if ($target -eq "template_release") { $WindowsReleaseLtoArgs } else { @() }
        Invoke-Native scons platform=windows target=$target dlss=yes extra_suffix=dlss `
            d3d12=$d3d12Enabled accesskit=$accesskitEnabled angle=$angleEnabled @ltoArgs -j $Jobs
        $exe = "godot.windows.$target.x86_64.dlss.exe"
        $console = "godot.windows.$target.x86_64.dlss.console.exe"
        Copy-BuiltExe -Pattern $exe -Dest $templatesDest -Rename @{ $exe = "windows_${label}_x86_64.dlss.exe" }
        Copy-BuiltExe -Pattern $console -Dest $templatesDest -Rename @{ $console = "windows_${label}_x86_64.dlss_console.exe" }
    }
    Write-Ok "DLSS templates -> $templatesDest (your own games only: never hand these on)"
} else {
    # An earlier run's DLSS templates no longer match this editor's shader bake.
    Get-ChildItem -Path $templatesDest -Filter "windows_*.dlss*.exe" -ErrorAction SilentlyContinue | Remove-Item -Force
}

if (-not $SkipWeb) {
    $env:Path = $webPath
    Build-WebTemplate -Dlink yes -Target template_debug
    Build-WebTemplate -Dlink yes -Target template_release
    if (-not $SkipWebGL) {
        Build-WebTemplate -Dlink yes -Target template_debug -Renderer webgl
        Build-WebTemplate -Dlink yes -Target template_release -Renderer webgl
    }
}

New-TpzPackage

Write-Host "`nDone. Output in builds\$Version\" -ForegroundColor Green
