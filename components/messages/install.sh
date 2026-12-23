#!/bin/bash
# Install Messages on a running ARM64 Omarchy A phone.
set -euo pipefail
export PATH=/usr/bin:/bin
umask 077

app=messages
version=0.1.0
release=$version-1
sha256=ee272e63d3ac351530a52cae1492c9497d064c0ff3720b5a1448afa89c180635
repo=https://github.com/BLTs-Ice/$app
file=$app-$release-aarch64.pkg.tar.zst

fail() {
  printf '%s: %s\n' "$app" "$*" >&2
  exit 1
}

install_package() {
  work=$(mktemp -d /tmp/$app.XXXXXXXX)
  trap 'rm -f -- "$work/$file"; rmdir -- "$work"' EXIT
  echo "Downloading Messages $version..."
  curl -q --proto '=https' --proto-redir '=https' -fsSL --connect-timeout 12 --max-time 120 \
    --max-filesize 16777216 --retry 2 -o "$work/$file" "$repo/releases/download/v$version/$file" ||
    fail "Download failed. No installation attempted."
  printf '%s  %s\n' "$sha256" "$work/$file" | sha256sum -c --quiet - ||
    fail "Package checksum mismatch."
  [[ $(pacman -Qp "$work/$file") == "$app $release" ]] || fail "Unexpected package or version."
  # curl | bash uses stdin for the script. Keep pacman prompts on the terminal.
  sudo /usr/bin/pacman -U "$work/$file" </dev/tty
}

main() {
  case ${1:-} in
    -h|--help)
      echo "Usage: bash install.sh"
      echo "Install or update Messages for ARM64 Omarchy A."
      return ;;
    '') ;;
    *) fail "Use --help to see the supported options." ;;
  esac
  [[ $# -le 0 ]] || fail "Unexpected argument."
  [[ $EUID != 0 ]] || fail "Run as the desktop user without sudo."
  [[ $(uname -m) == aarch64 && -x /usr/bin/omarchy-shell &&
     -f /usr/share/omarchy/shell/shell.qml ]] || fail "ARM64 Omarchy A is required."
  for tool in curl pacman sha256sum sudo vercmp; do
    command -v "$tool" >/dev/null || fail "Missing $tool."
  done
  if pacman -Q phone-suite >/dev/null 2>&1; then
    echo "Phone Suite already includes Messages. Update the suite to update this component."
    return 0
  fi
  local installed origin
  installed=$(pacman -Q "$app" 2>/dev/null || :)
  if [[ -n $installed ]]; then
    origin=$(LC_ALL=C pacman -Qi "$app" | awk '$1=="URL" {print $3}')
    [[ ${origin%/} == "$repo" ]] || fail "This package name belongs to another project on your system."
    [[ $(vercmp "${installed#* }" "$release") -le 0 ]] || fail "A newer version is installed."
  fi
  if [[ $installed != "$app $release" ]] || ! pacman -Qkq "$app" >/dev/null 2>&1; then
    install_package
  fi
  [[ $(pacman -Q "$app") == "$app $release" ]] && pacman -Qkq "$app" >/dev/null ||
    fail "Installation was cancelled or is incomplete."
  echo "Open Messages from the launcher or run messages."
  if ! systemctl --user is-active --quiet phone-agent.service; then
    echo "To exchange SMS you also need a running Phone agent and a configured cellular provider."
  fi
}

main "$@"
