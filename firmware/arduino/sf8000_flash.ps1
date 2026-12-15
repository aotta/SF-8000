# SF-8000 - puts the RP2350 in BOOTSEL mode with the "1200 baud touch" and,
# if a .uf2 is given, copies it to the RP2350 drive.
#
#   sf8000_flash.bat                       only BOOTSEL (the RP2350 drive appears)
#   sf8000_flash.bat SF8000_v36_pcb05.uf2  BOOTSEL + firmware update
#   sf8000_flash.bat COM7 [file.uf2]       with a given serial port
#
# The SF-8000 firmware (Arduino core) reboots into the bootloader when its USB
# serial port is opened at 1200 baud and closed again.

param([string]$a1, [string]$a2)

$port = $null; $uf2 = $null
foreach ($a in @($a1, $a2)) {
    if (!$a) { continue }
    if ($a -match '^COM\d+$') { $port = $a.ToUpper() } else { $uf2 = $a }
}
if ($uf2 -and !(Test-Path $uf2)) { Write-Host "File not found: $uf2" -ForegroundColor Red; exit 1 }

function Find-RpDrive {
    Get-CimInstance Win32_LogicalDisk -Filter "DriveType=2" -ErrorAction SilentlyContinue |
        Where-Object { $_.VolumeName -match '^RP2(350|040)$' -or (Test-Path ($_.DeviceID + '\INFO_UF2.TXT')) } |
        Select-Object -First 1
}

$drive = Find-RpDrive
if ($drive) {
    Write-Host "The RP2350 drive is already there: $($drive.DeviceID)"
} else {
    if (!$port) {
        # Raspberry Pi USB VID 2E8A
        $dev = Get-CimInstance Win32_PnPEntity -ErrorAction SilentlyContinue |
            Where-Object { $_.PNPDeviceID -match 'VID_2E8A' -and $_.Name -match '\((COM\d+)\)' } |
            Select-Object -First 1
        if ($dev -and $dev.Name -match '\((COM\d+)\)') { $port = $Matches[1] }
    }
    if (!$port) {
        Write-Host "No RP2350 serial port found. Is the cartridge connected by USB?" -ForegroundColor Red
        Write-Host "Ports present: $([System.IO.Ports.SerialPort]::GetPortNames() -join ', ')"
        Write-Host "You can give the port by hand: sf8000_flash.bat COM7"
        exit 1
    }
    Write-Host "Serial port $port at 1200 baud -> BOOTSEL..."
    # The RP2350 reboots as soon as the port is set to 1200 baud, often while Open() is
    # still running: Open() or Close() then fail with "device does not exist", which means
    # it worked. So errors are only remembered, and reported if the drive does not appear.
    $err = $null
    $sp = New-Object System.IO.Ports.SerialPort $port, 1200, 'None', 8, 'One'
    try { $sp.DtrEnable = $true; $sp.Open() } catch { $err = $_.Exception.InnerException; if (!$err) { $err = $_.Exception } }
    Start-Sleep -Milliseconds 200
    try { $sp.DtrEnable = $false } catch { }
    try { $sp.Close() } catch { }
    try { $sp.Dispose() } catch { }
    Write-Host -NoNewline "Waiting for the RP2350 drive"
    for ($i = 0; $i -lt 30 -and !$drive; $i++) {
        Start-Sleep -Milliseconds 500; Write-Host -NoNewline "."
        $drive = Find-RpDrive
    }
    Write-Host ""
    if (!$drive) {
        Write-Host "The RP2350 drive did not appear." -ForegroundColor Red
        if ($err) { Write-Host "Opening $port gave: $($err.Message)"; Write-Host "(close the Arduino Serial Monitor or any terminal using it)" }
        exit 1
    }
    Write-Host "RP2350 drive: $($drive.DeviceID)" -ForegroundColor Green
}

if ($uf2) {
    Write-Host "Copying $(Split-Path $uf2 -Leaf) to $($drive.DeviceID) ..."
    Copy-Item -LiteralPath $uf2 -Destination ($drive.DeviceID + '\') -ErrorAction SilentlyContinue
    # the RP2350 reboots by itself at the end of the copy: an error on the very last write is normal
    Start-Sleep -Seconds 2
    if (Find-RpDrive) { Write-Host "The drive is still there: the copy may have failed." -ForegroundColor Yellow }
    else { Write-Host "Done: the cartridge restarted with the new firmware." -ForegroundColor Green }
}
