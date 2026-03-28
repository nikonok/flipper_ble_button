# Flipper Zero BLE Remote for Home Assistant

Use your Flipper Zero as a wireless button to trigger Home Assistant automations via BLE — no phone, no WiFi dev board required.

## How It Works

The Flipper impersonates a **Shelly BLU Button1** using the open [BTHome v2](https://bthome.io/) protocol. Your existing Shelly 2PM devices (in BLU bridge mode) pick up the BLE advertisement and forward it to Home Assistant, exactly as they would for a real Shelly BLU Button.

```
Flipper Zero  →  Shelly 2PM (BLU bridge, nearest room)  →  HA BTHome integration  →  Automation
```

Multi-room Shelly coverage means the button works anywhere in the apartment.

---

## Quick Start

Install [Task](https://taskfile.dev/installation/), then:

| Command | What it does |
|---------|-------------|
| `task setup` | Install ufbt + configure Momentum SDK (run once) |
| `task setup-test` | Install Python deps for laptop BLE test |
| `task build` | Compile the Flipper FAP |
| `task deploy` | Build + send to connected Flipper via USB |
| `task format` | Format C source with clang-format |
| `task test` | Broadcast BTHome test packet for 30s |
| `task test -- 60` | Broadcast for 60 seconds |
| `task clean` | Remove build artifacts |

---

## Phase 1: Validate with Laptop (Recommended First Step)

Before building the Flipper app, confirm the packet format works end-to-end using your Linux laptop's Bluetooth adapter.

### Requirements

```bash
task setup-test     # installs python3-gi and python3-dbus
```

### Run the test

```bash
task test           # broadcast for 30 seconds
task test -- 60     # broadcast for 60 seconds
```

### What to check

**First time only — add device to HA:**
HA will show a notification: *"New device discovered: BTHome"* → click **Add**.
Or go to **Settings → Integrations → BTHome** → new device listed there.

The device will have a **Button** entity and a **Battery** entity.

**Every test run:**
- HA → **Developer Tools → Events** → listen `bthome_event` → run test → event appears

---

## Phase 2: Build the Flipper App

### Requirements

```bash
task setup      # installs ufbt + Momentum SDK (run once)
```

### Build

```bash
task build
# Output: flipper_app/dist/shelly_remote.fap
```

### Deploy

**Via USB (Flipper connected and unlocked):**
```bash
task deploy     # builds + sends in one step
```

**Via SD card:**
```
Copy flipper_app/dist/shelly_remote.fap to:  /ext/apps/BLE/shelly_remote.fap
```
Then on Flipper: **Apps → BLE → Shelly Remote**

### Usage

- Press **OK** → sends a BTHome button press → Shelly bridge forwards to HA
- Press **Back** → exit app

The LED flashes green on each successful broadcast.

---

## Home Assistant Automation

After the device is discovered and added in HA:

1. **Settings → Automations → Create Automation**
2. Trigger: **Device** → select your Flipper device → **Button** → **Press**
3. Action: e.g. `light.turn_off` for all rooms

Or use the community **Shelly BLU Button1** blueprint — it works identically since Flipper appears as a real Shelly BLU Button.

---

## Troubleshooting

### Shelly doesn't pick up the device

- Ensure the Shelly 2PM is nearby (BLE range ~10m)
- Check that BLU bridge / Bluetooth proxy is enabled on the Shelly 2PM

### `python3-gi` import error

```bash
sudo apt install python3-gi python3-dbus
```

### Flipper app not visible in Apps menu

- Ensure Momentum firmware is installed on the Flipper
- Copy the `.fap` to `/ext/apps/BLE/` (not another subfolder)

---

## Packet Format Reference

```
02 01 06                               Flags: LE general discoverable
06 08 53 42 42 54 2D                   Name: "SBBT-" (Shelly BLU Button prefix)
0A 16 D2 FC 44 00 <ctr> 01 64 3A 01   BTHome v2 service data
```

| Field | Value | Meaning |
|-------|-------|---------|
| `D2 FC` | UUID | BTHome UUID 0xFCD2, little-endian |
| `44` | Device info | Version 2, event-triggered, no encryption |
| `00` + `<ctr>` | Packet counter | Increments per press (0–255, wraps) |
| `01` + `64` | Battery | 100% |
| `3A` + `01` | Button | Press (0x02=double, 0x04=long) |

---

## License

GPL-3.0 — see [LICENSE](LICENSE).
