#!/usr/bin/env bash
set -euo pipefail
root=$(pwd)
tmp=$(mktemp -d "$root/.version-test.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
export GIT_EDITOR=true GIT_CONFIG_NOSYSTEM=1 GIT_CONFIG_GLOBAL=/dev/null
cd "$tmp"
git init -q
git config user.name Fixture
git config user.email fixture@example.invalid
touch tracked
git add tracked
git commit -qm base
git tag v1.2.3
git commit --allow-empty -qm build
git tag test-only
mkdir src docs web web/scripts web/dist-app out firmware
touch docs/boot_app0.bin firmware/firmware.bin web/dist-app/index.html
cp "$root/web/package.json" web/
cp "$root/web/scripts/package-app-bundle.sh" web/scripts/
export GITHUB_ENV="$tmp/env" PATH="$tmp:$PATH"
printf '#!/bin/sh\nexit 0\n' > npm
printf '#!/bin/sh\nprintf "%%s\\n" "$@" > args\n' > curl
chmod +x npm curl
unset RELEASE_SIGNING_KEY
export UPDATE_SERVER_HOST=http://localhost UPDATE_SERVER_API_KEY=test FIRMWARE_DIR=firmware FIRMWARE_FILES=firmware.bin
sed -n '/^      run: |/,$p' "$root/.github/actions/upload-firmware/action.yml" | sed '1d;s/^        //' > upload.sh
for workflow in build build-nightly; do
    file="$root/.github/workflows/$workflow.yml"
    git restore tracked
    sed -n '/git describe /,/GITHUB_ENV/p' "$file" | bash -e
    export GM_RELEASE_VERSION=$(cut -d= -f2 env | tail -1)
    [[ $GM_RELEASE_VERSION == v1.2.3-1-g* && $GM_RELEASE_VERSION == "$(cat out/version.txt)" ]]
    [[ $(grep -Fc 'version: ${{ env.GM_RELEASE_VERSION }}' "$file") == 3 ]]
    echo dirty > tracked
    BUNDLE_VERSION=$(cat out/version.txt) web/scripts/package-app-bundle.sh out nightly
    grep -Fq "\"version\": \"$GM_RELEASE_VERSION\"" out/app-web.json
    for target in controller display headless; do
        python3 -c 'import runpy,sys; runpy.run_path(sys.argv[1], init_globals={"Import": lambda name: None})' "$root/scripts/auto_firmware_version.py"
        grep -Fxq "#define BUILD_GIT_VERSION \"$GM_RELEASE_VERSION\"" src/version.h
        TARGET=$target CHANNEL=nightly VERSION=$GM_RELEASE_VERSION bash upload.sh
        grep -Fxq "version=$GM_RELEASE_VERSION" args
    done
done
