package com.airbridge.companion;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

public class MainActivity extends Activity {

    private static final int REQ_RUNTIME_PERMS = 101;

    private TextView statusPill;
    private LinearLayout pairRequestCard;
    private TextView pairRequestText;
    private Button btnApprovePair;
    private Button btnDenyPair;
    private EditText deviceNameInput;
    private TextView networkInfoText;
    private TextView pinText;
    private TextView permStatusText;
    private TextView pairedListText;
    private TextView activityLogText;
    private LinearLayout pcListContainer;
    private Button btnScanPcs;

    private final Handler uiHandler = new Handler(Looper.getMainLooper());
    private String currentPendingClientId = null;
    private String lastPcRenderSig = "";
    private volatile boolean pairDialogActive = false;

    private final Runnable refreshTicker = new Runnable() {
        @Override
        public void run() {
            refreshUi();
            uiHandler.postDelayed(this, 1500);
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_main);

        statusPill = (TextView) findViewById(R.id.statusPill);
        pairRequestCard = (LinearLayout) findViewById(R.id.pairRequestCard);
        pairRequestText = (TextView) findViewById(R.id.pairRequestText);
        btnApprovePair = (Button) findViewById(R.id.btnApprovePair);
        btnDenyPair = (Button) findViewById(R.id.btnDenyPair);
        deviceNameInput = (EditText) findViewById(R.id.deviceNameInput);
        networkInfoText = (TextView) findViewById(R.id.networkInfoText);
        pinText = (TextView) findViewById(R.id.pinText);
        permStatusText = (TextView) findViewById(R.id.permStatusText);
        pairedListText = (TextView) findViewById(R.id.pairedListText);
        activityLogText = (TextView) findViewById(R.id.activityLogText);
        pcListContainer = (LinearLayout) findViewById(R.id.pcListContainer);
        btnScanPcs = (Button) findViewById(R.id.btnScanPcs);

        BridgeState state = BridgeState.get(this);
        deviceNameInput.setText(state.getDeviceName());

        btnScanPcs.setOnClickListener(v -> triggerPcScan());
        findViewById(R.id.btnManualPcIp).setOnClickListener(v -> showManualPcIpDialog());

        findViewById(R.id.btnSaveName).setOnClickListener(v -> {
            String name = deviceNameInput.getText().toString().trim();
            if (!name.isEmpty()) {
                state.setDeviceName(name);
                Toast.makeText(this, "Saved device name: " + name, Toast.LENGTH_SHORT).show();
                startBridgeService();
            }
        });

        findViewById(R.id.btnToggleService).setOnClickListener(v -> {
            Intent stop = new Intent(this, BridgeService.class);
            stop.setAction(BridgeService.ACTION_STOP);
            startService(stop);
            uiHandler.postDelayed(this::startBridgeService, 450);
        });

        btnApprovePair.setOnClickListener(v -> {
            if (currentPendingClientId != null) {
                state.resolvePairRequest(currentPendingClientId, true);
                refreshUi();
            }
        });

        btnDenyPair.setOnClickListener(v -> {
            if (currentPendingClientId != null) {
                state.resolvePairRequest(currentPendingClientId, false);
                refreshUi();
            }
        });

        findViewById(R.id.btnGrantPerms).setOnClickListener(v -> requestCoreRuntimePermissions());
        findViewById(R.id.btnGrantFiles).setOnClickListener(v -> requestAllFilesAccess());
        findViewById(R.id.btnNotifAccess).setOnClickListener(v -> {
            try {
                startActivity(new Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS));
            } catch (Exception e) {
                Toast.makeText(this, "Open Settings -> Notifications -> Notification Access", Toast.LENGTH_LONG).show();
            }
        });
        findViewById(R.id.btnClearPaired).setOnClickListener(v -> {
            state.clearTrusted();
            refreshUi();
        });

