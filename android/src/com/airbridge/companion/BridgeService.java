package com.airbridge.companion;

import android.Manifest;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.IBinder;
import android.telephony.PhoneStateListener;
import android.telephony.TelephonyManager;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.InterfaceAddress;
import java.net.NetworkInterface;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.net.URLDecoder;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public class BridgeService extends Service {

    public static final String ACTION_START = "com.airbridge.START";
    public static final String ACTION_STOP = "com.airbridge.STOP";
    private static final String CHANNEL_ID = "airbridge_live_channel";
    private static final int NOTIF_ID = 4782;

    private volatile boolean active = false;
    private ServerSocket httpServer;
    private DatagramSocket discoverySocket;
    private ExecutorService pool;
    private WifiManager.WifiLock wifiLock;
    private TelephonyManager telephonyManager;
    private PhoneStateListener phoneListener;

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent != null && ACTION_STOP.equals(intent.getAction())) {
            stopBridge();
            stopSelf();
            return START_NOT_STICKY;
        }
        startForegroundCompat();
        startBridge();
        return START_STICKY;
    }

    @Override
    public void onDestroy() {
        stopBridge();
        super.onDestroy();
    }

    private void startForegroundCompat() {
        NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (Build.VERSION.SDK_INT >= 26 && nm != null) {
            NotificationChannel ch = new NotificationChannel(
                    CHANNEL_ID, "AirBridge Connection Service", NotificationManager.IMPORTANCE_LOW
            );
            ch.setDescription("Keeps your phone discoverable and connected to AirBridge PC");
            nm.createNotificationChannel(ch);
        }

        Intent openIntent = new Intent(this, MainActivity.class);
        int piFlags = PendingIntent.FLAG_UPDATE_CURRENT;
        if (Build.VERSION.SDK_INT >= 23) piFlags |= PendingIntent.FLAG_IMMUTABLE;
        PendingIntent pi = PendingIntent.getActivity(this, 0, openIntent, piFlags);

        Notification.Builder nb = Build.VERSION.SDK_INT >= 26
                ? new Notification.Builder(this, CHANNEL_ID)
                : new Notification.Builder(this);

        List<String> ips = DeviceOps.getLocalIpv4Addresses();
        String ipStr = ips.isEmpty() ? "Waiting for Wi-Fi" : ips.get(0);
        BridgeState st = BridgeState.get(this);

        Notification notif = nb
                .setContentTitle("AirBridge Active: " + st.getDeviceName())
                .setContentText("Wi-Fi: " + ipStr + ":" + st.getActivePort() + " • PIN: " + st.getPairingPin())
                .setSmallIcon(R.drawable.ic_launcher)
                .setContentIntent(pi)
                .setOngoing(true)
                .build();

        if (Build.VERSION.SDK_INT >= 29) {
            startForeground(NOTIF_ID, notif, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
        } else {
            startForeground(NOTIF_ID, notif);
        }
    }

    private synchronized void startBridge() {
        if (active) return;
        active = true;
        BridgeState state = BridgeState.get(this);
        pool = Executors.newFixedThreadPool(16);

        try {
            WifiManager wm = (WifiManager) getApplicationContext().getSystemService(Context.WIFI_SERVICE);
            if (wm != null) {
                wifiLock = wm.createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF, "AirBridge:WifiLock");
                wifiLock.setReferenceCounted(false);
                wifiLock.acquire();
            }
        } catch (Exception ignored) {}

        registerCallListener();

        Thread httpThread = new Thread(this::runHttpServer, "AirBridge-HTTP");
        httpThread.setDaemon(true);
        httpThread.start();

        Thread udpListenThread = new Thread(this::runUdpDiscoveryListener, "AirBridge-UDP-Listen");
        udpListenThread.setDaemon(true);
        udpListenThread.start();

        Thread udpBeaconThread = new Thread(this::runUdpBeaconLoop, "AirBridge-UDP-Beacon");
        udpBeaconThread.setDaemon(true);
        udpBeaconThread.start();

        state.setRunning(true);
        state.addLog("AirBridge service started.");
    }

    @SuppressWarnings("deprecation")
    private void registerCallListener() {
        try {
            if (!DeviceOps.hasPerm(this, Manifest.permission.READ_PHONE_STATE)) return;
            telephonyManager = (TelephonyManager) getSystemService(Context.TELEPHONY_SERVICE);
            if (telephonyManager == null) return;
            phoneListener = new PhoneStateListener() {
                @Override
                public void onCallStateChanged(int stateCode, String phoneNumber) {
                    String stName = "IDLE";
                    if (stateCode == TelephonyManager.CALL_STATE_RINGING) stName = "RINGING";
                    else if (stateCode == TelephonyManager.CALL_STATE_OFFHOOK) stName = "OFFHOOK";
                    String num = phoneNumber != null ? phoneNumber : "";
                    String contact = num.isEmpty() ? "" : DeviceOps.lookupContactName(BridgeService.this, num);
                    BridgeState.get(BridgeService.this).updateCallState(stName, num, contact);
                }
            };
            telephonyManager.listen(phoneListener, PhoneStateListener.LISTEN_CALL_STATE);
        } catch (Exception ignored) {}
    }

    @SuppressWarnings("deprecation")
    private synchronized void stopBridge() {
        active = false;
        BridgeState.get(this).setRunning(false);
        try {
            if (telephonyManager != null && phoneListener != null) {
                telephonyManager.listen(phoneListener, PhoneStateListener.LISTEN_NONE);
            }
        } catch (Exception ignored) {}
        try { if (httpServer != null) httpServer.close(); } catch (Exception ignored) {}
        try { if (discoverySocket != null) discoverySocket.close(); } catch (Exception ignored) {}
        if (pool != null) pool.shutdownNow();
        try {
            if (wifiLock != null && wifiLock.isHeld()) wifiLock.release();
        } catch (Exception ignored) {}
    }

    private byte[] buildBeaconPayload() {
        JSONObject o = new JSONObject();
        BridgeState st = BridgeState.get(this);
        try {
            JSONObject tel = DeviceOps.getTelemetry(this);
            o.put("proto", "airbridge/1");
            o.put("device_id", st.getDeviceId());
            o.put("name", st.getDeviceName());
            o.put("model", Build.MODEL);
            o.put("manufacturer", Build.MANUFACTURER);
            o.put("port", st.getActivePort());
            o.put("battery", tel.optInt("battery", -1));
            o.put("charging", tel.optBoolean("charging", false));
            o.put("ip", tel.optString("ip", "0.0.0.0"));
        } catch (Exception ignored) {}
        return o.toString().getBytes(StandardCharsets.UTF_8);
    }

    private static List<InetAddress> getBroadcastTargets() {
        List<InetAddress> list = new ArrayList<>();
        try {
            list.add(InetAddress.getByName("255.255.255.255"));
            Enumeration<NetworkInterface> ifaces = NetworkInterface.getNetworkInterfaces();
            while (ifaces != null && ifaces.hasMoreElements()) {
                NetworkInterface ni = ifaces.nextElement();
                if (!ni.isUp() || ni.isLoopback()) continue;
                for (InterfaceAddress ia : ni.getInterfaceAddresses()) {
                    InetAddress bcast = ia.getBroadcast();
                    if (bcast instanceof Inet4Address && !list.contains(bcast)) {
                        list.add(bcast);
                    }
                }
            }
        } catch (Exception ignored) {}
        return list;
    }

    private void runUdpDiscoveryListener() {
        try {
            discoverySocket = new DatagramSocket(BridgeState.DISCOVERY_PORT);
            discoverySocket.setBroadcast(true);
            discoverySocket.setSoTimeout(2000);
            byte[] buf = new byte[1024];
            while (active) {
                DatagramPacket pkt = new DatagramPacket(buf, buf.length);
                try {
                    discoverySocket.receive(pkt);
                    String msg = new String(pkt.getData(), 0, pkt.getLength(), StandardCharsets.UTF_8).trim();
                    if (msg.contains("AIRBRIDGE_DISCOVER_PC")) {
                        continue;
                    } else if (msg.contains("AIRBRIDGE_DISCOVER")) {
                        byte[] reply = buildBeaconPayload();
                        DatagramPacket resp = new DatagramPacket(
                                reply, reply.length, pkt.getAddress(), pkt.getPort()
                        );
                        discoverySocket.send(resp);
                    } else if (msg.startsWith("{") && msg.contains("airbridge-pc/1")) {
                        handlePcBeaconMessage(this, msg, pkt.getAddress().getHostAddress());
                    }
                } catch (SocketTimeoutException ignored) {}
            }
        } catch (Exception e) {
            BridgeState.get(this).addLog("UDP discovery listener error: " + e.getMessage());
        }
    }

    private static void handlePcBeaconMessage(Context ctx, String jsonStr, String senderIp) {
        try {
            JSONObject obj = new JSONObject(jsonStr);
            if (!"airbridge-pc/1".equals(obj.optString("proto", ""))) return;
            String pcId = obj.optString("pc_id", "").trim();
            String pcName = obj.optString("pc_name", "Windows PC").trim();
            int rdpPort = obj.optInt("rdp_port", 47825);
            boolean rdpEnabled = obj.optBoolean("rdp_enabled", true);
            if (!pcId.isEmpty() && senderIp != null && !senderIp.isEmpty()) {
                BridgeState.get(ctx).upsertDiscoveredPc(pcId, pcName, senderIp, rdpPort, rdpEnabled);
            }
        } catch (Exception ignored) {}
    }

    public static void discoverPcsNow(Context ctx) {
        List<InetAddress> targets = getBroadcastTargets();

        try (DatagramSocket sock = new DatagramSocket()) {
            sock.setBroadcast(true);
            sock.setSoTimeout(350);
            byte[] probe = "AIRBRIDGE_DISCOVER_PC".getBytes(StandardCharsets.UTF_8);
            for (InetAddress t : targets) {
                try {
                    sock.send(new DatagramPacket(probe, probe.length, t, BridgeState.DISCOVERY_PORT));
                } catch (Exception ignored) {}
            }
            long deadline = System.currentTimeMillis() + 1200L;
            byte[] buf = new byte[1536];
            while (System.currentTimeMillis() < deadline) {
                try {
                    DatagramPacket pkt = new DatagramPacket(buf, buf.length);
                    sock.receive(pkt);
                    String msg = new String(pkt.getData(), 0, pkt.getLength(), StandardCharsets.UTF_8).trim();
                    if (msg.startsWith("{") && msg.contains("airbridge-pc/1")) {
                        handlePcBeaconMessage(ctx, msg, pkt.getAddress().getHostAddress());
                    }
                } catch (SocketTimeoutException ignored) {
                    /* keep listening until deadline */
                }
            }
        } catch (Exception ignored) {}
    }

    private void runUdpBeaconLoop() {
        try (DatagramSocket sock = new DatagramSocket()) {
            sock.setBroadcast(true);
            byte[] pcProbe = "AIRBRIDGE_DISCOVER_PC".getBytes(StandardCharsets.UTF_8);
            int tick = 0;
            while (active) {
                byte[] data = buildBeaconPayload();
                for (InetAddress target : getBroadcastTargets()) {
                    try {
                        DatagramPacket pkt = new DatagramPacket(
                                data, data.length, target, BridgeState.DISCOVERY_PORT
                        );
                        sock.send(pkt);
                        if (tick % 2 == 0) {
                            sock.send(new DatagramPacket(pcProbe, pcProbe.length, target, BridgeState.DISCOVERY_PORT));
                        }
                    } catch (Exception ignored) {}
                }
                tick++;
                try { Thread.sleep(1800); } catch (InterruptedException ignored) { break; }
            }
        } catch (Exception ignored) {}
    }

    private void runHttpServer() {
        BridgeState state = BridgeState.get(this);
        for (int port = BridgeState.HTTP_PORT_BASE; port < BridgeState.HTTP_PORT_BASE + 15; port++) {
            try {
                httpServer = new ServerSocket(port);
                state.setActivePort(port);
                state.addLog("HTTP Server listening on port " + port);
                break;
            } catch (IOException ignored) {}
        }
        if (httpServer == null) {
            state.addLog("ERROR: Failed to bind HTTP port");
            return;
        }
        startForegroundCompat();

        while (active) {
            try {
                Socket client = httpServer.accept();
                pool.submit(() -> handleClient(client));
            } catch (IOException e) {
                if (active) state.addLog("Accept error: " + e.getMessage());
            }
        }
    }

    private void handleClient(Socket sock) {
        try {
            sock.setSoTimeout(30000);
            InputStream in = sock.getInputStream();
            OutputStream out = sock.getOutputStream();

            // Read headers without over-reading body bytes permanently: store remainder!
            byte[] buf = new byte[16384];
            int totalRead = 0;
            int headerEnd = -1;
            while (totalRead < buf.length) {
                int r = in.read(buf, totalRead, buf.length - totalRead);
                if (r < 0) break;
                totalRead += r;
                headerEnd = findHeaderEnd(buf, totalRead);
                if (headerEnd >= 0) break;
            }
            if (headerEnd < 0) {
                sendJson(out, 400, "{\"ok\":false,\"error\":\"Malformed HTTP request\"}");
                return;
            }

            String headerStr = new String(buf, 0, headerEnd, StandardCharsets.ISO_8859_1);
            String[] lines = headerStr.split("\r\n");
            if (lines.length == 0) return;
            String[] reqLine = lines[0].split(" ");
            if (reqLine.length < 2) {
                sendJson(out, 400, "{\"ok\":false,\"error\":\"Bad request line\"}");
                return;
            }
            String method = reqLine[0].toUpperCase(Locale.US);
            String rawTarget = reqLine[1];
            int qIdx = rawTarget.indexOf('?');
            String path = qIdx >= 0 ? rawTarget.substring(0, qIdx) : rawTarget;
            String queryStr = qIdx >= 0 ? rawTarget.substring(qIdx + 1) : "";
            Map<String, String> qs = parseQuery(queryStr);

            Map<String, String> headers = new HashMap<>();
            for (int i = 1; i < lines.length; i++) {
                int colon = lines[i].indexOf(':');
                if (colon > 0) {
                    headers.put(
                            lines[i].substring(0, colon).trim().toLowerCase(Locale.US),
                            lines[i].substring(colon + 1).trim()
                    );
                }
            }

            long contentLength = -1L;
            String clStr = headers.get("content-length");
            if (clStr != null) {
                try { contentLength = Long.parseLong(clStr); } catch (NumberFormatException ignored) {}
            }

            int bodyStart = headerEnd + 4;
            int initialBodyLen = Math.max(0, totalRead - bodyStart);
            byte[] initialBody = new byte[initialBodyLen];
            if (initialBodyLen > 0) {
                System.arraycopy(buf, bodyStart, initialBody, 0, initialBodyLen);
            }

            if ("OPTIONS".equals(method)) {
                sendEmpty(out, 204);
                return;
            }

            String remoteIp = sock.getInetAddress() != null ? sock.getInetAddress().getHostAddress() : "";
            BridgeState state = BridgeState.get(this);

            // Unauthenticated discovery / pairing endpoints
            if ("GET".equals(method) && "/api/ping".equals(path)) {
                sendJson(out, 200, new String(buildBeaconPayload(), StandardCharsets.UTF_8));
                return;
            }

            if ("POST".equals(method) && "/api/pair/request".equals(path)) {
                JSONObject body = readJsonBody(initialBody, in, contentLength, 32768);
                String clientId = body.optString("client_id", "").trim();
                String pcName = body.optString("pc_name", "Windows PC").trim();
                if (clientId.isEmpty()) {
                    sendJson(out, 400, "{\"ok\":false,\"error\":\"client_id required\"}");
                    return;
                }
                BridgeState.PairRequest req = state.createOrGetPairRequest(clientId, pcName, remoteIp);
                JSONObject resp = new JSONObject();
                resp.put("ok", true);
                resp.put("status", req.status);
                if ("approved".equals(req.status)) resp.put("token", req.token);
                sendJson(out, 200, resp.toString());
                return;
            }

            if ("GET".equals(method) && "/api/pair/poll".equals(path)) {
                String clientId = qs.getOrDefault("client_id", "");
                BridgeState.PairRequest req = state.getPairRequest(clientId);
                JSONObject resp = new JSONObject();
                if (req == null) {
                    resp.put("ok", false);
                    resp.put("status", "expired");
                } else {
                    resp.put("ok", true);
                    resp.put("status", req.status);
                    if ("approved".equals(req.status)) resp.put("token", req.token);
                }
                sendJson(out, 200, resp.toString());
                return;
            }

            if ("POST".equals(method) && "/api/pair/pin".equals(path)) {
                JSONObject body = readJsonBody(initialBody, in, contentLength, 32768);
                String clientId = body.optString("client_id", "").trim();
                String pcName = body.optString("pc_name", "Windows PC").trim();
                String pin = body.optString("pin", "").trim();
                String expected = state.getPairingPin();
                boolean pinOk = !clientId.isEmpty() && MessageDigest.isEqual(
                        pin.getBytes(StandardCharsets.UTF_8),
                        expected.getBytes(StandardCharsets.UTF_8)
                );
                if (!pinOk) {
                    sendJson(out, 403, "{\"ok\":false,\"error\":\"Invalid pairing PIN\"}");
                    return;
                }
                String tok = state.authorizeClient(clientId, pcName);
                JSONObject resp = new JSONObject();
                resp.put("ok", true);
                resp.put("token", tok);
                sendJson(out, 200, resp.toString());
                return;
            }

            // Authenticated endpoints
            String token = headers.get("x-airbridge-token");
            if (token == null || token.isEmpty()) token = qs.get("token");
            if (!state.isValidToken(token)) {
                sendJson(out, 401, "{\"ok\":false,\"error\":\"Unauthorized or unpaired PC\"}");
                return;
            }

            // Streaming file upload (OOM-safe)
            if ("POST".equals(method) && "/api/files/upload".equals(path)) {
                sock.setSoTimeout(300000);
                String dir = qs.getOrDefault("dir", "");
                String name = qs.getOrDefault("name", "upload.bin");
                JSONObject resp = FileOps.saveStreamToDir(
                        dir, name, initialBody, initialBodyLen, in, contentLength
                );
                if (resp.optBoolean("ok")) {
                    state.addLog("Uploaded from PC: " + resp.optString("name"));
                }
                sendJson(out, resp.optBoolean("ok") ? 200 : 400, resp.toString());
                return;
            }

            // Streaming file download (with Range support)
            if (("GET".equals(method) || "HEAD".equals(method)) && "/api/files/download".equals(path)) {
                sock.setSoTimeout(300000);
                String rawFile = qs.getOrDefault("path", "");
                File f = FileOps.resolveSafePath(rawFile);
                if (f == null || !f.exists() || !f.isFile()) {
                    sendJson(out, 404, "{\"ok\":false,\"error\":\"File not found\"}");
                    return;
                }
                serveFileDownload(out, f, headers.get("range"), "HEAD".equals(method));
                return;
            }

            // Standard JSON API endpoints
            JSONObject body = ("POST".equals(method) && contentLength > 0)
                    ? readJsonBody(initialBody, in, contentLength, 256 * 1024)
                    : new JSONObject();

            if ("GET".equals(method) && "/api/status".equals(path)) {
                JSONObject tel = DeviceOps.getTelemetry(this);
                tel.put("ok", true);
                tel.put("notifications_count", state.getNotificationsJson().length());
                sendJson(out, 200, tel.toString());
            } else if ("GET".equals(method) && "/api/contacts".equals(path)) {
                sendJson(out, 200, DeviceOps.getContacts(this, qs.getOrDefault("q", "")).toString());
            } else if ("GET".equals(method) && "/api/calls/log".equals(path)) {
                sendJson(out, 200, DeviceOps.getCallLogs(this, 80).toString());
            } else if ("POST".equals(method) && "/api/calls/dial".equals(path)) {
                sendJson(out, 200, DeviceOps.placeCall(this, body.optString("number", "")).toString());
            } else if ("POST".equals(method) && "/api/calls/action".equals(path)) {
                sendJson(out, 200, DeviceOps.callAction(this, body.optString("action", "")).toString());
            } else if ("GET".equals(method) && "/api/sms/list".equals(path)) {
                sendJson(out, 200, DeviceOps.getSmsMessages(this, 60).toString());
            } else if ("POST".equals(method) && "/api/sms/send".equals(path)) {
                sendJson(out, 200, DeviceOps.sendSms(
                        this, body.optString("number", ""), body.optString("body", "")
                ).toString());
            } else if ("GET".equals(method) && "/api/notifications".equals(path)) {
                JSONObject resp = new JSONObject();
                resp.put("ok", true);
                resp.put("enabled", DeviceOps.hasNotificationAccess(this));
                resp.put("notifications", state.getNotificationsJson());
                sendJson(out, 200, resp.toString());
            } else if ("GET".equals(method) && "/api/clipboard".equals(path)) {
                sendJson(out, 200, DeviceOps.getClipboard(this).toString());
            } else if ("POST".equals(method) && "/api/clipboard".equals(path)) {
                sendJson(out, 200, DeviceOps.setClipboard(this, body.optString("text", "")).toString());
            } else if ("POST".equals(method) && "/api/control/media".equals(path)) {
                sendJson(out, 200, DeviceOps.controlMedia(
                        this,
                        body.optString("action", ""),
                        body.optString("stream", "music"),
                        body.optInt("value", 0)
                ).toString());
            } else if ("POST".equals(method) && "/api/control/ring".equals(path)) {
                sendJson(out, 200, DeviceOps.ringPhone(this, body.optBoolean("start", true)).toString());
            } else if ("GET".equals(method) && "/api/apps".equals(path)) {
                sendJson(out, 200, DeviceOps.getInstalledApps(this).toString());
            } else if ("POST".equals(method) && "/api/apps/launch".equals(path)) {
                sendJson(out, 200, DeviceOps.launchApp(this, body.optString("package", "")).toString());
            } else if ("POST".equals(method) && "/api/open-url".equals(path)) {
                sendJson(out, 200, DeviceOps.openUrl(this, body.optString("url", "")).toString());
            } else if ("POST".equals(method) && "/api/pc/announce".equals(path)) {
                String pcId = body.optString("pc_id", "").trim();
                String pcName = body.optString("pc_name", "Windows PC").trim();
                int rdpPort = body.optInt("rdp_port", 47825);
                boolean rdpEnabled = body.optBoolean("rdp_enabled", true);
                String rdpToken = body.optString("rdp_token", "").trim();
                if (!pcId.isEmpty() && !remoteIp.isEmpty()) {
                    state.savePcRdpToken(pcId, pcName, remoteIp, rdpPort, rdpEnabled, rdpToken);
                    state.addLog("Remote Desktop linked with PC: " + pcName + " (" + remoteIp + ")");
                    sendJson(out, 200, "{\"ok\":true}");
                } else {
                    sendJson(out, 400, "{\"ok\":false,\"error\":\"pc_id required\"}");
                }
            } else if ("GET".equals(method) && "/api/files/list".equals(path)) {
                sendJson(out, 200, FileOps.listDir(qs.getOrDefault("path", "")).toString());
            } else if ("POST".equals(method) && "/api/files/mkdir".equals(path)) {
                sendJson(out, 200, FileOps.makeDir(
                        body.optString("path", ""), body.optString("name", "")
                ).toString());
            } else if ("POST".equals(method) && "/api/files/rename".equals(path)) {
                sendJson(out, 200, FileOps.renamePath(
                        body.optString("path", ""), body.optString("name", "")
                ).toString());
            } else if ("POST".equals(method) && "/api/files/delete".equals(path)) {
                sendJson(out, 200, FileOps.deletePath(body.optString("path", "")).toString());
            } else {
                sendJson(out, 404, "{\"ok\":false,\"error\":\"Unknown endpoint\"}");
            }
        } catch (Exception ignored) {
        } finally {
            try { sock.close(); } catch (IOException ignored) {}
        }
    }

    private static int findHeaderEnd(byte[] buf, int len) {
        for (int i = 0; i <= len - 4; i++) {
            if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n') {
                return i;
            }
        }
        return -1;
    }

    private static Map<String, String> parseQuery(String q) {
        Map<String, String> map = new HashMap<>();
        if (q == null || q.isEmpty()) return map;
        for (String pair : q.split("&")) {
            int eq = pair.indexOf('=');
            try {
                if (eq > 0) {
                    map.put(
                            URLDecoder.decode(pair.substring(0, eq), "UTF-8"),
                            URLDecoder.decode(pair.substring(eq + 1), "UTF-8")
                    );
                } else if (!pair.isEmpty()) {
                    map.put(URLDecoder.decode(pair, "UTF-8"), "");
                }
            } catch (Exception ignored) {}
        }
        return map;
    }

    private static JSONObject readJsonBody(byte[] initial, InputStream in, long contentLength, int maxBytes) {
        try {
            if (contentLength <= 0 || contentLength > maxBytes) {
                return new JSONObject();
            }
            int expected = (int) contentLength;
            ByteArrayOutputStream baos = new ByteArrayOutputStream(expected);
            int takeInit = Math.min(initial.length, expected);
            if (takeInit > 0) baos.write(initial, 0, takeInit);
            byte[] buf = new byte[8192];
            while (baos.size() < expected) {
                int r = in.read(buf, 0, Math.min(buf.length, expected - baos.size()));
                if (r < 0) break;
                baos.write(buf, 0, r);
            }
            return new JSONObject(new String(baos.toByteArray(), StandardCharsets.UTF_8));
        } catch (Exception e) {
            return new JSONObject();
        }
    }

    private static void serveFileDownload(OutputStream out, File f, String rangeHeader, boolean headOnly) throws IOException {
        long fileLen = f.length();
        long start = 0L;
        long end = fileLen - 1L;
        boolean partial = false;
        if (rangeHeader != null && rangeHeader.startsWith("bytes=") && fileLen > 0) {
            String spec = rangeHeader.substring(6).trim();
            int dash = spec.indexOf('-');
            if (dash >= 0) {
                String sStr = spec.substring(0, dash).trim();
                String eStr = spec.substring(dash + 1).trim();
                try {
                    if (!sStr.isEmpty()) start = Long.parseLong(sStr);
                    if (!eStr.isEmpty()) end = Math.min(end, Long.parseLong(eStr));
                    if (start <= end && start < fileLen) partial = true;
                } catch (NumberFormatException ignored) {}
            }
        }

        long sendLen = Math.max(0L, end - start + 1L);
        String mime = FileOps.guessMime(f.getName());
        String safeName = f.getName().replace("\"", "_");
        StringBuilder hdr = new StringBuilder();
        hdr.append(partial ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n");
        hdr.append("Content-Type: ").append(mime).append("\r\n");
        hdr.append("Content-Length: ").append(sendLen).append("\r\n");
        hdr.append("Accept-Ranges: bytes\r\n");
        hdr.append("Content-Disposition: attachment; filename=\"").append(safeName).append("\"\r\n");
        if (partial) {
            hdr.append("Content-Range: bytes ").append(start).append("-").append(end).append("/").append(fileLen).append("\r\n");
        }
        hdr.append("Connection: close\r\n\r\n");
        out.write(hdr.toString().getBytes(StandardCharsets.ISO_8859_1));
        if (!headOnly && sendLen > 0) {
            try (FileInputStream fis = new FileInputStream(f)) {
                long toSkip = start;
                while (toSkip > 0) {
                    long s = fis.skip(toSkip);
                    if (s <= 0) break;
                    toSkip -= s;
                }
                byte[] buf = new byte[65536];
                long remaining = sendLen;
                while (remaining > 0) {
                    int r = fis.read(buf, 0, (int) Math.min(buf.length, remaining));
                    if (r < 0) break;
                    out.write(buf, 0, r);
                    remaining -= r;
                }
            }
        }
        out.flush();
    }

    private static void sendJson(OutputStream out, int status, String json) throws IOException {
        byte[] body = json.getBytes(StandardCharsets.UTF_8);
        String statusText = status == 200 ? "OK" : status == 401 ? "Unauthorized"
                : status == 403 ? "Forbidden" : status == 404 ? "Not Found" : "Bad Request";
        String hdr = "HTTP/1.1 " + status + " " + statusText + "\r\n"
                + "Content-Type: application/json; charset=utf-8\r\n"
                + "Content-Length: " + body.length + "\r\n"
                + "Cache-Control: no-store\r\n"
                + "Connection: close\r\n\r\n";
        out.write(hdr.getBytes(StandardCharsets.ISO_8859_1));
        out.write(body);
        out.flush();
    }

    private static void sendEmpty(OutputStream out, int status) throws IOException {
        String hdr = "HTTP/1.1 " + status + " No Content\r\nConnection: close\r\n\r\n";
        out.write(hdr.getBytes(StandardCharsets.ISO_8859_1));
        out.flush();
    }
}
