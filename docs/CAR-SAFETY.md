# What our code can change on the car

Audit of 2026-12-07 (user, after the installer's slot cleanup ran `rm -rf <slot>/.` and `rm -rf <slot>/..` on the
car: it removed the slot it had just written). Every delete, move, process stop and write outside our own folders
that the code at this commit can do on the head unit, from reading the sources (`grep` for `rm`, `mv`, `unlink`,
`rename`, `rmdir`, `slay`, `kill`, `ln`, `pathmgr_symlink`, `system`, file opens for writing). Keep it current when
such code changes.

Our places:
- the package folder `/var/opt/hmi/data/rw/NbtAndroidAutoRT` (settings, slots, CarPlay pairing, logs);
- the plugin folder `/var/opt/hmi/data/rw/Plugins/NbtAndroidAuto` (the loader and its manifest);
- RAM: `/fs/ram3/nbt-*` and the runtime folder `/fs/ram3/nbt-aa-native` (gone at every restart).

## Deletes and moves

All of them name fixed files or folders in our places, except the four that work from a listing (marked).

| Who | What |
|---|---|
| installer: install | the slot's `.tmp` files after a failed read-back; `plugin.new` / `plugin.old` (its staging, in the package folder) and the plugin folder swapped by two renames; **files in the slot that the package does not have (from a listing: since patch 77 without `.` and `..`)**; the slot's mark and `proven`; in the package folder the old layout's program files by their names from the package, `disabled`, `gateway`; the running slot's mark (`/fs/ram3/nbt-aa-slot/unproven`) |
| installer: uninstall | the loader's RAM link and info (`/fs/ram3/nbt-aa-slot`, `nbt-aa-slot-info`), then **the two folders** (by design: Uninstall removes what it installed, settings and pairing included) |
| boot.sh | flag and mode files in the runtime folder and the package folder (`a2i-shim.trying`); `logs.prev`, then `logs` renamed to `logs.prev`; `/fs/ram3/nbt-aa-logging`; its copies of `nbt_wifi`, `nbt_iapgate` and `wifi.sock` in the runtime folder |
| restart.sh | the picture mode files in the package folder (after `cd` into it, the script stops if that fails); **snapshots beyond the newest 5 (from the glob `snapshots/restart-*.txt`)**; `service.lock` |
| native_service | its runtime files and FIFOs (relative names, its folder is `/fs/ram3/nbt-aa-native`), `/fs/ram3/nbt-aa-*` state files; **logs over their limit (`log_limit`: once half of `/fs/ram3` is used, 6 MB in its folder and 2 MB for `/fs/ram3/nbt-*.log`; 10 MB in the persistent `logs`): the biggest is shortened; only files with `.log` in the name** |
| plugin (in HmiMain3D) | settings files (fixed names) on a tick or "Reset values", `climate-log.trying` in the package folder (written before the climate's car data is asked for, removed 20 s later, at an orderly end or when "Log the car's climate messages" is unticked), and nbt_wifi's `wifi.ap` when wireless or the head unit's own Wi-Fi is switched off; the slot file and a slot's mark; `/fs/ram3/nbt-aa-*` request and state files; writes `logs/climate-cds.log` in the package folder (only with `climate-log`, 256 KB at most) |
| nbt_wifi (local wireless mode) | its socket `/fs/ram3/nbt-aa-native/wifi.sock` (a stale one at its start); writes `wifi.psk` (a made passphrase) and `wifi.ap` (its network, when it changed) in the package folder through `.tmp` + rename |
| nbt_knob, nbt_decoder, nbt_carplay, oneplus_native, decode_runner, nbt_reset | `/fs/ram3/nbt-*` files by name; nbt_knob also `panel-at-start`, `decoder.panelsize`, `decoder.panelpage2`, `decoder.altoverlay` in the package folder (the cluster's overlay menu), and with `climate-log` writes `logs/climate.log` there (256 KB at most) and `/fs/ram3/nbt-aa-climate` (through `.new` + rename, removed when the option goes off and at its start); at a press of "Diagnostic read test" it removes `/fs/ram3/nbt-aa-diagread-press` and writes `/fs/ram3/nbt-aa-diagread` (`.new` + rename; both removed at its start) and `logs/diag-read.log` in the package folder (64 KB at most); nbt_reset the running slot's mark |
| nbt_cryptotest ("Encryption speed test", only at a press) | writes `/fs/ram3/nbt-aa-cryptotest` (`.new` + rename) and `nbt-aa-cryptotest.lock` beside it; appends to `logs/crypto-test.log` in the package folder, nothing more once it has 64 KB. No device, no other process |
| accessory_window `--selftest` | its own fixture folder in `/tmp` (only that test mode) |

The installer itself refuses, before sending, any command that changes files outside our places, has `.` or `..`
in a path, a wildcard or a variable, a relative path without a `cd` into our places (a `cd` holds only for what
follows it with `&&`), or stops a program not ours; also any program it does not run itself, a command
substitution, and a shell operator it does not follow, quoted ones included
(`refused()` in `installer/nbt_aa_installer.py`; `installer/test_installer_guard.py`, also in CI). `--dry-run`
(`build_all.py --install --dry-run`, `nbt_aa_installer.py --cli install --dry-run`) sends only commands that read
and prints the others.

## Processes stopped

| Who | Which |
|---|---|
| native_service | its own children (each in its own process group: SIGTERM, SIGKILL after 5 s) |
| native_service (Android Auto, old hardware video path) | `NmeCmdLine` by name: our copy of BMW's player started by decode_runner; the stock player does not run `NmeCmdLine` (it goes through mme / io-media-cinemo), but `slay` by name would also end one of BMW's if it ran |
| decode_runner | its own child |
| restart.sh, installer uninstall | `native_service`; boot.sh and uninstall `nbt_cluster` (ours) |
| boot.sh | `nbt_wifi`, `nbt_iapgate`, `nbt_btlink` (ours, by name: those a killed native_service left), and with a stale `service.lock` also the service's other programs (ours) |
| **nbt_carplay** (`cp_usb.c`, `end_ipod_handlers`) | **the car's own iPod handler of the connected iPhone**: processes whose command line has `-dipod` and the iPhone's `busno=` / `devno=`, SIGTERM, SIGKILL after 3 s; only when the iPhone was plugged in before and those handlers hold its USB interfaces, so CarPlay can use them. The one stock process our code stops |

Never: natp, io-nme, HmiMain3D, WalServer or any other stock process (docs/DEVELOPMENT.md, safety rules).

**nbt_btlink** (the same mode) registers two services with the car's Bluetooth stack (memory only, taken back when it
ends; the car's own registrations are not touched) and opens links to phones ticked for wireless only. It never closes the
stack (`BSS_GAP_Close`).

**nbt_iapgate** (local wireless mode, docs/WIRELESS-LOCAL-WIFI.md) stops no process but **refuses stock processes the
iPhone's Bluetooth iAP channel**: registered in front of `/dev/IAP1` (process manager, memory only), it answers an open
from any process other than nbt_carplay with EACCES (BMW's iPod driver, `io-fs-media`, then does not get the iPhone
over Bluetooth; car 2026-12-15); processes whose name cannot be read are let through. It runs only while the USB Wi-Fi stick is the mode;
stopped (or killed), `/dev/IAP1` is BMW's alone again.

**nbt_wifi**, only with "Wi-Fi: idle phone gives way (test)" ticked (`wifi.handover`, off by default), **disconnects a phone from
our own access point** (a deauthentication): one that had no session for 45 s, when another one was refused and asks again;
it is refused for 30 s then. A phone with a running session is never put off, and other networks are not touched. Without the
tick a connected phone keeps the place until it leaves or is silent.

**nbt_wifi**, only with "Wi-Fi: encryption in the stick (test)" ticked (`wifi.hwcrypto`, off by default) and an RTL8821AU stick,
lets the stick's chip encrypt and decrypt the phone's frames. For that it writes **the USB stick's own registers only** (its
security settings and its key memory, in the stick's RAM: gone when it loses its power); nothing on the car's buses, nothing
in the head unit. The key is taken out when the phone leaves and when nbt_wifi stops. If the chip does not do it right,
nbt_wifi goes back to software by itself (docs/WIRELESS-LOCAL-WIFI.md). Not tried in a car yet.

## Outside our places

| Who | What |
|---|---|
| boot.sh (Maintain Bluetooth on only) | `ln -sP` of our shim as `/opt/speech/lib/liba2i_client.so`: a process manager link, in memory until the next restart; the file on flash is not touched |
| aa_loader (in HmiMain3D) | the link `/fs/ram3/nbt-aa-slot` to the running slot (process manager, memory) |
| nbt_reset (Reboot) | UDS 11 01 (reset) to the head unit's own diagnostic server |
| nbt_knob (only with Suggested Appearance "Automatic (Light Sensor)" chosen) | up to three MOST requests after its start, 10 s apart, until the car's value is known: Get of the day / night function (C31) of the Vehicle function block (05/00), at the address the MOST server's registry gives. A read: no registration, nothing set. With any other choice none is sent |
| nbt_knob (only with "AA phone as car telephone (test)" ticked, `aa-call-link`, and "Car Bluetooth for AA calls" not unticked) | requests over MOST to the car's own units, in a wireless Android Auto session from 10 s on: two Gets of the telephone's connection status (50/01 and 50/02, 700), and if no phone is the car's telephone, BTDConnectAs (54/00, C11, profile 1) for the session's own phone: at most five, 15 s apart, the status asked again before each. It changes which phone is the car's telephone. Not during a call or another Bluetooth request, not for a phone whose telephone is unticked in iDrive or that iDrive just disconnected. Without the tick (the default) none is sent |
| nbt_knob ("Diagnostic read test", only at a press) | one identification read to the engine control unit over MOST, see [Diagnostic requests](#diagnostic-requests) |
| nbt_hwvideo (old hardware video path) | commands to the display manager device (`/dev/DisplayManager:0`), no file |

## Diagnostic requests

"Diagnostic read test (engine unit)" (Developer Options > Cluster and car tests) is the first code here that sends a diagnostic
request on the car's bus to another control unit. **Its format is not confirmed on a car yet** (it was read in another project,
see [WORKFLOW.md](WORKFLOW.md#diagnostic-read-test)).

- What it sends, whole: one MOST message, FBlock 06 instance F0 function 050 operation 0, to the device the MOST registry lists
  for 06F0, data `63 F0 31 01 0F 0B 12 00 03 22 F1 50`: the gateway's routine 0F0B is started to pass the UDS request `22 F1 50`
  (read the identification record) on to the engine control unit, address 12. To the gateway it is a "start routine" (31 01);
  to the engine unit it is a read.
- What it never sends: a clear, a write, a session change, another service, another unit, a second try. The twelve bytes are
  one constant (`kRequest`, `src/android_auto/knob/diag_read.hpp`); the request file carries only the time of the press, no
  setting or environment variable is read, and `test_diag_read_host.cpp` compares the message byte by byte.
- When: once per press of the button, never at a start and never by itself. The plugin lets a press through only while the car's
  speed is known and 0 and 10 s after the last one; nbt_knob again refuses a second one within 10 s, one older than 3 s, and
  one left from before its start. A program that writes `/fs/ram3/nbt-aa-diagread-press` itself goes around the plugin's speed
  check, not around the rest.
- For the answer nothing is registered: no route, no device control, no notification.
