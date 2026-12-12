# Builds the PC version of AwayWatch: pc\build\awaywatch-pc.exe (+ awaywatch-ble.exe).
#
#   pc\build.ps1            build what changed (also a fast check before flashing the board)
#   pc\build.ps1 -Clean     build everything again
#   pc\build.ps1 -Run       build, then start it in this terminal
#
# Needs llvm-mingw in ..\..\tools\llvm-mingw (next to the AwayWatch folder) and
# the board's Arduino libraries (TFT_eSPI for the fonts, ArduinoJson). The
# firmware's own .cpp files compile unchanged; pc\shim stands in for the ESP32's
# headers and pc\src for the parts only a board has. Never built in: the World
# page, net_probe (raw LAN probes) and awaywatch_config.h (the WiFi password).
param(
  [switch]$Clean,
  [switch]$Run,
  [int]$Jobs = [Math]::Max(2, [Environment]::ProcessorCount)
)
$ErrorActionPreference = 'Stop'
$Pc = $PSScriptRoot
$Fw = Join-Path $Pc '..\firmware\AwayWatch' | Resolve-Path | ForEach-Object Path
$Out = Join-Path $Pc 'build'
$Obj = Join-Path $Out 'obj'
$Llvm = Join-Path $Pc '..\..\tools\llvm-mingw'
$Cxx = Join-Path $Llvm 'bin\x86_64-w64-mingw32-clang++.exe'
$Libs = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Arduino\libraries'

if (-not (Test-Path $Cxx)) { throw "llvm-mingw not found: expected $Cxx" }
foreach ($l in 'TFT_eSPI', 'ArduinoJson') {
  if (-not (Test-Path (Join-Path $Libs $l))) { throw "Arduino library $l not found in $Libs" }
}
if ($Clean -and (Test-Path $Out)) { Remove-Item -Recurse -Force $Obj -ErrorAction Ignore }
New-Item -ItemType Directory -Force $Obj | Out-Null

# Firmware files the PC version leaves out or replaces (pc\src has its own).
$Skip = @(
  'page_phone.cpp',                                      # -> pc\src\page_phone_pc.cpp
  'wifi_link.cpp'                                        # -> pc\src\wifi_link_pc.cpp
)
$Sources = @()
$Sources += Get-ChildItem $Fw -Filter *.cpp | Where-Object { $Skip -notcontains $_.Name }
$Sources += Get-Item (Join-Path $Fw 'AwayWatch.ino')
$Sources += Get-ChildItem (Join-Path $Pc 'src') -Filter *.cpp

$Flags = @(
  '-std=gnu++17', '-O1', '-g', '-gcodeview',
  '-DAWAYWATCH_PC', '-D_POSIX_THREAD_SAFE_FUNCTIONS', '-DNOMINMAX',
  '-Wall', '-Wextra', '-Wformat', '-Wno-unused-parameter', '-Wno-missing-field-initializers',
  '-fno-strict-aliasing',
  '-I', (Join-Path $Pc 'shim'), '-I', (Join-Path $Pc 'src'), '-I', $Fw,
  '-I', (Join-Path $Libs 'TFT_eSPI'), '-I', (Join-Path $Libs 'ArduinoJson\src')
)

# Up to date if the object is newer than the source and every header it read (its .d file).
function Test-Stale($src, $o, $d) {
  if (-not (Test-Path $o) -or -not (Test-Path $d)) { return $true }
  $ot = (Get-Item $o).LastWriteTimeUtc
  $text = [IO.File]::ReadAllText($d) -replace '\\\r?\n', ' '
  $deps = ($text.Substring($text.IndexOf(': ') + 2) -replace '\\ ', [char]1) -split '\s+' |
    Where-Object { $_ } | ForEach-Object { $_.Replace([char]1, ' ') }
  foreach ($p in $deps) {
    if (-not (Test-Path -LiteralPath $p)) { return $true }
    if ((Get-Item -LiteralPath $p).LastWriteTimeUtc -gt $ot) { return $true }
  }
  return $false
}

$work = @()
foreach ($s in $Sources) {
  $base = if ($s.DirectoryName -eq (Join-Path $Pc 'src')) { 'pc_' + $s.BaseName } else { $s.BaseName }
  $o = Join-Path $Obj "$base.o"
  $d = Join-Path $Obj "$base.d"
  if ($Clean -or (Test-Stale $s.FullName $o $d)) {
    $work += [pscustomobject]@{ Src = $s.FullName; Name = $s.Name; O = $o; D = $d; Log = (Join-Path $Obj "$base.log") }
  }
}
$objects = $Sources | ForEach-Object {
  $base = if ($_.DirectoryName -eq (Join-Path $Pc 'src')) { 'pc_' + $_.BaseName } else { $_.BaseName }
  Join-Path $Obj "$base.o"
}

