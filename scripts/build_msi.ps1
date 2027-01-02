# Script to package BopCore into a professional MSI installer.
$ErrorActionPreference = "Stop"

# Run from repository root
$repoRoot = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $repoRoot

$releaseDir = "build\release"
$wixToolsDir = "build\wix_tools"

# Extract version dynamically from VERSION file
$versionPath = "VERSION"
if (-not (Test-Path $versionPath)) {
    Write-Error "VERSION file not found at $versionPath"
}
$appVersion = (Get-Content $versionPath -Raw).Trim()

# Format version for WiX Product element (requires 4-part numeric version e.g., "1.0.0.0")
$wixVersion = $appVersion
$versionParts = $wixVersion.Split('.')
if ($versionParts.Count -eq 2) {
    $wixVersion = "$wixVersion.0.0"
} elseif ($versionParts.Count -eq 3) {
    $wixVersion = "$wixVersion.0"
}

Write-Host "Detected app version from VERSION: $appVersion (WiX Version: $wixVersion)"

# Stage release payload cleanly
New-Item -ItemType Directory -Force -Path $releaseDir | Out-Null
New-Item -ItemType Directory -Force -Path "build\dist" | Out-Null

if (-not (Test-Path "BopCore.exe")) {
    Write-Error "BopCore.exe not found. Please run build.bat first."
}
if (-not (Test-Path "Scintilla.dll") -or -not (Test-Path "Lexilla.dll")) {
    Write-Error "Scintilla.dll and/or Lexilla.dll not found in repository root."
}

