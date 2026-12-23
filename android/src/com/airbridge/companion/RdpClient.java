package com.airbridge.companion;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import org.json.JSONObject;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.ArrayDeque;
import java.util.concurrent.atomic.AtomicBoolean;

public final class RdpClient {

    public static final int MAGIC = 0x41425250; // "ABRP"

    public static final int MSG_FRAME_JPEG     = 1;
    public static final int MSG_CLIPBOARD_PC   = 2;
    public static final int MSG_SESSION_INFO   = 3;
    public static final int MSG_PONG           = 4;

    public static final int MSG_MOUSE_MOVE     = 10;
    public static final int MSG_MOUSE_BTN      = 11;
    public static final int MSG_MOUSE_WHEEL    = 12;
    public static final int MSG_KEY_EVENT      = 13;
    public static final int MSG_TEXT_INPUT     = 14;
    public static final int MSG_SPECIAL_ACTION = 15;
    public static final int MSG_STREAM_OPTS    = 16;
    public static final int MSG_CLIPBOARD_SET  = 17;
    public static final int MSG_FRAME_ACK      = 18;
    public static final int MSG_PING           = 19;

    public static final int BTN_LEFT   = 1;
    public static final int BTN_RIGHT  = 2;
    public static final int BTN_MIDDLE = 3;

    public static final int ACT_DOWN     = 1;
    public static final int ACT_UP       = 2;
    public static final int ACT_CLICK    = 3;
    public static final int ACT_DBLCLICK = 4;
    public static final int ACT_TAP      = 3;

    public static final int FLAG_HAS_COORDS = 0x01;

    public static final int MOD_CTRL  = 1;
    public static final int MOD_ALT   = 2;
    public static final int MOD_SHIFT = 4;
    public static final int MOD_WIN   = 8;

    public static final int SPEC_WIN_D        = 1;
    public static final int SPEC_ALT_TAB      = 2;
    public static final int SPEC_TASK_MGR     = 3;
    public static final int SPEC_LOCK_PC      = 4;
    public static final int SPEC_ALT_F4       = 5;
    public static final int SPEC_PRTSC        = 6;
    public static final int SPEC_VOL_UP       = 7;
    public static final int SPEC_VOL_DOWN     = 8;
    public static final int SPEC_VOL_MUTE     = 9;
    public static final int SPEC_MEDIA_PP     = 10;
    public static final int SPEC_CLIP_PULL    = 11;
    public static final int SPEC_WIN_KEY      = 12;
    public static final int SPEC_WIN_E        = 13;
    public static final int SPEC_WIN_R        = 14;
    public static final int SPEC_WIN_TAB      = 15;

    public static final int VK_BACK     = 0x08;
    public static final int VK_TAB      = 0x09;
    public static final int VK_RETURN   = 0x0D;
    public static final int VK_SHIFT    = 0x10;
    public static final int VK_CONTROL  = 0x11;
    public static final int VK_MENU     = 0x12;
    public static final int VK_ESCAPE   = 0x1B;
    public static final int VK_SPACE    = 0x20;
    public static final int VK_PRIOR    = 0x21;
    public static final int VK_NEXT     = 0x22;
    public static final int VK_END      = 0x23;
    public static final int VK_HOME     = 0x24;
    public static final int VK_LEFT     = 0x25;
    public static final int VK_UP       = 0x26;
    public static final int VK_RIGHT    = 0x27;
    public static final int VK_DOWN     = 0x28;
    public static final int VK_SNAPSHOT = 0x2C;
    public static final int VK_INSERT   = 0x2D;
    public static final int VK_DELETE   = 0x2E;
    public static final int VK_LWIN     = 0x5B;
    public static final int VK_F4       = 0x73;
    public static final int VK_F5       = 0x74;
    public static final int VK_F11      = 0x7A;

