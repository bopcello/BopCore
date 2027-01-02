# Script to fetch and stage portable MCU compilers for BopCore into build\toolchains
$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $repoRoot

$cacheDir = "build\toolchain_downloads"
$stageDir = "build\toolchains"
New-Item -ItemType Directory -Force -Path $cacheDir | Out-Null
New-Item -ItemType Directory -Force -Path $stageDir | Out-Null

# 1. TinyCC (tcc) 0.9.27 win64 portable zip (~489 KB)
$tccDir = "$stageDir\tcc"
if (-not (Test-Path "$tccDir\tcc.exe")) {
    Write-Host "[1/3] Fetching TinyCC (tcc) win64..."
    $tccZip = "$cacheDir\tcc-0.9.27-win64-bin.zip"
    if (-not (Test-Path $tccZip)) {
        & curl.exe -fsSL "https://download.savannah.gnu.org/releases/tinycc/tcc-0.9.27-win64-bin.zip" -o $tccZip
        if ($LASTEXITCODE -ne 0) { throw "Failed to download TinyCC." }
    }
    $tmpTcc = "$cacheDir\tmp_tcc"
    Remove-Item $tmpTcc -Recurse -Force -ErrorAction SilentlyContinue
    Expand-Archive -Path $tccZip -DestinationPath $tmpTcc -Force
    New-Item -ItemType Directory -Force -Path $tccDir | Out-Null
    $inner = Get-ChildItem $tmpTcc -Directory | Select-Object -First 1
    $srcTcc = if ($inner -and (Test-Path "$($inner.FullName)\tcc.exe")) { $inner.FullName } else { $tmpTcc }
    Copy-Item "$srcTcc\*" -Destination $tccDir -Recurse -Force
}

# 2. Arduino CLI (arduino-cli) Windows x64 (~20 MB)
$acliDir = "$stageDir\arduino-cli"
if (-not (Test-Path "$acliDir\arduino-cli.exe")) {
    Write-Host "[2/3] Fetching Arduino CLI (Windows x64)..."
    $acliRel = Invoke-RestMethod -Uri "https://api.github.com/repos/arduino/arduino-cli/releases/latest"
    $asset = $acliRel.assets | Where-Object { $_.name -like "*Windows_64bit.zip" } | Select-Object -First 1
    if (-not $asset) { throw "Could not find arduino-cli Windows_64bit.zip release asset." }
    $acliZip = "$cacheDir\$($asset.name)"
    if (-not (Test-Path $acliZip)) {
        & curl.exe -fsSL $asset.browser_download_url -o $acliZip
        if ($LASTEXITCODE -ne 0) { throw "Failed to download arduino-cli." }
    }
    New-Item -ItemType Directory -Force -Path $acliDir | Out-Null
    Expand-Archive -Path $acliZip -DestinationPath $acliDir -Force
}

# 3. SDCC (Small Device C Compiler: 8051, STM8, Z80, PIC14/16, Padauk)
$sdccDir = "$stageDir\sdcc"
if (-not (Test-Path "$sdccDir\bin\sdcc.exe")) {
    Write-Host "[3/3] Fetching SDCC (8051/STM8/Z80/PIC/Padauk C Compiler)..."
    $sdccUrl = "https://downloads.sourceforge.net/project/sdcc/sdcc-win64/4.4.0/sdcc-4.4.0-x64-setup.exe"
    try {
        $sf = Invoke-RestMethod -Uri "https://sourceforge.net/projects/sdcc/best_release.json"
        if ($sf.platform_releases.windows.url) { $sdccUrl = $sf.platform_releases.windows.url }
    } catch {}
    $sdccExe = "$cacheDir\sdcc-setup.exe"
    if (-not (Test-Path $sdccExe)) {
        & curl.exe -fsSL -A "Mozilla/5.0" $sdccUrl -o $sdccExe
        if ($LASTEXITCODE -ne 0) { throw "Failed to download SDCC." }
    }
    # Silent install into isolated staging directory (relocatable portable layout)
    $absSdcc = (New-Item -ItemType Directory -Force -Path $sdccDir).FullName
    $proc = Start-Process -FilePath $sdccExe -ArgumentList "/S", "/D=$absSdcc" -Wait -PassThru
    if ($proc.ExitCode -ne 0 -or -not (Test-Path "$absSdcc\bin\sdcc.exe")) {
        throw "Failed to stage SDCC into $absSdcc"
    }
    # Trim docs/examples if needed to keep MSI sleek while preserving all compilers, headers & libs
    Remove-Item "$absSdcc\doc" -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item "$absSdcc\uninstall.exe" -Force -ErrorAction SilentlyContinue
}

