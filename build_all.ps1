param(
    [ValidateSet("los16", "los18", "los19_gapps", "")]
    [string]$Profile = ""
)

$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

if ([string]::IsNullOrWhiteSpace($Profile)) {
    Write-Host "========================================="
    Write-Host "  HyperVM All-in-One Builder (Windows)"
    Write-Host "========================================="
    Write-Host "  1) los16       - LineageOS 16.0 (Android 9, recommended first test)"
    Write-Host "  2) los18       - LineageOS 18.1 (Android 11)"
    Write-Host "  3) los19_gapps - LineageOS 19.1 (Android 12L + MindTheGApps + Magisk)"
    $choice = Read-Host "Choose ROM profile [1-3] (default 1)"
    switch ($choice) {
        "" { $Profile = "los16" }
        "1" { $Profile = "los16" }
        "los16" { $Profile = "los16" }
        "2" { $Profile = "los18" }
        "los18" { $Profile = "los18" }
        "3" { $Profile = "los19_gapps" }
        "los19_gapps" { $Profile = "los19_gapps" }
        default { throw "Invalid profile selection: $choice" }
    }
}

New-Item -ItemType Directory -Force -Path "dist" | Out-Null

Write-Host "[1/3] Compiling HyperVM-debug.apk..."
if (Test-Path ".\gradlew.bat") {
    .\gradlew.bat assembleDebug --no-daemon
} else {
    gradle assembleDebug --no-daemon
}
Copy-Item "app\build\outputs\apk\debug\app-debug.apk" "dist\HyperVM-debug.apk" -Force

Write-Host "[2/3] Downloading & patching ROM profile: $Profile..."
python tools/rom_builder.py --profile $Profile --work-dir build_rom_work --out-dir dist

Write-Host "[3/3] Packaging .7z bundle into dist/..."
python tools/pack_release.py `
    --profile $Profile `
    --apk "dist\HyperVM-debug.apk" `
    --rom "dist\rootfs_${Profile}.img.gz" `
    --out-dir "dist"

Write-Host "`nDone! Output files in dist\:"
Get-ChildItem dist\ | Format-Table Name, Length
