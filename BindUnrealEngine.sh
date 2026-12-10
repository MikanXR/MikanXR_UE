#!/usr/bin/env bash
# Records the Unreal Engine install the other scripts build and launch with.
# Pass the Engine folder as the argument
# (ex: ~/Documents/Linux_Unreal_Engine_5.8.4/Engine, or
# "/Users/Shared/Epic Games/UE_5.9/Engine" on macOS).
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# The engine's name for this platform, which names its build scripts, its binaries folder,
# and the files the Bind scripts write
case "$(uname -s)" in
	Darwin) UE_PLATFORM="Mac" ;;
	*) UE_PLATFORM="Linux" ;;
esac

if [[ $# -lt 1 ]]; then
	echo "usage: $0 <path to the Engine folder of an Unreal Engine install>"
	exit 1
fi

UNREAL_ENGINE_PATH="$(cd "$1" && pwd)"
if [[ ! -f "${UNREAL_ENGINE_PATH}/Build/BatchFiles/${UE_PLATFORM}/Build.sh" ]]; then
	echo "${UNREAL_ENGINE_PATH} is not an Unreal Engine folder: no Build/BatchFiles/${UE_PLATFORM}/Build.sh"
	exit 1
fi

printf 'UNREAL_ENGINE_PATH=%q\n' "${UNREAL_ENGINE_PATH}" > "${ROOT_DIR}/SetUnrealEngineVars_${UE_PLATFORM}.sh"
echo "Bound to ${UNREAL_ENGINE_PATH}"
