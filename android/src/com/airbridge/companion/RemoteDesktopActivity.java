package com.airbridge.companion;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.pm.ActivityInfo;
import android.graphics.Bitmap;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import android.widget.Toast;
import org.json.JSONArray;
import org.json.JSONObject;

import java.util.Locale;

public class RemoteDesktopActivity extends Activity implements RdpClient.Listener, RemoteCanvasView.Callback {

    public static final String EXTRA_PC_ID = "pc_id";
    public static final String EXTRA_PC_NAME = "pc_name";
    public static final String EXTRA_IP = "ip";
    public static final String EXTRA_PORT = "port";
    public static final String EXTRA_TOKEN = "token";

    private String pcId;
    private String pcName;
    private String pcIp;
    private int pcPort;
    private String rdpToken;

    private RemoteCanvasView canvas;
    private TextView rdpHudText;
    private TextView btnHudHide;
    private LinearLayout topHudPill;
    private ScrollView controlDock;
    private TextView fabMenu;
    private HorizontalScrollView mouseThumbBar;
    private HorizontalScrollView shortcutKeysBar;
    private LinearLayout shortcutKeysRow;
    private Button btnToggleInputMode;
    private Button btnMouseHold;

    private RdpClient rdpClient;
    private final Handler uiHandler = new Handler(Looper.getMainLooper());

    // Stream options
    private int fps = 20;
    private int quality = 65;
    private int scalePct = 75;
    private int monitorIdx = 0;
    private int monitorCount = 1;
    private int lastScreenW = 0;
    private int lastScreenH = 0;

    // Live FPS / RTT stats
    private int frameCounter = 0;
    private int currentFps = 0;
    private long lastRttMs = 0L;
    private boolean landscapeMode = false;
    private boolean hudHidden = false;

    // Sticky modifiers (bitmask: 1=Ctrl, 2=Alt, 4=Shift, 8=Win)
    private int stickyMods = 0;
    private Button btnModCtrl, btnModAlt, btnModShift, btnModWin;

