package com.airbridge.companion;

import android.Manifest;
import android.app.ActivityManager;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.database.Cursor;
import android.media.AudioAttributes;
import android.media.AudioManager;
import android.media.Ringtone;
import android.media.RingtoneManager;
import android.net.Uri;
import android.net.wifi.WifiInfo;
import android.net.wifi.WifiManager;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.os.StatFs;
import android.os.SystemClock;
import android.provider.CallLog;
import android.provider.ContactsContract;
import android.provider.Settings;
import android.telecom.TelecomManager;
import android.telephony.SmsManager;
import android.view.KeyEvent;
import org.json.JSONArray;
import org.json.JSONObject;

import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.NetworkInterface;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.Enumeration;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;

public final class DeviceOps {

    private static Ringtone activeRingtone;
    private static final Object RING_LOCK = new Object();

    private DeviceOps() {}

    public static boolean hasPerm(Context ctx, String perm) {
        return ctx.checkSelfPermission(perm) == PackageManager.PERMISSION_GRANTED;
    }

    public static boolean hasAllFilesAccess(Context ctx) {
        if (Build.VERSION.SDK_INT >= 30) {
            return Environment.isExternalStorageManager();
        }
        return hasPerm(ctx, Manifest.permission.WRITE_EXTERNAL_STORAGE);
    }

    public static boolean hasNotificationAccess(Context ctx) {
        String flat = Settings.Secure.getString(ctx.getContentResolver(), "enabled_notification_listeners");
        return flat != null && flat.contains(ctx.getPackageName());
    }

    public static List<String> getLocalIpv4Addresses() {
        List<String> ips = new ArrayList<>();
        try {
            Enumeration<NetworkInterface> ifaces = NetworkInterface.getNetworkInterfaces();
            while (ifaces != null && ifaces.hasMoreElements()) {
                NetworkInterface ni = ifaces.nextElement();
                if (!ni.isUp() || ni.isLoopback()) continue;
                Enumeration<InetAddress> addrs = ni.getInetAddresses();
                while (addrs.hasMoreElements()) {
                    InetAddress addr = addrs.nextElement();
                    if (addr instanceof Inet4Address && !addr.isLoopbackAddress()) {
                        ips.add(addr.getHostAddress());
                    }
                }
            }
        } catch (Exception ignored) {}
        return ips;
    }