Remove-Item "$releaseDir\*" -Recurse -Force -ErrorAction SilentlyContinue
Copy-Item "BopCore.exe" -Destination "$releaseDir\BopCore.exe" -Force
Copy-Item "Scintilla.dll" -Destination "$releaseDir\Scintilla.dll" -Force
Copy-Item "Lexilla.dll" -Destination "$releaseDir\Lexilla.dll" -Force
if (Test-Path "windows\drivers") {
    New-Item -ItemType Directory -Force -Path "$releaseDir\Drivers" | Out-Null
    Copy-Item "windows\drivers\*" -Destination "$releaseDir\Drivers" -Recurse -Force
}
if (Test-Path "build\toolchains") {
    $sevenZr = "build\toolchain_downloads\7zr.exe"
    if (-not (Test-Path $sevenZr)) {
        New-Item -ItemType Directory -Force -Path "build\toolchain_downloads" | Out-Null
        & curl.exe -fsSL "https://www.7-zip.org/a/7zr.exe" -o $sevenZr
        if ($LASTEXITCODE -ne 0) { throw "Failed to download 7zr.exe" }
    }

    Write-Host "Staging trimmed toolchains (keeping only compilers/models BopCore uses)..."
    $payloadStage = "build\payload_stage"
    if (Test-Path $payloadStage) { Remove-Item $payloadStage -Recurse -Force }
    $tcStage = "$payloadStage\Toolchains"
    New-Item -ItemType Directory -Force -Path $tcStage | Out-Null

    # 1. TinyCC (skip docs/examples/32-bit binary)
    $tccDst = "$tcStage\tcc"
    New-Item -ItemType Directory -Force -Path $tccDst | Out-Null
    Copy-Item "build\toolchains\tcc\*" -Destination $tccDst -Recurse -Force
    Remove-Item "$tccDst\doc", "$tccDst\examples", "$tccDst\i386-win32-tcc.exe" -Recurse -Force -ErrorAction SilentlyContinue

    # 2. Arduino CLI (keep untouched - MinGW strip corrupts Go PE binaries!)
    New-Item -ItemType Directory -Force -Path "$tcStage\arduino-cli" | Out-Null
    Copy-Item "build\toolchains\arduino-cli\arduino-cli.exe" -Destination "$tcStage\arduino-cli\arduino-cli.exe" -Force

    # 3. ngspice (required DLLs + spinit + the 5 XSPICE codemodels BopCore loads)
    $ngSrc = "build\toolchains\ngspice\Spice64_dll"
    $ngDst = "$tcStage\ngspice\Spice64_dll"
    New-Item -ItemType Directory -Force -Path "$ngDst\dll-vs", "$ngDst\lib\ngspice", "$ngDst\share\ngspice\scripts" | Out-Null
    foreach ($fn in @("ngspice.dll", "libomp140.x86_64.dll", "sndfile.dll", "samplerate.dll")) {
        Copy-Item "$ngSrc\dll-vs\$fn" -Destination "$ngDst\dll-vs\$fn" -Force
    }
    foreach ($cm in @("analog.cm", "digital.cm", "xtradev.cm", "xtraevt.cm", "table.cm")) {
        if (Test-Path "$ngSrc\lib\ngspice\$cm") {
            Copy-Item "$ngSrc\lib\ngspice\$cm" -Destination "$ngDst\lib\ngspice\$cm" -Force
        }
    }
    if (Test-Path "$ngSrc\share\ngspice\scripts\spinit") {
        Copy-Item "$ngSrc\share\ngspice\scripts\spinit" -Destination "$ngDst\share\ngspice\scripts\spinit" -Force
    }

    # 4. SDCC (keep only mcs51, stm8, z80, pdk13, pic14 + required libexec\cc1 + runtime DLLs)
    $sdccSrc = "build\toolchains\sdcc"
    $sdccDst = "$tcStage\sdcc"
    New-Item -ItemType Directory -Force -Path "$sdccDst\bin", "$sdccDst\share\sdcc\include", "$sdccDst\share\sdcc\lib" | Out-Null
    $keepBin = @(
        "sdcc.exe", "sdcpp.exe",
        "sdas8051.exe", "sdasstm8.exe", "sdasz80.exe", "sdaspdk13.exe",
        "sdld.exe", "sdldstm8.exe", "sdldz80.exe", "sdldpdk.exe",
        "makebin.exe", "packihx.exe",
        "libgcc_s_seh-1.dll", "libstdc++-6.dll", "libwinpthread-1.dll", "libintl-8.dll", "zlib1.dll"
    )
    foreach ($f in $keepBin) {
        if (Test-Path "$sdccSrc\bin\$f") {
            Copy-Item "$sdccSrc\bin\$f" -Destination "$sdccDst\bin\$f" -Force
            if ($f -like "*.dll" -and (Get-Command strip -ErrorAction SilentlyContinue)) {
                & strip --strip-debug "$sdccDst\bin\$f" 2>$null
            }
        }
    }
    if (Test-Path "$sdccSrc\libexec") {
        Copy-Item "$sdccSrc\libexec" -Destination "$sdccDst\libexec" -Recurse -Force
    }
    Get-ChildItem "$sdccSrc\share\sdcc\include" -File | Copy-Item -Destination "$sdccDst\share\sdcc\include" -Force
    foreach ($d in @("mcs51", "stm8", "z80", "pdk13", "pic14", "asm")) {
        if (Test-Path "$sdccSrc\share\sdcc\include\$d") {
            Copy-Item "$sdccSrc\share\sdcc\include\$d" -Destination "$sdccDst\share\sdcc\include\$d" -Recurse -Force
        }
    }
    foreach ($d in @("small", "medium", "large", "huge", "stm8", "z80", "pdk13", "pic14")) {
        if (Test-Path "$sdccSrc\share\sdcc\lib\$d") {
            Copy-Item "$sdccSrc\share\sdcc\lib\$d" -Destination "$sdccDst\share\sdcc\lib\$d" -Recurse -Force
        }
    }

    # Include components.sqlite inside the solid LZMA2 archive (77.37 MB -> ~5.8 MB!)
    if (Test-Path "component_database\components.sqlite") {
        New-Item -ItemType Directory -Force -Path "$payloadStage\component_database" | Out-Null
        Copy-Item "component_database\components.sqlite" -Destination "$payloadStage\component_database\components.sqlite" -Force
    }

    Write-Host "Compressing Toolchains + components.sqlite into payload.7z (LZMA2 mx=9 solid)..."
    $payload7z = (Resolve-Path $releaseDir).Path + "\payload.7z"
    if (Test-Path $payload7z) { Remove-Item $payload7z -Force }
    $absSevenZr = (Resolve-Path $sevenZr).Path
    Push-Location $payloadStage
    try {
        $itemsToPack = @("Toolchains")
        if (Test-Path "component_database") { $itemsToPack += "component_database" }
        & $absSevenZr a -t7z -m0=lzma2 -mx=9 -ms=on $payload7z @itemsToPack | Out-Null
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path $payload7z)) {
            throw "7zr.exe failed to create payload.7z"
        }
    } finally {
        Pop-Location
    }
    Copy-Item $absSevenZr -Destination "$releaseDir\7zr.exe" -Force
    Write-Host ("payload.7z created: {0:N2} MB" -f ((Get-Item $payload7z).Length / 1MB))
} elseif (Test-Path "component_database\components.sqlite") {
    New-Item -ItemType Directory -Force -Path "$releaseDir\component_database" | Out-Null
    Copy-Item "component_database\components.sqlite" -Destination "$releaseDir\component_database\components.sqlite" -Force
}
if (Test-Path "samples") {
    New-Item -ItemType Directory -Force -Path "$releaseDir\samples" | Out-Null
    Copy-Item "samples\*" -Destination "$releaseDir\samples" -Recurse -Force
}