    public interface Listener {
        void onConnected();
        void onSessionInfo(JSONObject info);
        void onFrame(Bitmap bmp, int screenW, int screenH, int cursorNormX, int cursorNormY,
                     boolean cursorInside, int monIdx, int monCount, boolean screenOk);
        void onPcClipboard(String text);
        void onPong(long rttMs);
        void onAuthFailed();
        void onDisconnected(String reason);
    }

    private static final class OutMsg {
        final int type;
        final int flags;
        final int aux;
        final byte[] payload;

        OutMsg(int type, int flags, int aux, byte[] payload) {
            this.type = type;
            this.flags = flags;
            this.aux = aux;
            this.payload = payload;
        }
    }

    private final Listener listener;
    private final AtomicBoolean running = new AtomicBoolean(false);
    private final Object sendLock = new Object();
    private final ArrayDeque<OutMsg> outQueue = new ArrayDeque<>();
    private OutMsg pendingMouseMove = null;
    private final Object drawLock = new Object();
    private Bitmap activeBitmap = null;
    private Bitmap spareBitmap = null;

    private Socket socket;
    private Thread readThread;
    private Thread writeThread;

    public RdpClient(Listener listener) {
        this.listener = listener;
    }

    public Object getDrawLock() {
        return drawLock;
    }

    public Bitmap getActiveBitmap() {
        return activeBitmap;
    }

    public void connect(final String ip, final int port, final String token,
                        final int fps, final int quality, final int scale, final int monitor) {
        disconnect();
        running.set(true);

        readThread = new Thread(() -> runSession(ip, port, token, fps, quality, scale, monitor), "AirBridge-RDP-Read");
        readThread.setDaemon(true);
        readThread.start();
    }

    public void disconnect() {
        running.set(false);
        synchronized (sendLock) {
            outQueue.clear();
            pendingMouseMove = null;
            sendLock.notifyAll();
        }
        Socket s = socket;
        socket = null;
        if (s != null) {
            try { s.close(); } catch (IOException ignored) {}
        }
        if (writeThread != null) {
            writeThread.interrupt();
            writeThread = null;
        }
        synchronized (drawLock) {
            activeBitmap = null;
            spareBitmap = null;
        }
    }

