<#
.SYNOPSIS
    Menyalin file distribusi bare-metal PS1 ke MicroSD Card FAT32.
.DESCRIPTION
    Script ini memverifikasi huruf drive MicroSD dan menyalin seluruh isi folder 'sdcard/' 
    langsung ke root drive kartu memori.
#>

param (
    [Parameter(Mandatory = $false)]
    [string]$DriveLetter
)

$SourcePath = Join-Path $PSScriptRoot "..\sdcard"

Write-Host "==========================================================" -ForegroundColor Cyan
Write-Host " Flash Helper: PS1 Bare-Metal Firmware ke MicroSD" -ForegroundColor Cyan
Write-Host "==========================================================" -ForegroundColor Cyan

if (-not (Test-Path $SourcePath)) {
    Write-Error "Folder sumber $SourcePath tidak ditemukan!"
    exit 1
}

if (-not $DriveLetter) {
    Write-Host "`nDaftar Drive Penyimpanan yang Terdeteksi:" -ForegroundColor Yellow
    Get-Volume | Where-Object { $_.DriveType -eq 'Removable' -or $_.FileSystemLabel -like '*SD*' } | Format-Table DriveLetter, FileSystemLabel, FileSystem, SizeRemaining, Size
    
    $DriveLetter = Read-Host "`nMasukkan huruf drive MicroSD Anda (contoh: E atau F)"
}

$CleanDrive = $DriveLetter.TrimEnd(":\") + ":\"

if (-not (Test-Path $CleanDrive)) {
    Write-Error "Drive $CleanDrive tidak dapat diakses! Pastikan MicroSD sudah terpasang."
    exit 1
}

Write-Host "`n[+] Menyalin seluruh file distribusi ke $CleanDrive ..." -ForegroundColor Green
Copy-Item -Path "$SourcePath\*" -Destination $CleanDrive -Recurse -Force

Write-Host "`n==========================================================" -ForegroundColor Green
Write-Host " SUKSES! MicroSD Card siap digunakan di Raspberry Pi 3." -ForegroundColor Green
Write-Host "==========================================================" -ForegroundColor Green
