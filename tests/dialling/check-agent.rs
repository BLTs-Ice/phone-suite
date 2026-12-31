//! Use a private D-Bus, an empty home and our own modem socket. Never contact a network.
use std::{
    env, fs,
    io::{BufRead, BufReader, Write},
    os::unix::net::{UnixListener, UnixStream},
    path::PathBuf,
    process::{Child, Command, Stdio},
    sync::atomic::{AtomicBool, Ordering},
    thread,
    time::{Duration, Instant},
};

struct Agent(Child);
impl Drop for Agent {
    fn drop(&mut self) {
        let _ = self.0.kill();
        let _ = self.0.wait();
    }
}
fn line(socket: &UnixListener) -> (UnixStream, String) {
    let end = Instant::now() + Duration::from_secs(7);
    let (mut conn, _) = loop {
        match socket.accept() {
            Ok(pair) => break pair,
            Err(e) if e.kind() == std::io::ErrorKind::WouldBlock && Instant::now() < end => {
                thread::sleep(Duration::from_millis(1))
            }
            Err(e) => panic!("Missing test modem connection {e}"),
        }
    };
    conn.set_read_timeout(Some(Duration::from_secs(3))).unwrap();
    let mut line = String::new();
    BufReader::new(&mut conn).read_line(&mut line).unwrap();
    (conn, line.trim_end().to_owned())
}
fn bus() -> Command {
    let mut c = Command::new("busctl");
    c.args(["--user", "--timeout=4", "call"]);
    c
}
fn phone(method: &str) -> Command {
    let mut c = bus();
    c.args([
        "org.omarchy.Phone",
        "/org/omarchy/Phone",
        "org.omarchy.Phone",
        method,
    ]);
    c
}
fn wait_radio(needle: &str) {
    let deadline = Instant::now() + Duration::from_secs(4);
    loop {
        let radio = phone("RadioState").output().unwrap();
        assert!(radio.status.success());
        let state = String::from_utf8_lossy(&radio.stdout).replace("\\\"", "\"");
        assert!(!state.contains("home_country"));
        if state.contains(needle) {
            break;
        }
        assert!(Instant::now() < deadline, "Waiting for {needle} in {state}");
    }
}
fn status(events: &mut UnixStream, value: &str) {
    // The modem and D-Bus have independent queues. Flip an observable capability
    // after the SIM update and wait until the agent has consumed both messages.
    static SMS: AtomicBool = AtomicBool::new(false);
    let sms = SMS.fetch_xor(true, Ordering::Relaxed);
    let cap = if value.is_empty() {
        String::new()
    } else {
        format!(",\"national_dialing\":{value}")
    };
    writeln!(events,r#"{{"event":"status","status":{{"modem_state":"ready","capabilities":{{"calls":true,"sms":{sms}{cap}}}}}}}"#).unwrap();
    wait_radio(&format!(r#""sms":{sms}"#));
}
fn sim(events: &mut UnixStream, id: &str) {
    writeln!(
        events,
        r#"{{"event":"sim","kind":"snapshot","state":"ready","home_country":"{id}"}}"#
    )
    .unwrap();
}
fn main() {
    let args = env::args().collect::<Vec<_>>();
    let extended = args.get(3).map(PathBuf::from);
    let assist = match args[2].as_str() {
        "full" => true,
        "plain" => false,
        _ => panic!("Expected full or plain"),
    };
    let home = PathBuf::from(env::var_os("HOME").unwrap());
    let path = home.join("provider.sock");
    assert!(env::var_os("DBUS_SESSION_BUS_ADDRESS").is_some());
    let socket = UnixListener::bind(&path).unwrap();
    socket.set_nonblocking(true).unwrap();
    let config = home.join("modem.json");
    fs::write(&config, format!(r#"{{"control":"{}"}}"#, path.display())).unwrap();
    let agent = Agent(
        Command::new(&args[1])
            .arg("agent")
            .env("PHONE_MODEM_CONFIG", config)
            .env("PHONE_STORE", home.join("calls.sqlite"))
            .env("CONTACTS_DIR", home.join("contacts"))
            .env_remove("PHONE_CELLULAR_SOCKET")
            .env_remove("PHONE_SPOOL")
            .stdin(Stdio::null())
            .spawn()
            .unwrap(),
    );
    let (mut events, subscription) = line(&socket);
    assert_eq!(subscription, "events all");
    let pid = bus()
        .args([
            "org.freedesktop.DBus",
            "/org/freedesktop/DBus",
            "org.freedesktop.DBus",
            "GetConnectionUnixProcessID",
            "s",
            "org.omarchy.Phone",
        ])
        .output()
        .unwrap();
    assert!(pid.status.success());
    assert_eq!(
        String::from_utf8_lossy(&pid.stdout).trim(),
        format!("u {}", agent.0.id())
    );
    writeln!(events, "ok").unwrap();
    status(&mut events, "true");
    sim(&mut events, "DE");
    writeln!(events, "{{\"event\":\"ready\"}}").unwrap();
    let mut passed = 0;
    let mut bad = 0;
    let mut dial = |raw: &str, want: &str, why: &str| {
        let request = phone("Dial")
            .args(["s", raw])
            .stdout(Stdio::null())
            .stderr(Stdio::piped())
            .spawn()
            .unwrap();
        let (mut reply, command) = line(&socket);
        // Refuse after capturing the command so the agent immediately clears its call guard.
        reply
            .write_all(
                b"{\"ok\":false,\"code\":\"dial_failed\",\"message\":\"synthetic provider\"}\n",
            )
            .unwrap();
        drop(reply);
        let result = request.wait_with_output().unwrap();
        assert!(!result.status.success());
        let actual = command.strip_prefix("json dial ").unwrap();
        if actual == want {
            passed += 1;
        } else {
            bad += 1;
            if bad < 25 {
                eprintln!("Wrong destination {why} {raw} expected {want} received {actual}");
            }
        }
    };
    for (flag, name) in [
        ("true", "managed"),
        ("", "legacy"),
        ("null", "null"),
        ("\"false\"", "malformed"),
        ("false", "external"),
    ] {
        sim(&mut events, "DE");
        status(&mut events, flag);
        for (raw, compact, converted) in [
            ("0171 1234567", "01711234567", "+491711234567"),
            ("030 123456", "030123456", "+4930123456"),
            ("+49 171 1234567", "+491711234567", "+491711234567"),
            ("0049 30 123456", "004930123456", "004930123456"),
            ("*100#", "*100#", "*100#"),
            ("112", "112", "112"),
            ("911", "911", "911"),
            ("12", "12", "12"),
        ] {
            dial(
                raw,
                if assist && flag == "false" {
                    converted
                } else {
                    compact
                },
                name,
            );
        }
    }
    status(&mut events, "false");
    for (country, input, expected) in [
        ("fr", "0612345678", "+33612345678"),
        ("TR", "5015550123", "+905015550123"),
        ("US", "5015550123", "+15015550123"),
        ("US", "15015550123", "+15015550123"),
        ("US", "0114930123456", "0114930123456"),
        ("DE", "0123", "0123"),
        ("IT", "0212345678", "+390212345678"),
        ("ZZ", "01711234567", "01711234567"),
        ("USA", "2025550123", "2025550123"),
        ("", "01711234567", "01711234567"),
    ] {
        sim(&mut events, country);
        status(&mut events, "false");
        dial(input, if assist { expected } else { input }, country);
    }
    sim(&mut events, "DE");
    writeln!(events, r#"{{"event":"sim","kind":"refresh"}}"#).unwrap();
    status(&mut events, "false");
    dial("01711234567", "01711234567", "SIM refresh");
    sim(&mut events, "DE");
    writeln!(
        events,
        r#"{{"event":"sim","kind":"state","state":"ready"}}"#
    )
    .unwrap();
    status(&mut events, "false");
    dial("01711234567", "01711234567", "missing SIM country");
    sim(&mut events, "DE");
    status(&mut events, "true");
    dial("01711234567", "01711234567", "provider regained control");
    let radio = phone("RadioState").output().unwrap();
    let state = String::from_utf8_lossy(&radio.stdout);
    assert!(radio.status.success() && !state.contains("home_country") && !state.contains("DE"));
    status(&mut events, "false");
    sim(&mut events, "DE");
    writeln!(
        events,
        r#"{{"event":"status","status":{{"modem_state":"silent"}}}}"#
    )
    .unwrap();
    wait_radio(r#""modem":"silent""#);
    dial("01711234567", "01711234567", "missing capabilities");
    status(&mut events, "false");
    sim(&mut events, "DE");
    drop(events);
    let (mut events, subscription) = line(&socket);
    assert_eq!(subscription, "events all");
    writeln!(events, "ok").unwrap();
    status(&mut events, "false");
    writeln!(events, r#"{{"event":"ready"}}"#).unwrap();
    dial(
        "01711234567",
        "01711234567",
        "reconnect without SIM country",
    );
    writeln!(
        events,
        r#"{{"event":"sim","kind":"state","state":"ready","home_country":"DE"}}"#
    )
    .unwrap();
    status(&mut events, "false");
    dial(
        "01711234567",
        if assist {
            "+491711234567"
        } else {
            "01711234567"
        },
        "new card on the same link",
    );
    drop(events);
    let (mut events, subscription) = line(&socket);
    assert_eq!(subscription, "events all");
    writeln!(events, "ok").unwrap();
    sim(&mut events, "DE");
    writeln!(events, r#"{{"event":"ready"}}"#).unwrap();
    wait_radio(r#""sim":"ready""#);
    dial(
        "01711234567",
        "01711234567",
        "reconnect without capabilities",
    );
    if extended.is_none() {
        for _ in 0..128 {
            for (region, digits, destination) in [
                ("MU", "8001234567", "8001234567"),
                ("MV", "8001234567", "+9608001234567"),
                ("TR", "5015550123", "+905015550123"),
                ("US", "5015550123", "+15015550123"),
            ] {
                sim(&mut events, region);
                status(&mut events, "false");
                dial(digits, if assist { destination } else { digits }, region);
            }
        }
        println!("Agent checked 512 consecutive SIM changes in MU, MV, TR and US");
    }
    if let Some(dir) = extended {
        let data = fs::read_to_string(dir.join("plans.tsv")).unwrap();
        for flag in ["true", "false"] {
            status(&mut events, flag);
            let mut n = 0;
            for row in data.lines() {
                let v = row.split('\t').collect::<Vec<_>>();
                if v[0] == "001" || !matches!(v[3], "mobile" | "fixedLine") {
                    continue;
                }
                sim(&mut events, v[0]);
                status(&mut events, flag);
                dial(
                    v[5],
                    if flag == "false" && assist {
                        v[4]
                    } else {
                        v[5]
                    },
                    v[0],
                );
                dial(v[4], v[4], v[0]);
                n += 2;
            }
            assert_eq!(n, 978);
            println!("Agent national_dialing={flag} checked {n} subscriber requests");
        }
        let mut regional = 0;
        let mut global = 0;
        for row in data.lines() {
            let v = row.split('\t').collect::<Vec<_>>();
            if v[0] == "001" {
                dial(v[4], v[4], "global service");
                global += 1;
            } else if !matches!(v[3], "mobile" | "fixedLine") {
                sim(&mut events, v[0]);
                status(&mut events, "false");
                dial(v[5], if assist { v[4] } else { v[5] }, v[0]);
                dial(v[4], v[4], v[0]);
                regional += 2;
            }
        }
        assert_eq!((regional, global), (1278, 12));
        println!("Agent checked {regional} other geographic and {global} global service requests");
        for name in ["short", "idd"] {
            let mut n = 0;
            for row in fs::read_to_string(dir.join(format!("{name}.tsv")))
                .unwrap()
                .lines()
            {
                let v = row.split('\t').collect::<Vec<_>>();
                sim(&mut events, v[0]);
                status(&mut events, "false");
                dial(v[2], v[2], v[0]);
                n += 1;
            }
            println!("Agent checked {n} {name} requests");
            assert_eq!(n, if name == "short" { 1064 } else { 245 });
        }
    }
    println!("{} passed {passed}, mismatched {bad}", args[2]);
    assert_eq!(bad, 0);
}
