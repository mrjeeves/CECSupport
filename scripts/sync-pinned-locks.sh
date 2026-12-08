#!/usr/bin/env bash
# Resolve the Tauri dependency graph from the suite pins and local manifests.
# AllMyStuff's tag must exist before Cargo can resolve the GUI workspace.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
AMS_PIN="$(tr -d '[:space:]' < "$ROOT/.allmystuff-rev")"
MESH_PIN="$(tr -d '[:space:]' < "$ROOT/.myownmesh-rev")"
MANIFEST="$ROOT/gui/src-tauri/Cargo.toml"
LOCK="$ROOT/gui/src-tauri/Cargo.lock"
MODE="${1:-sync}"

fail() { echo "error: $*" >&2; exit 1; }

case "$MODE" in
  sync|--check) ;;
  *) fail "usage: $0 [--check]" ;;
esac

for pair in "AllMyStuff:$AMS_PIN" "MyOwnMesh:$MESH_PIN"; do
  name="${pair%%:*}"; pin="${pair#*:}"
  [[ "$pin" =~ ^v[0-9]+\.[0-9]+\.[0-9]+([-.][A-Za-z0-9.-]+)?$ ]] \
    || fail ".$(echo "$name" | tr '[:upper:]' '[:lower:]')-rev contains invalid release pin '$pin'"
done

for package in allmystuff-node allmystuff-inventory allmystuff-protocol allmystuff-cec-protocol allmystuff-cec-consent; do
  grep -Eq "^${package} = .*tag = \"${AMS_PIN}\"" "$MANIFEST" \
    || fail "$MANIFEST does not pin $package to .allmystuff-rev ($AMS_PIN)"
done

# Always resolve local path dependencies too. Their workspace versions change
# on a CECSupport release even when the AllMyStuff pin stays the same.
if [[ "$MODE" == "sync" ]]; then
  cargo update --manifest-path "$MANIFEST" --workspace
else
  cargo update --manifest-path "$MANIFEST" --workspace --locked
fi

[[ -f "$LOCK" ]] || fail "$LOCK is missing"
source_count=0
while IFS= read -r source; do
  source_count=$((source_count + 1))
  [[ "$source" == *"?tag=${AMS_PIN}#"* ]] \
    || fail "$LOCK disagrees with .allmystuff-rev ($AMS_PIN): $source"
done < <(grep 'source = "git+https://github.com/mrjeeves/AllMyStuff?tag=' "$LOCK" || true)
((source_count > 0)) || fail "$LOCK contains no pinned AllMyStuff packages"

echo "pinned Cargo locks agree with AllMyStuff $AMS_PIN; MyOwnMesh sidecar pin is $MESH_PIN"
