<#
.SYNOPSIS
  Build, flash and watch the AwayWatch firmware on a LilyGO T-Display-S3.

.EXAMPLE
  .\tools\hw.ps1 flash                  # compile, upload, then show 20 s of serial output
  .\tools\hw.ps1 monitor -Seconds 60    # just watch the serial output for a minute
  .\tools\hw.ps1 monitor -Send "3:open Detect"   # after 3 s, open the Detect page over serial
  .\tools\hw.ps1 setup-tft              # point TFT_eSPI at LilyGO's Setup206 (redo after a library update)
  .\tools\hw.ps1 erase                  # wipe the board's whole flash (logs, PIN hash, WiFi name)
#>
param(
  [Parameter(Position = 0)]
  [ValidateSet('setup-tft', 'compile', 'upload', 'monitor', 'flash', 'erase')]
  [string]$Action = 'flash',
  [string]$Port = 'COM4',
  [int]$Seconds = 20,
  [string[]]$Define = @(),   # extra -D defines, e.g. -Define NAME=VALUE
  [string[]]$Send = @(),     # "seconds:text" pairs to type into the serial port while monitoring
  [string]$SendFile = '',    # the same, one "seconds:text" per line, read from a file (for text with spaces/JSON)
  [switch]$Reset             # reset the board when the monitor starts (to see boot messages)
)
$ErrorActionPreference = 'Stop'
# "powershell -File" hands arrays over as one comma-joined string; split them back.
# -Send items are separated with | (so they can contain commas, e.g. JSON).
$Define = @($Define | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$Send   = @($Send   | ForEach-Object { $_ -split '\|' } | Where-Object { $_ })
if ($SendFile) { $Send += @(Get-Content $SendFile | Where-Object { $_.Trim() }) }

# HomeWatch's PC companion (a separate project) grabs ANY T-Display-S3's serial
# port while it runs, this board's too. Ask it to step aside before we need the
# port, and restart it after. AwayWatch itself has no companion.
$companionDir = Join-Path $env:USERPROFILE '.homewatch'
function Stop-Companion {
  $procs = @(Get-CimInstance Win32_Process -Filter "Name='powershell.exe' OR Name='pwsh.exe'" -ErrorAction SilentlyContinue |
    Where-Object { $_.CommandLine -like '*homewatch-companion.ps1*' -and $_.CommandLine -notlike '*-DryRun*' })   # dry runs don't hold the port: leave them running
  if (-not $procs) { return $false }
  New-Item -ItemType Directory -Force $companionDir | Out-Null
  Set-Content (Join-Path $companionDir 'stop-request') 'stop'
  for ($i = 0; $i -lt 30 -and (Get-Process -Id $procs[0].ProcessId -ErrorAction SilentlyContinue); $i++) { Start-Sleep -Milliseconds 200 }
  foreach ($p in $procs) { Stop-Process -Id $p.ProcessId -Force -ErrorAction SilentlyContinue }
  Write-Host 'Paused the HomeWatch companion while using the serial port.'
  return $true
}
function Start-Companion {
  # Through start-companion.ps1: started with a plain Start-Process from an app such as Claude,
  # the companion ended (silently) when that app closed or restarted.
  $script = Join-Path $companionDir 'homewatch-companion.ps1'
  if (-not (Test-Path $script)) { return }
  Start-Process powershell.exe -WindowStyle Hidden -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$script`""
  Write-Output 'Restarted the HomeWatch companion.'
}

$cli = (Get-Command arduino-cli -ErrorAction SilentlyContinue).Source
if (-not $cli) { $cli = Join-Path $env:ProgramFiles 'Arduino CLI\arduino-cli.exe' }
$root   = Split-Path -Parent $PSScriptRoot
$sketch = Join-Path $root 'firmware\AwayWatch'
$build  = Join-Path $root 'firmware\build'
$fqbn   = 'esp32:esp32:lilygo_t_display_s3'   # 16MB flash, 3MB app partition, OPI PSRAM, USB serial on boot

function Invoke-SetupTft {
  $file = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Arduino\libraries\TFT_eSPI\User_Setup_Select.h'
  if (-not (Test-Path $file)) { throw "TFT_eSPI not found at $file" }
  $text = [IO.File]::ReadAllText($file)
  $new = $text -replace '(?m)^(\s*)#include <User_Setup\.h>', '$1//#include <User_Setup.h>'
  $new = $new -replace '(?m)^(\s*)//\s*#include <User_Setups/Setup206_LilyGo_T_Display_S3\.h>', '$1#include <User_Setups/Setup206_LilyGo_T_Display_S3.h>'
  if ($new -ne $text) {
    if (-not (Test-Path "$file.orig")) { Copy-Item $file "$file.orig" }
    [IO.File]::WriteAllText($file, $new, (New-Object Text.UTF8Encoding $false))
    Write-Output "Updated $file (original saved as User_Setup_Select.h.orig)"
  } else {
    Write-Output "Already set up: $file"
  }
  Write-Output 'Active setup include(s):'
  Select-String -Path $file -Pattern '^\s*#include <User_Setup' | ForEach-Object { "  line $($_.LineNumber): $($_.Line.Trim())" }
}

function Invoke-Compile {
  $cliArgs = @('compile', '--fqbn', $fqbn, '--build-path', $build, '--warnings', 'default')
  if ($Define.Count -gt 0) {
    $flags = ($Define | ForEach-Object { "-D$_" }) -join ' '
    $cliArgs += @('--build-property', "compiler.cpp.extra_flags=$flags")
    Write-Output "Extra defines: $flags"
  }
  $cliArgs += $sketch
  & $cli @cliArgs
  if ($LASTEXITCODE -ne 0) { throw 'Compile failed.' }
}

# Fallback when the USB link drops out mid-upload (it happened with one cable):
# write each image, and the app in 128 KB pieces, in short separate sessions,
# retrying any piece that fails. Each piece needs only a short flash erase.
function Invoke-ChunkedUpload {
  $esptool = Get-ChildItem (Join-Path $env:LOCALAPPDATA 'Arduino15\packages\esp32\tools\esptool_py') -Recurse -Filter esptool.exe |
    Select-Object -First 1 -ExpandProperty FullName
  $bootApp0 = Join-Path $env:LOCALAPPDATA 'Arduino15\packages\esp32\hardware\esp32\2.0.14\tools\partitions\boot_app0.bin'
  $pieceDir = Join-Path $build 'pieces'
  New-Item -ItemType Directory -Force $pieceDir | Out-Null
  Get-ChildItem $pieceDir -Filter '*.bin' | Remove-Item
  $jobs = @(
    @{ Addr = 0x0; File = Join-Path $build 'AwayWatch.ino.bootloader.bin' },
    @{ Addr = 0x8000; File = Join-Path $build 'AwayWatch.ino.partitions.bin' },
    @{ Addr = 0xE000; File = $bootApp0 })
  $bytes = [IO.File]::ReadAllBytes((Join-Path $build 'AwayWatch.ino.bin'))
  for ($o = 0; $o -lt $bytes.Length; $o += 128KB) {
    $f = Join-Path $pieceDir ('app{0:D2}.bin' -f ($o / 128KB))
    [IO.File]::WriteAllBytes($f, $bytes[$o..([Math]::Min($o + 128KB, $bytes.Length) - 1)])
    $jobs += @{ Addr = 0x10000 + $o; File = $f }
  }
  for ($i = 0; $i -lt $jobs.Count; $i++) {
    $j = $jobs[$i]
    $after = if ($i -eq $jobs.Count - 1) { 'hard_reset' } else { 'no_reset' }
    $ok = $false
    for ($try = 1; $try -le 5 -and -not $ok; $try++) {
      $r = & $esptool --chip esp32s3 --port $Port --baud 921600 --before default_reset --after $after write_flash -z `
        --flash_mode keep --flash_freq keep --flash_size keep ('0x{0:X}' -f $j.Addr) $j.File 2>&1 | Out-String
      $ok = $r -match 'Hash of data verified'
      if (-not $ok) { Start-Sleep -Seconds 2 }
    }
    Write-Output ('  piece {0}/{1} at 0x{2:X}: {3}' -f ($i + 1), $jobs.Count, $j.Addr, $(if ($ok) { 'ok' } else { 'FAILED' }))
    if (-not $ok) { return $false }
  }
  return $true
}

