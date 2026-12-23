(() => {
  const state = {
    connected: false,
    pairing: false,
    activeDevice: null,
    phoneDir: "",
    pcDir: "",
    dragPayload: null,
    contacts: [],
    apps: [],
    pairPollTimer: null,
    statusTimer: null,
    xferTimer: null,
    lastCallState: "IDLE",
  };

  const el = {
    connSubtitle: document.getElementById("connSubtitle"),
    statusPill: document.getElementById("statusPill"),
    btnTopScan: document.getElementById("btnTopScan"),
    btnSwitchPhone: document.getElementById("btnSwitchPhone"),
    btnDisconnect: document.getElementById("btnDisconnect"),
    callBanner: document.getElementById("callBanner"),
    callBannerTitle: document.getElementById("callBannerTitle"),
    callBannerSub: document.getElementById("callBannerSub"),
    btnCallAnswer: document.getElementById("btnCallAnswer"),
    btnCallSpeaker: document.getElementById("btnCallSpeaker"),
    btnCallEnd: document.getElementById("btnCallEnd"),
    discoveryView: document.getElementById("discoveryView"),
    workspaceView: document.getElementById("workspaceView"),
    deviceGrid: document.getElementById("deviceGrid"),
    pcNameBadge: document.getElementById("pcNameBadge"),
    btnScanNow: document.getElementById("btnScanNow"),
    manualIpForm: document.getElementById("manualIpForm"),
    manualIpInput: document.getElementById("manualIpInput"),
    pairModal: document.getElementById("pairModal"),
    pairModalDesc: document.getElementById("pairModalDesc"),
    pairModalStatus: document.getElementById("pairModalStatus"),
    pinForm: document.getElementById("pinForm"),
    pinInput: document.getElementById("pinInput"),
    btnCancelPair: document.getElementById("btnCancelPair"),
    quickTelemetry: document.getElementById("quickTelemetry"),
    phonePane: document.getElementById("phonePane"),
    pcPane: document.getElementById("pcPane"),
    phonePathText: document.getElementById("phonePathText"),
    pcPathText: document.getElementById("pcPathText"),
    phoneShortcuts: document.getElementById("phoneShortcuts"),
    pcShortcuts: document.getElementById("pcShortcuts"),
    phoneFileList: document.getElementById("phoneFileList"),
    pcFileList: document.getElementById("pcFileList"),
    btnPhoneUp: document.getElementById("btnPhoneUp"),
    btnPhoneMkdir: document.getElementById("btnPhoneMkdir"),
    btnPhoneUploadPicker: document.getElementById("btnPhoneUploadPicker"),
    hiddenFileInput: document.getElementById("hiddenFileInput"),
    btnPcUp: document.getElementById("btnPcUp"),
    btnPcMkdir: document.getElementById("btnPcMkdir"),
    btnPcOpenExplorer: document.getElementById("btnPcOpenExplorer"),
    dialNumberInput: document.getElementById("dialNumberInput"),
    btnDialNow: document.getElementById("btnDialNow"),
    dialPad: document.getElementById("dialPad"),
    callLogList: document.getElementById("callLogList"),
    btnRefreshCalls: document.getElementById("btnRefreshCalls"),
    contactSearchInput: document.getElementById("contactSearchInput"),
    contactsList: document.getElementById("contactsList"),
    btnRefreshContacts: document.getElementById("btnRefreshContacts"),
    smsForm: document.getElementById("smsForm"),
    smsToInput: document.getElementById("smsToInput"),
    smsBodyInput: document.getElementById("smsBodyInput"),
    smsList: document.getElementById("smsList"),
    btnRefreshSms: document.getElementById("btnRefreshSms"),
    telemetryStats: document.getElementById("telemetryStats"),
    permBadges: document.getElementById("permBadges"),
    btnRingStart: document.getElementById("btnRingStart"),
    btnRingStop: document.getElementById("btnRingStop"),
    volMusic: document.getElementById("volMusic"),
    volRing: document.getElementById("volRing"),
    volAlarm: document.getElementById("volAlarm"),
    btnClipPush: document.getElementById("btnClipPush"),
    btnClipPull: document.getElementById("btnClipPull"),
    clipPreviewBox: document.getElementById("clipPreviewBox"),
    openUrlForm: document.getElementById("openUrlForm"),
    openUrlInput: document.getElementById("openUrlInput"),
    btnForgetPhone: document.getElementById("btnForgetPhone"),
    notifHint: document.getElementById("notifHint"),
    notifList: document.getElementById("notifList"),
    btnRefreshNotifs: document.getElementById("btnRefreshNotifs"),
    appSearchInput: document.getElementById("appSearchInput"),
    appsList: document.getElementById("appsList"),
    btnRefreshApps: document.getElementById("btnRefreshApps"),
    previewModal: document.getElementById("previewModal"),
    previewTitle: document.getElementById("previewTitle"),
    previewBody: document.getElementById("previewBody"),
    btnClosePreview: document.getElementById("btnClosePreview"),
    xferBarWrap: document.getElementById("xferBarWrap"),
    xferLabel: document.getElementById("xferLabel"),
    xferFill: document.getElementById("xferFill"),
    xferPct: document.getElementById("xferPct"),
    toastMsg: document.getElementById("toastMsg"),
    rdpPendingBanner: document.getElementById("rdpPendingBanner"),
    rdpPendingTitle: document.getElementById("rdpPendingTitle"),
    rdpPendingSub: document.getElementById("rdpPendingSub"),
    btnRdpAllow: document.getElementById("btnRdpAllow"),
    btnRdpDeny: document.getElementById("btnRdpDeny"),
    rdpActiveBanner: document.getElementById("rdpActiveBanner"),
    rdpActiveTitle: document.getElementById("rdpActiveTitle"),
    rdpActiveSub: document.getElementById("rdpActiveSub"),
    btnRdpStopSession: document.getElementById("btnRdpStopSession"),
    rdpHostAddr: document.getElementById("rdpHostAddr"),
    rdpHostPin: document.getElementById("rdpHostPin"),
    btnRdpRotatePin: document.getElementById("btnRdpRotatePin"),
    btnRdpToggle: document.getElementById("btnRdpToggle"),
    btnRdpToggle2: document.getElementById("btnRdpToggle2"),
    btnRdpUnpairAll: document.getElementById("btnRdpUnpairAll"),
    rdpWorkspaceStatus: document.getElementById("rdpWorkspaceStatus"),
  };

  let rdpEnabledState = true;
  let pendingRdpDeviceId = "";

  function esc(s) {
    return String(s || "")
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;");
  }

  function toast(msg) {
    el.toastMsg.textContent = msg;
  }

  function fmtBytes(n) {
    const v = Number(n || 0);
    if (v < 1024) return `${v} B`;
    if (v < 1024 * 1024) return `${(v / 1024).toFixed(1)} KB`;
    if (v < 1024 * 1024 * 1024) return `${(v / (1024 * 1024)).toFixed(1)} MB`;
    return `${(v / (1024 * 1024 * 1024)).toFixed(2)} GB`;
  }

  async function apiGet(url) {
    const r = await fetch(url);
    return r.json();
  }

  async function apiPost(url, body = {}) {
    const r = await fetch(url, {
      method: "POST",
      headers: {
        "Content-Type": "application/json",
        "X-AirBridge-UI": "1",
      },
      body: JSON.stringify(body),
    });
    return r.json();
  }

  function setConnectedUi(connected, active) {
    state.connected = connected;
    state.activeDevice = active || null;
    if (connected && active && active.name) {
      el.statusPill.textContent = "CONNECTED";
      el.statusPill.className = "pill online";
      el.connSubtitle.textContent = `Connected to ${active.name} (${active.ip})`;
      el.discoveryView.classList.add("hidden");
      el.workspaceView.classList.remove("hidden");
      el.btnSwitchPhone.classList.remove("hidden");
      el.btnDisconnect.classList.remove("hidden");
      el.btnTopScan.classList.add("hidden");
      loadConnectedWorkspace();
    } else {
      el.statusPill.textContent = "DISCONNECTED";
      el.statusPill.className = "pill offline";
      el.connSubtitle.textContent = "Same Wi-Fi par phone khoj raha hai...";
      el.discoveryView.classList.remove("hidden");
      el.workspaceView.classList.add("hidden");
      el.btnSwitchPhone.classList.add("hidden");
      el.btnDisconnect.classList.add("hidden");
      el.btnTopScan.classList.remove("hidden");
      el.callBanner.classList.add("hidden");
    }
  }

  async function refreshDevices() {
    try {
      const data = await apiGet("/api/devices");
      if (!data.ok) return;
      el.pcNameBadge.textContent = `PC: ${data.pc_name || "Windows"}`;
      if (data.connected && !state.connected) {
        setConnectedUi(true, data.active);
      } else if (!data.connected && state.connected) {
        setConnectedUi(false, null);
      }
      renderDeviceGrid(data.devices || []);
    } catch (_) {}
  }

  function renderDeviceGrid(devices) {
    if (!devices.length) {
      el.deviceGrid.innerHTML = `<div class="empty-card">Abhi koi phone nahi mila. Phone me <b>AirBridge</b> app kholein aur same Wi-Fi/Hotspot par <b>Scan Wi-Fi</b> dabayein.</div>`;
      return;
    }
    el.deviceGrid.innerHTML = devices
      .map((d) => {
        const bat = d.battery >= 0 ? `Battery ${d.battery}%${d.charging ? " ⚡" : ""}` : "Battery --";
        const tag = d.paired ? `<span class="paired-tag">PAIRED</span>` : `<span class="paired-tag">NEW</span>`;
        return `
          <div class="device-card">
            <div class="device-card-top">
              <div>
                <div class="device-name">${esc(d.name)}</div>
                <div class="device-meta">${esc(d.model || "Android")} • ${esc(d.ip)}:${d.port}</div>
              </div>
              ${tag}
            </div>
            <div class="device-meta">${esc(bat)}</div>
            <button class="btn btn-primary connect-dev-btn" data-id="${esc(d.device_id)}">Connect to ${esc(d.name)}</button>
          </div>
        `;
      })
      .join("");

    el.deviceGrid.querySelectorAll(".connect-dev-btn").forEach((btn) => {
      btn.addEventListener("click", () => {
        const dev = devices.find((x) => x.device_id === btn.dataset.id);
        if (dev) connectDevice(dev);
      });
    });
  }

  async function connectDevice(dev) {
    toast(`Connecting to ${dev.name}...`);
    const res = await apiPost("/api/connect", dev);
    if (!res.ok) {
      toast(res.error || "Connection failed");
      return;
    }
    if (res.connected) {
      el.pairModal.classList.add("hidden");
      setConnectedUi(true, dev);
      toast(`Connected to ${dev.name}`);
      return;
    }
    if (res.pairing) {
      state.pairing = true;
      el.pairModalDesc.innerHTML = `Phone <b>${esc(dev.name)}</b> par <b>ALLOW PC</b> tap karein, ya 6-digit PIN daalein:`;
      el.pairModalStatus.textContent = "Waiting for approval on phone...";
      el.pinInput.value = "";
      el.pairModal.classList.remove("hidden");
      startPairPolling(dev);
    }
  }

  function startPairPolling(dev) {
    if (state.pairPollTimer) clearInterval(state.pairPollTimer);
    state.pairPollTimer = setInterval(async () => {
      try {
        const p = await apiGet("/api/pair/poll");
        if (p.status === "approved" || p.connected) {
          clearInterval(state.pairPollTimer);
          state.pairPollTimer = null;
          state.pairing = false;
          el.pairModal.classList.add("hidden");
          setConnectedUi(true, dev);
          toast(`Paired & Connected to ${dev.name}`);
        } else if (p.status === "denied") {
          clearInterval(state.pairPollTimer);
          state.pairPollTimer = null;
          state.pairing = false;
          el.pairModalStatus.textContent = "Connection denied on phone.";
        }
      } catch (_) {}
    }, 1000);
  }

  el.pinForm.addEventListener("submit", async (e) => {
    e.preventDefault();
    const pin = el.pinInput.value.trim();
    if (!pin) return;
    const res = await apiPost("/api/pair/pin", { pin });
    if (res.ok && res.connected) {
      if (state.pairPollTimer) clearInterval(state.pairPollTimer);
      el.pairModal.classList.add("hidden");
      refreshDevices();
      toast("PIN verified & connected!");
    } else {
      el.pairModalStatus.textContent = res.error || "Invalid PIN";
    }
  });

  el.btnCancelPair.addEventListener("click", () => {
    if (state.pairPollTimer) clearInterval(state.pairPollTimer);
    el.pairModal.classList.add("hidden");
    apiPost("/api/disconnect", {});
  });

  el.btnScanNow.addEventListener("click", async () => {
    toast("Scanning local Wi-Fi subnet...");
    el.btnScanNow.disabled = true;
    try {
      const data = await apiPost("/api/devices/scan", {});
      renderDeviceGrid(data.devices || []);
      toast(`Scan finished (${(data.devices || []).length} phone found)`);
    } finally {
      el.btnScanNow.disabled = false;
    }
  });
  el.btnTopScan.addEventListener("click", () => el.btnScanNow.click());

  el.manualIpForm.addEventListener("submit", async (e) => {
    e.preventDefault();
    const raw = el.manualIpInput.value.trim();
    if (!raw) return;
    const parts = raw.split(":");
    const res = await apiPost("/api/devices/probe", {
      ip: parts[0].trim(),
      port: parts[1] ? parseInt(parts[1], 10) : 47821,
    });
    if (res.ok) {
      renderDeviceGrid(res.devices || []);
      toast("Phone found via IP!");
    } else {
      toast(res.error || "Phone not found at that IP");
    }
  });

  el.btnDisconnect.addEventListener("click", async () => {
    await apiPost("/api/disconnect", {});
    setConnectedUi(false, null);
    toast("Disconnected");
  });
  el.btnSwitchPhone.addEventListener("click", () => {
    el.discoveryView.classList.remove("hidden");
    el.workspaceView.classList.add("hidden");
  });

  /* Tab Switching */
  document.querySelectorAll(".tab-btn").forEach((btn) => {
    btn.addEventListener("click", () => {
      const t = btn.dataset.tab;
      document.querySelectorAll(".tab-btn").forEach((b) => b.classList.toggle("active", b === btn));
      document.querySelectorAll(".tab-panel").forEach((p) => p.classList.toggle("active", p.id === `tab-${t}`));
      if (t === "calls") {
        loadCallLogs();
        loadContacts();
        loadSms();
      } else if (t === "apps") {
        loadNotifications();
        loadApps();
      }
    });
  });

  function loadConnectedWorkspace() {
    loadPhoneDir("");
    loadPcDir("");
    pollTelemetry();
  }

  /* Telemetry & Call Banner Polling */
  async function pollTelemetry() {
    if (!state.connected) return;
    try {
      const d = await apiGet("/api/phone/status");
      if (!d.ok) return;
      const freeGb = ((d.storage_free_bytes || 0) / (1024 * 1024 * 1024)).toFixed(1);
      el.quickTelemetry.textContent = `Battery ${d.battery}%${d.charging ? " ⚡" : ""} • Free ${freeGb} GB`;

      const call = d.call || {};
      if (call.state === "RINGING" || call.state === "OFFHOOK") {
        el.callBanner.classList.remove("hidden");
        el.callBannerTitle.textContent = call.state === "RINGING" ? "Incoming Call on Phone" : "Active Call";
        el.callBannerSub.textContent = call.contact ? `${call.contact} (${call.number})` : (call.number || "Unknown");
        el.btnCallAnswer.classList.toggle("hidden", call.state !== "RINGING");
      } else {
        el.callBanner.classList.add("hidden");
      }

      const audio = d.audio || {};
      if (typeof audio.music_max === "number") {
        el.volMusic.max = audio.music_max;
        el.volMusic.value = audio.music;
      }
      if (typeof audio.ring_max === "number") {
        el.volRing.max = audio.ring_max;
        el.volRing.value = audio.ring;
      }
      if (typeof audio.alarm_max === "number") {
        el.volAlarm.max = audio.alarm_max;
        el.volAlarm.value = audio.alarm;
      }

      const totalGb = ((d.storage_total_bytes || 0) / (1024 * 1024 * 1024)).toFixed(1);
      el.telemetryStats.innerHTML = [
        ["Battery", `${d.battery}% ${d.charging ? "(Charging)" : ""} • ${d.battery_temp_c || 0}°C`],
        ["Storage", `${freeGb} GB free / ${totalGb} GB`],
        ["RAM Free", `${d.ram_free_mb || 0} MB / ${d.ram_total_mb || 0} MB`],
        ["Wi-Fi", `${d.wifi_ssid || "LAN"} (${d.wifi_speed_mbps || "--"} Mbps)`],
        ["Android", `Android ${d.android_version || "--"} (${d.model || ""})`],
        ["IP Address", `${d.ip || "--"}:${d.port || 47821}`],
      ]
        .map(([k, v]) => `<div class="stat-box"><div class="stat-lbl">${esc(k)}</div><div class="stat-val">${esc(v)}</div></div>`)
        .join("");

      const p = d.permissions || {};
      const permLabels = [
        ["All Files", p.files],
        ["Calls", p.call],
        ["Answer/End", p.answer_calls],
        ["Contacts", p.contacts],
        ["Call Logs", p.call_log],
        ["SMS", p.read_sms && p.send_sms],
        ["Notifications", p.notifications],
      ];
      el.permBadges.innerHTML = permLabels
        .map(([lbl, ok]) => `<span class="perm-badge ${ok ? "ok" : "warn"}">${ok ? "✓" : "!"} ${esc(lbl)}</span>`)
        .join("");
    } catch (_) {}
  }

  /* Phone Files Pane */
  async function loadPhoneDir(path) {
    const res = await apiGet(`/api/phone/files/list?path=${encodeURIComponent(path || "")}`);
    if (!res.ok) {
      el.phoneFileList.innerHTML = `<div class="empty-card">${esc(res.error || "Grant All Files Access on Phone")}</div>`;
      return;
    }
    state.phoneDir = res.path;
    el.phonePathText.textContent = res.rel || res.path;
    el.btnPhoneUp.disabled = !res.parent;
    el.btnPhoneUp.dataset.parent = res.parent || "";

    el.phoneShortcuts.innerHTML = (res.shortcuts || [])
      .map((s) => `<button class="sc-chip" data-path="${esc(s.path)}">${esc(s.label)}</button>`)
      .join("");
    el.phoneShortcuts.querySelectorAll(".sc-chip").forEach((b) => {
      b.addEventListener("click", () => loadPhoneDir(b.dataset.path));
    });

    const entries = res.entries || [];
    el.phoneFileList.innerHTML = entries.length
      ? entries
          .map((e) => {
            const ico = e.is_dir ? "📁" : "📄";
            const meta = e.is_dir ? "Folder" : fmtBytes(e.size);
            const saveBtn = !e.is_dir ? `<button class="act-btn save-pc-btn">Save to PC</button>` : "";
            const prevBtn = !e.is_dir ? `<button class="act-btn prev-btn">View</button>` : "";
            const delBtn = `<button class="act-btn del-phone-btn">Del</button>`;
            return `
              <div class="file-row" draggable="true" data-src="phone" data-path="${esc(e.path)}" data-name="${esc(e.name)}" data-dir="${e.is_dir ? "1" : "0"}" data-mime="${esc(e.mime || "application/octet-stream")}">
                <div class="file-left">
                  <span>${ico}</span>
                  <span class="file-name">${esc(e.name)}</span>
                </div>
                <span class="file-meta">${esc(meta)}</span>
                <div class="file-acts">${prevBtn}${saveBtn}${delBtn}</div>
              </div>
            `;
          })
          .join("")
      : `<div class="empty-card">Empty folder</div>`;

    el.phoneFileList.querySelectorAll(".file-row").forEach((row) => {
      const p = row.dataset.path;
      const name = row.dataset.name;
      const isDir = row.dataset.dir === "1";

      row.addEventListener("dblclick", () => {
        if (isDir) loadPhoneDir(p);
        else openPreview(p, name, row.dataset.mime);
      });
      if (isDir) {
        row.addEventListener("click", (ev) => {
          if (!ev.target.classList.contains("act-btn")) loadPhoneDir(p);
        });
        row.addEventListener("dragover", (ev) => {
          ev.preventDefault();
          row.classList.add("folder-drop-over");
        });
        row.addEventListener("dragleave", () => row.classList.remove("folder-drop-over"));
        row.addEventListener("drop", async (ev) => {
          ev.preventDefault();
          ev.stopPropagation();
          row.classList.remove("folder-drop-over");
          await handleDropToPhone(ev, p);
        });
      }

      row.addEventListener("dragstart", (ev) => {
        state.dragPayload = { source: "phone", path: p, name, isDir };
        ev.dataTransfer.effectAllowed = "copy";
        ev.dataTransfer.setData("text/plain", name);
        if (!isDir) {
          const dlUrl = `${window.location.origin}/api/phone/download?path=${encodeURIComponent(p)}`;
          ev.dataTransfer.setData("DownloadURL", `${row.dataset.mime || "application/octet-stream"}:${name}:${dlUrl}`);
        }
      });

      const prevBtn = row.querySelector(".prev-btn");
      if (prevBtn) prevBtn.addEventListener("click", (ev) => { ev.stopPropagation(); openPreview(p, name, row.dataset.mime); });

      const saveBtn = row.querySelector(".save-pc-btn");
      if (saveBtn) saveBtn.addEventListener("click", (ev) => {
        ev.stopPropagation();
        startTransferToPc(p, state.pcDir || "downloads", name);
      });

      const delBtn = row.querySelector(".del-phone-btn");
      if (delBtn) delBtn.addEventListener("click", async (ev) => {
        ev.stopPropagation();
        if (!confirm(`Delete "${name}" from phone?`)) return;
        const dr = await apiPost("/api/phone/files/delete", { path: p });
        toast(dr.ok ? `Deleted ${name}` : (dr.error || "Delete failed"));
        loadPhoneDir(state.phoneDir);
      });
    });
  }

  /* PC Files Pane */
  async function loadPcDir(path) {
    const res = await apiGet(`/api/pc/files?path=${encodeURIComponent(path || "")}`);
    if (!res.ok) {
      el.pcFileList.innerHTML = `<div class="empty-card">${esc(res.error || "Folder unavailable")}</div>`;
      return;
    }
    state.pcDir = res.path;
    el.pcPathText.textContent = res.path;
    el.btnPcUp.disabled = !res.parent;
    el.btnPcUp.dataset.parent = res.parent || "";

    el.pcShortcuts.innerHTML = (res.shortcuts || [])
      .map((s) => `<button class="sc-chip" data-path="${esc(s.path)}">${esc(s.label)}</button>`)
      .join("");
    el.pcShortcuts.querySelectorAll(".sc-chip").forEach((b) => {
      b.addEventListener("click", () => loadPcDir(b.dataset.path));
    });

    const entries = res.entries || [];
    el.pcFileList.innerHTML = entries.length
      ? entries
          .map((e) => {
            const ico = e.is_dir ? "📁" : "📄";
            const meta = e.is_dir ? "Folder" : fmtBytes(e.size);
            const sendBtn = !e.is_dir ? `<button class="act-btn send-phone-btn">To Phone</button>` : "";
            return `
              <div class="file-row" draggable="${!e.is_dir ? "true" : "false"}" data-src="pc" data-path="${esc(e.path)}" data-name="${esc(e.name)}" data-dir="${e.is_dir ? "1" : "0"}">
                <div class="file-left">
                  <span>${ico}</span>
                  <span class="file-name">${esc(e.name)}</span>
                </div>
                <span class="file-meta">${esc(meta)}</span>
                <div class="file-acts">${sendBtn}</div>
              </div>
            `;
          })
          .join("")
      : `<div class="empty-card">Empty folder</div>`;

    el.pcFileList.querySelectorAll(".file-row").forEach((row) => {
      const p = row.dataset.path;
      const name = row.dataset.name;
      const isDir = row.dataset.dir === "1";

      row.addEventListener("dblclick", () => {
        if (isDir) loadPcDir(p);
        else apiPost("/api/pc/open", { path: p });
      });
      if (isDir) {
        row.addEventListener("click", () => loadPcDir(p));
        row.addEventListener("dragover", (ev) => {
          if (state.dragPayload && state.dragPayload.source === "phone" && !state.dragPayload.isDir) {
            ev.preventDefault();
            row.classList.add("folder-drop-over");
          }
        });
        row.addEventListener("dragleave", () => row.classList.remove("folder-drop-over"));
        row.addEventListener("drop", (ev) => {
          ev.preventDefault();
          ev.stopPropagation();
          row.classList.remove("folder-drop-over");
          if (state.dragPayload && state.dragPayload.source === "phone" && !state.dragPayload.isDir) {
            startTransferToPc(state.dragPayload.path, p, state.dragPayload.name);
            state.dragPayload = null;
          }
        });
      }

      row.addEventListener("dragstart", (ev) => {
        state.dragPayload = { source: "pc", path: p, name, isDir };
        ev.dataTransfer.effectAllowed = "copy";
        ev.dataTransfer.setData("text/plain", name);
      });

      const sendBtn = row.querySelector(".send-phone-btn");
      if (sendBtn) sendBtn.addEventListener("click", (ev) => {
        ev.stopPropagation();
        startTransferToPhone(p, state.phoneDir);
      });
    });
  }

  /* Pane Drop Handlers */
  async function handleDropToPhone(ev, targetPhoneDir) {
    if (ev.dataTransfer && ev.dataTransfer.files && ev.dataTransfer.files.length > 0) {
      await uploadBrowserFiles(ev.dataTransfer.files, targetPhoneDir);
      return;
    }
    if (state.dragPayload && state.dragPayload.source === "pc" && !state.dragPayload.isDir) {
      await startTransferToPhone(state.dragPayload.path, targetPhoneDir);
      state.dragPayload = null;
    }
  }

  el.phonePane.addEventListener("dragover", (ev) => {
    ev.preventDefault();
    el.phonePane.classList.add("drag-over");
  });
  el.phonePane.addEventListener("dragleave", () => el.phonePane.classList.remove("drag-over"));
  el.phonePane.addEventListener("drop", async (ev) => {
    ev.preventDefault();
    el.phonePane.classList.remove("drag-over");
    await handleDropToPhone(ev, state.phoneDir);
  });

  el.pcPane.addEventListener("dragover", (ev) => {
    if (state.dragPayload && state.dragPayload.source === "phone" && !state.dragPayload.isDir) {
      ev.preventDefault();
      el.pcPane.classList.add("drag-over");
    }
  });
  el.pcPane.addEventListener("dragleave", () => el.pcPane.classList.remove("drag-over"));
  el.pcPane.addEventListener("drop", async (ev) => {
    ev.preventDefault();
    el.pcPane.classList.remove("drag-over");
    if (state.dragPayload && state.dragPayload.source === "phone" && !state.dragPayload.isDir) {
      await startTransferToPc(state.dragPayload.path, state.pcDir, state.dragPayload.name);
      state.dragPayload = null;
    }
  });

  document.addEventListener("dragend", () => {
    state.dragPayload = null;
    el.phonePane.classList.remove("drag-over");
    el.pcPane.classList.remove("drag-over");
    document.querySelectorAll(".folder-drop-over").forEach((n) => n.classList.remove("folder-drop-over"));
  });

  async function uploadBrowserFiles(fileList, phoneDir) {
    for (const file of fileList) {
      toast(`Uploading ${file.name} to phone...`);
      el.xferBarWrap.classList.remove("hidden");
      el.xferLabel.textContent = `-> Phone: ${file.name}`;
      el.xferFill.style.width = "35%";
      el.xferPct.textContent = "...";
      const r = await fetch(`/api/phone/upload?dir=${encodeURIComponent(phoneDir || "")}&name=${encodeURIComponent(file.name)}`, {
        method: "POST",
        headers: { "X-AirBridge-UI": "1" },
        body: file,
      });
      const data = await r.json();
      el.xferFill.style.width = "100%";
      el.xferPct.textContent = "100%";
      toast(data.ok ? `Uploaded ${file.name} to Phone!` : (data.error || "Upload failed"));
    }
    setTimeout(() => el.xferBarWrap.classList.add("hidden"), 1500);
    loadPhoneDir(state.phoneDir);
  }

  async function startTransferToPc(phonePath, pcDir, fileName) {
    const res = await apiPost("/api/transfer/to-pc", { phone_path: phonePath, pc_dir: pcDir, file_name: fileName });
    if (res.ok) watchTransferProgress("pc");
    else toast(res.error || "Transfer failed");
  }

  async function startTransferToPhone(pcPath, phoneDir) {
    const res = await apiPost("/api/transfer/to-phone", { pc_path: pcPath, phone_dir: phoneDir });
    if (res.ok) watchTransferProgress("phone");
    else toast(res.error || "Upload failed");
  }

  function watchTransferProgress(side) {
    if (state.xferTimer) clearInterval(state.xferTimer);
    el.xferBarWrap.classList.remove("hidden");
    state.xferTimer = setInterval(async () => {
      const st = await apiGet("/api/transfer/status");
      const pct = st.bytes_total > 0 ? Math.min(100, Math.round((st.bytes_done * 100) / st.bytes_total)) : 0;
      el.xferLabel.textContent = `${st.direction === "to_pc" ? "-> PC" : "-> Phone"}: ${st.file_name}`;
      el.xferFill.style.width = `${pct}%`;
      el.xferPct.textContent = `${pct}%`;
      if (!st.active) {
        clearInterval(state.xferTimer);
        state.xferTimer = null;
        toast(st.xfer_ok ? `${st.file_name}: ${st.message}` : (st.message || "Transfer failed"));
        setTimeout(() => el.xferBarWrap.classList.add("hidden"), 1800);
        if (side === "pc") loadPcDir(state.pcDir);
        else loadPhoneDir(state.phoneDir);
      }
    }, 250);
  }

  el.btnPhoneUp.addEventListener("click", () => { if (el.btnPhoneUp.dataset.parent) loadPhoneDir(el.btnPhoneUp.dataset.parent); });
  el.btnPcUp.addEventListener("click", () => { if (el.btnPcUp.dataset.parent) loadPcDir(el.btnPcUp.dataset.parent); });
  el.btnPhoneMkdir.addEventListener("click", async () => {
    const name = prompt("New folder name on Phone:");
    if (!name) return;
    await apiPost("/api/phone/files/mkdir", { path: state.phoneDir, name });
    loadPhoneDir(state.phoneDir);
  });
  el.btnPcMkdir.addEventListener("click", async () => {
    const name = prompt("New folder name on PC:");
    if (!name) return;
    await apiPost("/api/pc/mkdir", { path: state.pcDir, name });
    loadPcDir(state.pcDir);
  });
  el.btnPcOpenExplorer.addEventListener("click", () => apiPost("/api/pc/open", { path: state.pcDir }));
  el.btnPhoneUploadPicker.addEventListener("click", () => el.hiddenFileInput.click());
  el.hiddenFileInput.addEventListener("change", () => {
    if (el.hiddenFileInput.files.length) uploadBrowserFiles(el.hiddenFileInput.files, state.phoneDir);
    el.hiddenFileInput.value = "";
  });

  async function openPreview(path, name, mime) {
    el.previewTitle.textContent = name;
    const dlUrl = `/api/phone/download?path=${encodeURIComponent(path)}`;
    if ((mime || "").startsWith("image/")) {
      el.previewBody.innerHTML = `<img src="${dlUrl}" alt="${esc(name)}" />`;
    } else if ((mime || "").startsWith("text/") || (mime || "").includes("json")) {
      const r = await fetch(dlUrl);
      const txt = await r.text();
      el.previewBody.innerHTML = `<pre>${esc(txt.slice(0, 60000))}</pre>`;
    } else {
      el.previewBody.innerHTML = `<div style="padding:14px;">Preview not available for this format. Drag to PC pane or click Save to PC.<br><br><button class="btn btn-primary" id="btnPrevSave">Save to Current PC Folder</button></div>`;
      setTimeout(() => {
        const b = document.getElementById("btnPrevSave");
        if (b) b.addEventListener("click", () => { el.previewModal.classList.add("hidden"); startTransferToPc(path, state.pcDir, name); });
      }, 20);
    }
    el.previewModal.classList.remove("hidden");
  }
  el.btnClosePreview.addEventListener("click", () => el.previewModal.classList.add("hidden"));

  /* Calls, Contacts & SMS */
  ["1","2","3","4","5","6","7","8","9","*","0","#"].forEach((k) => {
    const b = document.createElement("button");
    b.className = "dial-key";
    b.textContent = k;
    b.addEventListener("click", () => { el.dialNumberInput.value += k; });
    el.dialPad.appendChild(b);
  });

  async function dialNumber(num) {
    const clean = (num || el.dialNumberInput.value).trim();
    if (!clean) return;
    const res = await apiPost("/api/phone/calls/dial", { number: clean });
    toast(res.message || res.error || "Dialing...");
  }
  el.btnDialNow.addEventListener("click", () => dialNumber());
  el.btnCallAnswer.addEventListener("click", () => apiPost("/api/phone/calls/action", { action: "answer" }));
  el.btnCallEnd.addEventListener("click", () => apiPost("/api/phone/calls/action", { action: "end" }));
  let spk = false;
  el.btnCallSpeaker.addEventListener("click", async () => {
    spk = !spk;
    await apiPost("/api/phone/calls/action", { action: spk ? "speaker_on" : "speaker_off" });
    el.btnCallSpeaker.textContent = spk ? "Speaker: ON" : "Speaker";
  });

  async function loadCallLogs() {
    const d = await apiGet("/api/phone/calls/log");
    const list = d.calls || [];
    el.callLogList.innerHTML = list.length
      ? list.map((c) => `
          <div class="list-item">
            <div class="list-item-col">
              <div class="list-main">${esc(c.name || c.number)}</div>
              <div class="list-sub">${esc(c.type)} • ${esc(c.number)} • ${c.duration || 0}s</div>
            </div>
            <button class="btn btn-sm btn-success redial-btn" data-num="${esc(c.number)}">Call</button>
          </div>
        `).join("")
      : `<div class="empty-card">${esc(d.error || "No call logs")}</div>`;
    el.callLogList.querySelectorAll(".redial-btn").forEach((b) => {
      b.addEventListener("click", () => dialNumber(b.dataset.num));
    });
  }

  async function loadContacts() {
    const d = await apiGet("/api/phone/contacts");
    state.contacts = d.contacts || [];
    renderContacts();
  }
  function renderContacts() {
    const q = el.contactSearchInput.value.trim().toLowerCase();
    const list = state.contacts.filter((c) => !q || c.name.toLowerCase().includes(q) || c.number.includes(q));
    el.contactsList.innerHTML = list.length
      ? list.slice(0, 120).map((c) => `
          <div class="list-item">
            <div class="list-item-col">
              <div class="list-main">${esc(c.name)}</div>
              <div class="list-sub">${esc(c.number)}</div>
            </div>
            <button class="btn btn-sm btn-success c-call" data-num="${esc(c.number)}">Call</button>
            <button class="btn btn-sm btn-ghost c-sms" data-num="${esc(c.number)}">SMS</button>
          </div>
        `).join("")
      : `<div class="empty-card">No contacts found</div>`;
    el.contactsList.querySelectorAll(".c-call").forEach((b) => b.addEventListener("click", () => dialNumber(b.dataset.num)));
    el.contactsList.querySelectorAll(".c-sms").forEach((b) => b.addEventListener("click", () => {
      el.smsToInput.value = b.dataset.num;
      el.smsBodyInput.focus();
    }));
  }
  el.contactSearchInput.addEventListener("input", renderContacts);
  el.btnRefreshCalls.addEventListener("click", loadCallLogs);
  el.btnRefreshContacts.addEventListener("click", loadContacts);

  async function loadSms() {
    const d = await apiGet("/api/phone/sms/list");
    const list = d.messages || [];
    el.smsList.innerHTML = list.length
      ? list.map((m) => `
          <div class="list-item">
            <div class="list-item-col">
              <div class="list-main">${esc(m.contact || m.address)} <span style="color:var(--muted);font-size:10px;">(${esc(m.type)})</span></div>
              <div class="list-sub">${esc(m.body)}</div>
            </div>
            <button class="btn btn-sm btn-ghost sms-reply" data-num="${esc(m.address)}">Reply</button>
          </div>
        `).join("")
      : `<div class="empty-card">${esc(d.error || "No SMS messages")}</div>`;
    el.smsList.querySelectorAll(".sms-reply").forEach((b) => b.addEventListener("click", () => {
      el.smsToInput.value = b.dataset.num;
      el.smsBodyInput.focus();
    }));
  }
  el.btnRefreshSms.addEventListener("click", loadSms);
  el.smsForm.addEventListener("submit", async (e) => {
    e.preventDefault();
    const res = await apiPost("/api/phone/sms/send", {
      number: el.smsToInput.value.trim(),
      body: el.smsBodyInput.value.trim(),
    });
    toast(res.message || res.error || "SMS sent");
    if (res.ok) { el.smsBodyInput.value = ""; loadSms(); }
  });

  /* Device Controls */
  el.btnRingStart.addEventListener("click", async () => {
    await apiPost("/api/phone/control/ring", { start: true });
    toast("Ringing phone!");
  });
  el.btnRingStop.addEventListener("click", async () => {
    await apiPost("/api/phone/control/ring", { start: false });
    toast("Stopped ring");
  });
  document.querySelectorAll(".media-btn").forEach((b) => {
    b.addEventListener("click", () => apiPost("/api/phone/control/media", { action: b.dataset.action }));
  });
  [["music", el.volMusic], ["ring", el.volRing], ["alarm", el.volAlarm]].forEach(([stream, slider]) => {
    slider.addEventListener("change", () => {
      apiPost("/api/phone/control/media", { action: "set_volume", stream, value: parseInt(slider.value, 10) });
    });
  });

  el.btnClipPush.addEventListener("click", async () => {
    const r = await apiPost("/api/clipboard/push", {});
    if (r.ok) { el.clipPreviewBox.value = r.text || ""; toast("Sent PC clipboard to phone!"); }
    else toast(r.error || "Clipboard push failed");
  });
  el.btnClipPull.addEventListener("click", async () => {
    const r = await apiPost("/api/clipboard/pull", {});
    if (r.ok) { el.clipPreviewBox.value = r.text || ""; toast("Copied phone clipboard to PC!"); }
    else toast(r.error || "Clipboard pull failed");
  });
  el.openUrlForm.addEventListener("submit", async (e) => {
    e.preventDefault();
    const r = await apiPost("/api/phone/open-url", { url: el.openUrlInput.value.trim() });
    toast(r.ok ? "Opened URL on phone!" : (r.error || "Invalid URL"));
  });
  el.btnForgetPhone.addEventListener("click", async () => {
    if (!confirm("Unpair this phone?")) return;
    await apiPost("/api/forget", {});
    setConnectedUi(false, null);
    refreshDevices();
  });

  /* Apps & Notifications */
  async function loadNotifications() {
    const d = await apiGet("/api/phone/notifications");
    el.notifHint.classList.toggle("hidden", !!d.enabled);
    const list = d.notifications || [];
    el.notifList.innerHTML = list.length
      ? list.map((n) => `
          <div class="list-item">
            <div class="list-item-col">
              <div class="list-main">${esc(n.app)} — ${esc(n.title)}</div>
              <div class="list-sub">${esc(n.text)}</div>
            </div>
          </div>
        `).join("")
      : `<div class="empty-card">No notifications received yet</div>`;
  }
  async function loadApps() {
    const d = await apiGet("/api/phone/apps");
    state.apps = d.apps || [];
    renderApps();
  }
  function renderApps() {
    const q = el.appSearchInput.value.trim().toLowerCase();
    const list = state.apps.filter((a) => !q || a.name.toLowerCase().includes(q));
    el.appsList.innerHTML = list.map((a) => `
      <div class="app-tile">
        <span class="file-name">${esc(a.name)}</span>
        <button class="btn btn-sm btn-primary open-app-btn" data-pkg="${esc(a.package)}">Open</button>
      </div>
    `).join("");
    el.appsList.querySelectorAll(".open-app-btn").forEach((b) => {
      b.addEventListener("click", async () => {
        const r = await apiPost("/api/phone/apps/launch", { package: b.dataset.pkg });
        toast(r.ok ? "Launched on phone" : (r.error || "Failed"));
      });
    });
  }
  el.appSearchInput.addEventListener("input", renderApps);
  el.btnRefreshNotifs.addEventListener("click", loadNotifications);
  el.btnRefreshApps.addEventListener("click", loadApps);

  refreshDevices();
  refreshRdpStatus();
  setInterval(refreshDevices, 2500);
  setInterval(refreshRdpStatus, 1200);
  setInterval(() => { if (state.connected) pollTelemetry(); }, 1500);

  async function refreshRdpStatus() {
    try {
      const d = await apiGet("/api/rdp/status");
      if (!d.ok) return;
      rdpEnabledState = !!d.rdp_enabled;
      const ips = (d.ips && d.ips.length) ? d.ips.join(", ") : "Check Wi-Fi";
      if (el.rdpHostAddr) {
        el.rdpHostAddr.textContent = `PC IP: ${ips}  •  Port: ${d.rdp_port}`;
      }
      if (el.rdpHostPin) {
        el.rdpHostPin.textContent = d.pin || "------";
      }
      if (el.btnRdpToggle) {
        el.btnRdpToggle.textContent = rdpEnabledState ? "Remote: ON" : "Remote: OFF";
        el.btnRdpToggle.className = `btn btn-sm ${rdpEnabledState ? "btn-success" : "btn-danger"}`;
      }
      if (el.btnRdpToggle2) {
        el.btnRdpToggle2.textContent = rdpEnabledState ? "Remote Control: ON" : "Remote Control: OFF";
      }
      if (el.rdpWorkspaceStatus) {
        el.rdpWorkspaceStatus.textContent = `Phone -> PC Remote Desktop: ${rdpEnabledState ? "ON" : "OFF"} • IP: ${ips}:${d.rdp_port} • PIN: ${d.pin} • Trusted phones: ${d.trusted_count || 0}`;
      }

      const pend = d.pending || {};
      if (pend.active) {
        pendingRdpDeviceId = pend.device_id || "";
        el.rdpPendingBanner.classList.remove("hidden");
        el.rdpPendingTitle.textContent = `"${pend.name || "Phone"}" wants to control your PC`;
        el.rdpPendingSub.textContent = `${pend.model || "Android"} (${pend.ip || ""}) requesting screen & mouse/keyboard control`;
      } else {
        pendingRdpDeviceId = "";
        el.rdpPendingBanner.classList.add("hidden");
      }

      const sess = d.session || {};
      if (sess.active) {
        el.rdpActiveBanner.classList.remove("hidden");
        el.rdpActiveTitle.textContent = `Remote Control Active: ${sess.phone_name || "Phone"}`;
        el.rdpActiveSub.textContent = `Viewing & controlling PC from ${sess.phone_ip || "Wi-Fi"} (${sess.fps} FPS • ${sess.scale}% scale)`;
      } else {
        el.rdpActiveBanner.classList.add("hidden");
      }
    } catch (_) {}
  }

  if (el.btnRdpAllow) {
    el.btnRdpAllow.addEventListener("click", async () => {
      await apiPost("/api/rdp/pair/resolve", { device_id: pendingRdpDeviceId, approve: true });
      toast("Approved Remote Control for phone");
      refreshRdpStatus();
    });
  }
  if (el.btnRdpDeny) {
    el.btnRdpDeny.addEventListener("click", async () => {
      await apiPost("/api/rdp/pair/resolve", { device_id: pendingRdpDeviceId, approve: false });
      toast("Denied Remote Control request");
      refreshRdpStatus();
    });
  }
  if (el.btnRdpStopSession) {
    el.btnRdpStopSession.addEventListener("click", async () => {
      await apiPost("/api/rdp/disconnect", {});
      toast("Stopped phone Remote Control session");
      refreshRdpStatus();
    });
  }
  if (el.btnRdpRotatePin) {
    el.btnRdpRotatePin.addEventListener("click", async () => {
      await apiPost("/api/rdp/pin/rotate", {});
      refreshRdpStatus();
      toast("Generated new PC Remote PIN");
    });
  }
  async function toggleRdp() {
    await apiPost("/api/rdp/toggle", { enabled: !rdpEnabledState });
    refreshRdpStatus();
    toast(!rdpEnabledState ? "Remote Control enabled" : "Remote Control disabled");
  }
  if (el.btnRdpToggle) el.btnRdpToggle.addEventListener("click", toggleRdp);
  if (el.btnRdpToggle2) el.btnRdpToggle2.addEventListener("click", toggleRdp);
  if (el.btnRdpUnpairAll) {
    el.btnRdpUnpairAll.addEventListener("click", async () => {
      if (!confirm("Reset all phones paired for Remote Control?")) return;
      await apiPost("/api/rdp/unpair-all", {});
      refreshRdpStatus();
      toast("Cleared trusted remote control phones");
    });
  }
})();