    private final Runnable statsTicker = new Runnable() {
        @Override
        public void run() {
            currentFps = frameCounter;
            frameCounter = 0;
            updateHudText();
            if (rdpClient != null) {
                rdpClient.sendPing();
            }
            uiHandler.postDelayed(this, 1000L);
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        setContentView(R.layout.activity_remote_desktop);

        pcId = getIntent().getStringExtra(EXTRA_PC_ID);
        pcName = getIntent().getStringExtra(EXTRA_PC_NAME);
        pcIp = getIntent().getStringExtra(EXTRA_IP);
        pcPort = getIntent().getIntExtra(EXTRA_PORT, 47825);
        rdpToken = getIntent().getStringExtra(EXTRA_TOKEN);
        if (pcName == null || pcName.isEmpty()) pcName = "Windows PC";

        if (pcIp == null || pcIp.isEmpty() || rdpToken == null || rdpToken.isEmpty()) {
            Toast.makeText(this, "Missing PC connection info", Toast.LENGTH_SHORT).show();
            finish();
            return;
        }

        canvas = (RemoteCanvasView) findViewById(R.id.remoteCanvas);
        rdpHudText = (TextView) findViewById(R.id.rdpHudText);
        btnHudHide = (TextView) findViewById(R.id.btnHudHide);
        topHudPill = (LinearLayout) findViewById(R.id.topHudPill);
        controlDock = (ScrollView) findViewById(R.id.controlDock);
        fabMenu = (TextView) findViewById(R.id.fabMenu);
        mouseThumbBar = (HorizontalScrollView) findViewById(R.id.mouseThumbBar);
        shortcutKeysBar = (HorizontalScrollView) findViewById(R.id.shortcutKeysBar);
        shortcutKeysRow = (LinearLayout) findViewById(R.id.shortcutKeysRow);
        btnToggleInputMode = (Button) findViewById(R.id.btnToggleInputMode);
        btnMouseHold = (Button) findViewById(R.id.btnMouseHold);

        rdpClient = new RdpClient(this);
        canvas.attach(rdpClient, this);

        setupDraggableFab();
        setupControlDock();
        setupMouseThumbBar();
        setupShortcutKeysBar();

        btnHudHide.setOnClickListener(v -> {
            hudHidden = !hudHidden;
            rdpHudText.setVisibility(hudHidden ? View.GONE : View.VISIBLE);
            btnHudHide.setText(hudHidden ? "HUD" : "Hide");
        });

        rdpHudText.setText("Connecting to " + pcName + "...");
        rdpClient.connect(pcIp, pcPort, rdpToken, fps, quality, scalePct, monitorIdx);
        uiHandler.postDelayed(statsTicker, 1000L);
    }

    @Override
    public void onBackPressed() {
        if (controlDock.getVisibility() == View.VISIBLE) {
            controlDock.setVisibility(View.GONE);
            return;
        }
        new AlertDialog.Builder(this)
                .setTitle("Disconnect Remote Desktop?")
                .setMessage("Close control session with " + pcName + "?")
                .setPositiveButton("Disconnect", (d, w) -> {
                    rdpClient.disconnect();
                    finish();
                })
                .setNegativeButton("Stay", null)
                .show();
    }

    @Override
    protected void onDestroy() {
        uiHandler.removeCallbacks(statsTicker);
        if (rdpClient != null) {
            rdpClient.disconnect();
        }
        super.onDestroy();
    }

    private void setupDraggableFab() {
        fabMenu.setOnTouchListener(new View.OnTouchListener() {
            float downRawX, downRawY, startX, startY;
            boolean moved;

            @Override
            public boolean onTouch(View v, MotionEvent ev) {
                switch (ev.getActionMasked()) {
                    case MotionEvent.ACTION_DOWN:
                        downRawX = ev.getRawX();
                        downRawY = ev.getRawY();
                        startX = v.getX();
                        startY = v.getY();
                        moved = false;
                        return true;
                    case MotionEvent.ACTION_MOVE:
                        float dx = ev.getRawX() - downRawX;
                        float dy = ev.getRawY() - downRawY;
                        if (!moved && Math.hypot(dx, dy) > 16f) moved = true;
                        if (moved) {
                            View parent = (View) v.getParent();
                            float nx = Math.max(0f, Math.min(parent.getWidth() - v.getWidth(), startX + dx));
                            float ny = Math.max(0f, Math.min(parent.getHeight() - v.getHeight(), startY + dy));
                            v.setX(nx);
                            v.setY(ny);
                        }
                        return true;
                    case MotionEvent.ACTION_UP:
                        if (!moved) {
                            boolean show = controlDock.getVisibility() != View.VISIBLE;
                            controlDock.setVisibility(show ? View.VISIBLE : View.GONE);
                        }
                        return true;
                }
                return false;
            }
        });
    }

    private void setupControlDock() {
        btnToggleInputMode.setOnClickListener(v -> {
            boolean next = !canvas.isTrackpadMode();
            canvas.setTrackpadMode(next);
            btnToggleInputMode.setText(next ? "Mode: Trackpad" : "Mode: Direct Touch");
            Toast.makeText(this, next
                    ? "Trackpad Mode: Slide to move, tap to click, 2-finger tap = right click"
                    : "Direct Touch: Tap screen directly to click, long-press = right click", Toast.LENGTH_SHORT).show();
        });

        findViewById(R.id.btnToggleKeyboard).setOnClickListener(v -> {
            controlDock.setVisibility(View.GONE);
            canvas.requestFocus();
            InputMethodManager imm = (InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
            if (imm != null) {
                imm.toggleSoftInput(InputMethodManager.SHOW_FORCED, 0);
            }
        });

        findViewById(R.id.btnToggleKeysBar).setOnClickListener(v -> {
            boolean show = shortcutKeysBar.getVisibility() != View.VISIBLE;
            shortcutKeysBar.setVisibility(show ? View.VISIBLE : View.GONE);
            controlDock.setVisibility(View.GONE);
        });

        findViewById(R.id.btnToggleMouseBar).setOnClickListener(v -> {
            boolean show = mouseThumbBar.getVisibility() != View.VISIBLE;
            mouseThumbBar.setVisibility(show ? View.VISIBLE : View.GONE);
            controlDock.setVisibility(View.GONE);
        });

        findViewById(R.id.btnQuickType).setOnClickListener(v -> {
            controlDock.setVisibility(View.GONE);
            showQuickTypeDialog();
        });

        findViewById(R.id.btnRotateScreen).setOnClickListener(v -> {
            landscapeMode = !landscapeMode;
            setRequestedOrientation(landscapeMode
                    ? ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
                    : ActivityInfo.SCREEN_ORIENTATION_PORTRAIT);
            controlDock.setVisibility(View.GONE);
        });

        findViewById(R.id.btnPcActions).setOnClickListener(v -> {
            controlDock.setVisibility(View.GONE);
            showPcActionsDialog();
        });

        findViewById(R.id.btnStreamSettings).setOnClickListener(v -> {
            controlDock.setVisibility(View.GONE);
            showStreamSettingsDialog();
        });

        findViewById(R.id.btnDisconnectRdp).setOnClickListener(v -> {
            rdpClient.disconnect();
            finish();
        });
    }

    private void setupMouseThumbBar() {
        findViewById(R.id.btnMouseLeft).setOnClickListener(v ->
                rdpClient.sendMouseButton(RdpClient.BTN_LEFT, RdpClient.ACT_CLICK, false, 0, 0));
        findViewById(R.id.btnMouseDbl).setOnClickListener(v ->
                rdpClient.sendMouseButton(RdpClient.BTN_LEFT, RdpClient.ACT_DBLCLICK, false, 0, 0));
        btnMouseHold.setOnClickListener(v -> {
            boolean next = !canvas.isHoldLeftButton();
            canvas.setHoldLeftButton(next);
            btnMouseHold.setBackgroundColor(next ? 0xFF2563EB : 0xFF1E293B);
            btnMouseHold.setTextColor(next ? 0xFFFFFFFF : 0xFF93C5FD);
        });
        findViewById(R.id.btnMouseRight).setOnClickListener(v ->
                rdpClient.sendMouseButton(RdpClient.BTN_RIGHT, RdpClient.ACT_CLICK, false, 0, 0));
        findViewById(R.id.btnScrollUp).setOnClickListener(v -> rdpClient.sendMouseWheel(0, 180));
        findViewById(R.id.btnScrollDown).setOnClickListener(v -> rdpClient.sendMouseWheel(0, -180));
        findViewById(R.id.btnZoomReset).setOnClickListener(v -> canvas.resetZoom());
    }

    private Button makeKeyBtn(String label, int bgColor, View.OnClickListener listener) {
        Button b = new Button(this);
        b.setText(label);
        b.setTextSize(11f);
        b.setTextColor(0xFFF8FAFC);
        b.setBackgroundColor(bgColor);
        b.setAllCaps(false);
        int padH = dp(10);
        b.setPadding(padH, 0, padH, 0);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, dp(34)
        );
        lp.rightMargin = dp(6);
        b.setLayoutParams(lp);
        b.setOnClickListener(listener);
        return b;
    }

    private void setupShortcutKeysBar() {
        btnModCtrl = makeKeyBtn("Ctrl", 0xFF1E293B, v -> toggleStickyMod(RdpClient.MOD_CTRL));
        btnModAlt = makeKeyBtn("Alt", 0xFF1E293B, v -> toggleStickyMod(RdpClient.MOD_ALT));
        btnModShift = makeKeyBtn("Shift", 0xFF1E293B, v -> toggleStickyMod(RdpClient.MOD_SHIFT));
        btnModWin = makeKeyBtn("Win", 0xFF1E293B, v -> toggleStickyMod(RdpClient.MOD_WIN));
        shortcutKeysRow.addView(btnModCtrl);
        shortcutKeysRow.addView(btnModAlt);
        shortcutKeysRow.addView(btnModShift);
        shortcutKeysRow.addView(btnModWin);

        addVkKey("Esc", RdpClient.VK_ESCAPE);
        addVkKey("Tab", RdpClient.VK_TAB);
        addVkKey("Enter", RdpClient.VK_RETURN);
        addVkKey("Bksp", RdpClient.VK_BACK);
        addVkKey("Del", RdpClient.VK_DELETE);
        addVkKey("↑", RdpClient.VK_UP);
        addVkKey("↓", RdpClient.VK_DOWN);
        addVkKey("←", RdpClient.VK_LEFT);
        addVkKey("→", RdpClient.VK_RIGHT);

        shortcutKeysRow.addView(makeKeyBtn("Win+D", 0xFF0F766E, v -> rdpClient.sendSpecialAction(RdpClient.SPEC_WIN_D)));
        shortcutKeysRow.addView(makeKeyBtn("Alt+Tab", 0xFF0F766E, v -> rdpClient.sendSpecialAction(RdpClient.SPEC_ALT_TAB)));
        shortcutKeysRow.addView(makeKeyBtn("Ctrl+C", 0xFF1E293B, v -> rdpClient.sendKeyEvent('C', RdpClient.ACT_TAP, RdpClient.MOD_CTRL)));
        shortcutKeysRow.addView(makeKeyBtn("Ctrl+V", 0xFF1E293B, v -> rdpClient.sendKeyEvent('V', RdpClient.ACT_TAP, RdpClient.MOD_CTRL)));
        shortcutKeysRow.addView(makeKeyBtn("Ctrl+Z", 0xFF1E293B, v -> rdpClient.sendKeyEvent('Z', RdpClient.ACT_TAP, RdpClient.MOD_CTRL)));
        shortcutKeysRow.addView(makeKeyBtn("Ctrl+A", 0xFF1E293B, v -> rdpClient.sendKeyEvent('A', RdpClient.ACT_TAP, RdpClient.MOD_CTRL)));
        shortcutKeysRow.addView(makeKeyBtn("Alt+F4", 0xFF7F1D1D, v -> rdpClient.sendSpecialAction(RdpClient.SPEC_ALT_F4)));
        shortcutKeysRow.addView(makeKeyBtn("TaskMgr", 0xFF1E293B, v -> rdpClient.sendSpecialAction(RdpClient.SPEC_TASK_MGR)));
        addVkKey("F5", RdpClient.VK_F5);
        addVkKey("F11", RdpClient.VK_F11);
        shortcutKeysRow.addView(makeKeyBtn("PrtSc", 0xFF1E293B, v -> rdpClient.sendSpecialAction(RdpClient.SPEC_PRTSC)));
    }

    private void addVkKey(String label, int vk) {
        shortcutKeysRow.addView(makeKeyBtn(label, 0xFF1E293B, v -> {
            int mods = consumeStickyModifiers();
            rdpClient.sendKeyEvent(vk, RdpClient.ACT_TAP, mods);
        }));
    }

    private void toggleStickyMod(int modBit) {
        stickyMods ^= modBit;
        refreshModButtons();
    }

    private void refreshModButtons() {
        btnModCtrl.setBackgroundColor((stickyMods & RdpClient.MOD_CTRL) != 0 ? 0xFF2563EB : 0xFF1E293B);
        btnModAlt.setBackgroundColor((stickyMods & RdpClient.MOD_ALT) != 0 ? 0xFF2563EB : 0xFF1E293B);
        btnModShift.setBackgroundColor((stickyMods & RdpClient.MOD_SHIFT) != 0 ? 0xFF2563EB : 0xFF1E293B);
        btnModWin.setBackgroundColor((stickyMods & RdpClient.MOD_WIN) != 0 ? 0xFF2563EB : 0xFF1E293B);
    }

    private void showQuickTypeDialog() {
        final EditText input = new EditText(this);
        input.setHint("Type or paste text to send to PC...");
        input.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE);
        input.setMinLines(3);
        new AlertDialog.Builder(this)
                .setTitle("Type / Paste onto PC")
                .setView(input)
                .setPositiveButton("Type Now", (d, w) -> {
                    String txt = input.getText().toString();
                    if (!txt.isEmpty()) rdpClient.sendTextInput(txt);
                })
                .setNeutralButton("Paste via Ctrl+V", (d, w) -> {
                    String txt = input.getText().toString();
                    if (!txt.isEmpty()) {
                        rdpClient.sendClipboardToPc(txt);
                        uiHandler.postDelayed(() -> rdpClient.sendKeyEvent('V', RdpClient.ACT_TAP, RdpClient.MOD_CTRL), 80);
                    }
                })
                .setNegativeButton("Cancel", null)
                .show();
    }

