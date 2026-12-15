#!/bin/bash
# This program is entered only through tests/check-edge.
set -euo pipefail
test -f /probe/isolated
test ! -e /run/systemd
test ! -e /run/cellular

if [[ ${1:-} != session ]]; then
  mkdir -m 700 "$XDG_RUNTIME_DIR"
  mkdir -p "$HOME/.config/omarchy" "$HOME/.config/labwc" /tmp/services
  printf 'tr\n' > "$HOME/.config/omarchy/language"
  # A private bus with only the three application launchers.
  for app in Phone Contacts Messages; do
    file=/usr/share/dbus-1/services/org.omarchy.${app}App.service
    grep -Fxq "Exec=/usr/bin/env QT_QUICK_BACKEND=software /usr/bin/${app,,}" "$file"
    cp "$file" /tmp/services/
  done
  sed '/<listen>/a\  <servicedir>/tmp/services</servicedir>' /probe/bus.conf >/tmp/session.conf
  exec dbus-run-session --config-file=/tmp/session.conf -- bash /probe/cases/session.sh session
fi

wait_for_file() {
  for ((i = 0; i < 80; ++i)); do
    if [[ -e $1 ]]; then return 0; fi
    sleep 0.05
  done
  echo "Timed out waiting for $1" >&2
  exit 1
}

render() {
  OMARCHY_LOOK_SIZE=414x736 OMARCHY_LOOK_DELAY_MS=1000 CAMERA_LOOK_PICTURE=/probe/viewfinder.svg \
    OMARCHY_LOOK_SCREENSHOT="/tmp/$2.png" timeout -k 3 10 "/usr/bin/$1"
  test -s "/tmp/$2.png"
}

for app in camera contacts messages phone; do render "$app" "$app"; done
echo "All four apps opened in a clean profile"
python3 -I -B /probe/cases/provider.py &
provider=$!
wait_for_file /run/cellular/control.sock
/usr/bin/phone agent &
agent=$!
wait_for_file /run/cellular/subscribed
for app in phone messages; do
  render "$app" "$app-ready"
  if cmp -s "/tmp/$app-ready.png" "/tmp/$app.png"; then
    echo "The $app window did not react to the agent" >&2
    exit 1
  fi
done

bus_owner() {
  dbus-send --session --print-reply --dest=org.freedesktop.DBus /org/freedesktop/DBus \
    org.freedesktop.DBus.GetNameOwner "string:$1" | grep string
}
for app in Contacts Phone Messages; do
  service=org.omarchy.${app}App
  dbus-send --session --print-reply --reply-timeout=7000 --dest="$service" \
    "/org/omarchy/${app}App" "$service.Show" >/dev/null
  owner=$(bus_owner "$service")
  timeout -k 2 7 "/usr/bin/${app,,}"
  test "$owner" = "$(bus_owner "$service")"
  echo "$app reused its D-Bus window"
done

# Start the image's own compositor on a headless output with no autostart.
: >"$HOME/.config/labwc/autostart"
: >"$HOME/.config/labwc/shutdown"
printf '<labwc_config/>\n' >"$HOME/.config/labwc/rc.xml"
WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=1 WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 \
  labwc -C "$HOME/.config/labwc" >/tmp/labwc.log 2>&1 &
wm=$!
wait_for_file "$XDG_RUNTIME_DIR/wayland-0"
cp -a "$OMARCHY_PATH/shell" /tmp/qs
cp /probe/cases/shell.qml /tmp/qs/shell.qml
WAYLAND_DISPLAY=wayland-0 QT_QPA_PLATFORM=wayland \
  timeout -k 3 27 quickshell -n --no-detailed-logs -p /tmp/qs >/tmp/qs.log 2>&1 || {
    cat /tmp/qs.log >&2
    exit 1
  }
grep -F 'Control Center, bar and lock indicator OK' /tmp/qs.log || { cat /tmp/qs.log >&2; exit 1; }
test -f /run/cellular/done
dbus-send --session --print-reply --reply-timeout=2000 --dest=org.omarchy.Phone \
  /org/omarchy/Phone org.omarchy.Phone.Calls | grep -Fq 'string "[]"'
kill -TERM "$agent" "$wm"
wait "$agent" || [[ $? == 143 ]]
wait "$wm" || [[ $? == 143 ]]
wait "$provider"
echo "Edge integration passed with a simulated D211 modem"