# Compile, $Jobs at a time.
$sw = [Diagnostics.Stopwatch]::StartNew()
$failed = @()
$running = @()
$queue = [Collections.Queue]::new($work)
Write-Host ("Compiling {0} of {1} files ({2} at a time)..." -f $work.Count, $Sources.Count, $Jobs)
function Quote($a) { if ($a -match '[\s"]') { '"' + ($a -replace '"', '\"') + '"' } else { $a } }
while ($queue.Count -or $running.Count) {
  while ($queue.Count -and $running.Count -lt $Jobs) {
    $w = $queue.Dequeue()
    $cargs = @($Flags) + @('-MMD', '-MF', $w.D, '-c')
    if ($w.Name -like '*.ino') { $cargs += @('-x', 'c++') }
    $cargs += @($w.Src, '-o', $w.O)
    $p = Start-Process -FilePath $Cxx -ArgumentList (($cargs | ForEach-Object { Quote $_ }) -join ' ') `
      -NoNewWindow -PassThru -RedirectStandardError $w.Log -RedirectStandardOutput "$($w.Log).out"
    $null = $p.Handle  # keeps the exit code readable after it ends
    $running += [pscustomobject]@{ P = $p; W = $w }
  }
  Start-Sleep -Milliseconds 50
  $still = @()
  foreach ($r in $running) {
    if (-not $r.P.HasExited) { $still += $r; continue }
    $r.P.WaitForExit()
    $log = if (Test-Path $r.W.Log) { (Get-Content -Raw $r.W.Log) } else { '' }
    if ($r.P.ExitCode -ne 0) {
      $failed += $r.W.Name
      Remove-Item -Force $r.W.O -ErrorAction Ignore
      Write-Host "FAILED $($r.W.Name)" -ForegroundColor Red
    }
    if ($log) { Write-Host $log.TrimEnd() }
    Remove-Item -Force "$($r.W.Log).out" -ErrorAction Ignore
  }
  $running = $still
}
if ($failed.Count) { throw "$($failed.Count) file(s) failed to compile: $($failed -join ', ')" }

# Link (static: the exe needs no llvm-mingw DLLs).
$exe = Join-Path $Out 'awaywatch-pc.exe'
$newest = ($objects | ForEach-Object { (Get-Item $_).LastWriteTimeUtc } | Measure-Object -Maximum).Maximum
if ($work.Count -or -not (Test-Path $exe) -or (Get-Item $exe).LastWriteTimeUtc -lt $newest) {
  Write-Host 'Linking...'
  & $Cxx -static -g -gcodeview '-Wl,--pdb=' @objects -o $exe -lwlanapi -liphlpapi -lws2_32 -lbcrypt -lwinmm -lsetupapi
  if ($LASTEXITCODE) { throw 'link failed' }
}

# The Bluetooth helper (C#, .NET Framework's compiler that comes with Windows).
$ble = Join-Path $Out 'awaywatch-ble.exe'
$cs = Join-Path $Pc 'src\ble_helper.cs'
if (-not (Test-Path $ble) -or (Get-Item $ble).LastWriteTimeUtc -lt (Get-Item $cs).LastWriteTimeUtc) {
  $net = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
  $wm = Join-Path $env:WINDIR 'System32\WinMetadata'
  Write-Host 'Building awaywatch-ble.exe...'
  & (Join-Path $net 'csc.exe') -nologo -optimize -target:exe "-out:$ble" `
    "-r:$wm\Windows.Devices.winmd" "-r:$wm\Windows.Foundation.winmd" "-r:$wm\Windows.Storage.winmd" `
    "-r:$net\System.Runtime.dll" "-r:$net\System.Runtime.WindowsRuntime.dll" `
    "-r:$net\System.Runtime.InteropServices.WindowsRuntime.dll" $cs
  if ($LASTEXITCODE) { throw 'awaywatch-ble.exe failed to build' }
}

Write-Host ("Built {0} in {1:n1} s" -f $exe, $sw.Elapsed.TotalSeconds) -ForegroundColor Green
if ($Run) { & $exe }
