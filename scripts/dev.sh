#!/usr/bin/env bash

set -euo pipefail

repository_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
export GOCACHE="${GOCACHE:-${repository_root}/.cache/go-build}"
http_address="${HTTP_ADDRESS:-127.0.0.1:8080}"
server_directory="$(mktemp -d)"
server_executable="${server_directory}/my-cpp-tools-server"
processes=()

printer_path() {
    case "$1" in
        /*) printf '%s\n' "$1" ;;
        */*) printf '%s/%s\n' "${repository_root}" "$1" ;;
        *) printf '%s\n' "$1" ;;
    esac
}

ast_printer="$(printer_path "${AST_PRINTER_PATH:-cpp/build/src/tools/AstPrinter/AstPrinter}")"
cfg_printer="$(printer_path "${CFG_PRINTER_PATH:-cpp/build/src/tools/CfgPrinter/CfgPrinter}")"
cdg_printer="$(printer_path "${CDG_PRINTER_PATH:-cpp/build/src/tools/CdgPrinter/CdgPrinter}")"

cleanup() {
    if ((${#processes[@]} > 0)); then
        kill "${processes[@]}" 2>/dev/null || true
        wait "${processes[@]}" 2>/dev/null || true
    fi
    rm -f -- "${server_executable}"
    rmdir -- "${server_directory}"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

cmake -S "${repository_root}/cpp" -B "${repository_root}/cpp/build" -DCMAKE_BUILD_TYPE=Debug
cmake --build "${repository_root}/cpp/build" --target AstPrinter CfgPrinter CdgPrinter --parallel
go -C "${repository_root}/backend" build -o "${server_executable}" ./cmd/server

HTTP_ADDRESS="${http_address}" AST_PRINTER_PATH="${ast_printer}" \
    CFG_PRINTER_PATH="${cfg_printer}" CDG_PRINTER_PATH="${cdg_printer}" \
    "${server_executable}" &
processes+=("$!")

(
    cd "${repository_root}/web"
    ANALYSIS_API_TARGET="${ANALYSIS_API_TARGET:-${AST_API_TARGET:-http://${http_address}}}" \
        exec node ./node_modules/vite/bin/vite.js
) &
processes+=("$!")

echo "Web: http://127.0.0.1:5173"
echo "API: http://${http_address}"
wait -n "${processes[@]}"
