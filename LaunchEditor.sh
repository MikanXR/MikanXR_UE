#!/usr/bin/env bash
# Opens the test project in the bound engine's editor. Arguments pass through.
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [[ ! -f "${ROOT_DIR}/SetUnrealEngineVars_Linux.sh" ]]; then
	echo "No engine bound. Run BindUnrealEngine.sh first."
	exit 1
fi
source "${ROOT_DIR}/SetUnrealEngineVars_Linux.sh"

exec "${UNREAL_ENGINE_PATH}/Binaries/Linux/UnrealEditor" "${ROOT_DIR}/MikanXRTestApp.uproject" "$@"
