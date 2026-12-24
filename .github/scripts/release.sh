#!/usr/bin/env bash
# publishes packages/ as a release + deletes older builds
set -euo pipefail

tag="build-$GITHUB_RUN_NUMBER"
releases=$(gh release list --limit 100 --json tagName --jq '.[].tagName')
builds=$(grep -xE 'build-[0-9]+' <<< "$releases" || true)
for build in $builds; do
	if ((10#${build#build-} > GITHUB_RUN_NUMBER)); then
		echo "$build is newer. Delete it to publish this one"
		exit 1
	fi
done

if grep -qx "$tag" <<< "$builds"; then
	gh release delete "$tag" --cleanup-tag --yes
fi
gh release create "$tag" packages/MSDAW-Windows.zip packages/MSDAW-Linux.tar.gz --target "$GITHUB_SHA" --title "MSDAW build $GITHUB_RUN_NUMBER" --latest --notes "Newest build of \`main\` ($GITHUB_SHA)

- Windows 10+: unpack \`MSDAW-Windows.zip\` -> start \`MSDAW.exe\`
- Linux (x86-64): unpack \`MSDAW-Linux.tar.gz\` -> start \`MSDAW.x86_64\`. Requires glibc 2.30+, X11/XWayland, zenity/kdialog

Both need a GPU with Vulkan 1.3 drivers"

for build in $builds; do
	if [ "$build" != "$tag" ]; then
		gh release delete "$build" --cleanup-tag --yes
	fi
done
