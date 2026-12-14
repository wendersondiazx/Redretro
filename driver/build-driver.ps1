# Builds, packages and test-signs RedretroVhid.sys without the WDK Visual Studio integration.
# Output: driver\package\ (RedretroVhid.sys, .inf, .cat, RedretroTest.cer)
param([string]$Kit = "C:\Program Files (x86)\Windows Kits\10", [string]$KitVersion = "10.0.26100.0")
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$src = Join-Path $root "RedretroVhid"
$obj = Join-Path $root "obj"
$pkg = Join-Path $root "package"
New-Item -ItemType Directory -Force $obj, $pkg | Out-Null

$vcvars = Get-ChildItem "C:\Program Files\Microsoft Visual Studio" -Recurse -Filter vcvars64.bat -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $vcvars) { throw "vcvars64.bat not found (install Visual Studio C++ tools)." }

$inc = "$Kit\Include\$KitVersion"
$lib = "$Kit\Lib\$KitVersion\km\x64"
$wdfInc = "$Kit\Include\wdf\kmdf\1.33"
$wdfLib = "$Kit\Lib\wdf\kmdf\x64\1.33"
$defs = "/D_AMD64_ /DAMD64 /D_WIN64 /DNTDDI_VERSION=0x0A000004 /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /DKMDF_VERSION_MAJOR=1 /DKMDF_VERSION_MINOR=33 /DPOOL_NX_OPTIN=1"
$cl = "cl /nologo /c /kernel /W4 /WX /wd4324 /O2 /GS /Gy /Zi /Zp8 /GR- /Fd`"$obj\\`" $defs /I`"$src`" /I`"$inc\km`" /I`"$inc\km\crt`" /I`"$inc\shared`" /I`"$wdfInc`" /Fo`"$obj\\`" `"$src\driver.c`""
$link = "link /nologo /DRIVER /SUBSYSTEM:NATIVE,10.00 /ENTRY:FxDriverEntry /NODEFAULTLIB /MACHINE:X64 /RELEASE /DEBUG /OPT:REF /OPT:ICF /MERGE:_TEXT=.text /MERGE:_PAGE=PAGE /SECTION:INIT,d /PDB:`"$pkg\RedretroVhid.pdb`" /OUT:`"$pkg\RedretroVhid.sys`" `"$obj\driver.obj`" `"$wdfLib\WdfDriverEntry.lib`" `"$wdfLib\WdfLdr.lib`" `"$lib\ntoskrnl.lib`" `"$lib\hal.lib`" `"$lib\vhfkm.lib`" `"$lib\BufferOverflowFastFailK.lib`" `"$lib\ntstrsafe.lib`""
cmd /c "`"$($vcvars.FullName)`" >nul && $cl && $link"
if ($LASTEXITCODE -ne 0) { throw "Driver build failed." }

Copy-Item "$src\RedretroVhid.inf" $pkg -Force

# Test certificate (kept in the current user's store; only the public .cer ships).
$subject = "CN=Redretro Test Signing (Wenderson Dias)"
$cert = Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq $subject -and $_.NotAfter -gt (Get-Date) } | Select-Object -First 1
if (-not $cert) {
    $cert = New-SelfSignedCertificate -Subject $subject -Type CodeSigningCert -CertStoreLocation Cert:\CurrentUser\My -KeyUsage DigitalSignature -NotAfter (Get-Date).AddYears(5)
}
Export-Certificate -Cert $cert -FilePath "$pkg\RedretroTest.cer" -Force | Out-Null

$bin = "$Kit\bin\$KitVersion"
& "$bin\x86\Inf2Cat.exe" /driver:"$pkg" /os:10_X64 /uselocaltime | Out-Null
if ($LASTEXITCODE -ne 0) { throw "Inf2Cat failed." }
foreach ($file in "$pkg\RedretroVhid.sys", "$pkg\RedretroVhid.cat") {
    & "$bin\x64\signtool.exe" sign /q /fd SHA256 /sha1 $cert.Thumbprint /s My $file
    if ($LASTEXITCODE -ne 0) { throw "signtool failed for $file" }
}
Write-Host "Driver package ready: $pkg"