    private void runSession(String ip, int port, String token, int fps, int quality, int scale, int monitor) {
        String reason = "Disconnected";
        try {
            Socket s = new Socket();
            s.connect(new InetSocketAddress(ip, port), 5000);
            s.setTcpNoDelay(true);
            s.setSoTimeout(30000);
            socket = s;

            OutputStream rawOut = new BufferedOutputStream(s.getOutputStream(), 8192);
            String req = "GET /rdp/session?fps=" + fps + "&quality=" + quality
                    + "&scale=" + scale + "&monitor=" + monitor + " HTTP/1.1\r\n"
                    + "Host: " + ip + ":" + port + "\r\n"
                    + "X-AirBridge-Token: " + token + "\r\n"
                    + "Connection: close\r\n\r\n";
            rawOut.write(req.getBytes(StandardCharsets.ISO_8859_1));
            rawOut.flush();

            BufferedInputStream rawIn = new BufferedInputStream(s.getInputStream(), 65536);
            String headers = readHttpHeaders(rawIn);
            if (headers == null) {
                reason = "Invalid response from PC";
                return;
            }
            String firstLine = headers.split("\r\n")[0];
            if (firstLine.contains(" 401 ")) {
                running.set(false);
                listener.onAuthFailed();
                return;
            }
            if (firstLine.contains(" 403 ")) {
                reason = "Remote Control is disabled on PC";
                return;
            }
            if (!firstLine.contains(" 200 ")) {
                reason = "PC rejected connection: " + firstLine;
                return;
            }

            listener.onConnected();

            writeThread = new Thread(() -> runWriter(rawOut), "AirBridge-RDP-Write");
            writeThread.setDaemon(true);
            writeThread.start();

            DataInputStream dis = new DataInputStream(rawIn);
            BitmapFactory.Options opts = new BitmapFactory.Options();
            opts.inMutable = true;
            opts.inPreferredConfig = Bitmap.Config.ARGB_8888;

            while (running.get()) {
                int magic = dis.readInt();
                if (magic != MAGIC) {
                    reason = "Stream protocol mismatch";
                    break;
                }
                int msgType = dis.readUnsignedByte();
                int flags = dis.readUnsignedByte();
                int aux = dis.readUnsignedShort();
                int payloadLen = dis.readInt();
                if (payloadLen < 0 || payloadLen > 8 * 1024 * 1024) {
                    reason = "Invalid packet size";
                    break;
                }
                byte[] payload = new byte[payloadLen];
                if (payloadLen > 0) {
                    dis.readFully(payload);
                }

                if (msgType == MSG_FRAME_JPEG && payloadLen > 16) {
                    int seq = ((payload[0] & 0xFF) << 24) | ((payload[1] & 0xFF) << 16)
                            | ((payload[2] & 0xFF) << 8) | (payload[3] & 0xFF);
                    int screenW = ((payload[4] & 0xFF) << 8) | (payload[5] & 0xFF);
                    int screenH = ((payload[6] & 0xFF) << 8) | (payload[7] & 0xFF);
                    int curNx = ((payload[8] & 0xFF) << 8) | (payload[9] & 0xFF);
                    int curNy = ((payload[10] & 0xFF) << 8) | (payload[11] & 0xFF);
                    int monIdx = payload[12] & 0xFF;
                    int monCount = payload[13] & 0xFF;
                    boolean curInside = (payload[14] & 0xFF) != 0;
                    boolean screenOk = (payload[15] & 0xFF) != 0;

                    sendAck(seq);

                    Bitmap decoded = decodeFrame(payload, 16, payloadLen - 16, opts);
                    if (decoded != null) {
                        synchronized (drawLock) {
                            Bitmap prev = activeBitmap;
                            activeBitmap = decoded;
                            if (prev != null && prev != decoded && !prev.isRecycled()) {
                                spareBitmap = prev;
                            }
                        }
                        listener.onFrame(decoded, screenW, screenH, curNx, curNy,
                                curInside, monIdx, monCount, screenOk);
                    }
                } else if (msgType == MSG_SESSION_INFO) {
                    try {
                        String js = new String(payload, StandardCharsets.UTF_8);
                        listener.onSessionInfo(new JSONObject(js));
                    } catch (Exception ignored) {}
                } else if (msgType == MSG_CLIPBOARD_PC) {
                    listener.onPcClipboard(new String(payload, StandardCharsets.UTF_8));
                } else if (msgType == MSG_PONG && payloadLen >= 8) {
                    long sentMs = 0L;
                    for (int i = 0; i < 8; i++) {
                        sentMs = (sentMs << 8) | (payload[i] & 0xFFL);
                    }
                    long rtt = Math.max(0L, System.currentTimeMillis() - sentMs);
                    listener.onPong(rtt);
                }
            }
        } catch (Exception e) {
            if (running.get()) {
                reason = e.getMessage() != null ? e.getMessage() : "Connection lost";
            }
        } finally {
            boolean wasRunning = running.getAndSet(false);
            Socket s = socket;
            socket = null;
            if (s != null) {
                try { s.close(); } catch (IOException ignored) {}
            }
            if (writeThread != null) {
                writeThread.interrupt();
            }
            if (wasRunning) {
                listener.onDisconnected(reason);
            }
        }
    }

    private Bitmap decodeFrame(byte[] data, int offset, int length, BitmapFactory.Options opts) {
        Bitmap reuse = null;
        synchronized (drawLock) {
            if (spareBitmap != null && !spareBitmap.isRecycled()) {
                reuse = spareBitmap;
                spareBitmap = null;
            }
        }
        opts.inBitmap = reuse;
        try {
            Bitmap b = BitmapFactory.decodeByteArray(data, offset, length, opts);
            if (b != null) return b;
        } catch (IllegalArgumentException ignored) {
            /* Resolution changed; retry cleanly without inBitmap */
        }
        opts.inBitmap = null;
        try {
            return BitmapFactory.decodeByteArray(data, offset, length, opts);
        } catch (Exception ignored) {
            return null;
        }
    }

