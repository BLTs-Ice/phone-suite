echo "Place Mobile Data beside Wi-Fi in the Omarchy A bar"

# Existing profiles belong to the user. Leave a moved widget, a disabled
# plugin or a layout without the network widget alone.
config="$HOME/.config/omarchy-ipad/shell.json"
[[ -f $config && ! -L $config ]] || exit 0
python3 - "$config" <<'PY'
import json
import os
from pathlib import Path
import sys
import tempfile

path = Path(sys.argv[1])
original = path.read_bytes()
try:
    config = json.loads(original)
    layout = config["bar"]["layout"]
    disabled = config.get("disabledPlugins", [])
except (KeyError, TypeError, ValueError):
    sys.exit(0)
if not isinstance(layout, dict) or not isinstance(disabled, list) or "mobile.data" in disabled:
    sys.exit(0)

anchors = []
for section in layout.values():
    if not isinstance(section, list):
        sys.exit(0)
    for index, widget in enumerate(section):
        if not isinstance(widget, dict) or widget.get("id") == "mobile.data":
            sys.exit(0)
        if widget.get("id") == "omarchy.network":
            anchors.append((section, index))
if len(anchors) != 1:
    sys.exit(0)
section, index = anchors[0]
section.insert(index, {"id": "mobile.data"})
with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as output:
    tmp = Path(output.name)
try:
    tmp.write_text(json.dumps(config, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    if path.is_symlink() or path.read_bytes() != original:
        sys.exit("Bar layout changed during the update. Run the migration again.")
    os.replace(tmp, path)
finally:
    tmp.unlink(missing_ok=True)
PY
