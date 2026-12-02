#!/usr/bin/env bash
# Builds the test project's editor target, which builds the plugin with it.
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [[ ! -f "${ROOT_DIR}/SetUnrealEngineVars_Linux.sh" ]]; then
	echo "No engine bound. Run BindUnrealEngine.sh first."
	exit 1
fi
source "${ROOT_DIR}/SetUnrealEngineVars_Linux.sh"

"${UNREAL_ENGINE_PATH}/Build/BatchFiles/Linux/Build.sh" MikanXRTestAppEditor Linux Development -Project="${ROOT_DIR}/MikanXRTestApp.uproject" -WaitMutex -NoHotReload "$@"