    private void runWriter(OutputStream rawOut) {
        DataOutputStream dos = new DataOutputStream(rawOut);
        try {
            while (running.get()) {
                OutMsg msg;
                boolean shouldFlush;
                synchronized (sendLock) {
                    while (running.get() && outQueue.isEmpty() && pendingMouseMove == null) {
                        sendLock.wait();
                    }
                    if (!running.get()) break;
                    if (!outQueue.isEmpty()) {
                        msg = outQueue.removeFirst();
                    } else {
                        msg = pendingMouseMove;
                        pendingMouseMove = null;
                    }
                    shouldFlush = outQueue.isEmpty() && pendingMouseMove == null;
                }
                writePacket(dos, msg);
                if (shouldFlush) {
                    dos.flush();
                }
            }
        } catch (InterruptedException ignored) {
        } catch (IOException e) {
            if (running.get()) {
                disconnect();
            }
        }
    }

    private static void writePacket(DataOutputStream dos, OutMsg msg) throws IOException {
        byte[] payload = msg.payload;
        int len = payload != null ? payload.length : 0;
        dos.writeInt(MAGIC);
        dos.writeByte(msg.type);
        dos.writeByte(msg.flags);
        dos.writeShort(msg.aux);
        dos.writeInt(len);
        if (len > 0) {
            dos.write(payload);
        }
    }

    private void enqueue(int type, int flags, int aux, byte[] payload) {
        if (!running.get()) return;
        synchronized (sendLock) {
            while (outQueue.size() >= 256) {
                outQueue.removeFirst();
            }
            outQueue.addLast(new OutMsg(type, flags, aux, payload));
            sendLock.notifyAll();
        }
    }

    public void sendMouseMove(int normX, int normY) {
        if (!running.get()) return;
        int cx = Math.max(0, Math.min(65535, normX));
        int cy = Math.max(0, Math.min(65535, normY));
        byte[] p = new byte[]{
                (byte) ((cx >> 8) & 0xFF), (byte) (cx & 0xFF),
                (byte) ((cy >> 8) & 0xFF), (byte) (cy & 0xFF)
        };
        synchronized (sendLock) {
            pendingMouseMove = new OutMsg(MSG_MOUSE_MOVE, 0, 0, p);
            sendLock.notifyAll();
        }
    }

    public void sendMouseButton(int button, int action, boolean hasCoords, int normX, int normY) {
        int cx = Math.max(0, Math.min(65535, normX));
        int cy = Math.max(0, Math.min(65535, normY));
        byte[] p = new byte[]{
                (byte) button, (byte) action,
                (byte) ((cx >> 8) & 0xFF), (byte) (cx & 0xFF),
                (byte) ((cy >> 8) & 0xFF), (byte) (cy & 0xFF)
        };
        enqueue(MSG_MOUSE_BTN, hasCoords ? FLAG_HAS_COORDS : 0, 0, p);
    }

    public void sendMouseWheel(int dx, int dy) {
        int cdx = Math.max(-32767, Math.min(32767, dx));
        int cdy = Math.max(-32767, Math.min(32767, dy));
        byte[] p = new byte[]{
                (byte) ((cdx >> 8) & 0xFF), (byte) (cdx & 0xFF),
                (byte) ((cdy >> 8) & 0xFF), (byte) (cdy & 0xFF)
        };
        enqueue(MSG_MOUSE_WHEEL, 0, 0, p);
    }

    public void sendKeyEvent(int vkCode, int action, int modifiers) {
        byte[] p = new byte[]{
                (byte) ((vkCode >> 8) & 0xFF), (byte) (vkCode & 0xFF),
                (byte) (action & 0xFF), (byte) (modifiers & 0xFF)
        };
        enqueue(MSG_KEY_EVENT, 0, 0, p);
    }

