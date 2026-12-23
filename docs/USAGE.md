# AirBridge — Complete Usage Guide

This guide explains how to install, pair, and use every feature of **AirBridge** between your Android phone and Windows PC.

---

## Table of Contents

1. [Requirements](#1-requirements)
2. [Installation](#2-installation)
3. [First-Time Setup & Permissions (Android)](#3-first-time-setup--permissions-android)
4. [Connecting PC to Phone (PC → Phone)](#4-connecting-pc-to-phone-pc--phone)
5. [Remote Desktop: Controlling PC from Phone (Phone → PC)](#5-remote-desktop-controlling-pc-from-phone-phone--pc)
6. [Drag & Drop File Manager](#6-drag--drop-file-manager)
7. [Calls, Contacts & SMS](#7-calls-contacts--sms)
8. [Device Manager, Clipboard & Notifications](#8-device-manager-clipboard--notifications)
9. [Troubleshooting](#9-troubleshooting)

---

## 1. Requirements

- **Android Phone:** Android 7.0 (API 24) or higher.
- **Windows PC:** Windows 10 or Windows 11 (64-bit).
- **Network:** Both devices must be on the **same Wi-Fi router** OR the PC connected to your **Phone's Mobile Hotspot** (no internet data is required).

---

## 2. Installation

### On Android
1. Download [`AirBridge.apk`](../releases/AirBridge.apk) onto your phone.
2. Tap the `.apk` file and allow **"Install from unknown sources"** if prompted.
3. Open **AirBridge**.

### On Windows PC
Choose either option:
- **Installer (Recommended):** Run [`AirBridge_Setup.exe`](../releases/AirBridge_Setup.exe). It installs to your user AppData directory (no admin password needed) and adds Start Menu + Desktop shortcuts.
- **Portable (No Install):** Double-click [`AirBridge_Portable.exe`](../releases/AirBridge_Portable.exe) directly from any folder.

When Windows Defender Firewall pops up on first launch, check **Private networks** and click **Allow access**.

---

## 3. First-Time Setup & Permissions (Android)

Open the **AirBridge** app on your phone and verify the **Permissions Checklist**:

1. **All Files Access:** Tap **All Files Access** and enable permission for AirBridge. Required for browsing and transferring files between Phone and PC.
2. **Phone, Contacts & SMS:** Tap **Grant Phone & SMS** and allow Contacts, Phone, Call Logs, and SMS permissions.
3. **Notification Mirroring (Optional):** Tap **Enable Notification Mirroring** → toggle **AirBridge Notifications** ON in Android settings so WhatsApp/Messages/app alerts appear live on PC.
4. **Device Name:** Optionally edit the device name shown to your PC and tap **Save**.

> Keep the status pill in the top-right showing **`ONLINE`** — AirBridge runs a lightweight foreground service notification so your phone stays discoverable even when the screen turns off.

---

## 4. Connecting PC to Phone (PC → Phone)

1. Open **AirBridge** on your Windows PC.
2. Wait 2–3 seconds on the Discovery screen — your phone card will appear automatically with its IP and battery percentage.
   - If your router blocks UDP broadcast, click **Scan Wi-Fi**, or type the phone's Wi-Fi IP (shown in the Android app) into the **Manual IP** box and click **Connect IP**.
3. Click **Connect to \<Phone Name\>**.
4. **Approve Pairing:**
   - **Option A (1-Tap):** Tap **`ALLOW PC`** on the popup card inside your phone's AirBridge app.
   - **Option B (PIN):** Type the 6-digit **Pairing PIN** shown on your phone into the PC window.
5. Once paired, future connections are automatic and instant.

---

## 5. Remote Desktop: Controlling PC from Phone (Phone → PC)

Control your Windows desktop screen, mouse, and keyboard directly from your phone.

### Starting a Session
1. On PC, make sure **Remote: ON** is enabled in AirBridge PC (note the **PC IP** and 6-digit **REMOTE PIN** displayed on the top card).
2. On your Android phone, open AirBridge and look at **REMOTE DESKTOP (CONTROL PC)**:
   - Tap **Scan PCs** (or tap **Connect PC IP** and enter the PC IP).
   - Tap **Control PC** next to your PC name.
3. **Approve Control:**
   - If you already paired PC → Phone, Remote Desktop links automatically!
   - Otherwise, click **Allow Control** on the PC banner, or enter the 6-digit **Remote PIN** shown in AirBridge PC.

### Touch & Trackpad Controls
Tap the floating **`MENU`** button in the corner to switch modes or open toolbars:

| Control | Trackpad Mode (Default) | Direct Touch Mode |
| :--- | :--- | :--- |
| **Move Cursor** | Slide 1 finger anywhere | Tap / drag directly at target point |
| **Left Click** | Single tap | Single tap at position |
| **Double Click** | Double tap or `Dbl-Click` button | Double tap at position |
| **Right Click** | 2-finger tap or `R-Click` button | Long press or `R-Click` button |
| **Drag & Drop** | Toggle `Hold Drag` in Mouse Bar | Drag directly or toggle `Hold Drag` |
| **Scroll** | 2-finger vertical drag or `Scroll Up/Down` | `Scroll Up/Down` in Mouse Bar |
| **Zoom / Pan** | Pinch with 2 fingers (`1:1 Zoom` resets) | Pinch with 2 fingers (`1:1 Zoom` resets) |

### Extra Remote Tools (inside `MENU`)
- **Keyboard:** Opens your Android soft keyboard to type directly onto Windows.
- **PC Shortcut Keys:** Opens the bottom bar with sticky **Ctrl**, **Alt**, **Shift**, **Win** keys plus `Esc`, `Tab`, `Enter`, arrows, `Win+D`, `Alt+Tab`, `Ctrl+C`, `Ctrl+V`, `Ctrl+Z`, `Ctrl+A`, `Alt+F4`, `TaskMgr`, `F5`, `F11`, `PrtSc`.
- **Mouse Thumb Bar:** Quick thumb buttons for `L-Click`, `Dbl-Click`, `Hold Drag`, `R-Click`, `Scroll Up`, `Scroll Down`, and `1:1 Zoom`.
- **Type / Paste Text:** Type a paragraph or paste long text directly onto the PC or via `Ctrl+V`.
- **Rotate Screen:** Toggle Landscape / Portrait orientation.
- **PC Actions & Clipboard:** Sync phone clipboard ↔ PC clipboard, lock PC (`Win+L`), open Explorer (`Win+E`), Run (`Win+R`), or control PC volume/media.
- **Display & Quality:** Switch presets (**Fast**, **Balanced**, **HD Crisp**), adjust Trackpad Sensitivity (`0.6x–3.0x`), and switch between monitors (`Mon 1`, `Mon 2`, `All`).

### Ending a Session
- On Phone: Open `MENU` → **Disconnect** (or press Android Back).
- On PC: Click **Stop Control** on the top banner at any time to disconnect immediately.

---

## 6. Drag & Drop File Manager

Open the **Drag & Drop Files** tab in AirBridge PC:
- **Left Pane:** Phone Storage (with quick chips like `Home`, `Download`, `DCIM`, `Documents`).
- **Right Pane:** PC Folders (with quick chips like `Desktop`, `Downloads`, `Documents`, `Pictures`).
- **Phone → PC:** Drag any file from the Phone pane and drop it into the PC pane (or a folder row), or click **Save to PC**.
- **PC → Phone:** Drag any file from the PC pane — or straight from **Windows Explorer** — and drop it into the Phone pane (or a specific phone folder), or click **Upload Files**.
- **Preview & Manage:** Double-click images or text files to preview them, click **+ Folder** to create directories, or **Del** to delete phone files.

---

## 7. Calls, Contacts & SMS

Open the **Calls, Contacts & SMS** tab:
- **Dialer & Call Banner:** Dial any number using the keypad or click **Call** next to a contact or recent call entry. When a call rings, a green banner lets you **Answer**, **End / Reject**, or toggle **Speaker**.
- **Contacts:** Search contacts by name or phone number and start a call or prefill an SMS with one click.
- **SMS:** View recent inbox/sent messages, click **Reply**, and send SMS messages straight from your keyboard.

> **Note:** Cellular voice audio stays on your phone (or paired Bluetooth headset) due to Android OS call-audio restrictions.

---

## 8. Device Manager, Clipboard & Notifications

- **Device Manager Tab:**
  - View live Battery %, Temperature, Free Storage, RAM, Wi-Fi speed, and Permission status.
  - **Ring Phone Loudly / Stop Ring** to locate a misplaced phone around the house.
  - Switch phone ringer (`Normal`, `Vibrate`, `Silent`), control media (`Prev`, `Play/Pause`, `Next`), and drag **Media / Ring / Alarm** volume sliders.
  - Sync clipboard text (**Send PC Clipboard → Phone** / **Get Phone Clipboard → PC**) or open a URL directly in the phone's browser.
- **Apps & Notifications Tab:**
  - View mirrored phone notifications live.
  - Search installed phone apps and click **Open** to launch them on your phone.

---

## 9. Troubleshooting

| Issue | Fix |
| :--- | :--- |
| **Phone or PC not discovered automatically** | Verify both devices are on the **same Wi-Fi band / subnet** (avoid guest Wi-Fi with AP isolation) and allow AirBridge in **Windows Firewall (Private networks)**. Use **Manual IP** (`Connect IP`) as fallback. |
| **File list shows permission error** | On Android, tap **All Files Access** in AirBridge and turn the permission switch ON. |
| **Notifications tab is empty** | Tap **Enable Notification Mirroring** on Android and enable **AirBridge Notifications**. |
| **Remote Desktop lags on slow Wi-Fi** | Open `MENU` → **Display & Quality** → select **Fast** preset. |
| **Cannot click Windows UAC admin popups remotely** | Expected behavior: AirBridge runs as a standard user without admin rights, so Windows blocks remote clicks on UAC prompts. |
| **Need to reset all trusted devices** | Tap **Unpair All** on Android and **Reset Trusted** on PC, then pair again. |
