#!/bin/bash
# This program is entered only through tests/check-edge.
set -euo pipefail
test -f /probe/isolated
test ! -e /run/systemd
test ! -e /run/cellular

launchers=(Contacts Messages)
programs=(contacts messages)
react=(messages)
agent_cmd=(/usr/bin/phone agent)
if [[ ${SUITE_TEST_TABLET:-} == 1 ]]; then
  agent_cmd=(/usr/lib/phone-suite/messages-agent)
  test ! -f /usr/share/dbus-1/services/org.omarchy.PhoneApp.service
  test ! -f /usr/share/applications/phone.desktop
else
  launchers+=(Phone)
  programs+=(phone)
  react+=(phone)
fi

if [[ ${1:-} != session ]]; then
  mkdir -m 700 "$XDG_RUNTIME_DIR"
  mkdir -p "$HOME/.config/omarchy" "$HOME/.config/labwc" /tmp/services
  printf 'tr\n' > "$HOME/.config/omarchy/language"
  # A private bus with only the three application launchers.
  for app in "${launchers[@]}"; do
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
  OMARCHY_LOOK_SIZE=414x736 OMARCHY_LOOK_DELAY_MS=1000 \
    OMARCHY_LOOK_SCREENSHOT="/tmp/$2.png" timeout -k 3 10 "/usr/bin/$1"
  test -s "/tmp/$2.png"
}

agent_call() {
  local method="$1"
  shift
  dbus-send --session --print-reply --reply-timeout=4000 --dest=org.omarchy.Phone \
    /org/omarchy/Phone "org.omarchy.Phone.$method" "$@"
}

for app in "${programs[@]}"; do render "$app" "$app"; done
echo "All installed apps opened in a clean profile"
if [[ ${SUITE_TEST_EXTERNAL:-} == 1 ]]; then
  # The session is already running when the provider is installed or enabled.
  "${agent_cmd[@]}" &
  agent=$!
  for ((i=0; i<60; ++i)); do
    if agent_call RadioState >/dev/null 2>&1; then break; fi
    sleep 0.05
  done
  agent_call RadioState >/dev/null
  test ! -e /run/cellular
  if agent_call Dial string:+12025550165 >/dev/null 2>&1 ||
     agent_call SendSms string:+12025550165 string:offline >/dev/null 2>&1; then
    echo "The offline agent accepted an outgoing request" >&2
    exit 1
  fi
fi
python3 -I -B /probe/cases/provider.py &
provider=$!
wait_for_file /run/cellular/control.sock
if [[ ${SUITE_TEST_EXTERNAL:-} != 1 ]]; then
  "${agent_cmd[@]}" &
  agent=$!
fi
wait_for_file /run/cellular/subscribed
if [[ ${SUITE_TEST_EXTERNAL:-} == 1 ]]; then
  test ! -e /usr/lib/cellular/cellulard
  test ! -e /usr/lib/cellular/devices
  test ! -e /usr/lib/systemd/system/cellular.service
  cmp /usr/bin/cellular /probe/cases/external-client
  cellular status | jq -e '.hardware == true and .capabilities.sim_contacts == false' >/dev/null
  echo "Running agent discovered the external service without Intel software or a restart"
else
  cellular sim contacts list | python3 -I -B -c '
import json, sys
line = sys.stdin.read()
assert line.startswith("ok ")
data = json.loads(line[3:])
assert data["used"] == 2 and data["free"] == 15 and data["scanned"] == data["total"] == 17
assert [row["name"] for row in data["contacts"]] == ["Işık", "Öykü"]
assert data["contacts"][1]["emails"] == ["demo1@example.org"]
print("SIM phonebook pagination through the Rust client OK")'
fi
for app in "${react[@]}"; do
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
for app in "${launchers[@]}"; do
  service=org.omarchy.${app}App
  dbus-send --session --print-reply --reply-timeout=7000 --dest="$service" \
    "/org/omarchy/${app}App" "$service.Show" >/dev/null
  owner=$(bus_owner "$service")
  timeout -k 2 7 "/usr/bin/${app,,}"
  test "$owner" = "$(bus_owner "$service")"
  echo "$app reused its D-Bus window"
done

# The server above owns the only control socket in this private /run.
test -f /run/cellular/subscribed && test -S /run/cellular/control.sock
if [[ ${SUITE_TEST_TABLET:-} == 1 ]]; then
  agent_call RadioState | grep -Fq '"calls":false'
  busctl --user introspect org.omarchy.Phone /org/omarchy/Phone org.omarchy.Phone >/tmp/interface
  grep -q 'SendSms' /tmp/interface
  if grep -Eq 'Dial|Answer|HangUp|Recording|CallStateChanged|SendDtmf' /tmp/interface; then
    echo "The tablet service exposes a voice method" >&2
    exit 1
  fi
