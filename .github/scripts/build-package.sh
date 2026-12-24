#!/usr/bin/env bash
# builds + packs the app with the editor in engine/
set -euo pipefail
cd "$(dirname "$0")/../.."

if [ "$(uname -s)" = Linux ]; then
	system=Linux
	editor=engine/build-linux-release/bin/Shalltear
	files="MSDAW.x86_64 MSDAWConsole"
else
	system=Windows
	editor=engine/build-release/bin/Shalltear.exe
	files="MSDAW.exe MSDAWConsole.exe libc++.dll libunwind.dll"
fi
tools="$PWD/engine/External/Prebuilt"
export PATH="$tools/llvm-mingw/bin:$tools/cmake/bin:$tools/ninja:$PATH"

rm -rf out packages
"$editor" --project "$PWD/Studio" --index --compile --build "$system" --output "$PWD/out"
mv "out/$system" out/MSDAW
cp LICENSE out/MSDAW/LICENSE.txt

for file in $files Data/Content.slpak LICENSE.txt THIRD-PARTY-NOTICES.txt; do
	if [ ! -s "out/MSDAW/$file" ]; then
		echo "$file isn't in the package. See the build log above"
		exit 1
	fi
done
if [ $system = Linux ] && ldd out/MSDAW/MSDAW.x86_64 out/MSDAW/MSDAWConsole | grep "not found"; then
	echo "libraries above are missing in the package"
	exit 1
fi

mkdir packages
cd out
if [ $system = Linux ]; then
	cmake -E tar czf ../packages/MSDAW-Linux.tar.gz MSDAW
else
	cmake -E tar cf ../packages/MSDAW-Windows.zip --format=zip MSDAW
fi
ls -l ../packages
