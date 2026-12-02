# MSIX package of SecureLink Talk for the Microsoft Store, from the Setup.exe staging of local-build-windows.ps1.
# The Store signs the package; -TestSign signs it with a self-made certificate so it can be installed on a test PC.
#   powershell -ExecutionPolicy Bypass -File C:\sl\src\securelink\make-msix.ps1 `
#       -Name <Package/Identity/Name> -Publisher "CN=…" -PublisherDisplayName "Securelink s.r.o." [-TestSign]
# Name, Publisher and PublisherDisplayName: Partner Center → the app → Product identity.
# Output: C:\sl\out\SecureLink-Talk-<version>.msix (+ SecureLink-Test.cer with -TestSign).
param(
	[Parameter(Mandatory = $true)][string]$Name,
	[Parameter(Mandatory = $true)][string]$Publisher,
	[Parameter(Mandatory = $true)][string]$PublisherDisplayName,
	[switch]$TestSign
)
$ErrorActionPreference = 'Stop'
$src = 'C:\sl\src'; $out = 'C:\sl\out'; $stage = 'C:\sl\msix'
$kit = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\10.*\x64\makeappx.exe' | Sort-Object FullName -Descending | Select-Object -First 1
if (-not $kit) { throw 'makeappx.exe not found (Windows SDK)' }
$sdkbin = $kit.DirectoryName

# the files Setup.exe installs: CPack's NSIS staging of the last build (C:\b\OUTPUT lacks Qt – windeployqt runs at
# packaging); its name carries the built version, which the checkout may have passed since (script-only commits)
$built = Get-ChildItem 'C:\b\_CPack_Packages\win64\NSIS' -Directory -Filter 'SecureLink Talk-*-win64' | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if (-not $built -or -not (Test-Path "$($built.FullName)\bin\Qt6Quick.dll")) { throw 'no packaged build – run local-build-windows.ps1 first' }
$describe = $built.Name -replace '^SecureLink Talk-', '' -replace '-win64$', ''
$built = $built.FullName

# version: 6.2.5-52-g761b0c35 → 6.2.5052.0 (the Store wants the 4th part 0; 3rd = patch*1000 + commits since the tag)
if ($describe -notmatch '^(\d+)\.(\d+)\.(\d+)(?:-(\d+)-g[0-9a-f]+)?') { throw "unexpected git describe: $describe" }
$commits = if ($matches[4]) { [int]$matches[4] } else { 0 }
$version = '{0}.{1}.{2}.0' -f $matches[1], $matches[2], ([int]$matches[3] * 1000 + $commits)
Write-Host "version $version ($describe)"

# the app as installed by Setup.exe, without the SDK's headers, CMake files and import libraries
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory $stage | Out-Null
foreach ($d in 'bin', 'lib', 'share') { if (Test-Path "$built\$d") { Copy-Item -Recurse "$built\$d" "$stage\$d" } }
Get-ChildItem $stage -Recurse -Include *.lib, *.pdb, *.exp, *.ilk -File | Remove-Item -Force
Copy-Item -Recurse "$src\securelink\msix\Assets" "$stage\Assets"
(Get-Content -Raw "$src\securelink\msix\AppxManifest.xml") `
	-replace '@NAME@', $Name -replace '@PUBLISHER@', [Security.SecurityElement]::Escape($Publisher) `
	-replace '@PUBLISHER_DISPLAY_NAME@', [Security.SecurityElement]::Escape($PublisherDisplayName) -replace '@VERSION@', $version |
	Set-Content -Encoding UTF8 "$stage\AppxManifest.xml"

New-Item -ItemType Directory -Force $out | Out-Null
$msix = "$out\SecureLink-Talk-$version.msix"
if (Test-Path $msix) { Remove-Item -Force $msix }
& "$sdkbin\makeappx.exe" pack /d $stage /p $msix /o
if ($LASTEXITCODE -ne 0) { throw 'makeappx failed' }

if ($TestSign) {
	# a test certificate whose subject is the package's Publisher; trust it on the test PC (Trusted People) to install
	$cert = Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq $Publisher } | Select-Object -First 1
	if (-not $cert) {
		$cert = New-SelfSignedCertificate -Type Custom -Subject $Publisher -KeyUsage DigitalSignature -FriendlyName 'SecureLink MSIX test' `
			-CertStoreLocation Cert:\CurrentUser\My -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
	}
	Export-Certificate -Cert $cert -FilePath "$out\SecureLink-Test.cer" | Out-Null
	& "$sdkbin\signtool.exe" sign /fd SHA256 /sha1 $cert.Thumbprint $msix
	if ($LASTEXITCODE -ne 0) { throw 'signtool failed' }
}
Get-Item $msix | Select-Object Name, Length
