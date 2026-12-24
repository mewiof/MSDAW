#!/usr/bin/env bash
# builds engine/ for packages
set -euo pipefail
cd "$(dirname "$0")/../../engine"

if [ "$(uname -s)" = Linux ]; then
	prefix=linux-
	python3 Scripts/fetch_prebuilt.py --toolchain
else
	prefix=
	python Scripts/fetch_prebuilt.py --toolchain --lavapipe
fi
tools="$PWD/External/Prebuilt"
export PATH="$tools/llvm-mingw/bin:$tools/cmake/bin:$tools/ninja:$PATH"

build() {
	cmake --preset "$1" -DSHALLTEAR_BUILD_TESTS=OFF -DSHALLTEAR_BUILD_BENCHMARKS=OFF
	cmake --build --preset "$1" --target "${@:2}"
}
build "${prefix}static-release" ShalltearCore Audio
build "${prefix}release" ShalltearEditorExecutable Audio ShalltearNotices

# smaller cache
if [ "${CI:-}" = true ]; then
	rm -rf .git Samples Source/Tests
	find build-* \( -name '*.o' -o -name '*.obj' \) -delete
fi
