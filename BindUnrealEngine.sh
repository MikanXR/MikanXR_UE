#!/usr/bin/env bash
# Records the Unreal Engine install the other scripts build and launch with.
# Pass the Engine folder as the argument
# (ex: ~/Documents/Linux_Unreal_Engine_5.8.4/Engine).
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [[ $# -lt 1 ]]; then
	echo "usage: $0 <path to the Engine folder of an Unreal Engine install>"
	exit 1
fi

UNREAL_ENGINE_PATH="$(cd "$1" && pwd)"
if [[ ! -f "${UNREAL_ENGINE_PATH}/Build/BatchFiles/Linux/Build.sh" ]]; then
	echo "${UNREAL_ENGINE_PATH} is not an Unreal Engine folder: no Build/BatchFiles/Linux/Build.sh"
	exit 1
fi

printf 'UNREAL_ENGINE_PATH=%q\n' "${UNREAL_ENGINE_PATH}" > "${ROOT_DIR}/SetUnrealEngineVars_Linux.sh"
echo "Bound to ${UNREAL_ENGINE_PATH}"
