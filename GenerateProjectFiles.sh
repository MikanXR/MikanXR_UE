#!/usr/bin/env bash
# Generates the project files for the test project.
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

"${UNREAL_ENGINE_PATH}/Build/BatchFiles/${UE_PLATFORM}/Build.sh" -projectfiles -project="${ROOT_DIR}/MikanXRTestApp.uproject" -game -rocket -progress
