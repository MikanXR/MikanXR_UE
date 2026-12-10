#!/usr/bin/env bash
# Opens the test project in the bound engine's editor. Arguments pass through.
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# The engine's name for this platform, which names its build scripts, its binaries folder,
# and the files the Bind scripts write
case "$(uname -s)" in
	Darwin) UE_PLATFORM="Mac" ;;
	*) UE_PLATFORM="Linux" ;;
esac

if [[ ! -f "${ROOT_DIR}/SetUnrealEngineVars_${UE_PLATFORM}.sh" ]]; then
	echo "No engine bound. Run BindUnrealEngine.sh first."
	exit 1
fi
source "${ROOT_DIR}/SetUnrealEngineVars_${UE_PLATFORM}.sh"

if [[ "${UE_PLATFORM}" == "Mac" ]]; then
	UNREAL_EDITOR_PATH="${UNREAL_ENGINE_PATH}/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
else
	UNREAL_EDITOR_PATH="${UNREAL_ENGINE_PATH}/Binaries/Linux/UnrealEditor"
fi

exec "${UNREAL_EDITOR_PATH}" "${ROOT_DIR}/MikanXRTestApp.uproject" "$@"
