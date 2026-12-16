#!/bin/bash
# Phone Suite for Omarchy A. Run as your desktop user, never as root.
set -euo pipefail
export PATH=/usr/bin:/bin
umask 077

version=0.1.7
sha256=ecca79de5283dedb04576dc59885f5bdaf8bf43d3cb98c89d8d3048daf5c8adc

fail() {
  printf 'Phone Suite: %s\n' "$*" >&2
  exit 1
}

install_package() {
  local name="phone-suite-$version-1-aarch64.pkg.tar.zst"
  local url="https://github.com/BLTs-Ice/phone-suite/releases/download/v$version/$name"
  work=$(mktemp -d /tmp/phone-suite.XXXXXXXX)
  trap 'rm -f -- "$work/$archive"; rmdir -- "$work"' EXIT
  archive=$name
  printf '[1/4] Downloading Phone Suite %s...\n' "$version"
  curl -q --proto '=https' --proto-redir '=https' -fsSL --connect-timeout 12 --max-time 120 \
    --max-filesize 16777216 --retry 2 -o "$work/$name" "$url" ||
    fail "Download failed. No installation attempted."
  echo '[2/4] Checking package digest and version...'
  printf '%s  %s\n' "$sha256" "$work/$name" | sha256sum -c --quiet - ||
    fail "Package checksum mismatch."
  [[ $(pacman -Qp "$work/$name") == "phone-suite $version-1" ]] ||
    fail "Unexpected package name or version."
  echo '[3/4] Installing Contacts, Messages, Phone and Mobile Data together...'
  # Keep pacman prompts on the terminal even when the script arrives via stdin.
  sudo /usr/bin/pacman -U "$work/$name" </dev/tty
  [[ $(pacman -Q phone-suite) == "phone-suite $version-1" ]] ||
    fail "Installation was cancelled or did not finish."
}

main() {
  case ${1:-} in
    -h|--help)
      echo 'Usage: bash install.sh [--apps-only]'
      echo 'Installs Phone Suite and enables mobile data, VoLTE and Wi-Fi Calling where supported.'
      echo 'Carrier charges may apply. Use --apps-only to leave the modem alone.'
      return ;;
    ''|--apps-only) ;;
    *) fail "Use --help to see the supported options." ;;
  esac
  [[ $# -le 1 ]] || fail "Too many arguments."
  [[ $EUID != 0 ]] || fail "Run this from an Omarchy A terminal without sudo."
  [[ $(uname -m) == aarch64 && -x /usr/bin/omarchy-shell &&
     -f /usr/share/omarchy/shell/shell.qml ]] || fail "An ARM64 Omarchy A desktop is required."
  for tool in curl sha256sum pacman sudo vercmp; do
    command -v "$tool" >/dev/null || fail "Missing $tool."
  done
  export OMARCHY_PATH=/usr/share/omarchy
  timeout -k 2 6 omarchy-shell shell ping >/dev/null 2>&1 ||
    fail "Open a terminal in the running Omarchy A desktop and try again."
  if [[ ${1:-} != --apps-only ]]; then
    echo 'Mobile data, VoLTE and Wi-Fi Calling will be enabled where supported.'
    echo 'Carrier charges may apply. Use --apps-only to leave the modem alone.'
  fi
  local installed
  installed=$(pacman -Q phone-suite 2>/dev/null || :)
  if [[ $installed == "phone-suite $version-1" ]] && pacman -Qkq phone-suite >/dev/null 2>&1; then
    echo "Phone Suite $version is already installed. Checking setup..."
  else
    if [[ -n $installed && $(vercmp "${installed#* }" "$version-1") -gt 0 ]]; then
      fail "A newer Phone Suite is installed. Run phone-suite-setup to configure it."
    fi
    install_package
  fi
  echo '[4/4] Configuring the bar, services and supported features...'
  /usr/bin/phone-suite-setup "$@"
}

main "$@"