    public static JSONObject getTelemetry(Context ctx) {
        JSONObject o = new JSONObject();
        try {
            BridgeState state = BridgeState.get(ctx);
            o.put("device_id", state.getDeviceId());
            o.put("name", state.getDeviceName());
            o.put("model", Build.MODEL);
            o.put("manufacturer", Build.MANUFACTURER);
            o.put("android_version", Build.VERSION.RELEASE);
            o.put("sdk", Build.VERSION.SDK_INT);
            o.put("port", state.getActivePort());

            // Battery
            Intent batIntent = ctx.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
            int level = -1;
            int scale = 100;
            int status = -1;
            int tempTenths = 0;
            if (batIntent != null) {
                level = batIntent.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
                scale = batIntent.getIntExtra(BatteryManager.EXTRA_SCALE, 100);
                status = batIntent.getIntExtra(BatteryManager.EXTRA_STATUS, -1);
                tempTenths = batIntent.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0);
            }
            int pct = (level >= 0 && scale > 0) ? (level * 100 / scale) : -1;
            boolean charging = status == BatteryManager.BATTERY_STATUS_CHARGING
                    || status == BatteryManager.BATTERY_STATUS_FULL;
            o.put("battery", pct);
            o.put("charging", charging);
            o.put("battery_temp_c", tempTenths / 10.0);

            // RAM
            ActivityManager am = (ActivityManager) ctx.getSystemService(Context.ACTIVITY_SERVICE);
            ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
            if (am != null) {
                am.getMemoryInfo(mi);
                o.put("ram_total_mb", mi.totalMem / (1024 * 1024));
                o.put("ram_free_mb", mi.availMem / (1024 * 1024));
            }

            // Storage
            StatFs sf = new StatFs(Environment.getExternalStorageDirectory().getPath());
            long totalBytes = sf.getTotalBytes();
            long availBytes = sf.getAvailableBytes();
            o.put("storage_total_bytes", totalBytes);
            o.put("storage_free_bytes", availBytes);

            // Wi-Fi / IP
            List<String> ips = getLocalIpv4Addresses();
            o.put("ip", ips.isEmpty() ? "0.0.0.0" : ips.get(0));
            o.put("ips", new JSONArray(ips));
            WifiManager wm = (WifiManager) ctx.getApplicationContext().getSystemService(Context.WIFI_SERVICE);
            if (wm != null) {
                WifiInfo wi = wm.getConnectionInfo();
                if (wi != null) {
                    o.put("wifi_ssid", wi.getSSID() != null ? wi.getSSID().replace("\"", "") : "");
                    o.put("wifi_rssi", wi.getRssi());
                    o.put("wifi_speed_mbps", wi.getLinkSpeed());
                }
            }

            // Volume & Ringer
            AudioManager audio = (AudioManager) ctx.getSystemService(Context.AUDIO_SERVICE);
            if (audio != null) {
                JSONObject vol = new JSONObject();
                vol.put("ring", audio.getStreamVolume(AudioManager.STREAM_RING));
                vol.put("ring_max", audio.getStreamMaxVolume(AudioManager.STREAM_RING));
                vol.put("music", audio.getStreamVolume(AudioManager.STREAM_MUSIC));
                vol.put("music_max", audio.getStreamMaxVolume(AudioManager.STREAM_MUSIC));
                vol.put("alarm", audio.getStreamVolume(AudioManager.STREAM_ALARM));
                vol.put("alarm_max", audio.getStreamMaxVolume(AudioManager.STREAM_ALARM));
                int rm = audio.getRingerMode();
                vol.put("ringer_mode", rm == AudioManager.RINGER_MODE_SILENT ? "silent"
                        : rm == AudioManager.RINGER_MODE_VIBRATE ? "vibrate" : "normal");
                vol.put("speakerphone", audio.isSpeakerphoneOn());
                o.put("audio", vol);
            }

            // Permissions summary
            JSONObject perms = new JSONObject();
            perms.put("files", hasAllFilesAccess(ctx));
            perms.put("call", hasPerm(ctx, Manifest.permission.CALL_PHONE));
            perms.put("phone_state", hasPerm(ctx, Manifest.permission.READ_PHONE_STATE));
            perms.put("answer_calls", hasPerm(ctx, Manifest.permission.ANSWER_PHONE_CALLS));
            perms.put("contacts", hasPerm(ctx, Manifest.permission.READ_CONTACTS));
            perms.put("call_log", hasPerm(ctx, Manifest.permission.READ_CALL_LOG));
            perms.put("read_sms", hasPerm(ctx, Manifest.permission.READ_SMS));
            perms.put("send_sms", hasPerm(ctx, Manifest.permission.SEND_SMS));
            perms.put("notifications", hasNotificationAccess(ctx));
            o.put("permissions", perms);

            o.put("call", state.getCallStateJson());
            synchronized (RING_LOCK) {
                o.put("ringing_finder", activeRingtone != null && activeRingtone.isPlaying());
            }
        } catch (Exception ignored) {}
        return o;
    }

    public static JSONObject getContacts(Context ctx, String query) {
        JSONObject res = new JSONObject();
        JSONArray list = new JSONArray();
        try {
            if (!hasPerm(ctx, Manifest.permission.READ_CONTACTS)) {
                res.put("ok", false);
                res.put("error", "READ_CONTACTS permission not granted on phone");
                res.put("contacts", list);
                return res;
            }
            ContentResolver cr = ctx.getContentResolver();
            String[] proj = {
                ContactsContract.CommonDataKinds.Phone.DISPLAY_NAME,
                ContactsContract.CommonDataKinds.Phone.NUMBER
            };
            String sel = null;
            String[] selArgs = null;
            if (query != null && !query.trim().isEmpty()) {
                sel = ContactsContract.CommonDataKinds.Phone.DISPLAY_NAME + " LIKE ? OR "
                    + ContactsContract.CommonDataKinds.Phone.NUMBER + " LIKE ?";
                String q = "%" + query.trim() + "%";
                selArgs = new String[]{ q, q };
            }
            HashSet<String> seen = new HashSet<>();
            try (Cursor c = cr.query(
                    ContactsContract.CommonDataKinds.Phone.CONTENT_URI,
                    proj, sel, selArgs,
                    ContactsContract.CommonDataKinds.Phone.DISPLAY_NAME + " ASC")) {
                if (c != null) {
                    while (c.moveToNext() && list.length() < 300) {
                        String name = c.getString(0);
                        String num = c.getString(1);
                        if (num == null) continue;
                        String norm = num.replaceAll("\\s+", "");
                        String key = (name != null ? name : "") + "|" + norm;
                        if (!seen.add(key)) continue;
                        JSONObject item = new JSONObject();
                        item.put("name", name != null ? name : norm);
                        item.put("number", num.trim());
                        list.put(item);
                    }
                }
            }
            res.put("ok", true);
            res.put("contacts", list);
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
                res.put("contacts", list);
            } catch (Exception ignored) {}
        }
        return res;
    }

    public static String lookupContactName(Context ctx, String number) {
        if (number == null || number.trim().isEmpty()) return "";
        if (!hasPerm(ctx, Manifest.permission.READ_CONTACTS)) return "";
        try {
            Uri uri = Uri.withAppendedPath(ContactsContract.PhoneLookup.CONTENT_FILTER_URI, Uri.encode(number));
            try (Cursor c = ctx.getContentResolver().query(
                    uri, new String[]{ ContactsContract.PhoneLookup.DISPLAY_NAME }, null, null, null)) {
                if (c != null && c.moveToFirst()) {
                    return c.getString(0);
                }
            }
        } catch (Exception ignored) {}
        return "";
    }

    public static JSONObject getCallLogs(Context ctx, int limit) {
        JSONObject res = new JSONObject();
        JSONArray list = new JSONArray();
        try {
            if (!hasPerm(ctx, Manifest.permission.READ_CALL_LOG)) {
                res.put("ok", false);
                res.put("error", "READ_CALL_LOG permission not granted on phone");
                res.put("calls", list);
                return res;
            }
            String[] proj = {
                CallLog.Calls.CACHED_NAME,
                CallLog.Calls.NUMBER,
                CallLog.Calls.TYPE,
                CallLog.Calls.DATE,
                CallLog.Calls.DURATION
            };
            try (Cursor c = ctx.getContentResolver().query(
                    CallLog.Calls.CONTENT_URI,
                    proj, null, null,
                    CallLog.Calls.DATE + " DESC")) {
                if (c != null) {
                    while (c.moveToNext() && list.length() < limit) {
                        String name = c.getString(0);
                        String number = c.getString(1);
                        int typeInt = c.getInt(2);
                        long date = c.getLong(3);
                        long dur = c.getLong(4);
                        String typeStr = "other";
                        if (typeInt == CallLog.Calls.INCOMING_TYPE) typeStr = "incoming";
                        else if (typeInt == CallLog.Calls.OUTGOING_TYPE) typeStr = "outgoing";
                        else if (typeInt == CallLog.Calls.MISSED_TYPE) typeStr = "missed";
                        else if (typeInt == CallLog.Calls.REJECTED_TYPE) typeStr = "rejected";

                        JSONObject item = new JSONObject();
                        item.put("name", name != null ? name : "");
                        item.put("number", number != null ? number : "");
                        item.put("type", typeStr);
                        item.put("date", date);
                        item.put("duration", dur);
                        list.put(item);
                    }
                }
            }
            res.put("ok", true);
            res.put("calls", list);
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
                res.put("calls", list);
            } catch (Exception ignored) {}
        }
        return res;
    }

    public static JSONObject getSmsMessages(Context ctx, int limit) {
        JSONObject res = new JSONObject();
        JSONArray list = new JSONArray();
        try {
            if (!hasPerm(ctx, Manifest.permission.READ_SMS)) {
                res.put("ok", false);
                res.put("error", "READ_SMS permission not granted on phone");
                res.put("messages", list);
                return res;
            }
            String[] proj = { "_id", "address", "body", "date", "type" };
            try (Cursor c = ctx.getContentResolver().query(
                    Uri.parse("content://sms"),
                    proj, null, null, "date DESC")) {
                if (c != null) {
                    while (c.moveToNext() && list.length() < limit) {
                        JSONObject item = new JSONObject();
                        String addr = c.getString(1);
                        item.put("id", c.getLong(0));
                        item.put("address", addr != null ? addr : "");
                        item.put("contact", lookupContactName(ctx, addr));
                        item.put("body", c.getString(2) != null ? c.getString(2) : "");
                        item.put("date", c.getLong(3));
                        item.put("type", c.getInt(4) == 2 ? "sent" : "inbox");
                        list.put(item);
                    }
                }
            }
            res.put("ok", true);
            res.put("messages", list);
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
                res.put("messages", list);
            } catch (Exception ignored) {}
        }
        return res;
    }

    public static JSONObject sendSms(Context ctx, String number, String body) {
        JSONObject res = new JSONObject();
        try {
            if (!hasPerm(ctx, Manifest.permission.SEND_SMS)) {
                res.put("ok", false);
                res.put("error", "SEND_SMS permission not granted on phone");
                return res;
            }
            String clean = number != null ? number.replaceAll("[^0-9+*#]", "") : "";
            if (clean.isEmpty() || body == null || body.trim().isEmpty()) {
                res.put("ok", false);
                res.put("error", "Number and message body required");
                return res;
            }
            SmsManager sms;
            if (Build.VERSION.SDK_INT >= 31) {
                sms = ctx.getSystemService(SmsManager.class);
            } else {
                sms = SmsManager.getDefault();
            }
            if (sms == null) {
                res.put("ok", false);
                res.put("error", "SmsManager unavailable");
                return res;
            }
            ArrayList<String> parts = sms.divideMessage(body);
            if (parts.size() > 1) {
                sms.sendMultipartTextMessage(clean, null, parts, null, null);
            } else {
                sms.sendTextMessage(clean, null, body, null, null);
            }
            BridgeState.get(ctx).addLog("Sent SMS to " + clean);
            res.put("ok", true);
            res.put("message", "SMS sent to " + clean);
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
            } catch (Exception ignored) {}
        }
        return res;
    }

    public static JSONObject placeCall(Context ctx, String number) {
        JSONObject res = new JSONObject();
        try {
            String clean = number != null ? number.replaceAll("[^0-9+*#,;]", "") : "";
            if (clean.isEmpty()) {
                res.put("ok", false);
                res.put("error", "Valid phone number required");
                return res;
            }
            Uri uri = Uri.fromParts("tel", clean, null);
            if (hasPerm(ctx, Manifest.permission.CALL_PHONE)) {
                TelecomManager tm = (TelecomManager) ctx.getSystemService(Context.TELECOM_SERVICE);
                if (tm != null) {
                    tm.placeCall(uri, null);
                } else {
                    Intent i = new Intent(Intent.ACTION_CALL, uri);
                    i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    ctx.startActivity(i);
                }
                BridgeState.get(ctx).addLog("Calling " + clean + " from PC");
                res.put("ok", true);
                res.put("message", "Dialing " + clean + " on phone");
            } else {
                Intent i = new Intent(Intent.ACTION_DIAL, uri);
                i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                ctx.startActivity(i);
                res.put("ok", true);
                res.put("message", "Opened dialer on phone (grant CALL_PHONE for instant dial)");
            }
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
            } catch (Exception ignored) {}
        }
        return res;
    }

    @SuppressWarnings("deprecation")
    public static JSONObject callAction(Context ctx, String action) {
        JSONObject res = new JSONObject();
        try {
            if ("speaker_on".equals(action) || "speaker_off".equals(action)) {
                AudioManager audio = (AudioManager) ctx.getSystemService(Context.AUDIO_SERVICE);
                if (audio != null) {
                    audio.setSpeakerphoneOn("speaker_on".equals(action));
                    res.put("ok", true);
                    res.put("speakerphone", audio.isSpeakerphoneOn());
                    return res;
                }
            }
            if (!hasPerm(ctx, Manifest.permission.ANSWER_PHONE_CALLS)) {
                res.put("ok", false);
                res.put("error", "ANSWER_PHONE_CALLS permission not granted on phone");
                return res;
            }
            TelecomManager tm = (TelecomManager) ctx.getSystemService(Context.TELECOM_SERVICE);
            if (tm == null) {
                res.put("ok", false);
                res.put("error", "TelecomManager unavailable");
                return res;
            }
            if ("answer".equals(action) && Build.VERSION.SDK_INT >= 26) {
                tm.acceptRingingCall();
                BridgeState.get(ctx).addLog("Answered incoming call from PC");
                res.put("ok", true);
                res.put("message", "Call answered");
            } else if ("end".equals(action) && Build.VERSION.SDK_INT >= 28) {
                boolean ended = tm.endCall();
                BridgeState.get(ctx).addLog("Ended/rejected call from PC");
                res.put("ok", ended);
                res.put("message", ended ? "Call ended" : "No active call to end");
            } else {
                res.put("ok", false);
                res.put("error", "Unsupported call action or Android version");
            }
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
            } catch (Exception ignored) {}
        }
        return res;
    }

    public static JSONObject controlMedia(Context ctx, String action, String stream, int value) {
        JSONObject res = new JSONObject();
        try {
            AudioManager audio = (AudioManager) ctx.getSystemService(Context.AUDIO_SERVICE);
            if (audio == null) {
                res.put("ok", false);
                res.put("error", "AudioManager unavailable");
                return res;
            }
            if ("play_pause".equals(action) || "next".equals(action) || "prev".equals(action)) {
                int code = "play_pause".equals(action) ? KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE
                        : "next".equals(action) ? KeyEvent.KEYCODE_MEDIA_NEXT
                        : KeyEvent.KEYCODE_MEDIA_PREVIOUS;
                long now = SystemClock.uptimeMillis();
                audio.dispatchMediaKeyEvent(new KeyEvent(now, now, KeyEvent.ACTION_DOWN, code, 0));
                audio.dispatchMediaKeyEvent(new KeyEvent(now, now, KeyEvent.ACTION_UP, code, 0));
                res.put("ok", true);
            } else if ("ringer_normal".equals(action)) {
                audio.setRingerMode(AudioManager.RINGER_MODE_NORMAL);
                res.put("ok", true);
            } else if ("ringer_vibrate".equals(action)) {
                audio.setRingerMode(AudioManager.RINGER_MODE_VIBRATE);
                res.put("ok", true);
            } else if ("ringer_silent".equals(action)) {
                audio.setRingerMode(AudioManager.RINGER_MODE_SILENT);
                res.put("ok", true);
            } else if ("set_volume".equals(action)) {
                int st = "ring".equals(stream) ? AudioManager.STREAM_RING
                        : "alarm".equals(stream) ? AudioManager.STREAM_ALARM
                        : AudioManager.STREAM_MUSIC;
                int max = audio.getStreamMaxVolume(st);
                int clamped = Math.max(0, Math.min(max, value));
                audio.setStreamVolume(st, clamped, 0);
                res.put("ok", true);
            } else if ("vol_up".equals(action)) {
                audio.adjustStreamVolume(AudioManager.STREAM_MUSIC, AudioManager.ADJUST_RAISE, 0);
                res.put("ok", true);
            } else if ("vol_down".equals(action)) {
                audio.adjustStreamVolume(AudioManager.STREAM_MUSIC, AudioManager.ADJUST_LOWER, 0);
                res.put("ok", true);
            } else {
                res.put("ok", false);
                res.put("error", "Unknown control action");
            }
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
            } catch (Exception ignored) {}
        }
        return res;
    }

    public static JSONObject ringPhone(Context ctx, boolean start) {
        JSONObject res = new JSONObject();
        try {
            synchronized (RING_LOCK) {
                if (activeRingtone != null) {
                    try { activeRingtone.stop(); } catch (Exception ignored) {}
                    activeRingtone = null;
                }
                if (start) {
                    Uri uri = RingtoneManager.getDefaultUri(RingtoneManager.TYPE_ALARM);
                    if (uri == null) uri = RingtoneManager.getDefaultUri(RingtoneManager.TYPE_RINGTONE);
                    Ringtone rt = RingtoneManager.getRingtone(ctx.getApplicationContext(), uri);
                    if (rt != null) {
                        rt.setAudioAttributes(new AudioAttributes.Builder()
                                .setUsage(AudioAttributes.USAGE_ALARM)
                                .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                                .build());
                        rt.play();
                        activeRingtone = rt;
                    }
                    BridgeState.get(ctx).addLog("Find My Phone ring triggered from PC");
                } else {
                    BridgeState.get(ctx).addLog("Find My Phone ring stopped");
                }
            }
            res.put("ok", true);
            res.put("ringing", start);
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
            } catch (Exception ignored) {}
        }
        return res;
    }

    public static JSONObject getClipboard(Context ctx) {
        JSONObject res = new JSONObject();
        AtomicReference<String> textRef = new AtomicReference<>("");
        CountDownLatch latch = new CountDownLatch(1);
        new Handler(Looper.getMainLooper()).post(() -> {
            try {
                ClipboardManager cm = (ClipboardManager) ctx.getSystemService(Context.CLIPBOARD_SERVICE);
                if (cm != null && cm.hasPrimaryClip()) {
                    ClipData clip = cm.getPrimaryClip();
                    if (clip != null && clip.getItemCount() > 0) {
                        CharSequence cs = clip.getItemAt(0).coerceToText(ctx);
                        if (cs != null) textRef.set(cs.toString());
                    }
                }
            } catch (Exception ignored) {}
            latch.countDown();
        });
        try { latch.await(1500, TimeUnit.MILLISECONDS); } catch (InterruptedException ignored) {}
        try {
            res.put("ok", true);
            res.put("text", textRef.get());
        } catch (Exception ignored) {}
        return res;
    }

    public static JSONObject setClipboard(Context ctx, String text) {
        JSONObject res = new JSONObject();
        CountDownLatch latch = new CountDownLatch(1);
        AtomicReference<String> errRef = new AtomicReference<>(null);
        new Handler(Looper.getMainLooper()).post(() -> {
            try {
                ClipboardManager cm = (ClipboardManager) ctx.getSystemService(Context.CLIPBOARD_SERVICE);
                if (cm != null) {
                    cm.setPrimaryClip(ClipData.newPlainText("AirBridge", text != null ? text : ""));
                    BridgeState.get(ctx).addLog("Clipboard updated from PC");
                }
            } catch (Exception e) {
                errRef.set(e.getMessage());
            }
            latch.countDown();
        });
        try { latch.await(1500, TimeUnit.MILLISECONDS); } catch (InterruptedException ignored) {}
        try {
            if (errRef.get() == null) {
                res.put("ok", true);
            } else {
                res.put("ok", false);
                res.put("error", errRef.get());
            }
        } catch (Exception ignored) {}
        return res;
    }

    public static JSONObject getInstalledApps(Context ctx) {
        JSONObject res = new JSONObject();
        JSONArray arr = new JSONArray();
        try {
            PackageManager pm = ctx.getPackageManager();
            Intent main = new Intent(Intent.ACTION_MAIN, null);
            main.addCategory(Intent.CATEGORY_LAUNCHER);
            List<ResolveInfo> resolved = pm.queryIntentActivities(main, 0);
            HashSet<String> seen = new HashSet<>();
            List<JSONObject> items = new ArrayList<>();
            for (ResolveInfo ri : resolved) {
                if (ri.activityInfo == null) continue;
                String pkg = ri.activityInfo.packageName;
                if (pkg == null || !seen.add(pkg)) continue;
                CharSequence label = ri.loadLabel(pm);
                JSONObject o = new JSONObject();
                o.put("name", label != null ? label.toString() : pkg);
                o.put("package", pkg);
                boolean isSys = (ri.activityInfo.applicationInfo.flags & ApplicationInfo.FLAG_SYSTEM) != 0;
                o.put("system", isSys);
                items.add(o);
            }
            Collections.sort(items, Comparator.comparing(a -> a.optString("name", "").toLowerCase(Locale.US)));
            for (JSONObject o : items) arr.put(o);
            res.put("ok", true);
            res.put("apps", arr);
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
                res.put("apps", arr);
            } catch (Exception ignored) {}
        }
        return res;
    }

    public static JSONObject launchApp(Context ctx, String pkg) {
        JSONObject res = new JSONObject();
        try {
            if (pkg == null || pkg.trim().isEmpty()) {
                res.put("ok", false);
                res.put("error", "Package required");
                return res;
            }
            Intent launch = ctx.getPackageManager().getLaunchIntentForPackage(pkg.trim());
            if (launch == null) {
                res.put("ok", false);
                res.put("error", "App not launchable: " + pkg);
                return res;
            }
            launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(launch);
            BridgeState.get(ctx).addLog("Launched app: " + pkg);
            res.put("ok", true);
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
            } catch (Exception ignored) {}
        }
        return res;
    }

    public static JSONObject openUrl(Context ctx, String rawUrl) {
        JSONObject res = new JSONObject();
        try {
            if (rawUrl == null || (!rawUrl.startsWith("http://") && !rawUrl.startsWith("https://"))) {
                res.put("ok", false);
                res.put("error", "Only http:// or https:// URLs are allowed");
                return res;
            }
            Intent i = new Intent(Intent.ACTION_VIEW, Uri.parse(rawUrl));
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(i);
            BridgeState.get(ctx).addLog("Opened URL on phone");
            res.put("ok", true);
        } catch (Exception e) {
            try {
                res.put("ok", false);
                res.put("error", e.getMessage());
            } catch (Exception ignored) {}
        }
        return res;
    }
}
