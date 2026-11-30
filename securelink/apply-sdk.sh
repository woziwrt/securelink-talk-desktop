#!/usr/bin/env bash
# Apply the SecureLink changes to the linphone-sdk submodule (run from the repository root after
# `git submodule update --init --recursive`). Idempotent: a patch already in the tree is skipped.
#  - sdk-patches/: the same patches as the SecureLink phone apps (no secrets in the log, chat room list
#    SUBSCRIBE for its own account, LIME identity removed with the account); the iOS build file is not used here
#  - securelink-ca.pem replaces the SDK's rootca.pem: as on the phones, our CA is the only root the SIP, LIME,
#    provisioning and file transfer connections trust (the app resets root_ca to this packaged file)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
sdk="$here/../external/linphone-sdk"
cd "$sdk"
for p in "$here"/sdk-patches/*.patch; do
	if git apply --check --exclude=cmake/TasksIOS.cmake "$p" 2>/dev/null; then
		git apply --exclude=cmake/TasksIOS.cmake "$p"
		echo "applied $(basename "$p")"
	elif git apply --check -R --exclude=cmake/TasksIOS.cmake "$p" 2>/dev/null; then
		echo "already applied $(basename "$p")"
	else
		echo "FAILED $(basename "$p")" >&2
		exit 1
	fi
done
cp "$here/securelink-ca.pem" liblinphone/share/rootca.pem
echo "rootca.pem = SecureLink CA ($(grep -c 'BEGIN CERTIFICATE' liblinphone/share/rootca.pem) certificate)"
