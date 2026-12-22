# BopCore USB Sensor & MCU Bridge Driver Helper
Write-Host "=== BopCore USB Sensor & MCU Driver Hub ===" -ForegroundColor Cyan

$usbDevs = Get-PnpDevice -PresentOnly | Where-Object { $_.InstanceId -match "^USB\\" -or $_.Class -eq "Ports" }
$known = @(
    @{ Pattern = "VID_0403"; Name = "FTDI USB-UART / FT232H I2C-SPI"; Url = "https://ftdichip.com/drivers/vcp-drivers/" },
    @{ Pattern = "VID_10C4"; Name = "Silicon Labs CP210x"; Url = "https://www.silabs.com/developers/usb-to-uart-bridge-vcp-drivers" },
    @{ Pattern = "VID_1A86"; Name = "WCH CH340 / CH341 USB-UART/I2C"; Url = "https://www.wch-ic.com/downloads/CH341SER_EXE.html" },
    @{ Pattern = "VID_0483"; Name = "STMicroelectronics ST-Link"; Url = "https://www.st.com/en/development-tools/stsw-link009.html" },
    @{ Pattern = "VID_2E8A"; Name = "Raspberry Pi Pico (RP2040/RP2350)"; Url = "Microsoft Inbox USB CDC/WinUSB" },
    @{ Pattern = "VID_303A"; Name = "Espressif ESP32 USB-JTAG/Serial"; Url = "Microsoft Inbox USB CDC/WinUSB" },
    @{ Pattern = "VID_2341"; Name = "Arduino CDC-ACM"; Url = "Microsoft Inbox usbser.sys" }
)

foreach ($d in $usbDevs) {
    foreach ($k in $known) {
        if ($d.InstanceId -match $k.Pattern) {
            Write-Host "[DETECTED] $($d.FriendlyName) [$($d.Status)] -> $($k.Name) ($($k.Url))" -ForegroundColor Green
        }
    }
}

Write-Host "`nNote: Windows 10/11 includes signed inbox drivers for USB CDC-ACM (COM), HID, UVC Webcams, and WinUSB."
Write-Host "Template WinUSB INF located at: $PSScriptRoot\bopcore_winusb.inf"

