# Start a private Python using only inbox Windows tools. Leave the caller's PATH alone.
$ErrorActionPreference = 'Stop'
$timer = [Diagnostics.Stopwatch]::StartNew()
$repo = (Get-Item -LiteralPath "$PSScriptRoot\..\..\..").FullName
$cache = Join-Path $repo 'build\ki-build-cache'
$run = $null
try {
    if ($args -contains '--help' -or $args -contains '-h') {
        @'
Usage: ki-build.cmd (--check | --setup | --assets DIR) [--cache DIR] [--offline]
                    [--output DIR] [--target summercart|everdrive] [--year original|2025]
                    [--voices auto|none|both|ultra-combo|combo-breaker] [--ares FILE]

Windows x64. Check the host, prepare the private tools or build a ROM.
First use downloads verified tools. Default output is build\native\.
'@
        exit 0
    }
    if ($env:PROCESSOR_ARCHITECTURE -ne 'AMD64') { throw 'Use 64-bit Windows on x86-64.' }
    foreach ($tool in 'curl.exe', 'tar.exe') {
        if (!(Test-Path "$env:SystemRoot\System32\$tool")) { throw "Windows needs $tool." }
    }
    if (!(Test-Path -LiteralPath "$repo\.git")) { throw 'Run from a Git checkout.' }
    $actions = 0
    for ($i = 0; $i -lt $args.Count; $i++) {
        $option, $value = $args[$i] -split '=', 2
        if ($option -in '--check','--setup','--assets') { $actions++ }
        if ($option -in '--check','--setup','--offline') { continue }
        if ($option -notin '--assets','--output','--cache','--year','--target','--voices','--ares') {
            throw "Unsupported option $option. See ki-build.cmd --help."
        }
        if ($null -eq $value) { $value = $args[++$i] }
        if (!$value -or $value.StartsWith('--')) { throw "$option requires a value." }
        if ($option -eq '--cache') { $cache = $value }
        if ($option -eq '--assets' -and !(Test-Path -LiteralPath $value -PathType Container)) {
            throw '--assets must be a directory.'
        }
    }
    if ($actions -ne 1) { throw 'Choose one of --check, --setup or --assets DIR.' }
    $cache = [IO.Path]::GetFullPath($cache)
    if ($repo -match '\s' -or $cache -match '\s') {
        throw 'Keep the checkout and cache in paths without spaces.'
    }
    if ($args -contains '--check') {
        Write-Output 'Windows x86-64 bootstrap checks passed'
        exit 0
    }

    $base = Join-Path $cache 'windows-x86_64'
    $hash, $url = (Get-Content -LiteralPath "$PSScriptRoot\downloads.lock" -TotalCount 1) -split '\s+'
    $package = Join-Path $base "downloads\$hash"
    if (!(Test-Path -LiteralPath $package) -and $args -contains '--offline') {
        throw 'Missing private Python. Run ki-build.cmd --setup online first.'
    }
    $run = Join-Path $base ([IO.Path]::GetRandomFileName())
    [IO.Directory]::CreateDirectory($run) | Out-Null
    if (!(Test-Path -LiteralPath $package)) {
        Write-Output 'Downloading private Python for Windows'
        & "$env:SystemRoot\System32\curl.exe" -q -fsSL --proto '=https' --retry 3 --connect-timeout 20 --max-time 300 -o "$run\python.zip" $url
        if ($LASTEXITCODE) { throw 'Python download failed.' }
        if ((Get-FileHash -LiteralPath "$run\python.zip").Hash -ne $hash) { throw 'Python SHA-256 mismatch.' }
        [IO.Directory]::CreateDirectory("$base\downloads") | Out-Null
        [IO.File]::Move("$run\python.zip", $package)
    } elseif ((Get-FileHash -LiteralPath $package).Hash -ne $hash) {
        throw 'Cached Python SHA-256 mismatch. Choose a different --cache directory.'
    }
    & "$env:SystemRoot\System32\tar.exe" -xf $package -C $run tools
    if ($LASTEXITCODE) { throw 'Cannot extract private Python.' }
    Copy-Item -LiteralPath "$run\tools\python.exe" -Destination "$run\tools\python3.exe"
    & "$run\tools\python.exe" -I -B -u -X utf8 "$PSScriptRoot\bootstrap.py" $timer.ElapsedMilliseconds @args
    exit $LASTEXITCODE
} catch {
    [Console]::Error.WriteLine("ki-build: $_")
    exit 1
} finally {
    if ($run -and (Test-Path -LiteralPath $run)) { Remove-Item -LiteralPath $run -Recurse -Force }
}
