package com.airbridge.companion;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;
import org.json.JSONArray;
import org.json.JSONObject;

import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.text.SimpleDateFormat;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Date;
import java.util.Iterator;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;

public final class BridgeState {

    public static final int DISCOVERY_PORT = 47820;
    public static final int HTTP_PORT_BASE = 47821;
    private static final String PREFS_NAME = "airbridge_prefs";
    private static final String KEY_DEVICE_ID = "device_id";
    private static final String KEY_DEVICE_NAME = "device_name";
    private static final String KEY_TRUSTED = "trusted_clients";
    private static final String KEY_TRUSTED_PCS = "trusted_pcs";

    public static final class PcHost {
        public final String pcId;
        public volatile String pcName;
        public volatile String ip;
        public volatile int rdpPort;
        public volatile boolean rdpEnabled;
        public volatile String rdpToken;
        public volatile long lastSeenMs;

        public PcHost(String pcId, String pcName, String ip, int rdpPort, boolean rdpEnabled, String rdpToken, long lastSeenMs) {
            this.pcId = pcId;
            this.pcName = pcName;
            this.ip = ip;
            this.rdpPort = rdpPort;
            this.rdpEnabled = rdpEnabled;
            this.rdpToken = rdpToken != null ? rdpToken : "";
            this.lastSeenMs = lastSeenMs;
        }

        public boolean hasToken() {
            return rdpToken != null && rdpToken.length() >= 16;
        }

        public boolean isOnlineNow() {
            return lastSeenMs > 0 && (System.currentTimeMillis() - lastSeenMs) < 30000L;
        }
    }

    public static final class PairRequest {
        public final String clientId;
        public final String pcName;
        public final String remoteIp;
        public final long createdAt;
        public volatile String status; // "pending", "approved", "denied"
        public volatile String token;

        public PairRequest(String clientId, String pcName, String remoteIp) {
            this.clientId = clientId;
            this.pcName = pcName;
            this.remoteIp = remoteIp;
            this.createdAt = System.currentTimeMillis();
            this.status = "pending";
            this.token = "";
        }
    }

    public static final class NotifItem {
        public final String id;
        public final String pkg;
        public final String appName;
        public final String title;
        public final String text;
        public final long time;

        public NotifItem(String id, String pkg, String appName, String title, String text, long time) {
            this.id = id;
            this.pkg = pkg;
            this.appName = appName;
            this.title = title;
            this.text = text;
            this.time = time;
        }

        public JSONObject toJson() {
            JSONObject o = new JSONObject();
            try {
                o.put("id", id);
                o.put("package", pkg);
                o.put("app", appName);
                o.put("title", title);
                o.put("text", text);
                o.put("time", time);
            } catch (Exception ignored) {}
            return o;
        }
    }

    private static final SecureRandom RNG = new SecureRandom();
    private static BridgeState instance;

    private final SharedPreferences prefs;
    private final Object lock = new Object();
    private final ArrayDeque<String> logs = new ArrayDeque<>();
    private final ArrayDeque<NotifItem> notifications = new ArrayDeque<>();
    private final ConcurrentHashMap<String, PairRequest> pendingPairs = new ConcurrentHashMap<>();
    private final ConcurrentHashMap<String, PcHost> pcHosts = new ConcurrentHashMap<>();

    private String deviceId;
    private String deviceName;
    private volatile String pairingPin;
    private volatile int activePort = HTTP_PORT_BASE;
    private volatile boolean running = false;
    private volatile String callState = "IDLE";
    private volatile String callNumber = "";
    private volatile String callContact = "";
    private volatile long callUpdatedAt = 0L;
    private volatile Runnable onStateChangedListener;