    private void showPcActionsDialog() {
        final String[] items = {
                "Send Phone Clipboard -> PC",
                "Get PC Clipboard -> Phone",
                "Open Start Menu (Win)",
                "Show Desktop (Win+D)",
                "Task View (Win+Tab)",
                "File Explorer (Win+E)",
                "Run Dialog (Win+R)",
                "Task Manager (Ctrl+Shift+Esc)",
                "Lock PC (Win+L)",
                "Volume Up",
                "Volume Down",
                "Volume Mute",
                "Media Play / Pause"
        };
        new AlertDialog.Builder(this)
                .setTitle("PC Quick Actions & Clipboard")
                .setItems(items, (d, which) -> {
                    switch (which) {
                        case 0: pushPhoneClipboardToPc(); break;
                        case 1: rdpClient.sendSpecialAction(RdpClient.SPEC_CLIP_PULL); break;
                        case 2: rdpClient.sendSpecialAction(RdpClient.SPEC_WIN_KEY); break;
                        case 3: rdpClient.sendSpecialAction(RdpClient.SPEC_WIN_D); break;
                        case 4: rdpClient.sendSpecialAction(RdpClient.SPEC_WIN_TAB); break;
                        case 5: rdpClient.sendSpecialAction(RdpClient.SPEC_WIN_E); break;
                        case 6: rdpClient.sendSpecialAction(RdpClient.SPEC_WIN_R); break;
                        case 7: rdpClient.sendSpecialAction(RdpClient.SPEC_TASK_MGR); break;
                        case 8: rdpClient.sendSpecialAction(RdpClient.SPEC_LOCK_PC); break;
                        case 9: rdpClient.sendSpecialAction(RdpClient.SPEC_VOL_UP); break;
                        case 10: rdpClient.sendSpecialAction(RdpClient.SPEC_VOL_DOWN); break;
                        case 11: rdpClient.sendSpecialAction(RdpClient.SPEC_VOL_MUTE); break;
                        case 12: rdpClient.sendSpecialAction(RdpClient.SPEC_MEDIA_PP); break;
                    }
                })
                .show();
    }

