# Everyday workflow (Windows)

The commands used to build, install and debug this fork from a Windows laptop on the ENET cable. Run them in `cmd` in
the repository folder.

## SSH shortcut

Set this once per `cmd` window; every car command below starts with `%CAR%`:

```
set CAR=ssh -oHostKeyAlgorithms=+ssh-rsa -oPubkeyAcceptedAlgorithms=+ssh-rsa -oMACs=+hmac-sha1 -oPreferredAuthentications=password,keyboard-interactive -oPubkeyAuthentication=no -oIdentitiesOnly=yes root@169.254.199.99
```

The default root password is `ts&SK412`. SSH has to be enabled once first: see
[Requirements](../README.md#requirements-before-you-start) or the free serial method in
[SSH-ACCESS-SERIAL.md](SSH-ACCESS-SERIAL.md).

The head unit's shell has no `head`: use `sed 3q` instead (`tail` exists). Its `grep` has no `-A` / `-B`.

## Apply a patch, build, install

1. Apply a patch (made with `git format-patch`):
```
git am "%USERPROFILE%\Downloads\<patch file>.patch"
```

2. Build, install on the car and reboot the head unit, in one go (takes the root password from `local\password.txt`,
   first line; then runs by itself: builds with the QNX SDP 6.5.0 toolchain, makes the
   payload with the PEM files in `local\pem`, installs it, reboots with `nbt_reset`):
```
python scripts\build_all.py --install
```
Files already on the head unit with the same content are not written again (`same` in the output). To write
everything anyway, add `--force`; another head unit address: `--car <ip>`. It installs into the slot that is not
running (2026-12-06), so the version before stays as the fallback; to keep a trusted version in one slot and test in
the other, install with the installer's `--slot b` (Settings > System > About in iDrive shows and switches the slots).

Separately: `python scripts\build_all.py` only builds; `python installer\nbt_aa_installer.py --cli install` installs
the last payload; `python installer\nbt_aa_installer.py --cli reboot` reboots. Or on the car: ConnectedDrive → CarPlay /
Android Auto → **Restart system**.

Undo the last patch before it is pushed: `git reset --hard HEAD~1`. Undo a pushed commit: `git revert <commit>`.

## Logs on the car

The logs live in RAM (`/fs/ram3`): a reboot clears them, so read them before rebooting. What survives a restart:
- `/var/opt/hmi/data/rw/NbtAndroidAutoRT/logs` (this start) and `logs.prev` (the start before; the next start deletes
  it): copies taken whenever the service's state changes, and with System > Developer Options > Logging > Enable persistent logging the
  session programs' logs themselves (`carplay-N.log`, `nbt_decoder-N.log`, `capture-N.log`, ...) and native.log;
- `/var/dump`: the head unit's own crash files (a crashed program's `.core`, `sloginfo_<program>.txt` = the whole
  system log at that moment, the watchdog's `wd_err_x86_<pid>.log`), e.g. after a restart:
```
%CAR% "ls -l /var/dump"
```
```
%CAR% "cd /var/opt/hmi/data/rw/NbtAndroidAutoRT/logs.prev && for f in *; do echo === $f; cat $f; done" > prev.txt
```

| What | Command |
| --- | --- |
| Service state and session number | `%CAR% "cat /fs/ram3/nbt-aa-state"` |
| HMI plugin (page focus, show requests, parking assistant) | `%CAR% "tail -30 /fs/ram3/nbt-aa-plugin.log"` |
| Controller, steering wheel, audio source | `%CAR% "tail -30 /fs/ram3/nbt-aa-native/knob.log"` |
| Session logs, newest first (persistent logging: in `NbtAndroidAutoRT/logs`) | `%CAR% "ls -lt /fs/ram3/nbt-aa-native/capture-*.log"` |
| How sessions ended | `%CAR% "grep -h -e AA_USB -e 'No data' -e 'closed socket' /fs/ram3/nbt-aa-native/capture-*.log"` |
| System log | `%CAR% "sloginfo \| tail -40"` |

## CPU load

CPU use per adaptive partition (QNX APS) over the last 0.1 s, 1 s and 10 s:

```
%CAR% "aps show -v"
```

It groups processes, it does not name them: the HMI and everything this project starts (spawned from the HMI plugin) run
in `interaction`, system services such as `io-nme` (the decoder) most likely in `System`. Compare the **Total** of the
10 s column, taken in the same situation (same screen, video running, phone connected for a minute), for example with the
hardware decoder on and off.

### Measure performance

By program: System > Developer Options > Status > Performance > **Measure performance**, then drive or stand with the
phone's picture on the screen. The page shows the last 60 s with the picture. The log is `/fs/ram3/nbt-aa-native/perf.log`
(persistent logging: in `NbtAndroidAutoRT/logs`), "Save diagnostic logs" takes it. One line sums up 30 s:

```
up=110 case=picture secs=30 all=50.0 idle=50.0 ours=60.0 session=10.0 decoder=10.0 ... map=10.0 nav=10.0 idrive=10.0 thread=5.0 tid=1 dry=2 cut=0 free=212
```

| Column | What |
| --- | --- |
| `up` | seconds since the head unit started |
| `case` | `picture`: the phone's picture was on the screen; `other`: it was not; `changed`: nothing counted. 30 s with both are two lines |
| `secs` | seconds counted. A 5 s step in which the screen changed counts for neither case |
| `all`, `idle` | % of the whole CPU |
| `ours` | our programs together, % of **one** CPU thread; the CPU has two, together 200 |
| `session`, `decoder`, `wifi`, `service`, `knob`, `cluster`, `perf` | the same for each: Android Auto's or CarPlay's session, nbt_decoder, nbt_wifi, native_service, nbt_knob, nbt_cluster and the measuring itself |
| `map`, `nav`, `idrive` | BMW's map, navigation and iDrive (our plugin runs in it), % of one CPU thread |
| `thread`, `tid` | the session's busiest thread |
| `pics`, `slow` | pictures shown per second; ms the slowest took to decode |
| `dry`, `cut`, `gap` | how often the phone's sound ran empty; sound frames dropped; ms, the longest between two sound packages |
| `lost`, `dropped`, `signal` | Wi-Fi stick: frames that never came, frames not sent on, dBm |
| `free` | MB of memory |

What is not known is left out (`gap` with CarPlay: only Android Auto's sound output measures it). The camera's picture over
the phone's still counts as `picture`.

## MOST trace

60 s of all MOST messages the head unit receives, then copied to the laptop:

```
%CAR% "cd /fs/ram3/nbt-aa-native && LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib ./nbt_knob --trace --seconds 60 --fifo /fs/ram3/nbt-trace-dummy.fifo > /fs/ram3/trace.txt 2>&1"
```
```
%CAR% "cat /fs/ram3/trace.txt" > trace.txt
```

`--filter 05` keeps only that function block (and everything to and from the copy's own device); `--fkt C31,222` with
`--trace` only these function ids, no exception; such a copy only listens, sends nothing and counts them at its end.

### The car's day / night messages

While the package folder has the file `daynight-log` (looked for once a second), the running nbt_knob notes three Status
messages of FBlock 05/00 (`src/android_auto/knob/daynight_log.hpp`): `C31` day / night change-over (1 day, 2 night, 0 no
change), `222` dimmer, `720` light status. The ids come from reading the car's programs; not seen on a car yet. It only
listens: nothing is sent and no notification asked for, so what the car sends nobody is not there either.

- `logs/daynight.log` in the package folder: a line per message, `<uptime s.mmm> <src>-><dst> 05/00 fkt=C31 op=C len=1: 02`;
  the same payload again within 2 s (each receiver gets its own copy) is left out. It ends at 256 KB; `logs` is turned over at
  each start of the head unit.
- `/fs/ram3/nbt-aa-daynight`: per message `C31 count=<n> age_at=<uptime s of the last> last=<hex>`, then `up=<uptime s when
  written>`; at most once a second, and only after a message.

### The car's climate messages

Developer Options > Cluster and car tests > "Log the car's climate messages" (off by default) is the file `climate-log` in
the package folder. Two programs log while it is there, both only listening: nothing is sent by this project's code. The
function ids, the names and the car data names come from reading the car's programs; neither they nor the layouts have
been seen on a car yet, so everything is logged as it comes and nothing is decoded.

- nbt_knob, every message of FBlock 71 its message tap sees (`src/android_auto/knob/climate_log.hpp`), any instance,
  function and operation; a message in several segments and the car's own send reports are left out, as for the day / night
  ones. `logs/climate.log`, a line per message: `<uptime s.mmm> <src>-><dst> 71/<inst> fkt=222 AirConditionDRStatus op=C
  len=3: 010203` (`op`: 0 Set, 1 Get, C Status, F Error; the first 48 bytes). The same message again within 2 s is left
  out; it ends at 256 KB.
- `/fs/ram3/nbt-aa-climate`: `climate msgs=<n> functions=<n> other=<n> age_at=<uptime s of the last> last=<its function>`,
  then a line per function heard (the 19 known ones and 13 more; `other` counts the messages of any further ones, which are
  still logged), then `up=`; at most once a second, and only after a message.
- the plugin, eleven car data (CDS) names (`src/idrive/climate_cds.hpp`: `climate.*`, `controls.defrostRear`,
  `sensors.temperatureInterior`). `logs/climate-cds.log`, a line per new value: `<uptime s.mmm> CDS climate.ACMode = '<text>'`;
  the same value again is left out, one name takes 20 KB at most in a start, the file ends at 256 KB. For such a name
  iDrive's own program may read the value from the climate control (its own request on the bus, a Get).
- The page shows the current values in three grey lines under the counts, as numbers as the car gives them (`-`: no value,
  an error answer or a text that cannot be read); what a number means is not known yet.
- The box works at once, both ways, within a second. The names stay asked for until the next start; unticked, their values
  are left out.
- `climate-log.trying` in the package folder is there from before the plugin asks for the names until 20 s after it. Found
  at a start, the last try did not finish: the names are not asked for, the plugin log and the page say so, and unticking
  and ticking the box tries again. A head unit switched off within these 20 s looks the same.

### Diagnostic read test

Developer Options > Cluster and car tests > "Diagnostic read test (engine unit)". It answers one question: does the engine
control unit answer a diagnostic read sent over MOST. What it sends, and why it cannot send anything else:
[CAR-SAFETY.md](CAR-SAFETY.md#diagnostic-requests). The format of request and answer was read in the public project
[myNBT-iD4-Apps](https://github.com/Kammelleon/myNBT-iD4-Apps) (`apps/fault-codes/reader`, commit 578e5c7, GPL-3.0-only; no
code of it is used here); **it is not confirmed on a car**.

How to run it: stand still, open the page, press the button once, read the two grey lines, then fetch `logs/diag-read.log` from
the package folder. The plugin asks for the read only while the car's speed (`driving.speedActual`) is known and 0; whether the
engine runs is not looked at. One press sends one request; for 10 s after it another press is refused.

| Grey line | Meaning |
|---|---|
| Not sent: the car's speed is not known / the car is moving | the guard in the plugin; nothing was asked for |
| Not sent: wait 10 s between two tests | a press too soon, or while a request was open |
| Waiting for nbt_knob, then No word from nbt_knob | the service does not run, or is busy; nbt_knob does not send a press older than 3 s |
| Not sent: no route to the gateway | the MOST registry lists no device for FBlock 06 instance F0 (or two), or the link is down |
| Not sent: the send failed | the MOST client refused it |
| Answer after ... ms | the unit's answer, under it its UDS bytes (`62 F1 50`, then the identification record, not decoded) |
| The gateway refused it, code XX | `7F 31 XX`: the tunnel's routine was refused, the unit was not asked |
| The engine unit refused it, code XX | `7F 22 XX` from the unit: the way there and back works |
| Sent, no answer within 2 s | nothing came to our device; the log's `seen` lines say whether something came for another one |
| Not ready, then no answer within 5 s | `7F .. 78` came (once 5 s more), then nothing |
| Answer not understood / Error from the gateway's MOST function | under it the first bytes as they came |

- `logs/diag-read.log`: the request, every message of FBlock 06 function 050 the message tap saw while the request was open
  (`seen`, the first 48 bytes; 16 per pass at most), and the outcome with all bytes. It ends at 64 KB; `logs` is turned over at
  each start of the head unit. The bytes identify the car's control unit: do not publish them.
- `/fs/ram3/nbt-aa-diagread`: `diag press=<ms> ignored=<ms> code=<n> took=<ms> len=<n> age_at=<uptime s> state=<word>
  answer=<hex>`, at each change. Removed, with a press left over, when nbt_knob starts.

### Encryption speed test

Developer Options > Cluster and car tests > "Encryption speed test". It answers one question: would a faster decryption save
the processor much in an Android Auto session? The button starts `nbt_cryptotest` from the slot. It runs for about 5 s below
iDrive's priority, on made-up data, and ends by itself. No phone is needed, and how Android Auto decrypts does not change.

Everything the phone sends is encrypted. The test measures AES-128 in GCM mode. That is two pieces of work, AES and a
multiplication (GHASH). The numbers are clock cycles per byte, less is faster:

| Name | What |
|---|---|
| today | Mbed TLS as Android Auto uses it now |
| table | Mbed TLS with its large table for the multiplication (4 KB a key instead of 256 bytes) |
| sse2 | the large table, the multiplication in SSE2 (`src/android_auto/cryptotest/ghash_sse2.c`) |
| aes | AES alone: a faster multiplication cannot get below this |

- Each version first has to decrypt test records correctly and to refuse a changed one. If one does not, the test says so and
  gives no numbers.
- The fastest of many runs counts, so other programs disturb little. A real session may be slower: its data comes fresh from
  USB or Wi-Fi, not from the processor's cache.
- `logs/crypto-test.log`: the date, the clock rate, cycles per byte and MB/s for records of 1024, 4096 and 16384 bytes. The
  row "sse2, table on 8" is the same with the table on an address that is not a multiple of 16, as a program may get it.
  Nothing more is written once the file has 64 KB; `logs` is turned over at each start of the head unit.
- `/fs/ram3/nbt-aa-cryptotest`: `crypto at=<uptime s> took=<ms> today=<n> table=<n> sse2=<n> aes=<n> state=<word>`, for
  records of 4096 bytes, cycles per byte times 10. The words: `running`, `done`, `wrong` (a version decrypted wrongly),
  `failed` (anything else).
- **Which cipher the phone picked** is in the session's log: `[TLS] cipher ...` in `/fs/ram3/nbt-aa-native/capture-N.log`.
  With CHACHA20-POLY1305, which every phone is offered first ("Android Auto encryption" below), only the log's row
  "chacha20-poly1305" applies to that phone: today's code for it, nothing faster is measured. The other numbers are for a phone
  that refused it, or for all with `aa-chacha20-off`; with an AES-256-GCM cipher only the AES part grows (14 rounds instead of 10).

### CPU load on purpose

Developer Options > Cluster and car tests > "CPU load 1 s" and "CPU load 5 s". They answer one question: does the sound stutter
when the processor is busy? The button starts `nbt_loadtest` from the slot: one thread per hardware thread (two on the NBT) that
only counts, at priority 10, the same as iDrive's threads and the session's and below the sound writers' 21. It ends by itself.

How to run it: car parked (P), a phone connected, music on. Press "CPU load 1 s" and listen, wait 10 s, press "CPU load 5 s" and
listen. Then lay `logs/load-test.log` beside the session's log.

It is started from iDrive's plugin, as `boot.sh` and with it Android Auto's and CarPlay's programs are, so it should count in the
same adaptive partition (`interaction`, see [CPU load](#cpu-load)). Started by hand over SSH it can be in another one, and then it
tests something else.

A press starts nothing while one of these does not hold; what is not known counts as not allowed:

| Grey line | Meaning |
|---|---|
| Only with the car standing / the car's speed is not known | `driving.speedActual` must be known and 0 |
| Only in P / the gear is not known | `driving.gear` must be 3. A manual gearbox always says 15, not known: no run there |
| Not with the parking assistant or a camera on / not known | `sensors.PDCStatus` must be 2, and no camera display open |
| Not during a call / whether a call is on is not known | the car's telephone or the iPhone; known only while the service runs |
| Not started: one is running, Wait 10 s between two runs | also after iDrive alone started again |
| First the 1 s run | "5 s" only after a "1 s" that ended with `done` since the head unit's start |

BMW's watchdog restarts the head unit when one of its programs gets no processor time for too long. So all threads of the load
sleep 10 ms in every 250 ms, and it has three ends that do not need each other: its own clock, an alarm 1 s later, and a limit
of processor time. It reads the gear and the parking assistant every 50 ms and ends at once when the gear is not P any more or
the parking assistant comes on.

- `logs/load-test.log`: one line a run, for example `2026-12-29 12:00:00.123 to 12:00:05.125 CPU load 5 s: done, 5002 ms, uptime
  123456 to 128458 ms, 2 threads at priority 10, busy 90 %, gear 3 to 3, parking assistant 2 to 2`. Uptime is the clock the other
  logs' ms are in. busy: the processor time its threads got, of the whole time; what is missing went to the breaths and to
  programs that came first. Nothing more is written once the file has 64 KB; `logs` is turned over at each start of the head
  unit. The same line is in `/fs/ram3/nbt-loadtest.log`.
- `/fs/ram3/nbt-aa-loadtest`: `load at=<uptime s> want=<s> took=<ms> threads=<n> busy=<percent> state=<word>`. The words:
  `running`, `done`, `stopped` (the gear or the parking assistant, or one of them not known), `failed` (anything else, the alarm
  and the limit among them).

## Hardware decoder

Off by default (software decoding). Applies from the next session: replug the phone or use **Restart service**.

| What | Command |
| --- | --- |
| Hardware decoder on | `%CAR% "touch /var/opt/hmi/data/rw/NbtAndroidAutoRT/hwdecode"` |
| Hardware decoder off | `%CAR% "rm -f /var/opt/hmi/data/rw/NbtAndroidAutoRT/hwdecode"` |
| Which one runs | `%CAR% "grep -h 'decoder:' /fs/ram3/nbt-aa-native/decoder-*.log"` |

## Android Auto sound: USB or cable

By default the phone's sound comes over USB into the car (source `f3`, `f6` until 2026-12-06). To use the 3.5 mm cable on AUX instead:

| What | Command |
| --- | --- |
| Cable (AUX) | `%CAR% "touch /var/opt/hmi/data/rw/NbtAndroidAutoRT/media-jack"` |
| USB (default) | `%CAR% "rm -f /var/opt/hmi/data/rw/NbtAndroidAutoRT/media-jack"` |
| What the session does with the sound | `%CAR% "grep -h AA_MEDIA_OUT /fs/ram3/nbt-aa-native/capture-*.log"` |

Applies after **Restart service** (the service reads the file when it starts).

Navigation prompts while another source plays (radio, ...) cut in over connection `b8`. To turn that off (prompts only
on Android Auto's own source): `%CAR% "touch /var/opt/hmi/data/rw/NbtAndroidAutoRT/prompts-off"`. What happened:
`%CAR% "grep -e Prompt -e 'build handle' -e 'remove handle' /fs/ram3/nbt-aa-native/knob.log"` and
`%CAR% "grep -h -e prompt -e b8 /fs/ram3/nbt-aa-native/capture-*.log"`.

## Android Auto encryption: ChaCha20 or the phone's choice

Every phone is offered ChaCha20-Poly1305 alone, because the phones take AES when they can and that costs this processor more. A phone
that refuses it gets the usual ciphers from its next connection on, for good. When a handshake has no end (cable pulled, Wi-Fi
gone, no answer within 10 s) the next connection uses the usual ciphers and the one after it tries ChaCha20 alone again; if that has
no end either, it is the usual ciphers for good. The car keeps this in `aa-chacha20-phones`, with a hash in place of the phone's
name; phones that take ChaCha20 are not in it.

| What | Command |
| --- | --- |
| The usual ciphers for all phones | `%CAR% "touch /var/opt/hmi/data/rw/NbtAndroidAutoRT/aa-chacha20-off"` |
| ChaCha20 (default) | `%CAR% "rm -f /var/opt/hmi/data/rw/NbtAndroidAutoRT/aa-chacha20-off"` |
| Forget which phones refused | `%CAR% "rm -f /var/opt/hmi/data/rw/NbtAndroidAutoRT/aa-chacha20-phones"` |
| Which one runs, and why | `%CAR% "grep -h TLS /fs/ram3/nbt-aa-native/capture-*.log"` |

Applies from the next connection.

## Test tool nbt_key

Copy it to the car after a build (it is not part of the installer payload):

```
%CAR% "cat > /fs/ram3/nbt_key && chmod 755 /fs/ram3/nbt_key" < build\qnx-build-<newest>\programs\nbt_key
```

Read the current audio source:

```
%CAR% "LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib /fs/ram3/nbt_key source 5"
```

Beep test (`nbt_a2i_beep`, also only in the build folder): K short beeps into one io-amp input, audible only while
the amplifier has a connection to that input:

```
%CAR% "cat > /fs/ram3/nbt_a2i_beep && chmod 755 /fs/ram3/nbt_a2i_beep" < build\qnx-build-<newest>\programs\nbt_a2i_beep
```
```
%CAR% "LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib /fs/ram3/nbt_a2i_beep input_stereo_3 2"
```

Other modes: `--watch [s]` (print controller messages), `back [s]` (BACK after a tilt right),
`cm <fkt> <op> <bytes>` (send one ConnectionMaster message to 100E): `cm 053 6 00 10 00 bb` switches to AUX,
`cm 053 6 00 11 00 b8` builds the browser connection (main source muted, `input_stereo_3` audible), `cm 054 6 00 12 00 b8`
removes it again. The second pair of bytes is a request number of your choice; change it each time.
