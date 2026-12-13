# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
# LightOS VirtualBox Launcher — run_vbox.ps1
# PowerShell'den: .\tools\run_vbox.ps1

$VBOX = "C:\Program Files\Oracle\VirtualBox\VBoxManage.exe"
$ROOT = Split-Path -Parent $PSScriptRoot          # project folder (this script lives in tools\)
$VDI  = Join-Path $ROOT "lightos.vdi"
$IMG  = Join-Path $ROOT "lightos.img"
$VM   = "LightOS 3"
$CTRL = "IDE"

Write-Host "=== LightOS VirtualBox Launcher ===" -ForegroundColor Cyan

# IMG var mı?
if (-not (Test-Path $IMG)) {
    Write-Host "HATA: $IMG bulunamadi!" -ForegroundColor Red
    Write-Host "WSL2'de once: bash build.sh (lightos.img uretir)"
    exit 1
}

# VM'i kapat (çalışıyorsa)
Write-Host "[1] VM kapatiliyor..." -ForegroundColor Yellow
& $VBOX controlvm $VM poweroff 2>$null
Start-Sleep -Seconds 2

# VM'den diski ayır
Write-Host "[2] Disk ayrilıyor..." -ForegroundColor Yellow
& $VBOX storageattach $VM --storagectl $CTRL --port 0 --device 0 --type hdd --medium none 2>$null

# Registry'den çıkar
Write-Host "[3] Registry temizleniyor..." -ForegroundColor Yellow
& $VBOX closemedium disk $VDI 2>$null

# Dosyayı sil
Remove-Item $VDI -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500

# Yeni VDI oluştur
Write-Host "[4] IMG -> VDI donusturuluyor..." -ForegroundColor Yellow
& $VBOX convertdd $IMG $VDI --format VDI
if ($LASTEXITCODE -ne 0) {
    Write-Host "HATA: Donusum basarisiz!" -ForegroundColor Red
    exit 1
}
Write-Host "    VDI hazir." -ForegroundColor Green

# VM yoksa oluştur
$vmList = & $VBOX list vms
if ($vmList -notmatch [regex]::Escape("`"$VM`"")) {
    Write-Host "[5] VM olusturuluyor: $VM" -ForegroundColor Yellow
    & $VBOX createvm --name $VM --ostype "Other" --register
    & $VBOX modifyvm $VM --memory 256 --vram 64 --graphicscontroller vmsvga
    & $VBOX modifyvm $VM --ioapic off --acpi on
    & $VBOX modifyvm $VM --audio-driver dsound --audio-controller ac97
    & $VBOX modifyvm $VM --boot1 disk --boot2 none --boot3 none --boot4 none
    & $VBOX storagectl $VM --name $CTRL --add ide
} else {
    Write-Host "[5] VM mevcut: $VM" -ForegroundColor Green
}

# Diski bağla
Write-Host "[6] Disk baglaniyor..." -ForegroundColor Yellow
& $VBOX storageattach $VM --storagectl $CTRL --port 0 --device 0 --type hdd --medium $VDI

# Başlat
Write-Host "[7] Baslatiliyor..." -ForegroundColor Green
& $VBOX startvm $VM

Write-Host "=== Tamam! ===" -ForegroundColor Cyan
