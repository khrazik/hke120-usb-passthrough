# Installs the firmware on both boards, step by step. Start it with flash.bat (double-click), or "flash.bat rx" / "flash.bat tx" for one board.
# Optional: $env:HKE_PORT = "COM5" (serial adapter), $env:WCHISP = path of wchisp.exe
param([ValidateSet('both','rx','tx')][string]$Board = 'both')
$ErrorActionPreference = 'Stop'; $ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
Set-Location -LiteralPath $PSScriptRoot
$bin = Join-Path $PSScriptRoot 'firmware/bin'; $dl = Join-Path $PSScriptRoot 'download'
function Say($t) { Write-Host "`n$t" -ForegroundColor White }
function Die($t) { Write-Host "`n$t" -ForegroundColor Red; exit 1 }
function Same($file, $hash) { (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -eq $hash }

# downloads a file from its authors and checks it against a fixed checksum
function Fetch($url, $file, $hash) {
  if ((Test-Path -LiteralPath $file) -and (Same $file $hash)) { return }
  New-Item -ItemType Directory -Force $dl | Out-Null
  try { Invoke-WebRequest -UseBasicParsing $url -OutFile $file } catch { Die "The download failed. Is the internet connection working?`n$url" }
  if (-not (Same $file $hash)) { Remove-Item -LiteralPath $file; Die "The downloaded file is not the expected one. Stopped.`n$url" }
}

foreach ($l in Get-Content (Join-Path $bin 'SHA256SUMS')) {
  $h, $n = $l.Trim() -split '\s+', 2
  if (-not (Same (Join-Path $bin $n) $h)) { Die 'The firmware files are damaged. Please download everything again.' }
}

# calls wchisp; its text goes to $script:out, the result is true or false
function Run {
  $ErrorActionPreference = 'Continue'
  $script:out = ((& $script:wchisp @args 2>&1 | ForEach-Object { "$_" }) -join "`n") -replace '\x1b\[[0-9;]*m', ''
  return ($LASTEXITCODE -eq 0)
}

$wchisp = $env:WCHISP
if (-not $wchisp) {
  $wchisp = Join-Path $dl 'wchisp-win-x64/wchisp.exe'
  if (-not (Test-Path -LiteralPath $wchisp)) {
    Write-Host 'Downloading wchisp ...'
    $zip = Join-Path $dl 'wchisp.zip'
    Fetch 'https://github.com/ch32-rs/wchisp/releases/download/v0.3.0/wchisp-v0.3.0-win-x64.zip' $zip 'eba605bbc62f217f6454e7236d04ef1b8a6b4396dd7ce8dc26fc83016213c3aa'
    Expand-Archive -LiteralPath $zip -DestinationPath $dl -Force
  }
}
if (-not (Test-Path -LiteralPath $wchisp)) { Die "wchisp.exe is gone: $wchisp`nDid Windows Defender remove it? See docs/WINDOWS.md." }
if (-not (Run '--version') -and -not $env:WCHISP) {
  Write-Host "wchisp needs Microsoft's Visual C++ runtime. Installing it, please allow it ..."
  $vc = Join-Path $dl 'vc_redist.x64.exe'
  Invoke-WebRequest -UseBasicParsing 'https://aka.ms/vs/17/release/vc_redist.x64.exe' -OutFile $vc
  $sig = Get-AuthenticodeSignature -LiteralPath $vc
  if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Subject -notmatch 'O=Microsoft Corporation') { Die 'The downloaded runtime is not signed by Microsoft. Stopped.' }
  Start-Process -FilePath $vc -ArgumentList '/install', '/passive', '/norestart' -Wait
  if (-not (Run '--version')) { Die 'wchisp still does not run. Restart Windows and try again.' }
}

Write-Host @'

  This installs new firmware on the HKE120 extender.

  * The original firmware is erased. It cannot be saved first and there is NO way back.
  * Keep docs/WINDOWS.md open: it has the photos of every step.
'@
if ((Read-Host '  Type yes to continue') -cne 'yes') { Die 'Nothing was changed.' }

