<p align="center">
  <img src="assets/airbridge-icon.png" alt="AirBridge Logo" width="110" />
</p>

<h1 align="center">AirBridge</h1>

<p align="center">
  <strong>Fast, Offline Wi-Fi Bridge between Android &amp; Windows PC</strong><br/>
  Remote Desktop (Phone &rarr; PC) &bull; Drag &amp; Drop File Manager &bull; Calls, Contacts &amp; SMS &bull; Live Notifications
</p>

<p align="center">
  <img src="https://img.shields.io/badge/version-1.1.0-38bdf8?style=flat-square" alt="Version 1.1.0" />
  <img src="https://img.shields.io/badge/Android-7.0%2B%20(API%2024--34)-10b981?style=flat-square" alt="Android 7.0+" />
  <img src="https://img.shields.io/badge/Windows-10%20%2F%2011%20(x64)-2563eb?style=flat-square" alt="Windows 10/11 x64" />
  <img src="https://img.shields.io/badge/Network-100%25%20Local%20Wi--Fi-0f766e?style=flat-square" alt="Local Wi-Fi Only" />
  <img src="https://img.shields.io/badge/License-MIT-94a3b8?style=flat-square" alt="MIT License" />
</p>

---

**AirBridge** connects your Android phone and Windows PC directly over your local Wi-Fi or mobile hotspot — **no internet, no cloud account, and no cables required**.

Control your Windows PC screen from your phone with low-latency Remote Desktop, drag and drop files directly between Phone and PC, manage calls/contacts/SMS, mirror notifications, and control media &amp; clipboard from one lightweight native app.

---

## Key Features

### Phone &rarr; PC Remote Desktop
- **Live Screen Streaming** over a custom binary protocol (`ABRP`) on your local Wi-Fi.
- **Two Input Modes:**
  - **Trackpad Mode** — slide anywhere to move the cursor, tap to click, two-finger tap to right-click.
  - **Direct Touch Mode** — tap directly on screen elements, long-press to right-click.
- **Pinch-to-Zoom &amp; Rotate:** Smooth pinch zoom, `1:1 Zoom` reset, and Portrait/Landscape toggle.
- **Mouse Thumb Bar &amp; PC Shortcut Keys:** Dedicated `L-Click`, `Dbl-Click`, `Hold Drag`, `R-Click`, scroll buttons, sticky `Ctrl`/`Alt`/`Shift`/`Win` modifiers, and one-tap combos (`Win+D`, `Alt+Tab`, `Ctrl+C`, `Ctrl+V`, `Alt+F4`, `TaskMgr`, `PrtSc`).
- **Quality Presets &amp; Multi-Monitor:** Switch between `Fast`, `Balanced`, and `HD Crisp`, adjust trackpad sensitivity (`0.6x–3.0x`), and switch across multiple PC monitors.
- **Instant Kill Switch:** PC shows a persistent **"Remote Control Active — Stop Control"** banner to end the session anytime.

### PC &rarr; Phone Control &amp; Sync
- **1-Click Wi-Fi Auto-Discovery:** Automatic UDP broadcast discovery with LAN subnet scan and manual IP fallback.
- **Dual-Pane Drag &amp; Drop File Manager:** Browse Phone Storage and PC Folders side-by-side, drag files in either direction, or drop files straight from Windows Explorer into your phone. Includes in-browser image/text preview and OOM-safe streaming transfers.
- **Calls, Contacts &amp; SMS:** Dial numbers from PC, see live incoming/active call banners (Answer, Reject/End, Speakerphone), search contacts, view call history, and read/send SMS messages.
- **Device Manager:** Monitor battery, storage, RAM, and Wi-Fi speed; ring/find your phone loudly; switch ringer mode; control media playback &amp; volume sliders; sync clipboard; and open URLs on your phone.
- **Apps &amp; Live Notifications:** View mirrored Android notifications in real time and launch installed phone apps from PC.

---

## Screenshots

### AirBridge PC (Windows)

| Wi-Fi Discovery &amp; Remote Desktop Host | Dual-Pane Drag &amp; Drop File Manager |
| :---: | :---: |
| ![PC Discovery](assets/screenshots/01-pc-discovery-and-remote.png) | ![PC File Manager](assets/screenshots/02-pc-file-manager.png) |

| Calls, Contacts &amp; SMS | Device Manager &amp; Controls |
| :---: | :---: |
| ![PC Calls and SMS](assets/screenshots/03-pc-calls-contacts-sms.png) | ![PC Device Manager](assets/screenshots/04-pc-device-manager.png) |

### AirBridge Android Companion

| Android Home &amp; Pairing | Remote Desktop Control |
| :---: | :---: |
| <img src="assets/screenshots/05-android-home.png" alt="Android Home" width="280" /> | ![Android Remote Desktop](assets/screenshots/06-android-remote-desktop.png) |

---

## Downloads

Prebuilt binaries are available in [`releases/`](releases/) (and on the GitHub Releases page):

| Platform | File | Description |
| :--- | :--- | :--- |
| **Android (7.0+)** | [`AirBridge.apk`](releases/AirBridge.apk) | Android companion app &amp; Remote Desktop client (`v1.1.0`) |
| **Windows x64 (Installer)** | [`AirBridge_Setup.exe`](releases/AirBridge_Setup.exe) | Standard user installer (Start Menu + Desktop shortcut + Uninstaller) |
| **Windows x64 (Portable)** | [`AirBridge_Portable.exe`](releases/AirBridge_Portable.exe) | Single-file standalone executable (no installation required) |
| **Windows x64 (ZIP)** | [`AirBridge_PC_v1.1.0.zip`](releases/AirBridge_PC_v1.1.0.zip) | Portable `.exe`, quick-start guide, and icon bundle |

