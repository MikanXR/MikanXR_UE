#!/usr/bin/env bash
# Generates the project files for the test project.
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [[ ! -f "${ROOT_DIR}/SetUnrealEngineVars_Linux.sh" ]]; then
	echo "No engine bound. Run BindUnrealEngine.sh first."
	exit 1
fi
source "${ROOT_DIR}/SetUnrealEngineVars_Linux.sh"

"${UNREAL_ENGINE_PATH}/Build/BatchFiles/Linux/Build.sh" -projectfiles -project="${ROOT_DIR}/MikanXRTestApp.uproject" -game -rocket -progress