function Ports { @([IO.Ports.SerialPort]::GetPortNames() | Sort-Object -Unique) }
function Find-Port {
  if ($env:HKE_PORT) { return $env:HKE_PORT }
  $p = @(Ports); if ($p.Count -eq 1) { return $p[0] }
  if ($p.Count) { Read-Host '  Several serial ports found. Unplug the serial adapter, then press Enter' | Out-Null }
  $old = @(Ports); Write-Host '  Now plug the serial adapter into this computer ...'
  while ($true) { $new = @(Ports | Where-Object { $old -notcontains $_ }); if ($new.Count) { Start-Sleep 1; return $new[0] }; Start-Sleep -Milliseconds 500 }
}

function Install-Driver {
  Say '  Windows needs a driver for the transmitter, once per computer. A window called Zadig opens now:'
  Write-Host '  - Allow it to make changes. If it asks about updates, say No.'
  Write-Host '  - Check that it shows the USB ID 1A86 55E0 and WinUSB, then click "Install Driver".'
  Write-Host '  - If the list is empty, unplug the transmitter and plug it in again with the resistor.'
  $z = Join-Path $dl 'zadig-2.9.exe'
  Fetch 'https://github.com/pbatard/libwdi/releases/download/v1.5.1/zadig-2.9.exe' $z '4ecaa95df3da3621486a043aef8b3050b8bafe7c901402871e816229ef82039b'
  Set-Content -LiteralPath (Join-Path $dl 'zadig.ini') "[general]`r`nexit_on_success = true`r`n[driver]`r`ndefault_driver = 0"
  Start-Process -FilePath $z -WorkingDirectory $dl -Wait
}

function Flash-Board($name, $chip, $file, $opt) {
  Write-Host "  Waiting for the $name ... (Ctrl+C to stop)"; $driver = $false; $told = $false
  while ($true) {
    if (-not (Run @opt 'info')) {
      if ($script:out -match 'Zadig' -and -not $driver) { $driver = $true; Install-Driver; Write-Host "  Waiting for the $name again ..." }
      if ($script:out -match 'denied|busy|cannot find|no such file' -and -not $told) { $told = $true; Write-Host '  The serial adapter cannot be opened. Is it plugged in, and is another program (console.py) using it?' }
      Start-Sleep -Milliseconds 300; continue
    }
    if ($script:out -notmatch "Chip: $chip") { Die "This is not the expected chip ($chip). Nothing was written.`n$($script:out)" }
    if ($name -eq 'transmitter' -and $script:out -cmatch '- Protected') {
      Write-Host '  Found it. Removing the read protection ...'; Run @opt 'config' 'unprotect' | Out-Null
      Say '  Unplug the USB cable and plug it in again, with the resistor in place.'; Start-Sleep 3; continue
    }
    Write-Host '  Found it. Writing, do not touch anything ...'
    if ((Run @opt 'flash' (Join-Path $bin $file)) -and $script:out -match 'Verify OK') { Say "  The $name is done: written and verified."; return }
    Write-Host $script:out; Write-Host '  That was interrupted. No harm done: just do the same step again.'; Start-Sleep 1
  }
}

if ($Board -ne 'tx') {
  Say 'RECEIVER (the box at the monitor)'; $port = Find-Port; Write-Host "  Serial adapter: $port"
  Write-Host @'
  1. Receiver OFF. Adapter set to 3.3 V.
  2. Connect on header HJ1:  GND - adapter GND,  TX - adapter RXD,  RX - adapter TXD.  Leave 5V open.
  3. Connect HJ1 BOOT to GND.
  4. Switch the receiver ON.
'@
  Flash-Board 'receiver' 'CH582' 'rx.bin' @('-s', '-p', $port)
  Write-Host '  Remove the BOOT wire, then switch the receiver off and on.'
  if ($Board -eq 'both') { Read-Host '  Press Enter to go on with the transmitter' | Out-Null }
}
if ($Board -ne 'rx') {
  Say 'TRANSMITTER (the box at the PC)'
  Write-Host @'
  1. Unplug everything from the transmitter, power too.
  2. Hold a 5.1 kOhm resistor in the two holes of H4. NEVER a bare wire.
  3. Plug its USB cable into this computer. After a second you can let go of the resistor.
'@
  Flash-Board 'transmitter' 'CH32X035G8U6' 'tx.bin' @()
  Write-Host '  Take the resistor away, unplug the USB cable and plug it in again.'
}
Say 'Finished. Connect both boxes with the network cable and plug a USB device into the receiver.'