function Invoke-Upload {
  & $cli upload -p $Port --fqbn $fqbn --input-dir $build $sketch
  $ok = $LASTEXITCODE -eq 0
  if (-not $ok) {
    Write-Output 'Upload dropped out. Retrying piece by piece...'
    $ok = Invoke-ChunkedUpload
  }
  if (-not $ok) { throw 'Upload failed. Try another USB cable, or see README.md, "If an upload fails", for the button sequence.' }
}

function Invoke-Monitor {
  $start = Get-Date
  $deadline = $start.AddSeconds($Seconds)
  $pending = @($Send | ForEach-Object {
      $p = $_ -split ':', 2
      [pscustomobject]@{ At = [double]$p[0]; Text = $p[1]; Done = $false }
    })
  $doReset = [bool]$Reset
  $sp = $null
  $buf = ''
  while ((Get-Date) -lt $deadline) {
    $t = ((Get-Date) - $start).TotalSeconds
    if (-not $sp) {
      try {
        $sp = New-Object System.IO.Ports.SerialPort $Port, 115200
        $sp.Encoding = [Text.Encoding]::UTF8
        $sp.DtrEnable = $false
        $sp.RtsEnable = $false
        $sp.WriteTimeout = 1000   # a board that isn't reading would otherwise block Write forever
        $sp.Open()
        if ($doReset) {
          # On the ESP32-S3's built-in USB serial, RTS high with DTR low holds the chip in reset.
          $sp.RtsEnable = $true; Start-Sleep -Milliseconds 100; $sp.RtsEnable = $false
          $doReset = $false
          Write-Output ('{0,6:N1} -- reset board' -f $t)
        }
      } catch {
        $sp = $null; Start-Sleep -Milliseconds 300; continue
      }
    }
    try { $chunk = $sp.ReadExisting() } catch {
      try { $sp.Close() } catch {}
      $sp = $null; continue   # the port disappears for a moment when the board resets
    }
    if ($chunk) {
      $buf += $chunk
      while (($i = $buf.IndexOf("`n")) -ge 0) {
        $line = $buf.Substring(0, $i).TrimEnd("`r")
        $buf = $buf.Substring($i + 1)
        Write-Output ('{0,6:N1} {1}' -f $t, $line)
      }
    }
    foreach ($p in $pending) {
      if (-not $p.Done -and $t -ge $p.At) {
        try { $sp.Write($p.Text + "`n"); Write-Output ("{0,6:N1} >> sent '{1}'" -f $t, $p.Text) } catch {}
        $p.Done = $true
      }
    }
    Start-Sleep -Milliseconds 40
  }
  if ($sp) { try { $sp.Close() } catch {} }
  if ($buf) { Write-Output $buf }
}

