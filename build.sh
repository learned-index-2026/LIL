#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"

indexes=student
if (( $# )); then
    if [[ $# != 2 || ( $1 != -i && $1 != --index ) || ! $2 =~ ^[a-z]+(,[a-z]+)*$ ]]; then
        echo "Usage: bash build.sh [-i student,btree,...]" >&2
        exit 2
    fi
    indexes=$2
fi

export CMAKE_BUILD_PARALLEL_LEVEL=${CMAKE_BUILD_PARALLEL_LEVEL:-2}
export UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
if [[ $(uname -s) == Linux ]]; then
    export ASAN_OPTIONS=detect_leaks=1:halt_on_error=1
fi

check_build() {
    local dir=build/$1 type=$2 sanitize=$3 index available seen=,
    cmake -S . -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE="$type" \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DBUILD_TESTING=ON \
        -DLIL_ENABLE_SANITIZERS="$sanitize" -DLIL_ENABLE_COVERAGE=OFF

    available=$(cat "$dir/indexes.txt")
    for index in ${indexes//,/ }; do
        if [[ ,$available, != *",$index,"* || $seen == *",$index,"* ]]; then
            echo "Unknown or duplicate index '$index'. Available: $available" >&2
            exit 2
        fi
        seen+="$index,"
    done
    cmake --build "$dir" --target lil_tests
    if [[ $sanitize == ON && $(uname -s) == Linux ]]; then
        cmake --build "$dir" --target check-lsan
    fi
    ctest --test-dir "$dir" -R "/(${indexes//,/|})$" --no-tests=error --stop-on-failure \
        --output-on-failure --timeout 180 --output-junit "$PWD/$dir/results.xml"

    # Compare every selected suite with the template, including newly added tests.
    for index in ${indexes//,/ }; do
        sed -nE "s|^TEST_P\\(IndexTest, *([[:alnum:]_]+)\\).*|\\1/$index|p" tests/*.cpp
    done | sort > "$dir/expected.txt"
    grep -q '^Stress/' "$dir/expected.txt"
    sed -nE '/status="run"/s|.* name="Indexes/IndexTest\.([[:alnum:]_]+/[a-z]+)".*|\1|p' \
        "$dir/results.xml" | sort > "$dir/passed.txt"
    diff -u "$dir/expected.txt" "$dir/passed.txt"
}

check_build debug Debug ON
check_build release Release OFF
echo "All checks passed for $indexes."
