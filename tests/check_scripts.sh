#!/usr/bin/env bash
set -euo pipefail

cd -- "$(dirname -- "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
mkdir -p "$tmp/resources" "$tmp/tests"
cp run.sh build.sh "$tmp/"
cp resources/help.txt "$tmp/resources/"
cd "$tmp"
./run.sh --help > help.out
cmp resources/help.txt help.out
test ! -e build

mkdir -p build/{debug,release}
echo 'TEST_P(IndexTest, Stress) {' > tests/stress.cpp
echo 'TEST_P(IndexTest, DenseHighKeysGrowLeft) {' > tests/index.cpp
cat > cmake <<'CMAKE'
#!/usr/bin/env bash
set -eu
if [[ $* == *check-lsan* ]]; then
    echo check-lsan >> calls
    [[ ${FAIL:-} != lsan ]]
elif [[ $1 == -S ]]; then
    echo "configure $(basename "$4")" >> calls
    echo map,student,btree,alex > "$4/indexes.txt"
    if [[ $4 == */debug ]]; then
        [[ $* == *-DLIL_ENABLE_SANITIZERS=ON* && $* == *-DBUILD_TESTING=ON* ]]
    else
        [[ $* == *-DLIL_ENABLE_SANITIZERS=OFF* ]]
    fi
fi
CMAKE
cat > ctest <<'CTEST'
#!/usr/bin/env bash
set -eu
phase=$(basename "$2")
echo "test $phase" >> calls
[[ ${FAIL:-} != "$phase" ]] || exit 1
for index in student map btree alex; do
    [[ /$index =~ $4 ]] || continue
    for name in Stress DenseHighKeysGrowLeft; do
        if [[ ${FAIL:-} == incomplete && $name == Stress && $index == alex ]]; then continue; fi
        echo "<testcase name=\"Indexes/IndexTest.$name/$index\" status=\"run\"/>"
    done
done > "${!#}"
CTEST
cat > build/release/lil_benchmark <<'BENCH'
#!/usr/bin/env bash
echo "bench $*" >> calls
echo header
if [[ ${FAIL:-} == bench ]]; then exit 1; fi
if [[ ${FAIL:-} == partial ]]; then echo repeat1; exit 0; fi
printf '%s\n' repeat{1..4}
if [[ $* == *student,alex* ]]; then printf '%s\n' repeat{1..4}; fi
BENCH
chmod +x cmake ctest build/release/lil_benchmark
export PATH="$tmp:$PATH"

./run.sh > stdout.csv
{
    echo 'configure debug'
    if [[ $(uname -s) == Linux ]]; then echo check-lsan; fi
    echo 'test debug'
    echo 'configure release'
    echo 'test release'
    echo 'bench '
} | diff -u - calls
cmp stdout.csv build/results.csv
test "$(wc -l < stdout.csv)" -eq 5

args=(-k osm64 -i student,alex -w zipf --layout left --size 31 --query 1000)
./run.sh "${args[@]}" > stdout.csv
test "$(tail -1 calls)" = "bench ${args[*]}"
test "$(wc -l < stdout.csv)" -eq 9
cmp stdout.csv build/results.csv
cp build/results.csv previous.csv

: > calls
./build.sh --index btree,alex
test "$(tail -1 calls)" = 'test release'
cmp previous.csv build/results.csv
for flag in --page --tests-only --full --no-repeats --seed --segments --mixed --lower-bound -i; do
    if ./run.sh "$flag" 2>/dev/null; then exit 1; fi
done
for name in student,student unknown student, ,alex 'student|map'; do
    if ./build.sh -i "$name" 2>/dev/null; then exit 1; fi
done

for failure in lsan debug incomplete release bench partial; do
    if [[ $failure == lsan && $(uname -s) != Linux ]]; then continue; fi
    : > calls
    if FAIL=$failure ./run.sh "${args[@]}" > stdout.csv 2> stderr.log; then
        echo "run.sh ignored failure at $failure" >&2
        exit 1
    fi
    if [[ $failure != bench && $failure != partial ]] && grep -q '^bench ' calls; then
        echo "Benchmark started after failed $failure check" >&2
        exit 1
    fi
    test ! -s stdout.csv
    cmp previous.csv build/results.csv
done