    private void pushPhoneClipboardToPc() {
        try {
            ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
            if (cm != null && cm.hasPrimaryClip() && cm.getPrimaryClip().getItemCount() > 0) {
                CharSequence cs = cm.getPrimaryClip().getItemAt(0).coerceToText(this);
                if (cs != null) {
                    rdpClient.sendClipboardToPc(cs.toString());
                    Toast.makeText(this, "Sent phone clipboard to PC", Toast.LENGTH_SHORT).show();
                    return;
                }
            }
            Toast.makeText(this, "Phone clipboard is empty", Toast.LENGTH_SHORT).show();
        } catch (Exception e) {
            Toast.makeText(this, "Clipboard error: " + e.getMessage(), Toast.LENGTH_SHORT).show();
        }
    }

    private void showStreamSettingsDialog() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        int p = dp(16);
        root.setPadding(p, p, p, p);

        TextView lblQ = new TextView(this);
        lblQ.setText("Quality Preset");
        root.addView(lblQ);

        LinearLayout qRow = new LinearLayout(this);
        qRow.setOrientation(LinearLayout.HORIZONTAL);
        qRow.setPadding(0, dp(6), 0, dp(12));
        Button bFast = new Button(this);
        bFast.setText("Fast");
        bFast.setOnClickListener(v -> applyQuality(16, 45, 55));
        Button bBal = new Button(this);
        bBal.setText("Balanced");
        bBal.setOnClickListener(v -> applyQuality(20, 65, 75));
        Button bCrisp = new Button(this);
        bCrisp.setText("HD Crisp");
        bCrisp.setOnClickListener(v -> applyQuality(24, 82, 100));
        qRow.addView(bFast);
        qRow.addView(bBal);
        qRow.addView(bCrisp);
        root.addView(qRow);

