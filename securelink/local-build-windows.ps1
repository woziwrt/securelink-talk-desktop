# Local Windows build of SecureLink Talk: the same steps as .github/workflows/windows.yml, with the tools from
# securelink\local-setup-windows.ps1. Incremental: a rerun after a change rebuilds only what changed (the runner
# always builds everything, ~50 min). Output: C:\sl\out (Setup.exe, .msi, SHA256SUMS.txt), log C:\sl\build.log.
# Usage (elevated or SYSTEM): powershell -ExecutionPolicy Bypass -File C:\sl\src\securelink\local-build-windows.ps1 [-Pull] [-Clean]
param([switch]$Pull, [switch]$Clean)
# Continue: Windows PowerShell 5 turns any stderr line of a native tool (a CMake warning) into a terminating error
# with Stop. Native steps are checked by their exit code instead.
$ErrorActionPreference = 'Continue'
$src = 'C:\sl\src'; $build = 'C:\b'; $out = 'C:\sl\out'
Start-Transcript C:\sl\build-run.log
function Step($t) { Write-Host "=== $(Get-Date -Format HH:mm:ss) $t" }

# Visual Studio environment (what ilammy/msvc-dev-cmd does), then the CI's PATH order: MSYS2 MinGW after VS
Step 'environment'
$vcvars = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
cmd /c "`"$vcvars`" >nul && set" | ForEach-Object { if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($matches[1])" $matches[2] } }
$env:Path = "$env:Path;C:\msys64\mingw64\bin;C:\Program Files\Python312;C:\Program Files\Python312\Scripts;C:\Qt\6.10.1\msvc2022_64\bin;C:\tools\dotnet;C:\tools\wix;C:\Program Files\Git\cmd;C:\Program Files\7-Zip;C:\msys64;C:\msys64\usr\bin"
$env:Python3_ROOT_DIR = 'C:\Program Files\Python312'   # as actions/setup-python: not the MSYS2 python (no pystache)
$env:CMAKE_PREFIX_PATH = 'C:\Qt\6.10.1\msvc2022_64'; $env:QT_ROOT_DIR = $env:CMAKE_PREFIX_PATH
$env:DOTNET_ROOT = 'C:\tools\dotnet'
$env:CMAKE_BUILD_PARALLEL_LEVEL = $env:NUMBER_OF_PROCESSORS   # nested cmake --build calls of the SDK

Set-Location $src
if ($Pull) { Step 'pull'; git pull --ff-only }
if (-not (Test-Path external\linphone-sdk\CMakeLists.txt)) {
	Step 'SDK submodule'
	git submodule update --init external/linphone-sdk
	git -C external/linphone-sdk fetch --tags --quiet origin
	git -C external/linphone-sdk submodule update --init --recursive --jobs 8
	if ($LASTEXITCODE -ne 0) { throw 'SDK submodules failed' }
}
Step 'SecureLink SDK patches'
& 'C:\Program Files\Git\bin\bash.exe' securelink/apply-sdk.sh
if ($LASTEXITCODE -ne 0) { throw 'apply-sdk.sh failed' }
git describe --tags

if ($Clean -and (Test-Path $build)) { Remove-Item -Recurse -Force $build }
function Configure($msi) {
	cmake -S . -B $build -G Ninja `
		-DCMAKE_BUILD_TYPE=Release `
		-DCMAKE_C_COMPILER=cl.exe -DCMAKE_CXX_COMPILER=cl.exe -DCMAKE_RC_COMPILER=rc.exe `
		-DLINPHONESDK_PLATFORM=Desktop `
		-DENABLE_PQCRYPTO=ON -DENABLE_GPL_THIRD_PARTIES=OFF -DENABLE_CRASH_HANDLER=OFF -DENABLE_VIDEO=OFF `
		-DENABLE_OPENH264=OFF -DENABLE_LDAP=OFF -DENABLE_APP_PACKAGING=ON -DENABLE_WINDOWS_TOOLS_CHECK=OFF `
		"-DENABLE_WINDOWS_MSI=$msi" *> C:\sl\configure.log
	if ($LASTEXITCODE -ne 0) { Get-Content C:\sl\configure.log -Tail 60; throw 'configure failed' }
}
function Build($log) {
	cmake --build $build --target install --config Release --parallel $env:NUMBER_OF_PROCESSORS *> $log
	$rc = $LASTEXITCODE
	if ($rc -ne 0 -or (Select-String -Path $log -SimpleMatch 'build stopped: subcommand failed' -Quiet)) {
		Select-String -Path $log -Pattern 'FAILED|error' | Select-Object -Last 80; throw "build failed ($rc), $log"
	}
}
Step 'configure + build (MSI)'
Get-ChildItem "$build\OUTPUT\Packages\*", "$build\*" -Include *.exe, *.msi -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -like 'SecureLink*' } | Remove-Item -Force
Configure ON; Build C:\sl\build.log
New-Item -ItemType Directory -Force $out | Out-Null
Get-ChildItem $out | Remove-Item -Force
Get-ChildItem $build -Filter *.msi | Sort-Object LastWriteTime -Descending | Select-Object -First 1 | Copy-Item -Destination $out

Step 'package Setup.exe (NSIS)'
Get-ChildItem $build -Filter *.msi | Remove-Item -Force
Configure OFF; Build C:\sl\build-nsis.log
# the newest one: the folders keep the installers of earlier builds (1 Dec 2026 the first one found was two builds old)
$exe = Get-ChildItem "$build\OUTPUT\Packages", $build -Filter *.exe -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1
Copy-Item $exe.FullName "$out\SecureLink-Talk-Setup.exe"
Get-ChildItem $out -Include *.msi, *.exe -Recurse | ForEach-Object { (Get-FileHash $_.FullName -Algorithm SHA256).Hash + '  ' + $_.Name } | Out-File -Encoding ascii "$out\SHA256SUMS.txt"
Get-ChildItem $out
Step 'done'
Stop-Transcript
