#!/bin/bash
# Install or update Phone Suite on Omarchy A. Run as your desktop user, never as root.
set -euo pipefail
export PATH=/usr/bin:/bin
umask 077

version=0.1.10.4
sha256=2e53b5acb6cee4124c87bdde5a5d24a7947704430fb50b14fd03c4e5fdf55c89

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

# Say what is there and what will happen. Contacts, messages, calls and
# settings are in the home directory, which no package touches.
announce() {
  local name line singles=()
  for name in phone messages contacts mobile-data; do
    line=$(pacman -Q "$name" 2>/dev/null || :)
    # pacman also answers with a package that provides the name.
    [[ ${line%% *} != "$name" ]] || singles+=("$line")
  done
  if [[ -n $installed ]]; then
    name=${installed#* }
    echo "Updating Phone Suite ${name%-*} to $version."
  elif ((${#singles[@]})); then
    printf 'Phone Suite %s replaces these packages: %s.\n' "$version" "$(IFS=,; echo "${singles[*]}" | sed 's/,/, /g')"
    echo 'Answer y each time pacman asks to remove one of them.'
  else
    echo "Installing Phone Suite $version."
  fi
  echo 'Your contacts, messages, call history and settings stay as they are.'
}

# An app built from source into ~/.local hides the packaged one, and its old
# agent would keep running. Move such programs aside, never their data.
set_copies_aside() {
  local data=${XDG_DATA_HOME:-$HOME/.local/share} name file target icon found=() units=()
  for name in Phone Messages Contacts; do
    grep -qsF "org.omarchy.${name}App" "$HOME/.local/bin/${name,,}" || continue
    found+=("$HOME/.local/bin/${name,,}" "$data/applications/${name,,}.desktop"
            "$data/dbus-1/services/org.omarchy.${name}App.service")
    # Its plain icon would keep the drawn one out. A link leads to that already.
    for icon in "$data/icons/hicolor/scalable/apps"/{${name,,},"org.omarchy.$name"}.svg; do
      [[ -L $icon ]] || found+=("$icon")
    done
    [[ $name != Phone ]] || units=(agent voice)
  done
  ((${#found[@]})) || return 0
  for name in "${units[@]}"; do
    systemctl --user disable --now "phone-$name.service" >/dev/null 2>&1 || :
    found+=("$data/systemd/user/phone-$name.service")
  done
  if ((${#units[@]})); then found+=("$HOME/.local/bin/phone-voice"); fi
  target=${XDG_STATE_HOME:-$HOME/.local/state}/phone-suite/replaced-$(date +%Y%m%d-%H%M%S)
  for file in "${found[@]}"; do
    [[ -e $file || -L $file ]] || continue
    mkdir -p "$target/$(dirname "${file#"$HOME"/}")"
    mv -- "$file" "$target/${file#"$HOME"/}"
  done
  omarchy-theme-set-icons >/dev/null 2>&1 || :
  echo "Older programs in ~/.local would have hidden the new ones. They are now in $target."
}

# A window that is still open runs the old program.
name_old_windows() {
  local pid names=
  for pid in $(pgrep -u "$EUID" -x 'phone|messages|contacts'); do
    [[ $(readlink "/proc/$pid/exe") == *' (deleted)' ]] || continue
    ! tr '\0' ' ' <"/proc/$pid/cmdline" | grep -q ' agent ' || continue
    names+=" $(cat "/proc/$pid/comm")"
  done 2>/dev/null
  [[ -z $names ]] || echo "Close these apps and open them again to use the new version:$names"
}

main() {
  case ${1:-} in
    -h|--help)
      echo 'Usage: bash install.sh [--apps-only]'
      echo 'Installs or updates Phone Suite and enables mobile data, VoLTE and Wi-Fi Calling where supported.'
      echo 'Contacts, messages, call history and settings are kept.'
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
    announce
    install_package
  fi
  set_copies_aside
  echo '[4/4] Configuring the bar, services and supported features...'
  /usr/bin/phone-suite-setup "$@"
  name_old_windows
}

main "$@"
