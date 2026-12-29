#!/bin/bash
# Install or update Phone Suite on Omarchy A. Run as your desktop user, never as root.
set -euo pipefail
export PATH=/usr/bin:/bin
umask 077

version=0.2.2

fail() {
  printf 'Phone Suite: %s\n' "$*" >&2
  exit 1
}

# Identify the board locally before contacting GitHub. Device tree properties
# contain NUL-separated strings. Older boards often carry an "ap" suffix.
device_package() {
  local tree entry board phone=false
  for tree in "$@"; do
    for entry in "$tree/model" "$tree/compatible"; do
      [[ -r $entry ]] || continue
      while IFS= read -r -d '' board || [[ -n $board ]]; do
        board=${board,,}
        case $board in
          *ipad*) echo phone-suite-tablet; return ;;
          *iphone*) phone=true ;;
          apple,*) board=${board#apple,} ;;
          *) continue ;;
        esac
        case ${board%ap} in
          j1|j120|j121|j127|j128|j171|j171a|j172|j172a|j181|\
          j182|j2|j207|j208|j210|j211|j217|j218|j2a|j317|\
          j317x|j318|j318x|j320|j320x|j321|j321x|j417|j418|j420|\
          j421|j71|j71b|j71s|j71t|j72|j72b|j72s|j72t|j73|\
          j81|j82|j85|j85m|j86|j86m|j87|j87m|j96|j97|\
          j98a|j99a|k93|k93a|k94|k95|p101|p102|p103|p105|\
          p106|p107) echo phone-suite-tablet; return ;;
          d10|d101|d11|d111|d20|d201|d21|d211|d22|d221|\
          d321|d331|d331p|d421|d431|d79|n104|n41|n42|n48|\
          n49|n51|n53|n56|n61|n66|n66m|n69|n69u|n71|\
          n71m|n841|n94) phone=true ;;
        esac
      done <"$entry"
    done
  done
  if $phone; then echo phone-suite; else return 1; fi
}

install_package() {
  local name="$package-$version-1-$arch.pkg.tar.zst"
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
  [[ $(pacman -Qp "$work/$name") == "$package $version-1" ]] ||
    fail "Unexpected package name or version."
  echo '[3/4] Installing the suite for this device...'
  # Keep pacman prompts on the terminal even when the script arrives via stdin.
  sudo /usr/bin/pacman -U "$work/$name" </dev/tty
  [[ $(pacman -Q "$package") == "$package $version-1" ]] ||
    fail "Installation was cancelled or did not finish."
}

# Say what is there and what will happen. Contacts, messages, calls and
# settings are in the home directory, which no package touches.
announce() {
  local name line singles=()
  for name in phone-suite phone-suite-tablet phone messages contacts mobile-data; do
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
  if ((${#units[@]})); then found+=("$HOME/.local/bin/phone-voice" "$HOME/.local/bin/phone-recording"); fi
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
      echo 'Detects your iPhone or iPad and installs or updates its edition of Phone Suite.'
      echo 'Enables mobile data where supported. VoLTE and Wi-Fi Calling are for iPhones only.'
      echo 'Contacts, messages, call history and settings are kept.'
      echo 'Carrier charges may apply. Use --apps-only to leave the modem alone.'
      return ;;
    ''|--apps-only) ;;
    *) fail "Use --help to see the supported options." ;;
  esac
  [[ $# -le 1 ]] || fail "Too many arguments."
  [[ $EUID != 0 ]] || fail "Run this from an Omarchy A terminal without sudo."
  [[ -x /usr/bin/omarchy-shell && -f /usr/share/omarchy/shell/shell.qml ]] ||
    fail "An Omarchy A desktop is required."
  for tool in curl sha256sum pacman pacman-conf sudo vercmp; do
    command -v "$tool" >/dev/null || fail "Missing $tool."
  done
  # Match the userspace ABI, including 32-bit systems with a 64-bit kernel.
  local arch sha256 package
  package=$(device_package /sys/firmware/devicetree/base /proc/device-tree) ||
    fail "Could not identify an iPhone or iPad in the device tree. No package downloaded."
  arch=$(pacman-conf Architecture)
  case $package:$arch in
    phone-suite:aarch64) sha256=7654c15fcbdf1cc68d6f67f3765a9bed72e0e8c7291ff09a292aa16946ab82a5 ;;
    phone-suite:armv7h) sha256=f98e74cfc17e240bdca2c81901e3834fb8164d6d18d81277ee839c1a32e4fa35 ;;
    phone-suite-tablet:aarch64) sha256=55570df1a9473e67da61d937535a5dd94c8e0c8e1c0edcb2934c302e2c1003df ;;
    phone-suite-tablet:armv7h) sha256=a16796ad1ce1fe55b47f617673e644c26e4b88c32077da3dc804a0c610cb6770 ;;
    *) fail "Phone Suite requires aarch64 or armv7h. Pacman reports $arch." ;;
  esac
  if [[ $package == phone-suite-tablet ]]; then
    echo "Detected an iPad ($arch). Installing Messages, Contacts and Mobile Data."
  else
    echo "Detected an iPhone ($arch). Installing Phone, Messages, Contacts and Mobile Data."
  fi
  export OMARCHY_PATH=/usr/share/omarchy
  timeout -k 2 6 omarchy-shell shell ping >/dev/null 2>&1 ||
    fail "Open a terminal in the running Omarchy A desktop and try again."
  if [[ ${1:-} != --apps-only ]]; then
    if [[ $package == phone-suite-tablet ]]; then
      echo 'Mobile data will be enabled where supported.'
    else
      echo 'Mobile data, VoLTE and Wi-Fi Calling will be enabled where supported.'
    fi
    echo 'Carrier charges may apply. Use --apps-only to leave the modem alone.'
  fi
  local installed
  installed=$(pacman -Q "$package" 2>/dev/null || :)
  if [[ $installed == "$package $version-1" ]] && pacman -Qkq "$package" >/dev/null 2>&1; then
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
