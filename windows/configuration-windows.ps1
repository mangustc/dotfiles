[CmdletBinding()]
param(
    [ValidateSet("", "packages", "win-bin", "tray", "git", "neovim")]
    [string]$Module = "",
    [switch]$SkipPackages,
    [switch]$Upgrade
)

$ErrorActionPreference = "Stop"

$WindowsDir = $PSScriptRoot
$DotfilesDir = (Resolve-Path (Join-Path $WindowsDir "..")).Path

function Ensure-StandaloneDirectory {
    param(
        [Parameter(Mandatory = $true)]
        [string]$Path
    )

    if (Test-Path -LiteralPath $Path) {
        $item = Get-Item -LiteralPath $Path -Force
        if (($item.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -ne 0) {
            [System.IO.Directory]::Delete($Path, $false)
        }
    }

    if (-not (Test-Path -LiteralPath $Path)) {
        New-Item -Path $Path -ItemType Directory -Force | Out-Null
    }
}

function Remove-IfReparsePoint {
    param(
        [Parameter(Mandatory = $true)]
        [string]$Path
    )

    if (Test-Path -LiteralPath $Path) {
        $attrs = [System.IO.File]::GetAttributes($Path)
        if (($attrs -band [System.IO.FileAttributes]::ReparsePoint) -ne 0) {
            if (($attrs -band [System.IO.FileAttributes]::Directory) -ne 0) {
                [System.IO.Directory]::Delete($Path, $false)
            } else {
                [System.IO.File]::Delete($Path)
            }
        }
    }
}

function Copy-StandaloneFile {
    param(
        [Parameter(Mandatory = $true)]
        [string]$Source,
        [Parameter(Mandatory = $true)]
        [string]$Destination
    )

    if (-not (Test-Path -LiteralPath $Source)) {
        throw "Source file not found: $Source"
    }

    $parentDir = Split-Path -Path $Destination -Parent
    Ensure-StandaloneDirectory -Path $parentDir
    Remove-IfReparsePoint -Path $Destination
    Copy-Item -LiteralPath $Source -Destination $Destination -Force
}

function Write-StandaloneFile {
    param(
        [Parameter(Mandatory = $true)]
        [string]$Path,
        [Parameter(Mandatory = $true)]
        [string]$Content
    )

    $parentDir = Split-Path -Path $Path -Parent
    Ensure-StandaloneDirectory -Path $parentDir
    Remove-IfReparsePoint -Path $Path
    $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllText($Path, $Content, $utf8NoBom)
}

function Install-WingetPackages {
    param(
        [string[]]$PackageIds
    )

    if ($SkipPackages -or $null -eq $PackageIds -or $PackageIds.Count -eq 0) {
        return
    }

    if ($null -eq (Get-Command "winget" -ErrorAction SilentlyContinue)) {
        throw "winget was not found in PATH."
    }

    $installedIds = New-Object "System.Collections.Generic.HashSet[string]" ([System.StringComparer]::OrdinalIgnoreCase)
    $tmpJson = [System.IO.Path]::Combine([System.IO.Path]::GetTempPath(), "dotfiles-winget-" + [System.Guid]::NewGuid().ToString("N") + ".json")
    try {
        $null = & winget export -o $tmpJson --accept-source-agreements 2>$null
        if ($LASTEXITCODE -eq 0 -and (Test-Path -LiteralPath $tmpJson)) {
            $exportData = Get-Content -LiteralPath $tmpJson -Raw | ConvertFrom-Json
            if ($null -ne $exportData.Sources) {
                foreach ($source in $exportData.Sources) {
                    if ($null -ne $source.Packages) {
                        foreach ($pkg in $source.Packages) {
                            if (-not [string]::IsNullOrWhiteSpace($pkg.PackageIdentifier)) {
                                [void]$installedIds.Add($pkg.PackageIdentifier.Trim())
                            }
                        }
                    }
                }
            }
        }
    } catch {
        Write-Warning "Could not query installed winget packages via export; attempting requested installs directly."
    } finally {
        if (Test-Path -LiteralPath $tmpJson) {
            Remove-Item -LiteralPath $tmpJson -Force -ErrorAction SilentlyContinue
        }
    }

    $missingIds = @()
    foreach ($id in $PackageIds) {
        if (-not $installedIds.Contains($id)) {
            $missingIds += $id
        }
    }

    foreach ($id in $missingIds) {
        Write-Host "Installing $id..."
        & winget install --id $id -e --silent --accept-package-agreements --accept-source-agreements
        if ($LASTEXITCODE -notin @(0, -1978335189, -1978335135)) {
            throw "winget install failed for '$id' with exit code $LASTEXITCODE"
        }
    }
}

function Add-UserPathEntry {
    param(
        [Parameter(Mandatory = $true)]
        [string]$Entry
    )

    $normalizedTarget = $Entry.Trim().TrimEnd("\")
    $hkcuEnv = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey("Environment", $true)
    try {
        $rawUserPath = $null
        if ($null -ne $hkcuEnv) {
            $rawUserPath = $hkcuEnv.GetValue("Path", $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
        }
        $parts = @()
        if ($null -ne $rawUserPath) {
            $parts = @(
                ([string]$rawUserPath) -split ";" |
                    ForEach-Object { $_.Replace('"', '').Trim() } |
                    Where-Object { -not [string]::IsNullOrWhiteSpace($_) }
            )
        }

        $existsInUser = $false
        foreach ($part in $parts) {
            if ($part.TrimEnd("\").Equals($normalizedTarget, [System.StringComparison]::OrdinalIgnoreCase)) {
                $existsInUser = $true
                break
            }
        }

        $newParts = if ($existsInUser) { $parts } else { $parts + @($Entry) }
        $newUserPath = $newParts -join ";"
        if ($null -eq $rawUserPath -or $newUserPath -cne [string]$rawUserPath) {
            if ($null -eq $hkcuEnv) {
                $hkcuEnv = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey("Environment")
            }
            $hkcuEnv.SetValue("Path", $newUserPath, [Microsoft.Win32.RegistryValueKind]::ExpandString)
            if (-not $existsInUser) {
                Write-Host "Added to User PATH: $Entry"
            }
        }
    } finally {
        if ($null -ne $hkcuEnv) { $hkcuEnv.Dispose() }
    }

    $sessionParts = @(
        $env:Path -split ";" |
            ForEach-Object { $_.Replace('"', '').Trim() } |
            Where-Object { -not [string]::IsNullOrWhiteSpace($_) }
    )
    $existsInSession = $false
    foreach ($part in $sessionParts) {
        if ($part.TrimEnd("\").Equals($normalizedTarget, [System.StringComparison]::OrdinalIgnoreCase)) {
            $existsInSession = $true
            break
        }
    }
    $env:Path = $(if ($existsInSession) { $sessionParts } else { $sessionParts + @($Entry) }) -join ";"
}

if ($Module -in @("", "packages")) {
    Write-Host "[module: packages]" -ForegroundColor Cyan
    $packagesFile = Join-Path $WindowsDir "packages-windows"
    if (-not (Test-Path -LiteralPath $packagesFile)) {
        throw "Packages file not found: $packagesFile"
    }

    $pkgIds = @(
        Get-Content -LiteralPath $packagesFile | ForEach-Object {
            $line = $_.Trim()
            if ($line -and -not $line.StartsWith("#")) {
                $line
            }
        }
    )
    Install-WingetPackages -PackageIds $pkgIds

    if ($Upgrade -and -not $SkipPackages) {
        Write-Host "Upgrading installed winget packages..."
        & winget upgrade --all --silent --accept-package-agreements --accept-source-agreements
    }
}

if ($Module -in @("", "win-bin")) {
    Write-Host "[module: win-bin]" -ForegroundColor Cyan
    $winBinDir = Join-Path $env:USERPROFILE "win\bin"
    Ensure-StandaloneDirectory -Path $winBinDir
    Add-UserPathEntry -Entry $winBinDir

    $copiedTools = @(
        (Join-Path $WindowsDir "chres\chres.bat"),
        (Join-Path $WindowsDir "chres\Set-ScreenResolution.bat"),
        (Join-Path $WindowsDir "chres\Set-ScreenResolution.ps1"),
        (Join-Path $WindowsDir "pgen\pgen.bat")
    )
    foreach ($tool in $copiedTools) {
        $dest = Join-Path $winBinDir (Split-Path -Path $tool -Leaf)
        Copy-StandaloneFile -Source $tool -Destination $dest
    }

    $pgenSrcDir = Join-Path $DotfilesDir "secrets\pgen"
    if (Test-Path -LiteralPath (Join-Path $pgenSrcDir "pgen.go")) {
        function Resolve-GoExe {
            $cmd = Get-Command "go" -ErrorAction SilentlyContinue
            if ($null -ne $cmd) { return $cmd.Source }

            $machinePath = [Environment]::GetEnvironmentVariable("Path", "Machine")
            $userPath = [Environment]::GetEnvironmentVariable("Path", "User")
            $env:Path = @($machinePath, $userPath, $env:Path) -join ";"

            $cmd = Get-Command "go" -ErrorAction SilentlyContinue
            if ($null -ne $cmd) { return $cmd.Source }

            foreach ($candidate in @(
                "C:\Program Files\Go\bin\go.exe",
                (Join-Path $env:LOCALAPPDATA "Programs\Go\bin\go.exe")
            )) {
                if (Test-Path -LiteralPath $candidate) { return $candidate }
            }
            return $null
        }

        $goExe = Resolve-GoExe
        if ($null -eq $goExe -and -not $SkipPackages) {
            Install-WingetPackages -PackageIds @("GoLang.Go")
            $goExe = Resolve-GoExe
        }
        if ($null -eq $goExe) {
            throw "go.exe was not found. Install GoLang.Go (winget) or run without -SkipPackages to build secrets\pgen."
        }

        $pgenDest = Join-Path $winBinDir "pgen.exe"
        Push-Location -LiteralPath $pgenSrcDir
        try {
            & $goExe build -o $pgenDest .
            if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $pgenDest)) {
                throw "go build failed for pgen with exit code $LASTEXITCODE."
            }
        } finally {
            Pop-Location
        }
    }

    $configScriptPath = Join-Path $WindowsDir "configuration-windows.ps1"

    $winupdCmd = @"
@echo off
set "PATH=%PATH:"=%"
if not exist "$configScriptPath" (
    echo Error: dotfiles not found at "$DotfilesDir" >&2
    exit /b 1
)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$configScriptPath" %*
"@
    Write-StandaloneFile -Path (Join-Path $winBinDir "winupd.cmd") -Content $winupdCmd

    $wingitCmd = @"
@echo off
set "PATH=%PATH:"=%"
if exist "C:\Program Files\Git\mingw64\bin\git-askpass.exe" (
    set "SSH_ASKPASS=C:\Program Files\Git\mingw64\bin\git-askpass.exe"
    set "SSH_ASKPASS_REQUIRE=force"
)
if not exist "$DotfilesDir" (
    echo Error: dotfiles not found at "$DotfilesDir" >&2
    exit /b 1
)
lazygit -p "$DotfilesDir" %*
"@
    Write-StandaloneFile -Path (Join-Path $winBinDir "wingit.cmd") -Content $wingitCmd

    $winconfCmd = @"
@echo off
set "PATH=%PATH:"=%"
if not exist "$configScriptPath" (
    echo Error: dotfiles not found at "$DotfilesDir" >&2
    exit /b 1
)
set "DOTFILES_EDITOR=%EDITOR%"
if "%DOTFILES_EDITOR%"=="" set "DOTFILES_EDITOR=nvim"
"%DOTFILES_EDITOR%" "$configScriptPath"
"@
    Write-StandaloneFile -Path (Join-Path $winBinDir "winconf.cmd") -Content $winconfCmd

    $dotgitCmd = @"
@echo off
set "PATH=%PATH:"=%"
if exist "C:\Program Files\Git\mingw64\bin\git-askpass.exe" (
    set "SSH_ASKPASS=C:\Program Files\Git\mingw64\bin\git-askpass.exe"
    set "SSH_ASKPASS_REQUIRE=force"
)
if not exist "$DotfilesDir" (
    echo Error: dotfiles not found at "$DotfilesDir" >&2
    exit /b 1
)
lazygit -p "$DotfilesDir" %*
"@
    Write-StandaloneFile -Path (Join-Path $winBinDir "dotgit.cmd") -Content $dotgitCmd

    $clashConfigDir = Join-Path $DotfilesDir "secrets\clash-config"
    $clashgitCmd = @"
@echo off
set "PATH=%PATH:"=%"
if exist "C:\Program Files\Git\mingw64\bin\git-askpass.exe" (
    set "SSH_ASKPASS=C:\Program Files\Git\mingw64\bin\git-askpass.exe"
    set "SSH_ASKPASS_REQUIRE=force"
)
if not exist "$clashConfigDir\.git" (
    echo Error: clash-config repo not found at "$clashConfigDir" >&2
    exit /b 1
)
lazygit -p "$clashConfigDir" %*
"@
    Write-StandaloneFile -Path (Join-Path $winBinDir "clashgit.cmd") -Content $clashgitCmd

    $clashsyncPs1 = @'
param(
    [string]$Message = "sync"
)

$ErrorActionPreference = "Stop"
$clashDir = "__CLASH_CONFIG_DIR__"

if (-not (Test-Path -LiteralPath (Join-Path $clashDir ".git"))) {
    [Console]::Error.WriteLine("Error: clash-config repo not found at '$clashDir'")
    exit 1
}

Push-Location -LiteralPath $clashDir
try {
    $ErrorActionPreference = "Continue"
    $gitAskPass = "C:\Program Files\Git\mingw64\bin\git-askpass.exe"
    if (Test-Path -LiteralPath $gitAskPass) {
        $env:SSH_ASKPASS = $gitAskPass
        $env:SSH_ASKPASS_REQUIRE = "force"
    }

    $rebaseMerge = (& git rev-parse --git-path rebase-merge 2>$null)
    $rebaseApply = (& git rev-parse --git-path rebase-apply 2>$null)
    if (($rebaseMerge -and (Test-Path -LiteralPath $rebaseMerge)) -or ($rebaseApply -and (Test-Path -LiteralPath $rebaseApply))) {
        [Console]::Error.WriteLine("Error: rebase already in progress in '$clashDir' - resolve with 'clashgit'.")
        exit 1
    }

    $dirty = @(& git status --porcelain)
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    if ($dirty.Count -gt 0) {
        if ([string]::IsNullOrWhiteSpace($Message)) { $Message = "sync" }
        & git add -A
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        & git commit -m $Message
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    & git pull --rebase
    if ($LASTEXITCODE -ne 0) {
        [Console]::Error.WriteLine("Error: git pull --rebase failed - run 'clashgit' to inspect/resolve.")
        exit $LASTEXITCODE
    }

    $aheadRaw = (& git rev-list --count "@{u}..HEAD" 2>$null)
    if ($LASTEXITCODE -ne 0 -or ([int]$aheadRaw -gt 0)) {
        & git push
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    } else {
        Write-Host "clash-config is already in sync." -ForegroundColor Green
    }
} finally {
    Pop-Location
}
'@.Replace("__CLASH_CONFIG_DIR__", $clashConfigDir)
    Write-StandaloneFile -Path (Join-Path $winBinDir "clashsync.ps1") -Content $clashsyncPs1

    $clashsyncCmd = @'
@echo off
set "PATH=%PATH:"=%"
if exist "C:\Program Files\Git\mingw64\bin\git-askpass.exe" (
    set "SSH_ASKPASS=C:\Program Files\Git\mingw64\bin\git-askpass.exe"
    set "SSH_ASKPASS_REQUIRE=force"
)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0clashsync.ps1" %*
'@
    Write-StandaloneFile -Path (Join-Path $winBinDir "clashsync.cmd") -Content $clashsyncCmd

    $rebootLinuxPs1 = @'
$ErrorActionPreference = "Stop"

function Show-RebootError {
    param([string]$Message)
    [Console]::Error.WriteLine($Message)
    try {
        Add-Type -AssemblyName System.Windows.Forms
        [void][System.Windows.Forms.MessageBox]::Show(
            $Message,
            "Reboot to Linux",
            [System.Windows.Forms.MessageBoxButtons]::OK,
            [System.Windows.Forms.MessageBoxIcon]::Error
        )
    } catch {}
}

$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    $proc = Start-Process -FilePath "powershell.exe" -Verb RunAs -ArgumentList @(
        "-NoProfile",
        "-ExecutionPolicy", "Bypass",
        "-WindowStyle", "Hidden",
        "-File", "`"$PSCommandPath`""
    ) -Wait -PassThru
    exit $proc.ExitCode
}

try {
    $rawLines = & bcdedit.exe /enum firmware 2>&1
    if ($LASTEXITCODE -ne 0) {
        throw "bcdedit /enum firmware failed with exit code $LASTEXITCODE."
    }

    $blocks = ($rawLines -join "`n") -split "(`r?`n){2,}"
    $guidPattern = "\{[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\}"
    $priority1Guid = $null
    $priority2Guid = $null

    foreach ($block in $blocks) {
        if ([string]::IsNullOrWhiteSpace($block)) { continue }
        if ($block -match "\{fwbootmgr\}|\{bootmgr\}|Windows Boot Manager|bootmgfw\.efi") { continue }

        $m = [regex]::Match($block, $guidPattern)
        if (-not $m.Success) { continue }
        $guid = $m.Value

        if ($null -eq $priority1Guid -and $block -match "(?i)Linux Boot Manager|systemd-boot|\bArch\b") {
            $priority1Guid = $guid
            break
        }
        if ($null -eq $priority2Guid -and $block -match "(?i)\\EFI\\(systemd|arch|linux|grub)|\b(Linux|GRUB|rEFInd)\b") {
            $priority2Guid = $guid
        }
    }

    $targetGuid = if ($null -ne $priority1Guid) { $priority1Guid } else { $priority2Guid }
    if ([string]::IsNullOrWhiteSpace($targetGuid)) {
        throw "No Linux UEFI boot entry found in bcdedit /enum firmware."
    }

    $setOut = & bcdedit.exe /set "{fwbootmgr}" bootsequence $targetGuid 2>&1
    if ($LASTEXITCODE -ne 0) {
        throw "bcdedit /set bootsequence failed for ${targetGuid}: $($setOut -join ' ')"
    }

    & shutdown.exe /r /t 0
    if ($LASTEXITCODE -ne 0) {
        throw "shutdown.exe /r /t 0 failed with exit code $LASTEXITCODE."
    }
} catch {
    Show-RebootError -Message $_.Exception.Message
    exit 1
}
'@
    Write-StandaloneFile -Path (Join-Path $winBinDir "reboot-linux.ps1") -Content $rebootLinuxPs1

    $rebootLinuxCmd = @'
@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0reboot-linux.ps1" %*
'@
    Write-StandaloneFile -Path (Join-Path $winBinDir "reboot-linux.cmd") -Content $rebootLinuxCmd
}

if ($Module -in @("", "tray")) {
    Write-Host "[module: tray]" -ForegroundColor Cyan
    $winBinDir = Join-Path $env:USERPROFILE "win\bin"
    Ensure-StandaloneDirectory -Path $winBinDir

    $traySource = Join-Path $WindowsDir "tray\script-tray.c"
    if (-not (Test-Path -LiteralPath $traySource)) {
        throw "Tray source not found: $traySource"
    }

    $zigCmd = Get-Command "zig" -ErrorAction SilentlyContinue
    if ($null -eq $zigCmd) {
        $machinePath = [Environment]::GetEnvironmentVariable("Path", "Machine")
        $userPath = [Environment]::GetEnvironmentVariable("Path", "User")
        $env:Path = @($machinePath, $userPath, $env:Path) -join ";"
        $zigCmd = Get-Command "zig" -ErrorAction SilentlyContinue
    }
    if ($null -eq $zigCmd) {
        throw "zig was not found in PATH. Run packages module (zig.zig) first."
    }

    $tmpExe = Join-Path $winBinDir "script-tray.new.exe"
    $destExe = Join-Path $winBinDir "script-tray.exe"
    if (Test-Path -LiteralPath $tmpExe) {
        Remove-Item -LiteralPath $tmpExe -Force
    }

    & $zigCmd.Source cc -Os -s -municode "-Wl,--subsystem,windows" $traySource -o $tmpExe -luser32 -lgdi32 -lshell32 -ldwmapi
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $tmpExe)) {
        throw "Failed to compile script-tray.c with zig cc (exit code $LASTEXITCODE)."
    }

    $running = @(Get-Process -Name "script-tray" -ErrorAction SilentlyContinue)
    if ($running.Count -gt 0) {
        $running | Stop-Process -Force -ErrorAction SilentlyContinue
        for ($i = 0; $i -lt 20; $i++) {
            if (@(Get-Process -Name "script-tray" -ErrorAction SilentlyContinue).Count -eq 0) {
                break
            }
            Start-Sleep -Milliseconds 100
        }
    }

    Move-Item -LiteralPath $tmpExe -Destination $destExe -Force

    $runRegPath = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run"
    if (-not (Test-Path -LiteralPath $runRegPath)) {
        New-Item -Path $runRegPath -Force | Out-Null
    }
    New-ItemProperty -Path $runRegPath -Name "ScriptTray" -Value "`"$destExe`"" -PropertyType String -Force | Out-Null

    Start-Process -FilePath $destExe -WorkingDirectory $winBinDir
}

if ($Module -in @("", "git")) {
    Write-Host "[module: git]" -ForegroundColor Cyan
    if ($Module -eq "git") {
        Install-WingetPackages -PackageIds @("Git.Git", "GitHub.cli")
    }

    Copy-StandaloneFile -Source (Join-Path $WindowsDir "configs\git\.gitconfig") -Destination (Join-Path $env:USERPROFILE ".gitconfig")
    Copy-StandaloneFile -Source (Join-Path $DotfilesDir "modules\git\config.yml") -Destination (Join-Path $env:APPDATA "GitHub CLI\config.yml")

    $gitAskPass = "C:\Program Files\Git\mingw64\bin\git-askpass.exe"
    if (Test-Path -LiteralPath $gitAskPass) {
        [Environment]::SetEnvironmentVariable("SSH_ASKPASS", $gitAskPass, "User")
        [Environment]::SetEnvironmentVariable("SSH_ASKPASS_REQUIRE", "force", "User")
        $env:SSH_ASKPASS = $gitAskPass
        $env:SSH_ASKPASS_REQUIRE = "force"
    }
}

if ($Module -in @("", "neovim")) {
    Write-Host "[module: neovim]" -ForegroundColor Cyan
    if ($Module -eq "neovim") {
        Install-WingetPackages -PackageIds @(
            "Neovim.Neovim",
            "tree-sitter.tree-sitter-cli",
            "junegunn.fzf",
            "BurntSushi.ripgrep.MSVC",
            "sharkdp.fd",
            "zig.zig",
            "GoLang.Go"
        )
    }

    Copy-StandaloneFile -Source (Join-Path $DotfilesDir "modules\neovim\init.lua") -Destination (Join-Path $env:LOCALAPPDATA "nvim\init.lua")
    [Environment]::SetEnvironmentVariable("EDITOR", "nvim", "User")
    $env:EDITOR = "nvim"
}

Write-Host "Windows configuration applied successfully." -ForegroundColor Green