        TextView lblS = new TextView(this);
        lblS.setText("Trackpad Sensitivity: " + String.format(Locale.US, "%.1fx", canvas.getSensitivity()));
        root.addView(lblS);

        SeekBar sb = new SeekBar(this);
        sb.setMax(24); // 0.6 .. 3.0
        sb.setProgress(Math.round((canvas.getSensitivity() - 0.6f) * 10f));
        sb.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser) {
                float s = 0.6f + progress / 10f;
                canvas.setSensitivity(s);
                lblS.setText("Trackpad Sensitivity: " + String.format(Locale.US, "%.1fx", s));
            }
            @Override public void onStartTrackingTouch(SeekBar seekBar) {}
            @Override public void onStopTrackingTouch(SeekBar seekBar) {}
        });
        root.addView(sb);

        if (monitorCount > 1) {
            TextView lblM = new TextView(this);
            lblM.setText("Monitor Switch (" + monitorCount + " detected)");
            lblM.setPadding(0, dp(12), 0, dp(6));
            root.addView(lblM);

            LinearLayout mRow = new LinearLayout(this);
            mRow.setOrientation(LinearLayout.HORIZONTAL);
            for (int i = 0; i < Math.min(monitorCount, 3); i++) {
                final int idx = i;
                Button mb = new Button(this);
                mb.setText("Mon " + (i + 1));
                mb.setOnClickListener(v -> {
                    monitorIdx = idx;
                    rdpClient.sendStreamOptions(fps, quality, scalePct, monitorIdx);
                    Toast.makeText(this, "Switched to Monitor " + (idx + 1), Toast.LENGTH_SHORT).show();
                });
                mRow.addView(mb);
            }
            Button mall = new Button(this);
            mall.setText("All");
            mall.setOnClickListener(v -> {
                monitorIdx = 255;
                rdpClient.sendStreamOptions(fps, quality, scalePct, monitorIdx);
                Toast.makeText(this, "Showing all monitors", Toast.LENGTH_SHORT).show();
            });
            mRow.addView(mall);
            root.addView(mRow);
        }

        new AlertDialog.Builder(this)
                .setTitle("Display & Stream Settings")
                .setView(root)
                .setPositiveButton("Done", null)
                .show();
    }

    private void applyQuality(int newFps, int newQuality, int newScale) {
        fps = newFps;
        quality = newQuality;
        scalePct = newScale;
        rdpClient.sendStreamOptions(fps, quality, scalePct, monitorIdx);
        Toast.makeText(this, "Stream set to " + newScale + "% / Q" + newQuality + " / " + newFps + " FPS", Toast.LENGTH_SHORT).show();
    }

    private void updateHudText() {
        String res = (lastScreenW > 0 && lastScreenH > 0) ? (lastScreenW + "x" + lastScreenH + " • ") : "";
        String mon = monitorCount > 1 ? (monitorIdx == 255 ? "All Mon • " : ("Mon " + (monitorIdx + 1) + " • ")) : "";
        rdpHudText.setText(pcName + " • " + mon + res + currentFps + " FPS • " + lastRttMs + "ms");
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    /* --- RdpClient.Listener --- */

    @Override
    public void onConnected() {
        uiHandler.post(() -> {
            updateHudText();
            Toast.makeText(this, "Connected to " + pcName, Toast.LENGTH_SHORT).show();
        });
    }

    @Override
    public void onSessionInfo(JSONObject info) {
        JSONArray mons = info.optJSONArray("monitors");
        if (mons != null && mons.length() > 0) {
            monitorCount = mons.length();
        }
    }

    @Override
    public void onFrame(Bitmap bmp, int screenW, int screenH, int cursorNormX, int cursorNormY,
                        boolean cursorInside, int monIdx, int monCount, boolean screenOk) {
        lastScreenW = screenW;
        lastScreenH = screenH;
        if (monCount > 0) monitorCount = monCount;
        frameCounter++;
        canvas.updateFrameMeta(screenW, screenH, cursorNormX, cursorNormY, cursorInside);
    }

    @Override
    public void onPcClipboard(String text) {
        uiHandler.post(() -> {
            try {
                ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
                if (cm != null) {
                    cm.setPrimaryClip(ClipData.newPlainText("PC Clipboard", text != null ? text : ""));
                    Toast.makeText(this, "Copied PC clipboard to phone!", Toast.LENGTH_SHORT).show();
                }
            } catch (Exception ignored) {}
        });
    }

    @Override
    public void onPong(long rttMs) {
        lastRttMs = rttMs;
    }

    @Override
    public void onAuthFailed() {
        uiHandler.post(() -> {
            BridgeState.get(this).clearPcToken(pcId);
            Toast.makeText(this, "PC session expired or reset. Please pair again.", Toast.LENGTH_LONG).show();
            finish();
        });
    }

    @Override
    public void onDisconnected(String reason) {
        uiHandler.post(() -> {
            Toast.makeText(this, "Remote session ended: " + reason, Toast.LENGTH_SHORT).show();
            finish();
        });
    }

    /* --- RemoteCanvasView.Callback --- */

    @Override
    public void onSendMouseMove(int nx, int ny) {
        rdpClient.sendMouseMove(nx, ny);
    }

    @Override
    public void onSendMouseBtn(int button, int action, boolean hasCoords, int nx, int ny) {
        rdpClient.sendMouseButton(button, action, hasCoords, nx, ny);
    }

    @Override
    public void onSendWheel(int dx, int dy) {
        rdpClient.sendMouseWheel(dx, dy);
    }

    @Override
    public void onSendKey(int vk, int action, int mods) {
        rdpClient.sendKeyEvent(vk, action, mods);
    }

    @Override
    public void onSendText(String text) {
        rdpClient.sendTextInput(text);
    }

    @Override
    public int consumeStickyModifiers() {
        int m = stickyMods;
        if (m != 0) {
            stickyMods = 0;
            uiHandler.post(this::refreshModButtons);
        }
        return m;
    }

    @Override
    public void onZoomChanged(float zoom) {
        // Optional subtle feedback if needed
    }
}