function Open-BoardPort([int]$WaitS = 20) {
  $until = (Get-Date).AddSeconds($WaitS)
  while ($true) {   # after a flash the board restarts: its port comes back after a few seconds
    try {
      $sp = New-Object System.IO.Ports.SerialPort $Port, 115200
      $sp.DtrEnable = $false; $sp.RtsEnable = $false   # RTS high holds the ESP32-S3 in reset
      $sp.NewLine = "`n"; $sp.ReadTimeout = 300; $sp.WriteTimeout = 2000
      $sp.Open()
      return $sp
    } catch {
      if ((Get-Date) -gt $until) { throw "Can't open $Port." }
      Start-Sleep -Milliseconds 500
    }
  }
}

# The first line starting with $Prefix within $Ms (other output is skipped).
function Read-BoardLine($sp, [string]$Prefix, [int]$Ms) {
  $until = (Get-Date).AddMilliseconds($Ms)
  while ((Get-Date) -lt $until) {
    try { $l = $sp.ReadLine().TrimEnd("`r") } catch [TimeoutException] { continue }
    if ($l.StartsWith($Prefix)) { return $l }
  }
  $null
}


# Anything that needs the serial port pauses the companion first and restarts it after.
$paused = $false
if (@('upload', 'monitor', 'flash', 'erase') -contains $Action) { $paused = Stop-Companion }
try {
switch ($Action) {
  'setup-tft' { Invoke-SetupTft }
  'compile'   { Invoke-Compile }
  'upload'    { Invoke-Upload }
  'monitor'   { Invoke-Monitor }
  'flash'     {
    Invoke-Compile; Invoke-Upload; Invoke-Monitor
  }
  'erase'     {
    # Do this before giving the board away: it holds the Security log and settings.
    $esptool = Get-ChildItem (Join-Path $env:LOCALAPPDATA 'Arduino15\packages\esp32\tools\esptool_py') -Recurse -Filter esptool.exe |
      Select-Object -First 1 -ExpandProperty FullName
    if (-not $esptool) { throw 'esptool.exe not found under Arduino15' }
    & $esptool --chip esp32s3 --port $Port erase_flash
  }
}
} finally {
  if ($paused) { Start-Companion }
}
