# GitHub Repository & Release Metadata (Copy-Paste Ready)

Use these clean, privacy-safe details when creating your GitHub repository and uploading the release files.

---

## 1. Suggested Repository Name

```text
AirBridge
```
*(Alternative: `airbridge-phone-pc` or `airbridge-remote`)*

---

## 2. GitHub Short Description ("About" Box)

Copy and paste into GitHub's **Description** field (under 350 chars):

```text
Fast, offline Wi-Fi bridge between Android and Windows PC — featuring Remote Desktop (control PC from phone), dual-pane drag & drop file transfer, call/SMS/contact management, clipboard sync, and live notification mirroring. No cloud required.
```

*(Ultra-short 1-line version:)*
```text
Offline Android <-> Windows PC Wi-Fi bridge: Remote Desktop, drag-and-drop file manager, calls/SMS, clipboard sync & live notifications.
```

---

## 3. GitHub Topics (Tags)

Paste into GitHub **Topics**:

```text
android
windows
remote-desktop
file-transfer
wifi-direct
phone-link
screen-sharing
sms
c
java
local-network
offline-first
```

---

## 4. GitHub Release Description (Tag: `v1.1.0`)

When creating a GitHub Release (`v1.1.0`), attach the 4 files from `releases/` (`AirBridge.apk`, `AirBridge_Setup.exe`, `AirBridge_Portable.exe`, `AirBridge_PC_v1.1.0.zip`) and use this description:

```markdown
## AirBridge v1.1.0

Fast, 100% offline Wi-Fi bridge between **Android (7.0+)** and **Windows 10/11 (x64)**.

### Highlights
- **Phone → PC Remote Desktop:** Live screen stream with Trackpad & Direct Touch modes, pinch-to-zoom, sticky modifier & Windows shortcut keys, multi-monitor switching, quality presets, and PC Stop Control kill-switch.
- **Dual-Pane Drag & Drop Files:** Drag files seamlessly between Phone Storage, PC Folders, and Windows Explorer.
- **Calls, Contacts & SMS:** Dial, answer/reject/end calls, toggle speakerphone, browse call logs & contacts, and send/receive SMS from PC.
- **Device Manager & Notifications:** Live phone telemetry, Find/Ring phone, media & volume sliders, clipboard sync, app launcher, and mirrored notifications.
- **Private & Local:** Works strictly over local Wi-Fi / Mobile Hotspot with PIN / 1-tap approval and token authentication. No internet or cloud account needed.

### Downloads
- **`AirBridge.apk`** — Android companion app (Android 7.0+, minSdk 24 / targetSdk 34)
- **`AirBridge_Setup.exe`** — Windows x64 installer (user-level, no admin required)
- **`AirBridge_Portable.exe`** — Windows x64 single-file portable executable
- **`AirBridge_PC_v1.1.0.zip`** — Portable EXE + quick-start guide + icon
```

---

## 5. How to Upload This Folder to GitHub

### Option A: Using Git CLI (Recommended)
1. Create a new empty repository named `AirBridge` on GitHub (do **not** initialize with README/license since they are already here).
2. Open terminal inside this folder and run:
   ```bash
   git init -b main
   git config user.name "Your GitHub Username"
   git config user.email "your-public-noreply@users.noreply.github.com"
   git add .
   git commit -m "Initial release: AirBridge v1.1.0"
   git remote add origin https://github.com/<YOUR_USERNAME>/AirBridge.git
   git push -u origin main
   ```
   > **Privacy Tip:** Use GitHub's anonymous `noreply` email (`<id>+<username>@users.noreply.github.com`) in `git config user.email` so your personal email never appears in commit history!

### Option B: Browser Upload (No Terminal Needed)
1. Create a new repository named `AirBridge` on GitHub.
2. Click **uploading an existing file**, select all folders/files inside `AirBridge-GitHub` (excluding any `.git` folder), and commit.
3. Open **Releases → Create a new release** (`v1.1.0`) and attach `AirBridge.apk`, `AirBridge_Setup.exe`, `AirBridge_Portable.exe`, and `AirBridge_PC_v1.1.0.zip` from `releases/`.