    private BridgeState(Context ctx) {
        this.prefs = ctx.getApplicationContext().getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
        this.deviceId = prefs.getString(KEY_DEVICE_ID, null);
        if (this.deviceId == null || this.deviceId.trim().isEmpty()) {
            this.deviceId = UUID.randomUUID().toString();
            prefs.edit().putString(KEY_DEVICE_ID, this.deviceId).apply();
        }
        String savedName = prefs.getString(KEY_DEVICE_NAME, null);
        if (savedName == null || savedName.trim().isEmpty()) {
            String mfg = Build.MANUFACTURER != null ? Build.MANUFACTURER.trim() : "";
            String mdl = Build.MODEL != null ? Build.MODEL.trim() : "Android";
            if (!mfg.isEmpty() && !mdl.toLowerCase(Locale.US).startsWith(mfg.toLowerCase(Locale.US))) {
                savedName = Character.toUpperCase(mfg.charAt(0)) + mfg.substring(1) + " " + mdl;
            } else {
                savedName = mdl;
            }
            prefs.edit().putString(KEY_DEVICE_NAME, savedName).apply();
        }
        this.deviceName = savedName;
        loadTrustedPcs();
        rotatePin();
    }

    public static synchronized BridgeState get(Context ctx) {
        if (instance == null) {
            instance = new BridgeState(ctx);
        }
        return instance;
    }

    public void setListener(Runnable listener) {
        this.onStateChangedListener = listener;
    }

    private void notifyChanged() {
        Runnable l = this.onStateChangedListener;
        if (l != null) {
            l.run();
        }
    }

    public String getDeviceId() {
        return deviceId;
    }

    public String getDeviceName() {
        return deviceName;
    }

    public void setDeviceName(String name) {
        if (name == null) return;
        String clean = name.trim();
        if (clean.isEmpty()) return;
        if (clean.length() > 40) clean = clean.substring(0, 40);
        this.deviceName = clean;
        prefs.edit().putString(KEY_DEVICE_NAME, clean).apply();
        addLog("Device name set to: " + clean);
        notifyChanged();
    }

    public String getPairingPin() {
        return pairingPin;
    }

    public void rotatePin() {
        int code = 100000 + RNG.nextInt(900000);
        this.pairingPin = String.valueOf(code);
        notifyChanged();
    }

    public int getActivePort() {
        return activePort;
    }

    public void setActivePort(int port) {
        this.activePort = port;
    }

    public boolean isRunning() {
        return running;
    }

    public void setRunning(boolean running) {
        this.running = running;
        notifyChanged();
    }

    public void updateCallState(String state, String number, String contact) {
        this.callState = state != null ? state : "IDLE";
        this.callNumber = number != null ? number : "";
        this.callContact = contact != null ? contact : "";
        this.callUpdatedAt = System.currentTimeMillis();
        notifyChanged();
    }

    public JSONObject getCallStateJson() {
        JSONObject o = new JSONObject();
        try {
            o.put("state", callState);
            o.put("number", callNumber);
            o.put("contact", callContact);
            o.put("updated_at", callUpdatedAt);
        } catch (Exception ignored) {}
        return o;
    }

    public void addLog(String msg) {
        String ts = new SimpleDateFormat("HH:mm:ss", Locale.getDefault()).format(new Date());
        synchronized (lock) {
            logs.addFirst("[" + ts + "] " + msg);
            while (logs.size() > 35) {
                logs.removeLast();
            }
        }
        notifyChanged();
    }

    public String getLogsText() {
        synchronized (lock) {
            if (logs.isEmpty()) return "Waiting for connection...";
            StringBuilder sb = new StringBuilder();
            for (String line : logs) {
                sb.append(line).append("\n");
            }
            return sb.toString().trim();
        }
    }

    public void addNotification(NotifItem item) {
        synchronized (lock) {
            notifications.addFirst(item);
            while (notifications.size() > 50) {
                notifications.removeLast();
            }
        }
    }

    public JSONArray getNotificationsJson() {
        JSONArray arr = new JSONArray();
        synchronized (lock) {
            for (NotifItem n : notifications) {
                arr.put(n.toJson());
            }
        }
        return arr;
    }

    public static String generateToken() {
        byte[] buf = new byte[24];
        RNG.nextBytes(buf);
        StringBuilder sb = new StringBuilder(48);
        for (byte b : buf) {
            sb.append(String.format(Locale.US, "%02x", b));
        }
        return sb.toString();
    }

    private JSONObject loadTrustedObject() {
        try {
            String raw = prefs.getString(KEY_TRUSTED, "{}");
            return new JSONObject(raw != null ? raw : "{}");
        } catch (Exception e) {
            return new JSONObject();
        }
    }