else
  agent_call Dial string:+12025550165 >/dev/null
  for ((i=0; i<60; ++i)); do
    if agent_call RadioState | grep -Fq '"bearer":"volte"'; then break; fi
    sleep 0.05
  done
  agent_call RadioState | grep -Fq '"bearer":"volte"'
  agent_call HangUp int32:17 >/dev/null
fi
agent_call SendSms string:+12025550165 string:hello >/dev/null
wait_for_file /run/cellular/messages-checked
python3 -I -B - <<'PY'
from pathlib import Path
import os
import sqlite3
database = Path.home() / ".local/share/phone/phone.sqlite"
with sqlite3.connect(database.as_uri() + "?mode=ro", uri=True) as db:
    assert db.execute("select direction, body, status from messages order by id").fetchall() == [
        ("out", "hello", "sent"), ("in", "received", "received")]
    expected = 0 if os.environ.get("SUITE_TEST_TABLET") == "1" else 1
    assert db.execute("select count(*) from calls").fetchone()[0] == expected
print("Verified the call log and SMS in both directions with the simulated provider")
PY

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
if [[ -f /tmp/qs/plugins/panels/cellular/Standalone.qml ]]; then
  export SUITE_STANDALONE=1
  if [[ -L /var/lib/phone-suite-shell ]]; then
    /usr/lib/phone-suite/select-shell --check
    test -f /tmp/qs/controlcenter/qmldir
    test -f /tmp/qs/plugins/status/qmldir
    export SUITE_SURFACES=1
    # Feed the packaged Control Center the logical sizes of the target screens.
    # Change geometry and expose the card and input region only in this test copy.
    sed -i -e 's/readonly property real screenWidth:.*/property real screenWidth: 320/' \
           -e 's/readonly property real screenHeight:.*/property real screenHeight: 480/' \
           -e '/^  id: root$/a\  readonly property alias measuredCard: card' \
           -e '/^  id: root$/a\  readonly property real inputHeight: popupInputArea.height' \
           -e 's/width: root.phone ? parent.width : root.cardWidth/width: root.cardWidth/' \
           -e 's/height: root.phone ? parent.height - root.barInset/height: root.phone ? root.screenHeight - root.barInset/' \
           /tmp/qs/controlcenter/PhoneSuiteControlCenter.qml
  fi
fi
WAYLAND_DISPLAY=wayland-0 QT_QPA_PLATFORM=wayland \
  timeout -k 3 27 quickshell -n --no-detailed-logs -p /tmp/qs >/tmp/qs.log 2>&1 || {
    cat /tmp/qs.log >&2
    exit 1
  }
if [[ ${SUITE_SURFACES:-} == 1 ]]; then
  for torch in false true; do
    grep -F "Control Center sizes OK 24 torch $torch" /tmp/qs.log || { cat /tmp/qs.log >&2; exit 1; }
  done
  grep -F 'Control Center released input' /tmp/qs.log || { cat /tmp/qs.log >&2; exit 1; }
fi
grep -F 'Mobile Data integration OK' /tmp/qs.log || { cat /tmp/qs.log >&2; exit 1; }
if grep -E 'TypeError|ReferenceError|is not a type|Cannot assign|Unable to assign|Binding loop' /tmp/qs.log; then
  exit 1
fi
test -f /run/cellular/done
if [[ ${SUITE_TEST_TABLET:-} != 1 ]]; then
  bus_owner org.omarchy.PhoneApp >/dev/null || { echo 'Mobile Data did not open Phone' >&2; exit 1; }
fi
dbus-send --session --print-reply --reply-timeout=2000 --dest=org.omarchy.Phone \
  /org/omarchy/Phone org.omarchy.Phone.RadioState | grep -Fq '"sim":"ready"'
if [[ ${SUITE_TEST_TABLET:-} != 1 ]]; then
  dbus-send --session --print-reply --reply-timeout=2000 --dest=org.omarchy.Phone \
    /org/omarchy/Phone org.omarchy.Phone.Calls | grep -Fq 'string "[]"'
fi
kill -TERM "$agent" "$wm"
wait "$agent" || [[ $? == 143 ]]
wait "$wm" || [[ $? == 143 ]]
wait "$provider"
echo "Edge integration passed on simulated $SUITE_TEST_BOARD"
