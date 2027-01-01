#!/usr/bin/env bash
set -euo pipefail

tools=/Volumes/Scratch/SnowskyEcho/tools
arm="$tools/arm"
venv="$tools/gnarlyr-python314"
base=https://gitlab.arm.com/api/v4/projects/tooling%2Fgnu-toolchains-for-arm/packages/generic/gnu-toolchain/15.3.rel2
if [ ! -x "$arm/bin/arm-none-eabi-gcc" ]; then
  if [ "$RUNNER_OS" = Linux ]; then
    case "$RUNNER_ARCH" in
      ARM64) host=aarch64 sum=a0dc18893171d39dec82fd8d57eeab3da836fd3df4b61978db3eccbf4a6bb948 ;;
      *) host=x86_64 sum=463df9665c246fa13bab2102115bbf83440661b6eb70b44f3dfd4712ca30037a ;;
    esac
    archive="$TMPDIR/arm.tar.xz"
    curl --fail --location --retry 3 "$base/arm-gnu-toolchain-15.3.rel2-$host-arm-none-eabi.tar.xz" --output "$archive"
    echo "$sum  $archive" | shasum -a 256 --check
    mkdir -p "$arm"
    tar -xJf "$archive" --strip-components=1 -C "$arm"
  else
    archive="$TMPDIR/arm.pkg"
    curl --fail --location --retry 3 "$base/arm-gnu-toolchain-15.3.rel2-darwin-arm64-arm-none-eabi.pkg" --output "$archive"
    echo "779972fa545f738bfbba2ff0ae44d5ad7510b00cfb414702974844ba625412f3  $archive" | shasum -a 256 --check
    pkgutil --expand-full "$archive" "$TMPDIR/arm-expanded"
    mv "$TMPDIR/arm-expanded/Payload" "$arm"
    rm -rf "$TMPDIR/arm-expanded"
  fi
  rm "$archive"
fi
clang_format_version="${CLANG_FORMAT_VERSION:-23.1.4}"
if [ ! -x "$venv/bin/python" ]; then
  python3 -m venv "$venv"
fi
stamp_file="$venv/.gnarlyr-tools-stamp"
req_hash=$(shasum -a 256 firmware/tools/requirements.txt | awk '{print $1}')
expected_stamp="$("$venv/bin/python" --version 2>&1) req=$req_hash clang-format==$clang_format_version"
if [ ! -x "$venv/bin/clang-format" ] || [ ! -f "$stamp_file" ] || [ "$(cat "$stamp_file")" != "$expected_stamp" ]; then
  "$venv/bin/python" -m pip install --disable-pip-version-check -r firmware/tools/requirements.txt "clang-format==$clang_format_version"
  printf '%s\n' "$expected_stamp" > "$stamp_file"
fi
{
  echo "ECHO_ARM_BIN=$arm/bin"
  echo "ECHO_VENV=$venv"
} >> "$GITHUB_ENV"
echo "$venv/bin" >> "$GITHUB_PATH"
"$arm/bin/arm-none-eabi-gcc" --version
"$venv/bin/clang-format" --version
