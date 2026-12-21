#!/usr/bin/env bash

set -Eeuo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd -- "$SCRIPT_DIR/.." && pwd)"

rm -rf -- "$REPO_DIR/build"
for project_dir in "$REPO_DIR"/kernel "$REPO_DIR"/modules/* "$REPO_DIR"/libs/* "$REPO_DIR"/apps/*; do
    [[ -d "$project_dir/build" ]] && rm -rf -- "$project_dir/build"
done

printf 'Removed HydraOS build outputs.\n'