---

## Quick Start (How to Use)

> For the complete step-by-step walkthrough, gesture reference, and troubleshooting tips, read **[`docs/USAGE.md`](docs/USAGE.md)**.

1. **Install on Android:** Install [`AirBridge.apk`](releases/AirBridge.apk), open the app, and grant requested permissions (*All Files Access*, *Phone/Calls*, *Contacts*, *SMS*, and optional *Notification Access*).
2. **Connect Same Wi-Fi:** Connect both your Android phone and Windows PC to the **same Wi-Fi network** or **Phone Mobile Hotspot**.
3. **Run on Windows PC:** Launch [`AirBridge_Portable.exe`](releases/AirBridge_Portable.exe) (or install via [`AirBridge_Setup.exe`](releases/AirBridge_Setup.exe)).
   - Allow **Private networks** when Windows Firewall prompts so discovery and Remote Desktop work.
4. **Connect PC &rarr; Phone:** Your phone appears automatically in AirBridge PC. Click **Connect**, then tap **ALLOW PC** on your phone (or enter the 6-digit Pairing PIN).
5. **Control PC from Phone (Remote Desktop):** Open AirBridge on your phone, tap **Scan PCs** (or **Connect PC IP**), select your PC, and approve on PC (or enter the 6-digit Remote PIN). If PC &rarr; Phone is already connected, Remote Desktop pairs automatically.

---

## Security &amp; Privacy Architecture

- **100% Local Network:** All communication stays inside your local Wi-Fi/Hotspot LAN. Zero cloud relays, zero analytics, and zero third-party servers.
- **Explicit Pairing &amp; Token Auth:** Every PC/phone connection requires either on-screen approval or a 6-digit PIN verified in constant time, issuing a 256-bit random session token (`X-AirBridge-Token`). Remote PIN guessing is rate-limited (5 failures trigger a 10-second lockout).
- **Localhost-Only PC Web UI:** The PC control interface runs on `127.0.0.1` only (default port `47835`) with strict `Host` validation and `X-AirBridge-UI` anti-CSRF header enforcement.
- **Path Traversal Guards:** Both phone and PC file APIs sanitize filenames and validate canonical paths before reading or writing.
- **No Admin Privileges Needed:** Runs as a standard user app on Windows (`RequestExecutionLevel user`). *(Note: Windows UAC elevation dialogs cannot be clicked remotely for OS security.)*

### Network Ports Used

| Port | Protocol | Purpose |
| :--- | :--- | :--- |
| `47820` | UDP | Local LAN auto-discovery beacons |
| `47821` | TCP | Android companion HTTP API &amp; streaming file transfer |
| `47825` | TCP | PC Remote Desktop binary screen &amp; input stream (`ABRP`) |
| `47835` | TCP (`127.0.0.1`) | Localhost PC Web UI server |

---

## Building from Source

### 1. Build Windows PC Binaries (Linux/Termux Cross-Compile or MinGW-w64)

Requirements: `gcc`, `x86_64-w64-mingw32-gcc`, `x86_64-w64-mingw32-windres`, `makensis` (NSIS), `python3`, `zip`.

```bash
cd pc
chmod +x build_pc.sh
./build_pc.sh
```

This runs the C unit tests (`tests/test_common.c`), packs `ui/` assets into `src/assets_data.h`, compiles `AirBridge_Portable.exe`, builds the NSIS installer `AirBridge_Setup.exe`, and packages `AirBridge_PC_v1.1.0.zip` into `releases/`.

### 2. Build Android APK

Requirements: JDK (`javac` 8+), Android SDK platform `android-34` (`android.jar`), `aapt`, `d8`, `zipalign`, `apksigner`, `keytool`.

```bash
export ANDROID_SDK_ROOT=/path/to/Android/Sdk
cd android
chmod +x build_apk.sh
./build_apk.sh
```

Outputs a signed &amp; verified `releases/AirBridge.apk`. *(If `AIRBRIDGE_KEYSTORE` is not set, a local anonymous debug keystore is generated inside `android/build/` which is gitignored.)*

---

## Project Structure

```text
AirBridge/
├── android/                  # Native Android Java + XML source & build script
│   ├── AndroidManifest.xml
│   ├── build_apk.sh
│   ├── res/
│   └── src/com/airbridge/companion/
├── pc/                       # Native C11 Windows app, Web UI & NSIS installer
│   ├── build_pc.sh
│   ├── installer.nsi
│   ├── src/
│   ├── tests/
│   └── ui/
├── assets/                   # App icon & documentation screenshots
│   └── screenshots/
├── docs/
│   └── USAGE.md              # Full user manual & troubleshooting guide
├── releases/                 # Ready-to-install APK & Windows EXE artifacts
├── LICENSE                   # MIT License
└── README.md
```

---

## Known OS Limitations

- **Cellular Call Voice Audio:** Android restricts third-party apps from routing live cellular call voice audio over Wi-Fi without Bluetooth Hands-Free Profile (HFP). You can dial, answer, reject/end, and toggle speakerphone from your PC while voice audio remains on your phone or paired Bluetooth headset.
- **Windows UAC Prompts:** Because AirBridge PC runs without Administrator elevation, Windows User Account Control (UAC) secure desktop prompts must be confirmed directly on the PC.

---

## License

Released under the [MIT License](LICENSE).
