import QtQuick
import Quickshell
import "Devices.js" as Devices
import qs.Commons
import qs.Commons as Commons

// Mobile data state from the device-specific provider shared by
// the status cluster, the control center's tile and the page. Commands go to
// the service through its `cellular` client.
Item {
  id: root
  visible: false

  Commons.Translations { id: strings; directory: Qt.resolvedUrl("i18n") }
  function t(key) { return strings.t(key) }

  WatchedFile { id: deviceTree; path: "/sys/firmware/devicetree/base/compatible" }
  readonly property var profile: Devices.lookup(deviceTree.text)
  WatchedFile { id: file; path: root.profile.status || "" }
  // Only older Intel packages publish a board-specific status file. Never
  // revive that state while the current package is disabled or restarting.
  WatchedFile {
    id: unit
    path: root.profile.legacy_status && !file.text ? "/usr/lib/systemd/system/cellular.service" : ""
  }
  WatchedFile {
    id: legacyFile
    path: unit.path && !unit.text ? root.profile.legacy_status : ""
  }
  // Retry missed atomic replacements, including a service started after login.
  Timer {
    interval: 5000
    running: file.path !== ""
    repeat: true
    onTriggered: {
      file.reread()
      if (legacyFile.path) legacyFile.reread()
    }
  }

  readonly property var s: {
    if (file.path === "") return {}
    try {
      const data = JSON.parse(file.text || (legacyFile.path ? legacyFile.text : ""))
      return data && typeof data === "object" && !Array.isArray(data) ? data : {}
    } catch (e) { return {} }
  }
  // Only the original Intel service predates capability reports.
  readonly property bool hasCaps: !!s.capabilities && typeof s.capabilities === "object" && !Array.isArray(s.capabilities)
  readonly property bool legacy: profile.legacy_ims === true && s.capabilities === undefined
  readonly property bool service: typeof s.hardware === "boolean" &&
    (legacy || (typeof s.modem === "boolean" && hasCaps))
  readonly property bool hardware: service && s.hardware === true
  // How the modem is doing. A service that does not tell leaves this empty.
  readonly property string modemState:
    ["off", "starting", "ready", "silent", "restarting", "dead"].includes(s.modem_state) ? s.modem_state : ""
  // Nothing that was reported before the modem fell silent is true any more.
  readonly property bool modem: hardware && s.modem === true && (modemState === "" || modemState === "ready")
  readonly property bool modemFailed: hardware && ["silent", "restarting", "dead"].includes(modemState)
  // Only the trusted board description can select an executable. A provider
  // may narrow a board's capabilities or supply them for an external modem.
  readonly property var caps: hasCaps ? s.capabilities : ({})
  readonly property bool dataSupported: hardware && (caps.data === true ||
    (caps.data === undefined && (typeof s.data_wanted === "boolean" || typeof s.data === "boolean" || legacy)))
  readonly property string modeKey: {
    if (!hardware) return ""
    const supported = legacy ? profile.networks : caps.networks
    if (!Array.isArray(supported)) return ""
    return ["2g", "3g", "4g"].filter(m => supported.includes(m) &&
      (profile.networks === null || (Array.isArray(profile.networks) && profile.networks.includes(m)))).join(",")
  }
  readonly property var networks: modeKey ? modeKey.split(",") : []
  function supportsVoice(key) {
    if (tablet || !hardware || s.ims_supported === false || profile[key] === false) return false
    return legacy ? s.ims_supported === true && profile[key] === true : caps[key] === true
  }
  readonly property bool volteSupported: networks.includes("4g") && supportsVoice("volte")
  readonly property bool wifiCallingSupported: supportsVoice("wifi_calling")
  // Credentials are handled only in the user-opened SIM page. A provider
  // cannot select a socket by writing a path to its status file.
  readonly property bool simControls: modem && caps.sim_pin === true && (simInPhone || !!profile.sim_socket) &&
    (s.sim_lock === "pin" || s.sim_lock === "puk" ||
     (s.sim_lock === "ready" && typeof s.sim_pin_enabled === "boolean"))
  // Phone has a page for the PIN in its settings, and its launcher says so.
  // Then this panel only points there while the card is locked.
  WatchedFile { id: phoneApp; path: "/usr/share/applications/phone.desktop" }
  readonly property bool tablet: profile.tablet === true || Devices.tabletPackage
  readonly property bool simInPhone: !tablet && /^Exec=phone --sim$/m.test(phoneApp.text)
  readonly property bool simEntry: simControls && (!simInPhone || waitingForSim)
  readonly property string simState: {
    if (!modem || caps.sim_pin !== true || s.sim_lock === "ready") return ""
    return ["absent", "initializing", "pin", "puk", "blocked", "other"].includes(s.sim_lock)
      ? s.sim_lock : "unknown"
  }
  readonly property bool waitingForSim: simState !== ""
  readonly property bool registered: modem && !waitingForSim && s.registered === true
  readonly property bool connected: dataSupported && modem && !waitingForSim && s.data === true
  // On 2G a call through the modem takes the place of mobile data. A call over
  // Wi-Fi does not.
  readonly property bool dataPaused: registered && requested && s.rat === "2G"
    && (s.call || "idle") !== "idle" && !s.ims_call
  readonly property bool imsSupported: volteSupported || wifiCallingSupported
  readonly property bool voiceBusy: s.ims_stopping === true || (s.call || "idle") !== "idle"
  readonly property bool volteOn: volteSupported && s.ims_volte === true
  readonly property bool wifiCallingOn: wifiCallingSupported && s.ims_wifi === true
  property string imsWaiting: ""
  onVolteOnChanged: if (imsWaiting === "volte") imsWaiting = ""
  onWifiCallingOnChanged: if (imsWaiting === "wifi") imsWaiting = ""
  Timer { interval: 7000; running: root.imsWaiting !== ""; onTriggered: root.imsWaiting = "" }
  readonly property bool controlsReady: service && hardware && !voiceBusy
    && busy === "" && pending === "" && imsWaiting === ""
  // Turning off an existing preference remains possible before inserting
  // a new SIM. Never arm a new connection on a locked or absent card.
  readonly property bool canChange: dataSupported && controlsReady && (!waitingForSim || requested)
  readonly property bool canSetRadio: controlsReady && !waitingForSim
  function canSetIms(key) {
    if (!controlsReady || !imsSupported) return false
    if (key === "volte") return volteSupported && (!waitingForSim || volteOn)
    return key === "wifi" && wifiCallingSupported && (!waitingForSim || wifiCallingOn)
  }
  function toggleIms(key) {
    if (!canSetIms(key)) return
    imsWaiting = key
    const checked = key === "volte" ? volteOn : wifiCallingOn
    send(["ims", key, checked ? "off" : "on"])
  }
  readonly property bool onLte: registered && rat === "4G"
  function voiceText(key, lastCidConflict) {
    if (waitingForSim) return t("sim." + simState)
    const access = key === "volte" ? "volte" : "wificalling"
    if (s.ims_stopping && (s.ims === access || s.ims_pending === access)) return t("busy.closing")
    if (imsWaiting === key) return t("imsSaving")
    if (s.ims_call === access) return t("imsInCall")
    if (s.ims === access) return t("imsReady")
    if (s.ims_pending === access) return t("busy.connecting")
    if (!(key === "volte" ? volteOn : wifiCallingOn)) return t("off")
    if (Array.isArray(s.ims_blocked) && s.ims_blocked.includes(access)) return t("imsRejected")
    if (key === "wifi") return t("imsWifiWait")
    if (s.ims === "wificalling") return t("imsStandby")
    if (!onLte) return t("imsLteWait")
    return t(lastCidConflict ? "imsCidConflict" : "imsNotRegistered")
  }
  readonly property bool requested: dataSupported && (typeof s.data_wanted === "boolean" ? s.data_wanted : connected)
  onDataSupportedChanged: if (!dataSupported) pending = ""
  // The service publishes English text with a code ("busy_code", "error_code")
  // and its parameters; the catalogs translate it as "busy.<code>" or
  // "error.<code>", and uncoded text is shown as the service wrote it.
  function message(prefix, text, code, args) {
    if (typeof text !== "string" || text === "") return ""
    if (typeof code !== "string" || code === "" || code === "unexpected") return text
    let out = strings.t(prefix + code, text)
    if (Array.isArray(args))
      for (let i = 0; i < args.length; i++) out = out.split("%" + (i + 1)).join(String(args[i]))
    return out
  }
  readonly property string busy: root.message("busy.", s.busy, s.busy_code, s.busy_arg).slice(0, 60)
  readonly property string error: root.message("error.", s.error, s.error_code, s.error_arg).slice(0, 160)
  readonly property string rat: !waitingForSim && ["2G", "3G", "4G"].indexOf(s.rat) >= 0 ? s.rat : ""
  readonly property int bars: waitingForSim ? 0 : Math.max(0, Math.min(4, Number(s.bars) || 0))
  readonly property int strength: waitingForSim ? 0 : Math.max(0, Math.min(100, Number(s.signal) || 0))
  readonly property string maximumTechnology: {
    if (["2g", "3g", "4g", "custom"].indexOf(s.max) >= 0) return s.max
    if (typeof s.lte !== "boolean" || typeof s.umts !== "boolean") return ""
    return s.lte ? (s.umts ? "4g" : "custom") : (s.umts ? "3g" : "2g")
  }
  readonly property string radioNote: {
    if (!networks.includes(maximumTechnology)) return t("customLimit")
    if (modeKey === "2g,3g,4g" || modeKey === "2g,3g" || maximumTechnology === "2g")
      return t("limit" + maximumTechnology)
    return t("limitSelected").arg(maximumTechnology.toUpperCase())
  }
  readonly property string radioError: root.message("error.", s.radio_error, s.radio_error_code, s.radio_error_arg).slice(0, 160)
  // Optimistic: a pending command shows the state it asks for.
  property string pending: ""
  readonly property bool dataOn: pending === "on" ? true : pending === "off" ? false : requested
  onRequestedChanged: pending = ""
  onSimStateChanged: {
    pending = ""
    imsWaiting = ""
  }
  onBusyChanged: if (busy === "") pending = ""
  onHardwareChanged: {
    if (!hardware) {
      pending = ""
      imsWaiting = ""
    }
  }
  onErrorChanged: if (error !== "") pending = ""
  // A command the service finished between two reads leaves no busy state
  // behind: drop the optimistic state once the service is idle.
  Timer { interval: 15000; running: root.pending !== "" && root.busy === ""; onTriggered: root.pending = "" }

  readonly property string barsGlyph: ["󰢿", "󰢼", "󰢽", "󰢾", "󰣺"][bars]
  // The bar's glyph: shown while the modem is up, or when it has failed.
  readonly property string icon: registered ? barsGlyph : modem || modemFailed ? "󰞃" : ""
  readonly property string barLabel: modem && connected ? rat : ""
  readonly property string tileGlyph: !modem || waitingForSim ? "󰞃" : (rat === "4G" ? "󰜔" : rat === "3G" ? "󰜓" : rat === "2G" ? "󰜒" : barsGlyph)

  readonly property string statusText: {
    if (!service) return root.t("noService")
    if (hardware && modemState === "dead") return root.t("error.modem_dead")
    if (busy !== "") return busy
    if (hardware && modemState === "silent") return root.t("error.modem_silent")
    if (hardware && modemState === "restarting") return root.t("busy.restarting_modem")
    if (waitingForSim) return root.t("sim." + simState)
    if (error !== "") return error
    if (!hardware) return root.t("noModem")
    if (modemState === "starting") return root.t("busy.starting")
    if (!modem) return root.t("modemOff")
    if (!registered) return root.t("searching")
    if (!dataSupported) return root.t("noData")
    if (dataPaused) return root.t("callPause")
    if (!connected) return root.t("off")
    if (s.reachable === false) return root.t("unresponsive")
    if (s.reachable !== true) return root.t("unverified")
    return rat !== "" ? root.t("connectedRat").arg(rat) : root.t("connected")
  }

  function send(args) {
    if (hardware && profile.command) Quickshell.execDetached([profile.command].concat(args))
  }
  function toggleData() {
    if (!canChange) return
    root.pending = requested ? "off" : "on"
    send(["data", requested ? "off" : "on"])
  }
  function setMaximumTechnology(mode) {
    if (!canSetRadio || !networks.includes(mode)) return
    if (mode !== maximumTechnology || radioError !== "") send(["max", mode])
  }
}