$outputMsiName = "BopCore_v${appVersion}_Setup.msi"
$outputMsi = "build\dist\$outputMsiName"
if (Test-Path $outputMsi) {
    try {
        Remove-Item $outputMsi -Force -ErrorAction Stop
    } catch {
        $outputMsiName = "BopCore_v${appVersion}_Installer.msi"
        $outputMsi = "build\dist\$outputMsiName"
        if (Test-Path $outputMsi) {
            Remove-Item $outputMsi -Force -ErrorAction SilentlyContinue
        }
    }
}

# Locate or download WiX 3.11.2 standalone binaries
if (-not (Test-Path "$wixToolsDir\candle.exe")) {
    $localWixCache = "D:\Experiments\City of Wealth\city_of_wealth\build\wix_tools"
    if (Test-Path "$localWixCache\candle.exe") {
        Write-Host "Copying WiX tools from local cache..."
        New-Item -ItemType Directory -Force -Path $wixToolsDir | Out-Null
        Copy-Item "$localWixCache\*" -Destination $wixToolsDir -Recurse -Force
    } else {
        Write-Host "WiX Tools not found. Downloading WiX standalone binaries..."
        New-Item -ItemType Directory -Force -Path $wixToolsDir | Out-Null
        $zipPath = "$wixToolsDir\wix311-binaries.zip"
        Invoke-WebRequest -Uri "https://github.com/wixtoolset/wix3/releases/download/wix3112rtm/wix311-binaries.zip" -OutFile $zipPath
        Expand-Archive -Path $zipPath -DestinationPath $wixToolsDir -Force
    }
}

Write-Host "Generating custom installer graphics with app logo..."
& "$PSScriptRoot\generate_installer_graphics.ps1"

Write-Host "Harvesting release files with heat.exe..."
& "$wixToolsDir\heat.exe" dir "$releaseDir" -cg ReleaseFiles -dr INSTALLFOLDER -scom -sreg -srd -gg -out "build\ReleaseFiles.wxs"

# Filter out static build artifacts (.exp), installers, and stray zips from harvested XML
# (preserve toolchain .lib files and our bundled toolchains.zip archive!)
[xml]$wixXml = Get-Content "build\ReleaseFiles.wxs"
$ns = New-Object System.Xml.XmlNamespaceManager($wixXml.NameTable)
$ns.AddNamespace("wix", "http://schemas.microsoft.com/wix/2006/wi")
$components = $wixXml.SelectNodes("//wix:Component", $ns)
foreach ($comp in @($components)) {
    $src = $comp.File.Source
    if ($src -like "*.exp" -or $src -like "*.msi" -or ($src -like "*.zip" -and $src -notlike "*\toolchains.zip")) {
        $null = $comp.ParentNode.RemoveChild($comp)
    }
}
$wixXml.Save("$PWD\build\ReleaseFiles.wxs")

# Sanity check: make sure payload.7z and 7zr.exe are actually included when build\toolchains exists
if (Test-Path "build\toolchains") {
    $hasPayload = $wixXml.SelectNodes("//wix:File", $ns) | Where-Object { $_.Source -like "*\payload.7z" }
    $has7zr = $wixXml.SelectNodes("//wix:File", $ns) | Where-Object { $_.Source -like "*\7zr.exe" }
    if (-not $hasPayload -or -not $has7zr) {
        throw "ERROR: payload.7z and/or 7zr.exe was expected in ReleaseFiles.wxs but is missing!"
    }
}

Write-Host "Compiling BrowseFolderCA Managed Custom Action..."
$cscPath = "C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if (-not (Test-Path $cscPath)) {
    Write-Error "C# compiler (csc.exe) not found at $cscPath"
}
& $cscPath /target:library /out:"build\BrowseFolderCA.dll" /r:"$wixToolsDir\sdk\Microsoft.Deployment.WindowsInstaller.dll" /r:System.Windows.Forms.dll /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll "windows\installer\BrowseFolderCA.cs"
if ($LASTEXITCODE -ne 0) {
    throw "csc.exe failed to compile BrowseFolderCA.cs."
}