        state.setListener(() -> uiHandler.post(this::refreshUi));
        requestNotificationPermissionIfNeeded();
        startBridgeService();
    }

    @Override
    protected void onResume() {
        super.onResume();
        lastPcRenderSig = "";
        refreshUi();
        uiHandler.removeCallbacks(refreshTicker);
        uiHandler.postDelayed(refreshTicker, 1500);
    }

    @Override
    protected void onPause() {
        uiHandler.removeCallbacks(refreshTicker);
        super.onPause();
    }

    private void startBridgeService() {
        Intent svc = new Intent(this, BridgeService.class);
        svc.setAction(BridgeService.ACTION_START);
        if (Build.VERSION.SDK_INT >= 26) {
            startForegroundService(svc);
        } else {
            startService(svc);
        }
    }

    private void requestNotificationPermissionIfNeeded() {
        if (Build.VERSION.SDK_INT >= 33 && !DeviceOps.hasPerm(this, Manifest.permission.POST_NOTIFICATIONS)) {
            requestPermissions(new String[]{ Manifest.permission.POST_NOTIFICATIONS }, REQ_RUNTIME_PERMS);
        }
    }

    private void requestCoreRuntimePermissions() {
        List<String> needed = new ArrayList<>();
        String[] wanted = new String[]{
                Manifest.permission.CALL_PHONE,
                Manifest.permission.READ_PHONE_STATE,
                Manifest.permission.ANSWER_PHONE_CALLS,
                Manifest.permission.READ_CONTACTS,
                Manifest.permission.READ_CALL_LOG,
                Manifest.permission.READ_SMS,
                Manifest.permission.SEND_SMS,
                Manifest.permission.READ_EXTERNAL_STORAGE,
                Manifest.permission.WRITE_EXTERNAL_STORAGE
        };
        for (String p : wanted) {
            if (!DeviceOps.hasPerm(this, p)) {
                needed.add(p);
            }
        }
        if (Build.VERSION.SDK_INT >= 33) {
            needed.add(Manifest.permission.POST_NOTIFICATIONS);
            needed.add(Manifest.permission.READ_MEDIA_IMAGES);
            needed.add(Manifest.permission.READ_MEDIA_VIDEO);
            needed.add(Manifest.permission.READ_MEDIA_AUDIO);
        }
        if (needed.isEmpty()) {
            Toast.makeText(this, "All Phone/Contacts/SMS permissions already granted!", Toast.LENGTH_SHORT).show();
        } else {
            requestPermissions(needed.toArray(new String[0]), REQ_RUNTIME_PERMS);
        }
    }

    private void requestAllFilesAccess() {
        if (Build.VERSION.SDK_INT >= 30) {
            if (DeviceOps.hasAllFilesAccess(this)) {
                Toast.makeText(this, "All Files Access already enabled!", Toast.LENGTH_SHORT).show();
                return;
            }
            try {
                Intent i = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION);
                i.setData(Uri.parse("package:" + getPackageName()));
                startActivity(i);
            } catch (Exception e) {
                startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
            }
        } else {
            requestCoreRuntimePermissions();
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        refreshUi();
        startBridgeService();
    }

    private void refreshUi() {
        BridgeState state = BridgeState.get(this);

        if (state.isRunning()) {
            statusPill.setText("READY ON WI-FI");
            statusPill.setTextColor(0xFF34D399);
            statusPill.setBackgroundColor(0xFF132A24);
        } else {
            statusPill.setText("STOPPED");
            statusPill.setTextColor(0xFFFCA5A5);
            statusPill.setBackgroundColor(0xFF331B20);
        }

        List<String> ips = DeviceOps.getLocalIpv4Addresses();
        String ipDisplay = ips.isEmpty() ? "Connect to Wi-Fi / Hotspot" : String.join(", ", ips);
        networkInfoText.setText("IP: " + ipDisplay + "  •  Port: " + state.getActivePort());
        pinText.setText(state.getPairingPin());

        BridgeState.PairRequest pending = state.getFirstPendingRequest();
        if (pending != null) {
            currentPendingClientId = pending.clientId;
            pairRequestCard.setVisibility(View.VISIBLE);
            pairRequestText.setText("\"" + pending.pcName + "\" (" + pending.remoteIp + ") wants to connect");
        } else {
            currentPendingClientId = null;
            pairRequestCard.setVisibility(View.GONE);
        }

        StringBuilder perms = new StringBuilder();
        perms.append(DeviceOps.hasAllFilesAccess(this) ? "✅" : "⚠️").append(" All Files Drag & Drop\n");
        perms.append(DeviceOps.hasPerm(this, Manifest.permission.CALL_PHONE) ? "✅" : "⚠️").append(" Place & Manage Calls\n");
        perms.append(DeviceOps.hasPerm(this, Manifest.permission.READ_CONTACTS) ? "✅" : "⚠️").append(" Contacts & Call History\n");
        perms.append(DeviceOps.hasPerm(this, Manifest.permission.READ_SMS) ? "✅" : "⚠️").append(" SMS Inbox & Send\n");
        perms.append(DeviceOps.hasNotificationAccess(this) ? "✅" : "⚠️").append(" Notification Mirroring (optional)");
        permStatusText.setText(perms.toString().trim());

        pairedListText.setText(state.getTrustedSummary());
        activityLogText.setText(state.getLogsText());
        renderPcHosts(state.getPcHosts());
    }

    private void triggerPcScan() {
        btnScanPcs.setEnabled(false);
        btnScanPcs.setText("Scanning...");
        new Thread(() -> {
            BridgeService.discoverPcsNow(this);
            uiHandler.post(() -> {
                btnScanPcs.setEnabled(true);
                btnScanPcs.setText("Scan PCs");
                lastPcRenderSig = "";
                refreshUi();
                int cnt = BridgeState.get(this).getPcHosts().size();
                Toast.makeText(this, cnt > 0 ? ("Found " + cnt + " PC(s)") : "No PC found on Wi-Fi yet", Toast.LENGTH_SHORT).show();
            });
        }, "AirBridge-PcScan").start();
    }

    private void showManualPcIpDialog() {
        final EditText input = new EditText(this);
        input.setHint("e.g. 192.168.1.10 or 192.168.1.10:47825");
        input.setSingleLine(true);
        new AlertDialog.Builder(this)
                .setTitle("Connect to PC IP")
                .setMessage("Enter the PC IP shown in AirBridge PC window:")
                .setView(input)
                .setPositiveButton("Connect", (d, w) -> {
                    String raw = input.getText().toString().trim();
                    if (raw.isEmpty()) return;
                    String ip = raw;
                    int port = 47825;
                    int colon = raw.indexOf(':');
                    if (colon > 0) {
                        ip = raw.substring(0, colon).trim();
                        try { port = Integer.parseInt(raw.substring(colon + 1).trim()); } catch (Exception ignored) {}
                    }
                    probeAndConnectPc(ip, port);
                })
                .setNegativeButton("Cancel", null)
                .show();
    }

    private void probeAndConnectPc(final String ip, final int port) {
        Toast.makeText(this, "Checking " + ip + ":" + port + "...", Toast.LENGTH_SHORT).show();
        new Thread(() -> {
            JSONObject res = RdpClient.httpJson(ip, port, "GET", "/rdp/ping", null, 3000);
            uiHandler.post(() -> {
                if (res.optBoolean("ok")) {
                    String pcId = res.optString("pc_id", ip);
                    String pcName = res.optString("pc_name", "Windows PC");
                    int rPort = res.optInt("rdp_port", port);
                    boolean enabled = res.optBoolean("rdp_enabled", true);
                    BridgeState st = BridgeState.get(this);
                    st.upsertDiscoveredPc(pcId, pcName, ip, rPort, enabled);
                    lastPcRenderSig = "";
                    refreshUi();
                    for (BridgeState.PcHost h : st.getPcHosts()) {
                        if (pcId.equals(h.pcId)) {
                            connectToPc(h);
                            return;
                        }
                    }
                } else {
                    Toast.makeText(this, "No AirBridge PC found at " + ip + ":" + port, Toast.LENGTH_LONG).show();
                }
            });
        }, "AirBridge-PcProbe").start();
    }

    private void renderPcHosts(List<BridgeState.PcHost> hosts) {
        StringBuilder sig = new StringBuilder();
        for (BridgeState.PcHost h : hosts) {
            sig.append(h.pcId).append('|').append(h.pcName).append('|').append(h.ip).append('|')
               .append(h.rdpPort).append('|').append(h.hasToken()).append('|').append(h.isOnlineNow()).append(';');
        }
        String sigStr = sig.toString();
        if (sigStr.equals(lastPcRenderSig)) return;
        lastPcRenderSig = sigStr;

        pcListContainer.removeAllViews();
        if (hosts.isEmpty()) {
            TextView empty = new TextView(this);
            empty.setText("No PC discovered yet. Open AirBridge on your PC on the same Wi-Fi/Hotspot and tap Scan PCs.");
            empty.setTextColor(0xFF94A3B8);
            empty.setTextSize(12f);
            pcListContainer.addView(empty);
            return;
        }

        float dens = getResources().getDisplayMetrics().density;
        int pad = Math.round(10 * dens);
        for (final BridgeState.PcHost host : hosts) {
            LinearLayout row = new LinearLayout(this);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setBackgroundColor(0xFF0B1120);
            row.setPadding(pad, pad, pad, pad);
            LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT
            );
            rlp.bottomMargin = Math.round(8 * dens);
            row.setLayoutParams(rlp);

            LinearLayout info = new LinearLayout(this);
            info.setOrientation(LinearLayout.VERTICAL);
            info.setLayoutParams(new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

            TextView title = new TextView(this);
            title.setText(host.pcName);
            title.setTextColor(0xFFF8FAFC);
            title.setTextSize(15f);
            title.setTypeface(null, android.graphics.Typeface.BOLD);

            TextView sub = new TextView(this);
            String statusBadge = host.hasToken() ? "Paired" : "Pair Needed";
            String netBadge = host.isOnlineNow() ? "Online" : "Saved";
            sub.setText(host.ip + ":" + host.rdpPort + " • " + netBadge + " • " + statusBadge);
            sub.setTextColor(host.hasToken() ? 0xFF34D399 : 0xFF94A3B8);
            sub.setTextSize(11.5f);

            info.addView(title);
            info.addView(sub);

            Button btnCtrl = new Button(this);
            btnCtrl.setText(host.hasToken() ? "Control PC" : "Pair & Control");
            btnCtrl.setTextColor(0xFFFFFFFF);
            btnCtrl.setBackgroundColor(host.hasToken() ? 0xFF10B981 : 0xFF2563EB);
            btnCtrl.setTextSize(12f);
            btnCtrl.setPadding(Math.round(12 * dens), 0, Math.round(12 * dens), 0);
            btnCtrl.setOnClickListener(v -> connectToPc(host));

            row.addView(info);
            row.addView(btnCtrl);
            pcListContainer.addView(row);
        }
    }

    private void connectToPc(BridgeState.PcHost host) {
        if (!host.rdpEnabled) {
            Toast.makeText(this, "Remote Control is turned OFF in AirBridge PC", Toast.LENGTH_LONG).show();
            return;
        }
        if (host.hasToken()) {
            launchRemoteDesktop(host);
            return;
        }
        startPcPairingFlow(host);
    }

    private void launchRemoteDesktop(BridgeState.PcHost host) {
        Intent i = new Intent(this, RemoteDesktopActivity.class);
        i.putExtra(RemoteDesktopActivity.EXTRA_PC_ID, host.pcId);
        i.putExtra(RemoteDesktopActivity.EXTRA_PC_NAME, host.pcName);
        i.putExtra(RemoteDesktopActivity.EXTRA_IP, host.ip);
        i.putExtra(RemoteDesktopActivity.EXTRA_PORT, host.rdpPort);
        i.putExtra(RemoteDesktopActivity.EXTRA_TOKEN, host.rdpToken);
        startActivity(i);
    }

    private void startPcPairingFlow(final BridgeState.PcHost host) {
        final BridgeState st = BridgeState.get(this);
        new Thread(() -> {
            JSONObject reqBody = new JSONObject();
            try {
                reqBody.put("device_id", st.getDeviceId());
                reqBody.put("name", st.getDeviceName());
                reqBody.put("model", Build.MODEL);
            } catch (Exception ignored) {}
            JSONObject res = RdpClient.httpJson(host.ip, host.rdpPort, "POST", "/rdp/pair/request", reqBody.toString(), 4000);
            uiHandler.post(() -> {
                if (!res.optBoolean("ok")) {
                    Toast.makeText(this, res.optString("error", "Cannot reach PC on Wi-Fi"), Toast.LENGTH_LONG).show();
                    return;
                }
                showPcPairDialog(host);
            });
        }, "AirBridge-PcPairReq").start();
    }

    private void showPcPairDialog(final BridgeState.PcHost host) {
        final BridgeState st = BridgeState.get(this);
        LinearLayout wrap = new LinearLayout(this);
        wrap.setOrientation(LinearLayout.VERTICAL);
        int pad = Math.round(16 * getResources().getDisplayMetrics().density);
        wrap.setPadding(pad, pad, pad, pad);

        TextView msg = new TextView(this);
        msg.setText("Click 'Allow Control' on \"" + host.pcName + "\", OR enter the 6-digit Remote PIN shown on your PC:");
        wrap.addView(msg);

        final EditText pinInput = new EditText(this);
        pinInput.setHint("6-digit PC Remote PIN");
        pinInput.setInputType(InputType.TYPE_CLASS_NUMBER);
        pinInput.setMaxEms(6);
        wrap.addView(pinInput);

        final TextView statusTxt = new TextView(this);
        statusTxt.setText("Waiting for approval on PC...");
        statusTxt.setPadding(0, pad / 2, 0, 0);
        wrap.addView(statusTxt);

        pairDialogActive = true;
        final AlertDialog dlg = new AlertDialog.Builder(this)
                .setTitle("Pair with " + host.pcName)
                .setView(wrap)
                .setPositiveButton("Verify PIN", null)
                .setNegativeButton("Cancel", (d, w) -> pairDialogActive = false)
                .setOnDismissListener(d -> pairDialogActive = false)
                .create();
        dlg.show();

        dlg.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            String pin = pinInput.getText().toString().trim();
            if (pin.isEmpty()) return;
            statusTxt.setText("Verifying PIN...");
            new Thread(() -> {
                JSONObject body = new JSONObject();
                try {
                    body.put("device_id", st.getDeviceId());
                    body.put("name", st.getDeviceName());
                    body.put("pin", pin);
                } catch (Exception ignored) {}
                JSONObject resp = RdpClient.httpJson(host.ip, host.rdpPort, "POST", "/rdp/pair/pin", body.toString(), 4000);
                uiHandler.post(() -> {
                    if (!pairDialogActive) return;
                    if (resp.optBoolean("ok") && !resp.optString("token", "").isEmpty()) {
                        pairDialogActive = false;
                        dlg.dismiss();
                        st.savePcRdpToken(host.pcId, host.pcName, host.ip, host.rdpPort, true, resp.optString("token"));
                        lastPcRenderSig = "";
                        refreshUi();
                        launchRemoteDesktop(host);
                    } else {
                        statusTxt.setText(resp.optString("error", "Invalid PIN"));
                    }
                });
            }, "AirBridge-PcPin").start();
        });

        final Runnable pollTask = new Runnable() {
            @Override
            public void run() {
                final Runnable self = this;
                if (!pairDialogActive) return;
                new Thread(() -> {
                    String path = "/rdp/pair/poll?device_id=" + Uri.encode(st.getDeviceId());
                    JSONObject p = RdpClient.httpJson(host.ip, host.rdpPort, "GET", path, null, 2500);
                    uiHandler.post(() -> {
                        if (!pairDialogActive) return;
                        String status = p.optString("status", "");
                        if ("approved".equals(status) && !p.optString("token", "").isEmpty()) {
                            pairDialogActive = false;
                            dlg.dismiss();
                            st.savePcRdpToken(host.pcId, host.pcName, host.ip, host.rdpPort, true, p.optString("token"));
                            lastPcRenderSig = "";
                            refreshUi();
                            launchRemoteDesktop(host);
                        } else if ("denied".equals(status)) {
                            pairDialogActive = false;
                            statusTxt.setText("Denied on PC.");
                        } else {
                            uiHandler.postDelayed(self, 1000L);
                        }
                    });
                }, "AirBridge-PcPoll").start();
            }
        };
        uiHandler.postDelayed(pollTask, 1000L);
    }
}
