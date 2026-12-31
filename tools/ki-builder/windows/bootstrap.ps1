# Start a private Python using only inbox Windows tools. Leave the caller's PATH alone.
$ErrorActionPreference = 'Stop'
$timer = [Diagnostics.Stopwatch]::StartNew()
$repo = (Get-Item -LiteralPath "$PSScriptRoot\..\..\..").FullName
$cache = $null
$run = $null
try {
    if ($args -contains '--help' -or $args -contains '-h') {
        @'
Usage: ki-build.cmd [--method native|docker] (--check | --setup | --assets DIR) [--cache DIR] [--offline]
                    [--output DIR] [--target summercart|everdrive] [--year original|2025]
                    [--voices auto|none|both|ultra-combo|combo-breaker] [--include-menu] [--ares FILE]

       ki-build.cmd --prepare-joey KI.z64 [--output DIR]
       ki-build.cmd --flash-joey KI.z64 [--ares-tested SHA256] [--erase-eeprom]

Joey requires one Conker 6105 repro. Flash accepts standard or prepared KI images.
Confirm the overwrite interactively or supply the tested final Joey SHA-256.
Windows x64. Check the host, prepare the private tools or build a ROM.
Tools default to %USERPROFILE%\KI-Builder\build\ki-build-cache\. Output defaults to build\native\.
'@
        exit 0
    }
    if ($env:PROCESSOR_ARCHITECTURE -ne 'AMD64') { throw 'Use 64-bit Windows on x86-64.' }
    foreach ($tool in 'curl.exe', 'tar.exe') {
        if (!(Test-Path "$env:SystemRoot\System32\$tool")) { throw "Windows needs $tool." }
    }
    if (!(Test-Path -LiteralPath "$repo\.git") -and !(Test-Path -LiteralPath "$repo\.ki-native.zip")) {
        throw 'Run from a Git checkout.'
    }
    $method = 'native'
    $methodSet = $false
    $actions = 0
    $target = 'summercart'
    for ($i = 0; $i -lt $args.Count; $i++) {
        $option, $value = $args[$i] -split '=', 2
        if ($option -in '--check','--setup','--assets','--prepare-joey','--flash-joey') { $actions++ }
        if ($option -in '--check','--setup','--offline','--include-menu','--erase-eeprom') { continue }
        if ($option -notin '--prepare-joey','--flash-joey','--ares-tested','--assets','--output','--cache','--year','--target','--voices','--ares','--method') {
            throw "Unsupported option $option. See ki-build.cmd --help."
        }
        if ($null -eq $value) { $value = $args[++$i] }
        if (!$value -or $value.StartsWith('--')) { throw "$option requires a value." }
        if ($option -eq '--target') { $target = $value }
        if ($option -eq '--cache') { $cache = $value }
        if ($option -eq '--method') {
            if ($methodSet) { throw 'Choose only one build method.' }
            $methodSet = $true
            $method = $value
        }
        if ($option -eq '--assets' -and !(Test-Path -LiteralPath $value -PathType Container)) {
            throw '--assets must be a directory.'
        }
    }
    if ($actions -ne 1) { throw 'Choose one build or Joey action.' }
    if (($args -match '^--(erase-eeprom|ares-tested)(=|$)') -and !($args -match '^--flash-joey(=|$)')) {
        throw '--erase-eeprom and --ares-tested require --flash-joey.'
    }
    if (!$cache) {
        # bootstrap.py replaces USERPROFILE with a disposable directory.
        # Resolve the shared default before entering that environment.
        $cache = Join-Path $env:USERPROFILE 'KI-Builder\build\ki-build-cache'
        $args += @('--cache', $cache)
    }
    $cache = [IO.Path]::GetFullPath($cache)
    if ($method -cnotin 'native','docker') { throw 'Choose --method native or docker.' }
    if ($method -eq 'docker' -and ($args -contains '--offline' -or $args -contains '--setup')) {
        throw '--offline and --setup are available for native builds only.'
    }
    if ($args -contains '--include-menu' -and ($target -cne 'summercart' -or $args -contains '--check' -or $args -contains '--setup')) {
        throw '--include-menu requires a SummerCart64 ROM build.'
    }
    if ($method -eq 'docker' -and $args -contains '--check') {
        $docker = Get-Command docker.exe -CommandType Application -ErrorAction SilentlyContinue
        if (!$docker) { throw 'Docker was not found. Install Docker with Compose or use --method native.' }
        & $docker.Source compose version
        if ($LASTEXITCODE) { throw 'Docker Compose is required.' }
        exit 0
    }
    if ($args -contains '--check') {
        Write-Output "Tool cache: $cache"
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
        try {
            [IO.File]::Move("$run\python.zip", $package)
        } catch [IO.IOException] {
            # Another launcher may have published the identical download first.
            if (!(Test-Path -LiteralPath $package)) { throw }
        }
    }
    if ((Get-FileHash -LiteralPath $package).Hash -ne $hash) {
        throw 'Cached Python SHA-256 mismatch. Choose a different --cache directory.'
    }
    & "$env:SystemRoot\System32\tar.exe" -xf $package -C $run tools
    if ($LASTEXITCODE) { throw 'Cannot extract private Python.' }
    Copy-Item -LiteralPath "$run\tools\python.exe" -Destination "$run\tools\python3.exe"
    if ($method -eq 'docker') {
        & "$run\tools\python.exe" -I -B -u -X utf8 "$repo\ki-build" @args
    } else {
        & "$run\tools\python.exe" -I -B -u -X utf8 "$PSScriptRoot\bootstrap.py" $timer.ElapsedMilliseconds @args
    }
    exit $LASTEXITCODE
} catch {
    [Console]::Error.WriteLine("ki-build: $_")
    exit 1
} finally {
    if ($run -and (Test-Path -LiteralPath $run)) { Remove-Item -LiteralPath $run -Recurse -Force }
}