Write-Host "Packaging Custom Action into native DLL with MakeSfxCA.exe..."
$outCAPath = (Get-Item "build").FullName + "\BrowseFolderCA.CA.dll"
$sfxCAPath = (Get-Item "$wixToolsDir\sdk\x64\sfxca.dll").FullName
$inputCAPath = (Get-Item "build\BrowseFolderCA.dll").FullName
$dtfDllPath = (Get-Item "$wixToolsDir\sdk\Microsoft.Deployment.WindowsInstaller.dll").FullName
$caConfigPath = (Get-Item "windows\installer\CustomAction.config").FullName

& "$wixToolsDir\sdk\MakeSfxCA.exe" "$outCAPath" "$sfxCAPath" "$inputCAPath" "$dtfDllPath" "$caConfigPath"
if ($LASTEXITCODE -ne 0) {
    throw "MakeSfxCA.exe failed to package custom action."
}

Write-Host "Compiling WiX XML with candle.exe..."
& "$wixToolsDir\candle.exe" -arch x64 -dVersion="$wixVersion" -ext "$wixToolsDir\WixUIExtension.dll" -ext "$wixToolsDir\WixUtilExtension.dll" -out "build\Product.wixobj" "windows\installer\Product.wxs"
if ($LASTEXITCODE -ne 0) {
    throw "WiX failed to compile Product.wxs."
}
& "$wixToolsDir\candle.exe" -arch x64 -ext "$wixToolsDir\WixUIExtension.dll" -ext "$wixToolsDir\WixUtilExtension.dll" -out "build\ReleaseFiles.wixobj" "build\ReleaseFiles.wxs"
if ($LASTEXITCODE -ne 0) {
    throw "WiX failed to compile ReleaseFiles.wxs."
}

Write-Host "Linking MSI installer with light.exe..."
& "$wixToolsDir\light.exe" -ext "$wixToolsDir\WixUIExtension.dll" -ext "$wixToolsDir\WixUtilExtension.dll" -loc "windows\installer\WixUI_en-us.wxl" -b "$releaseDir" -out "$outputMsi" "build\Product.wixobj" "build\ReleaseFiles.wixobj"
if ($LASTEXITCODE -ne 0 -or -not (Test-Path $outputMsi)) {
    throw "WiX failed to link the MSI; the installer was not produced."
}

Write-Host "Post-processing MSI UI navigation..."
$absMsiPath = (Get-Item "$outputMsi").FullName
$comInstaller = New-Object -ComObject WindowsInstaller.Installer
$msiDb = $comInstaller.GetType().InvokeMember("OpenDatabase", "InvokeMethod", $null, $comInstaller, @($absMsiPath, 1))
$uiEventDeletes = @(
    # The custom action supplies the modern folder picker, so the stock dialog
    # must not be opened as well.
    "DELETE FROM ``ControlEvent`` WHERE ``Dialog_``='InstallDirDlg' AND ``Control_``='ChangeFolder' AND ``Event``='SpawnDialog' AND ``Argument``='BrowseDlg'",
    # WixUI_InstallDir normally routes this button to VerifyReadyDlg. Route
    # fresh installs to CustomVerifyReadyDlg, which contains the shortcut
    # choices, while leaving maintenance and uninstall on the stock dialog.
    "DELETE FROM ``ControlEvent`` WHERE ``Dialog_``='InstallDirDlg' AND ``Control_``='Next' AND ``Event``='NewDialog' AND ``Argument``='VerifyReadyDlg'",
    # Skip WelcomeDlg when an existing installation is detected (CustomUpdateDlg is shown instead).
    "UPDATE ``InstallUISequence`` SET ``Condition``='NOT Installed AND NOT WIX_UPGRADE_DETECTED' WHERE ``Action``='WelcomeDlg'"
)

foreach ($sql in $uiEventDeletes) {
    $msiView = $msiDb.GetType().InvokeMember("OpenView", "InvokeMethod", $null, $msiDb, @($sql))
    $msiView.GetType().InvokeMember("Execute", "InvokeMethod", $null, $msiView, $null)
    $msiView.GetType().InvokeMember("Close", "InvokeMethod", $null, $msiView, $null)
}
$msiDb.GetType().InvokeMember("Commit", "InvokeMethod", $null, $msiDb, $null)

if (Test-Path "$outputMsi") {
    $msiFile = Get-Item "$outputMsi"
    Write-Host "=========================================="
    Write-Host "SUCCESS: Installer created successfully!"
    Write-Host "MSI Installer: $($msiFile.FullName) ($([math]::Round($msiFile.Length / 1MB, 2)) MB)"
    Write-Host "=========================================="
} else {
    Write-Error "Failed to build MSI Installer."
}