    public void sendTextInput(String text) {
        if (text == null || text.isEmpty()) return;
        enqueue(MSG_TEXT_INPUT, 0, 0, text.getBytes(StandardCharsets.UTF_8));
    }

    public void sendSpecialAction(int specialCode) {
        enqueue(MSG_SPECIAL_ACTION, 0, specialCode, null);
    }

    public void sendStreamOptions(int fps, int quality, int scalePct, int monitorIdx) {
        byte[] p = new byte[]{
                (byte) (fps & 0xFF),
                (byte) (quality & 0xFF),
                (byte) (scalePct & 0xFF),
                (byte) (monitorIdx & 0xFF)
        };
        enqueue(MSG_STREAM_OPTS, 0, 0, p);
    }

    public void sendClipboardToPc(String text) {
        byte[] p = (text != null ? text : "").getBytes(StandardCharsets.UTF_8);
        enqueue(MSG_CLIPBOARD_SET, 0, 0, p);
    }

    private void sendAck(int seq) {
        byte[] p = new byte[]{
                (byte) ((seq >> 24) & 0xFF), (byte) ((seq >> 16) & 0xFF),
                (byte) ((seq >> 8) & 0xFF), (byte) (seq & 0xFF)
        };
        enqueue(MSG_FRAME_ACK, 0, 0, p);
    }

    public void sendPing() {
        long now = System.currentTimeMillis();
        byte[] p = new byte[8];
        for (int i = 7; i >= 0; i--) {
            p[i] = (byte) (now & 0xFFL);
            now >>>= 8;
        }
        enqueue(MSG_PING, 0, 0, p);
    }

    private static String readHttpHeaders(InputStream in) throws IOException {
        ByteArrayOutputStream baos = new ByteArrayOutputStream(512);
        int state = 0;
        while (baos.size() < 8192) {
            int b = in.read();
            if (b < 0) return null;
            baos.write(b);
            if ((state == 0 && b == '\r') || (state == 2 && b == '\r')) state++;
            else if ((state == 1 && b == '\n') || (state == 3 && b == '\n')) state++;
            else state = (b == '\r') ? 1 : 0;
            if (state == 4) break;
        }
        return state == 4 ? new String(baos.toByteArray(), StandardCharsets.ISO_8859_1) : null;
    }

    public static JSONObject httpJson(String ip, int port, String method, String path, String jsonBody, int timeoutMs) {
        HttpURLConnection conn = null;
        try {
            URL url = new URL("http://" + ip + ":" + port + path);
            conn = (HttpURLConnection) url.openConnection();
            conn.setRequestMethod(method);
            conn.setConnectTimeout(timeoutMs);
            conn.setReadTimeout(timeoutMs);
            if (jsonBody != null) {
                conn.setDoOutput(true);
                conn.setRequestProperty("Content-Type", "application/json; charset=utf-8");
                byte[] bytes = jsonBody.getBytes(StandardCharsets.UTF_8);
                conn.setFixedLengthStreamingMode(bytes.length);
                try (OutputStream os = conn.getOutputStream()) {
                    os.write(bytes);
                }
            }
            int code = conn.getResponseCode();
            InputStream is = (code >= 200 && code < 400) ? conn.getInputStream() : conn.getErrorStream();
            ByteArrayOutputStream baos = new ByteArrayOutputStream();
            if (is != null) {
                byte[] buf = new byte[2048];
                int r;
                while ((r = is.read(buf)) >= 0) {
                    baos.write(buf, 0, r);
                }
                is.close();
            }
            String respStr = new String(baos.toByteArray(), StandardCharsets.UTF_8);
            JSONObject obj = respStr.trim().startsWith("{") ? new JSONObject(respStr) : new JSONObject();
            obj.put("_http_code", code);
            return obj;
        } catch (Exception e) {
            JSONObject err = new JSONObject();
            try {
                err.put("ok", false);
                err.put("error", e.getMessage() != null ? e.getMessage() : "PC unreachable");
            } catch (Exception ignored) {}
            return err;
        } finally {
            if (conn != null) conn.disconnect();
        }
    }
}
