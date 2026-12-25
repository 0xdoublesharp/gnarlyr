#!/usr/bin/env bash
# Install the native packages. The Actions cache keeps the installed files for each runner image,
# so most jobs unpack those instead of waiting for the package mirror.
set -euo pipefail

files=/Volumes/Scratch/SnowskyEcho/tools/native.tar
packages=(ffmpeg fonts-dejavu-core libsdl2-dev librsvg2-bin pkg-config sccache) # The Linux image has its own cmake.

if [ "$RUNNER_OS" != Linux ]; then
  brew install cmake sdl2 ffmpeg sccache librsvg
  exit
fi

works() {
  ffmpeg -version && rsvg-convert --version && sccache --version && pkg-config --modversion sdl2
}
if [ -s "$files" ]; then
  sudo tar -xf "$files" -C /
  rm "$files"
  if works > /dev/null; then exit; fi
  echo "The kept packages do not work on this image, so install them again."
fi

# apt leaves a mirror that stops answering, but not one that is slow. Give the first mirror a short time,
# then use the next. This only stops downloads, and the finished ones are kept.
download() {
  sudo timeout --kill-after=10 "$1" bash -c \
    'apt-get update -qq && apt-get install -qq -y --no-install-recommends --download-only "$@"' bash "${packages[@]}"
}
if ! download 90; then
  if [ -f /etc/apt/apt-mirrors.txt ]; then sudo sed -i '/azure\.archive\.ubuntu\.com/d' /etc/apt/apt-mirrors.txt; fi
  download 600
fi
before=$(mktemp)
sudo apt-get install -y --no-install-recommends "${packages[@]}"
# Every file the installation added or replaced, with the library links and the linker's list.
sudo find /usr /etc -xdev \( -type f -o -type l \) -cnewer "$before" -print0 |
  sudo tar -cf "$files" --null --no-recursion --files-from=-
sudo chown "$(id -u):$(id -g)" "$files"
