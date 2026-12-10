#!/usr/bin/env bash
# Records the MikanXR client SDK the plugin vendors, then copies it in.
# Pass the SDK folder as the argument.
# On Linux: dist/ClientSDK/Linux64_libcxx in a MikanXR checkout after its
# tools/BuildClientSdk_LinuxLibcxx.sh, run with the engine's own toolchain.
# The engine's C++ runtime is libc++, so the default Linux SDK
# (dist/ClientSDK/Linux64, built against libstdc++) does not link.
# On macOS: dist/ClientSDK/MacArm64, which has one flavor.
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# The engine's name for this platform, which names its build scripts, its binaries folder,
# and the files the Bind scripts write
case "$(uname -s)" in
	Darwin) UE_PLATFORM="Mac" ;;
	*) UE_PLATFORM="Linux" ;;
esac

if [[ $# -lt 1 ]]; then
	echo "usage: $0 <path to a MikanXR client SDK folder (ex: ~/MikanXR/dist/ClientSDK/Linux64_libcxx, or ~/MikanXR/dist/ClientSDK/MacArm64 on macOS)>"
	exit 1
fi

MIKAN_DIST_PATH="$(cd "$1" && pwd)"
printf 'MIKAN_DIST_PATH=%q\n' "${MIKAN_DIST_PATH}" > "${ROOT_DIR}/SetMikanVars_${UE_PLATFORM}.sh"

"${ROOT_DIR}/FetchMikan.sh"