    private void saveTrustedObject(JSONObject obj) {
        prefs.edit().putString(KEY_TRUSTED, obj.toString()).apply();
    }

    public synchronized String authorizeClient(String clientId, String pcName) {
        String token = generateToken();
        JSONObject trusted = loadTrustedObject();
        try {
            JSONObject entry = new JSONObject();
            entry.put("pc_name", pcName != null ? pcName : "Windows PC");
            entry.put("token", token);
            entry.put("paired_at", System.currentTimeMillis());
            trusted.put(clientId, entry);
            saveTrustedObject(trusted);
            addLog("Paired with PC: " + pcName);
        } catch (Exception ignored) {}
        notifyChanged();
        return token;
    }

    public synchronized boolean isValidToken(String token) {
        if (token == null || token.length() < 16) return false;
        byte[] supplied = token.getBytes(StandardCharsets.UTF_8);
        JSONObject trusted = loadTrustedObject();
        Iterator<String> it = trusted.keys();
        while (it.hasNext()) {
            String k = it.next();
            JSONObject entry = trusted.optJSONObject(k);
            if (entry != null) {
                String expected = entry.optString("token", "");
                if (!expected.isEmpty() && MessageDigest.isEqual(supplied, expected.getBytes(StandardCharsets.UTF_8))) {
                    return true;
                }
            }
        }
        return false;
    }

    public synchronized String getTrustedSummary() {
        JSONObject trusted = loadTrustedObject();
        if (trusted.length() == 0) {
            return "No PC paired yet. Open AirBridge on your PC and click Connect.";
        }
        StringBuilder sb = new StringBuilder();
        Iterator<String> it = trusted.keys();
        while (it.hasNext()) {
            String k = it.next();
            JSONObject entry = trusted.optJSONObject(k);
            if (entry != null) {
                sb.append("• ").append(entry.optString("pc_name", "PC"))
                  .append(" (ID: ").append(k.length() > 8 ? k.substring(0, 8) : k).append(")\n");
            }
        }
        return sb.toString().trim();
    }

    public synchronized void clearTrusted() {
        prefs.edit().remove(KEY_TRUSTED).apply();
        pendingPairs.clear();
        rotatePin();
        addLog("Unpaired all PCs and rotated PIN.");
        notifyChanged();
    }

    public PairRequest createOrGetPairRequest(String clientId, String pcName, String remoteIp) {
        long now = System.currentTimeMillis();
        for (Map.Entry<String, PairRequest> e : pendingPairs.entrySet()) {
            if (now - e.getValue().createdAt > 120_000L) {
                pendingPairs.remove(e.getKey());
            }
        }
        PairRequest req = pendingPairs.get(clientId);
        if (req == null || !"pending".equals(req.status)) {
            req = new PairRequest(clientId, pcName, remoteIp);
            pendingPairs.put(clientId, req);
            addLog("Connection request from " + pcName + " (" + remoteIp + ")");
            notifyChanged();
        }
        return req;
    }

    public PairRequest getFirstPendingRequest() {
        long now = System.currentTimeMillis();
        for (PairRequest r : pendingPairs.values()) {
            if ("pending".equals(r.status) && (now - r.createdAt < 120_000L)) {
                return r;
            }
        }
        return null;
    }

    public PairRequest getPairRequest(String clientId) {
        return pendingPairs.get(clientId);
    }

    public void resolvePairRequest(String clientId, boolean approve) {
        PairRequest req = pendingPairs.get(clientId);
        if (req == null) return;
        if (approve) {
            req.token = authorizeClient(req.clientId, req.pcName);
            req.status = "approved";
        } else {
            req.status = "denied";
            addLog("Denied connection from " + req.pcName);
        }
        notifyChanged();
    }

