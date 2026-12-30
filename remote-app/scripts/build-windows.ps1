# Builds Zirah Remote on Windows, for x64 or ARM64, with OpenSSL 3.5 built
# into it. Results in dist\:
#   Zirah-Remote-<version>-windows-<arch>-setup.exe   installer (NSIS)
#   Zirah-Remote-<version>-windows-<arch>.exe         the app on its own (needs WebView2,
#                                                      which Windows 11 has)
#
#   .\scripts\build-windows.ps1              this PC's architecture
#   .\scripts\build-windows.ps1 -Arch arm64  for ARM64 PCs
#
# Needs Rust (https://rustup.rs, with the MSVC build tools), Node.js, and
# Strawberry Perl (https://strawberryperl.com) to configure OpenSSL; Git's own
# perl lacks modules OpenSSL needs. With NASM on the PATH, x64 builds use
# OpenSSL's assembly; ARM64 builds go without (OpenSSL's ARM64 assembly isn't
# for NASM). ARM64 also needs clang (LLVM) for ring.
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
if (-not $env:OPENSSL_SRC_PERL) {
  $strawberry = 'C:\Strawberry\perl\bin\perl.exe'
  if (Test-Path $strawberry) { $env:OPENSSL_SRC_PERL = $strawberry }
  elseif (-not (Get-Command perl -ErrorAction SilentlyContinue)) { throw 'Needs Strawberry Perl, to configure OpenSSL; see the top of this script.' }
}
if ($Arch -eq 'arm64' -and -not $env:OPENSSL_RUST_USE_NASM) { $env:OPENSSL_RUST_USE_NASM = '0' }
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
$name = "Zirah-Remote-$version-windows-$Arch"
New-Item -ItemType Directory -Force dist | Out-Null
Copy-Item (Get-ChildItem "$out\bundle\nsis\*.exe" | Select-Object -First 1).FullName "dist\$name-setup.exe"
Copy-Item "$out\zirah-remote.exe" "dist\$name.exe"
# No OpenSSL DLL looked for at run time
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$dumpbin = $null
if (Test-Path $vswhere) {
  $vs = & $vswhere -latest -products * -property installationPath
  if ($vs) { $dumpbin = Get-ChildItem "$vs\VC\Tools\MSVC" -Recurse -Filter dumpbin.exe -ErrorAction SilentlyContinue | Select-Object -First 1 }
}
if ($dumpbin) {
  $deps = & $dumpbin.FullName /dependents "dist\$name.exe" | Out-String
  if ($deps -match '(?i)libcrypto|libssl') { throw "The app links an OpenSSL DLL; it must carry its own.`n$deps" }
}
Get-FileHash "dist\$name-setup.exe", "dist\$name.exe" -Algorithm SHA256 | Format-Table Hash, Path
