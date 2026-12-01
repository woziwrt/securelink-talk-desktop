#!/usr/bin/env bash
# Local macOS build of SecureLink Talk (universal DMG, arm64 + x86_64): the same steps as .github/workflows/macos.yml,
# for a Mac with Xcode, Homebrew (cmake ninja doxygen nasm yasm pkg-config gettext sevenzip) and Qt 6.10.1 in ~/Qt
# (aqt install-qt mac desktop 6.10.1 clang_64 -m qtnetworkauth qtshadertools -O ~/Qt -E 7zz).
# Usage: securelink/local-build-mac.sh [build dir, default build-mac]   (incremental: rerun after a change)
set -euo pipefail
cd "$(dirname "$0")/.."
build=${1:-build-mac}
qt=${QT_DIR:-$HOME/Qt/6.10.1/macos}
export DEVELOPER_DIR=${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}
export PATH="$qt/bin:$PATH" CMAKE_PREFIX_PATH="$qt"
export CMAKE_BUILD_PARALLEL_LEVEL=${CMAKE_BUILD_PARALLEL_LEVEL:-$(sysctl -n hw.ncpu)}   # the per-architecture sub-builds run make, single-threaded without it
py=${PYTHON:-$HOME/Developer/superkrypto/.aqt-venv/bin/python}   # needs pystache + six

if [ ! -f external/linphone-sdk/CMakeLists.txt ]; then
	git submodule update --init external/linphone-sdk
	git -C external/linphone-sdk fetch --tags --quiet origin
	git -C external/linphone-sdk submodule update --init --recursive --jobs 8
fi
bash securelink/apply-sdk.sh

# the SDK's configure downloads the RNNoise model with cmake's own HTTP client, which times out on this Mac
# (the firewall lets curl out, not cmake): put the archive where the configure looks first
model=$(tr -d '[:space:]' < external/linphone-sdk/external/rnnoise/model_version)
cache="$HOME/Developer/superkrypto/desktop-builds/cache"; mkdir -p "$cache"
[ -f "$cache/rnnoise_data-$model.tar.gz" ] || curl -fsS -o "$cache/rnnoise_data-$model.tar.gz" "https://download.linphone.org/files/rnnoise_data-$model.tar.gz"
for arch in arm64 x86_64; do
	d="$build/app_macos-$arch/external/linphone-sdk/external/rnnoise"; mkdir -p "$d"
	cmp -s "$cache/rnnoise_data-$model.tar.gz" "$d/rnnoise_data-$model.tar.gz" || cp "$cache/rnnoise_data-$model.tar.gz" "$d/"
done

# the version comes from git describe at configure time: configure again on every run, or the DMG keeps the name
# of the first build (1 Dec 2026)
if [ -f "$build/build.ninja" ]; then cmake "$build" > /dev/null; fi
if [ ! -f "$build/build.ninja" ]; then
	cmake -S . -B "$build" -G Ninja \
		-DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_OSX_DEPLOYMENT_TARGET=12.3 \
		-DLINPHONEAPP_MACOS_ARCHS="arm64, x86_64" \
		-DPython3_EXECUTABLE="$py" \
		-DENABLE_PQCRYPTO=ON \
		-DENABLE_GPL_THIRD_PARTIES=OFF \
		-DENABLE_VIDEO=OFF \
		-DENABLE_CRASH_HANDLER=OFF \
		-DENABLE_OPENH264=OFF \
		-DENABLE_LDAP=OFF \
		-DENABLE_APP_PACKAGING=ON
fi
cmake --build "$build" --target install --config Release --parallel "$(sysctl -n hw.ncpu)"
find "$build/OUTPUT" "$build" -maxdepth 3 -name "*.dmg" -newer "$build/build.ninja" -print | head -3
