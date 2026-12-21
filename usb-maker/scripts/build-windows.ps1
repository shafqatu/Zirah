# Builds Zirah USB Maker on Windows, for x64 or ARM64. Results in dist\:
#   Zirah-USB-Maker-<version>-windows-<arch>-setup.exe   installer (NSIS)
#   Zirah-USB-Maker-<version>-windows-<arch>.exe         the app on its own (needs WebView2,
#                                                         which Windows 11 has)
#
#   .\scripts\build-windows.ps1              this PC's architecture
#   .\scripts\build-windows.ps1 -Arch arm64  for ARM64 PCs
#
# Needs Rust (https://rustup.rs, with the MSVC build tools) and Node.js.
#
# Signing (optional): set ZIRAH_WINDOWS_SIGN_COMMAND to a command that signs
# the file named %1, for example with Azure Artifact Signing or a certificate on
# a token:  signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /a %1
# Without it, Windows SmartScreen asks people to choose More info › Run anyway.
param(
  [ValidateSet('x64', 'arm64')]
  [string]$Arch = $(if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'arm64' } else { 'x64' })
)
$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..')

$target = @{ x64 = 'x86_64-pc-windows-msvc'; arm64 = 'aarch64-pc-windows-msvc' }[$Arch]
rustup target add $target
if (-not (Test-Path node_modules\.bin\tauri.cmd)) { npm ci --no-fund --no-audit }
python scripts\notices.py
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$extra = @()
if ($env:ZIRAH_WINDOWS_SIGN_COMMAND) {
  $config = @{ bundle = @{ windows = @{ signCommand = $env:ZIRAH_WINDOWS_SIGN_COMMAND } } } | ConvertTo-Json -Depth 5 -Compress
  $extra = @('--config', $config)
}
npx tauri build --target $target --bundles nsis @extra
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$version = (Get-Content src-tauri\tauri.conf.json | ConvertFrom-Json).version
$out = "target\$target\release"
$name = "Zirah-USB-Maker-$version-windows-$Arch"
New-Item -ItemType Directory -Force dist | Out-Null
Copy-Item (Get-ChildItem "$out\bundle\nsis\*.exe" | Select-Object -First 1).FullName "dist\$name-setup.exe"
Copy-Item "$out\zirah-usb-maker.exe" "dist\$name.exe"
Get-FileHash "dist\$name-setup.exe", "dist\$name.exe" -Algorithm SHA256 | Format-Table Hash, Path