# 4. ngspice Windows x64 Shared Library + XSPICE mixed-signal code models (Modified BSD)
$ngDir = "$stageDir\ngspice"
if (-not (Test-Path "$ngDir\Spice64_dll\dll-vs\ngspice.dll")) {
    Write-Host "[4/4] Fetching ngspice x64 DLL + XSPICE mixed-signal models..."
    $sevenZr = "$cacheDir\7zr.exe"
    if (-not (Test-Path $sevenZr)) {
        & curl.exe -fsSL "https://www.7-zip.org/a/7zr.exe" -o $sevenZr
    }
    $ng7z = "$cacheDir\ngspice-47_dll_64.7z"
    if (-not (Test-Path $ng7z)) {
        Invoke-WebRequest -Uri "https://sourceforge.net/projects/ngspice/files/ng-spice-rework/47/ngspice-47_dll_64.7z/download" -UserAgent "Wget/1.21.4" -OutFile $ng7z
    }
    New-Item -ItemType Directory -Force -Path $ngDir | Out-Null
    & $sevenZr x $ng7z "-o$ngDir" -y | Out-Null
    $sh = Get-ChildItem -Recurse $ngDir -Filter "sharedspice.h" | Select-Object -First 1
    if ($sh) { Copy-Item $sh.FullName "$repoRoot\third_party\include\sharedspice.h" -Force }
}
# Ensure runtime audio DLLs imported by ngspice.dll (sndfile.dll, samplerate.dll) are present
$ngDllDir = "$ngDir\Spice64_dll\dll-vs"
if (-not (Test-Path "$ngDllDir\sndfile.dll") -or -not (Test-Path "$ngDllDir\samplerate.dll")) {
    Write-Host "[4b/4] Fetching sndfile.dll & samplerate.dll required by ngspice.dll..."
    $sevenZr = "$cacheDir\7zr.exe"
    if (-not (Test-Path $sevenZr)) {
        & curl.exe -fsSL "https://www.7-zip.org/a/7zr.exe" -o $sevenZr
    }
    $ngFull7z = "$cacheDir\ngspice-47_64.7z"
    if (-not (Test-Path $ngFull7z)) {
        Invoke-WebRequest -Uri "https://sourceforge.net/projects/ngspice/files/ng-spice-rework/47/ngspice-47_64.7z/download" -UserAgent "Wget/1.21.4" -OutFile $ngFull7z
    }
    $tmpNgFull = "$cacheDir\tmp_ngfull"
    Remove-Item $tmpNgFull -Recurse -Force -ErrorAction SilentlyContinue
    & $sevenZr e $ngFull7z "-o$tmpNgFull" "Spice64\bin\sndfile.dll" "Spice64\bin\samplerate.dll" -y | Out-Null
    foreach ($d in @("sndfile.dll", "samplerate.dll")) {
        $found = Get-ChildItem -Recurse $tmpNgFull -Filter $d -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($found) { Copy-Item $found.FullName "$ngDllDir\$d" -Force }
    }
    Remove-Item $tmpNgFull -Recurse -Force -ErrorAction SilentlyContinue
}

Write-Host "=== Bundled Toolchains Ready ==="
& "$tccDir\tcc.exe" -v
& "$acliDir\arduino-cli.exe" version
& "$sdccDir\bin\sdcc.exe" --version
Get-ChildItem -Recurse $ngDir -Filter "ngspice.dll" | Select-Object FullName


