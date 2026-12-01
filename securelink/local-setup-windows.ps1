# One-time tool setup for a local Windows build of SecureLink Talk (what .github/workflows/windows.yml gets from the
# runner): Git, Python 3.12 (+ cmake 3.31, ninja, aqtinstall, pystache, six from pip), VS 2022 Build Tools (C++),
# MSYS2 with the SDK's tools, .NET 8 + WiX 5, Qt 6.10.1 MSVC. Run elevated (or as SYSTEM); ~1 h, idempotent.
# Log: C:\sl\setup.log. Then: securelink\local-build-windows.ps1
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'   # Invoke-WebRequest is very slow with the progress bar
New-Item -ItemType Directory -Force C:\sl\dl, C:\tools | Out-Null
Start-Transcript -Append C:\sl\setup.log
function Step($t) { Write-Host "=== $(Get-Date -Format HH:mm:ss) $t" }
function Get($url, $file) { if (-not (Test-Path $file)) { Invoke-WebRequest -UseBasicParsing $url -OutFile "$file.part"; Move-Item "$file.part" $file } }

# the build trees are scanned by Defender on every file write: the SDK build takes several times longer
Step 'Defender: exclude the build folders'
foreach ($p in 'C:\sl', 'C:\b', 'C:\msys64', 'C:\Qt', 'C:\tools') { Add-MpPreference -ExclusionPath $p }
reg add HKLM\SYSTEM\CurrentControlSet\Control\FileSystem /v LongPathsEnabled /t REG_DWORD /d 1 /f | Out-Null

if (-not (Test-Path 'C:\Program Files\Git\cmd\git.exe')) {
	Step 'Git'
	$rel = Invoke-RestMethod https://api.github.com/repos/git-for-windows/git/releases/latest
	$a = $rel.assets | Where-Object { $_.name -match '^Git-[\d.]+-64-bit\.exe$' } | Select-Object -First 1
	Get $a.browser_download_url C:\sl\dl\git.exe
	Start-Process C:\sl\dl\git.exe -ArgumentList '/VERYSILENT', '/NORESTART', '/SUPPRESSMSGBOXES' -Wait
}
$env:Path = "C:\Program Files\Git\cmd;$env:Path"
git config --system core.longpaths true

if (-not (Test-Path 'C:\Program Files\7-Zip\7z.exe')) {
	Step '7-Zip (the SDK configure wants 7z.exe; the runner has it)'
	$rel = Invoke-RestMethod https://api.github.com/repos/ip7z/7zip/releases/latest
	$a = $rel.assets | Where-Object { $_.name -match '^7z\d+-x64\.msi$' } | Select-Object -First 1
	Get $a.browser_download_url C:\sl\dl\7zip.msi
	Start-Process msiexec.exe -ArgumentList '/i', 'C:\sl\dl\7zip.msi', '/qn' -Wait
}

$py = 'C:\Program Files\Python312\python.exe'
if (-not (Test-Path $py)) {
	Step 'Python 3.12'
	Get https://www.python.org/ftp/python/3.12.10/python-3.12.10-amd64.exe C:\sl\dl\python.exe
	Start-Process C:\sl\dl\python.exe -ArgumentList '/quiet', 'InstallAllUsers=1', 'PrependPath=1', 'Include_test=0' -Wait
}
Step 'pip: cmake 3.31, ninja, aqtinstall, pystache, six'
& $py -m pip install --quiet --upgrade pip
& $py -m pip install --quiet 'cmake~=3.31.0' ninja aqtinstall pystache six

$vs = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $vs)) {
	Step 'VS 2022 Build Tools (C++ workload, ~20 min)'
	Get https://aka.ms/vs/17/release/vs_BuildTools.exe C:\sl\dl\vs_BuildTools.exe
	$p = Start-Process C:\sl\dl\vs_BuildTools.exe -PassThru -Wait -ArgumentList '--quiet', '--wait', '--norestart', '--nocache',
		'--add', 'Microsoft.VisualStudio.Workload.VCTools', '--includeRecommended'
	Write-Host "vs_BuildTools exit $($p.ExitCode)"   # 3010 = reboot wanted, fine for the build
	if (-not (Test-Path $vs)) { throw 'VS Build Tools: vcvars64.bat missing' }
}

if (-not (Test-Path C:\msys64\usr\bin\bash.exe)) {
	Step 'MSYS2'
	Get https://github.com/msys2/msys2-installer/releases/download/nightly-x86_64/msys2-base-x86_64-latest.sfx.exe C:\sl\dl\msys2.exe
	Start-Process C:\sl\dl\msys2.exe -ArgumentList '-y', '-oC:\' -Wait
	& C:\msys64\usr\bin\bash.exe -lc 'true'                       # first start: keys, profile
	& C:\msys64\usr\bin\bash.exe -lc 'pacman -Syuu --noconfirm' ; & C:\msys64\usr\bin\bash.exe -lc 'pacman -Syuu --noconfirm'
}
Step 'MSYS2 packages (as the CI)'
& C:\msys64\usr\bin\bash.exe -lc 'pacman -S --needed --noconfirm base-devel make perl bzip2 nasm gawk sed intltool mingw-w64-x86_64-toolchain mingw-w64-x86_64-python mingw-w64-x86_64-doxygen mingw-w64-x86_64-graphviz mingw-w64-x86_64-nsis'

if (-not (Test-Path C:\tools\dotnet\dotnet.exe)) {
	Step '.NET 8 SDK'
	Get https://dot.net/v1/dotnet-install.ps1 C:\sl\dl\dotnet-install.ps1
	& C:\sl\dl\dotnet-install.ps1 -Channel 8.0 -InstallDir C:\tools\dotnet
}
$env:DOTNET_ROOT = 'C:\tools\dotnet'; $env:Path = "C:\tools\dotnet;C:\tools\wix;$env:Path"
if (-not (Test-Path C:\tools\wix\wix.exe)) {
	Step 'WiX 5.0.2'
	dotnet tool install wix --version 5.0.2 --tool-path C:\tools\wix
}
wix extension add --global WixToolset.UI.wixext/5.0.2
wix --version

if (-not (Test-Path C:\Qt\6.10.1\msvc2022_64\bin\qmake.exe)) {
	Step 'Qt 6.10.1 MSVC'
	& $py -m aqt install-qt windows desktop 6.10.1 win64_msvc2022_64 -m qtnetworkauth qtshadertools -O C:\Qt
}

if (-not (Test-Path C:\sl\src\.git)) {
	Step 'source'
	git clone -b securelink https://github.com/woziwrt/securelink-talk-desktop.git C:\sl\src
}
Step 'done'
Stop-Transcript