    private void loadTrustedPcs() {
        try {
            String raw = prefs.getString(KEY_TRUSTED_PCS, "{}");
            JSONObject obj = new JSONObject(raw != null ? raw : "{}");
            Iterator<String> it = obj.keys();
            while (it.hasNext()) {
                String pcId = it.next();
                JSONObject e = obj.optJSONObject(pcId);
                if (e != null && pcId != null && !pcId.isEmpty()) {
                    PcHost host = new PcHost(
                            pcId,
                            e.optString("pc_name", "Windows PC"),
                            e.optString("ip", ""),
                            e.optInt("rdp_port", 47825),
                            true,
                            e.optString("rdp_token", ""),
                            0L
                    );
                    pcHosts.put(pcId, host);
                }
            }
        } catch (Exception ignored) {}
    }

    private synchronized void persistTrustedPcs() {
        JSONObject obj = new JSONObject();
        try {
            for (PcHost h : pcHosts.values()) {
                if (h.hasToken()) {
                    JSONObject e = new JSONObject();
                    e.put("pc_name", h.pcName);
                    e.put("ip", h.ip);
                    e.put("rdp_port", h.rdpPort);
                    e.put("rdp_token", h.rdpToken);
                    obj.put(h.pcId, e);
                }
            }
            prefs.edit().putString(KEY_TRUSTED_PCS, obj.toString()).apply();
        } catch (Exception ignored) {}
    }

    public void upsertDiscoveredPc(String pcId, String pcName, String ip, int rdpPort, boolean enabled) {
        if (pcId == null || pcId.trim().isEmpty() || ip == null || ip.trim().isEmpty()) return;
        String cleanName = (pcName != null && !pcName.trim().isEmpty()) ? pcName.trim() : "Windows PC";
        int port = (rdpPort > 0 && rdpPort <= 65535) ? rdpPort : 47825;
        long now = System.currentTimeMillis();
        PcHost existing = pcHosts.get(pcId);
        if (existing == null) {
            existing = new PcHost(pcId, cleanName, ip, port, enabled, "", now);
            pcHosts.put(pcId, existing);
            addLog("Discovered PC: " + cleanName + " (" + ip + ":" + port + ")");
            notifyChanged();
        } else {
            boolean changed = !ip.equals(existing.ip) || existing.rdpPort != port || existing.rdpEnabled != enabled || !cleanName.equals(existing.pcName);
            existing.pcName = cleanName;
            existing.ip = ip;
            existing.rdpPort = port;
            existing.rdpEnabled = enabled;
            existing.lastSeenMs = now;
            if (changed) {
                if (existing.hasToken()) persistTrustedPcs();
                notifyChanged();
            }
        }
    }

    public void savePcRdpToken(String pcId, String pcName, String ip, int rdpPort, boolean enabled, String token) {
        if (pcId == null || pcId.trim().isEmpty() || ip == null || ip.trim().isEmpty()) return;
        String cleanName = (pcName != null && !pcName.trim().isEmpty()) ? pcName.trim() : "Windows PC";
        int port = (rdpPort > 0 && rdpPort <= 65535) ? rdpPort : 47825;
        PcHost existing = pcHosts.get(pcId);
        if (existing == null) {
            existing = new PcHost(pcId, cleanName, ip, port, enabled, token, System.currentTimeMillis());
            pcHosts.put(pcId, existing);
        } else {
            existing.pcName = cleanName;
            existing.ip = ip;
            existing.rdpPort = port;
            existing.rdpEnabled = enabled;
            if (token != null && !token.isEmpty()) existing.rdpToken = token;
            existing.lastSeenMs = System.currentTimeMillis();
        }
        persistTrustedPcs();
        notifyChanged();
    }

    public void clearPcToken(String pcId) {
        if (pcId == null) return;
        PcHost h = pcHosts.get(pcId);
        if (h != null) {
            h.rdpToken = "";
            persistTrustedPcs();
            notifyChanged();
        }
    }

    public List<PcHost> getPcHosts() {
        List<PcHost> list = new ArrayList<>(pcHosts.values());
        list.sort((a, b) -> {
            if (a.isOnlineNow() != b.isOnlineNow()) return a.isOnlineNow() ? -1 : 1;
            if (a.hasToken() != b.hasToken()) return a.hasToken() ? -1 : 1;
            return a.pcName.compareToIgnoreCase(b.pcName);
        });
        return list;
    }
}
