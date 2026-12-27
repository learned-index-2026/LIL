#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"

if [[ $# == 1 && $1 == --help ]]; then
    exec cat resources/help.txt
fi

# Only the selected indexes are needed for the test phase.
args=("$@")
indexes=student
for ((i = 0; i < $#; i += 2)); do
    case ${args[i]} in
        -i|--index) indexes=${args[i+1]:-} ;;
        -k|--keyset|-w|--workload|--layout|--size|--query|--queries) ;;
        *) echo "Unknown option: ${args[i]}. Run bash run.sh --help" >&2; exit 2 ;;
    esac
    if [[ -z ${args[i+1]:-} || ${args[i+1]} == -* ]]; then
        echo "Missing value for ${args[i]}" >&2
        exit 2
    fi
done

bash build.sh -i "$indexes" >&2
cmake --build build/release --target lil_benchmark >&2

results=build/results.csv
tmp=$(mktemp "$results.XXXXXXXX")
trap 'rm -f -- "$tmp"' EXIT
build/release/lil_benchmark "$@" > "$tmp"
IFS=, read -ra selected <<< "$indexes"
if (( $(wc -l < "$tmp") != 1 + 4 * ${#selected[@]} )); then
    echo "Expected a CSV header and four measurements per index" >&2
    exit 1
fi
mv -f -- "$tmp" "$results"
echo "[INFO] CSV сохранён в $results" >&2
cat "$results"
