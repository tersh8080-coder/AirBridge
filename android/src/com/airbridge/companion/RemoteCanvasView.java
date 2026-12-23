package com.airbridge.companion;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.os.Handler;
import android.os.Looper;
import android.os.Vibrator;
import android.text.InputType;
import android.util.AttributeSet;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;

public class RemoteCanvasView extends View {

    public interface Callback {
        void onSendMouseMove(int nx, int ny);
        void onSendMouseBtn(int button, int action, boolean hasCoords, int nx, int ny);
        void onSendWheel(int dx, int dy);
        void onSendKey(int vk, int action, int mods);
        void onSendText(String text);
        int consumeStickyModifiers();
        void onZoomChanged(float zoom);
    }

    private final Paint bmpPaint = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.DITHER_FLAG);
    private final Paint cursorOuterPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint cursorInnerPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Matrix drawMatrix = new Matrix();
    private final Handler handler = new Handler(Looper.getMainLooper());

    private Callback callback;
    private RdpClient rdpClient;

    private volatile int pcWidth = 1920;
    private volatile int pcHeight = 1080;

    private boolean trackpadMode = true;
    private float sensitivity = 1.6f;
    private boolean holdLeftButton = false;

    private float zoom = 1.0f;
    private float panX = 0f;
    private float panY = 0f;

    // Virtual normalized cursor [0..65535]
    private float cursorNormX = 32768f;
    private float cursorNormY = 32768f;
    private long lastUserMoveMs = 0L;

    // Touch state
    private final float touchSlop;
    private int activeMode = 0; // 0=none, 1=single, 2=two-finger
    private float downX, downY, lastX, lastY;
    private long downTimeMs;
    private boolean singleMoved = false;
    private boolean longPressTriggered = false;
    private long lastTapUpMs = 0L;
    private float lastTapUpX = 0f, lastTapUpY = 0f;

    // Two-finger gesture state
    private float twoStartSpan, twoPrevSpan;
    private float twoStartMidX, twoStartMidY, twoPrevMidX, twoPrevMidY;
    private long twoStartMs;
    private boolean twoPinching = false;
    private boolean twoScrolling = false;
    private float scrollAccumX = 0f, scrollAccumY = 0f;

    private final Runnable longPressRunnable = new Runnable() {
        @Override
        public void run() {
            if (activeMode == 1 && !singleMoved && callback != null) {
                longPressTriggered = true;
                performSubtleHaptic();
                if (trackpadMode) {
                    callback.onSendMouseBtn(RdpClient.BTN_LEFT, RdpClient.ACT_DOWN, false, 0, 0);
                } else {
                    int[] norm = viewToNorm(downX, downY);
                    cursorNormX = norm[0];
                    cursorNormY = norm[1];
                    callback.onSendMouseBtn(RdpClient.BTN_RIGHT, RdpClient.ACT_CLICK, true, norm[0], norm[1]);
                }
            }
        }
    };

    public RemoteCanvasView(Context context) {
        this(context, null);
    }

    public RemoteCanvasView(Context context, AttributeSet attrs) {
        super(context, attrs);
        touchSlop = ViewConfiguration.get(context).getScaledTouchSlop();
        setFocusable(true);
        setFocusableInTouchMode(true);

        cursorOuterPaint.setStyle(Paint.Style.STROKE);
        cursorOuterPaint.setStrokeWidth(3.2f);
        cursorOuterPaint.setColor(0xCC38BDF8);

        cursorInnerPaint.setStyle(Paint.Style.FILL);
        cursorInnerPaint.setColor(0x99FFFFFF);
    }

    public void attach(RdpClient client, Callback cb) {
        this.rdpClient = client;
        this.callback = cb;
    }

    public void setTrackpadMode(boolean enabled) {
        this.trackpadMode = enabled;
        invalidate();
    }

    public boolean isTrackpadMode() {
        return trackpadMode;
    }

    public void setSensitivity(float sens) {
        this.sensitivity = Math.max(0.6f, Math.min(3.2f, sens));
    }

    public float getSensitivity() {
        return sensitivity;
    }

    public void setHoldLeftButton(boolean hold) {
        if (this.holdLeftButton == hold) return;
        this.holdLeftButton = hold;
        if (callback != null) {
            callback.onSendMouseBtn(RdpClient.BTN_LEFT, hold ? RdpClient.ACT_DOWN : RdpClient.ACT_UP, false, 0, 0);
        }
        invalidate();
    }

    public boolean isHoldLeftButton() {
        return holdLeftButton;
    }

    public void resetZoom() {
        zoom = 1.0f;
        panX = 0f;
        panY = 0f;
        if (callback != null) callback.onZoomChanged(zoom);
        invalidate();
    }

    public int getCursorNormX() {
        return Math.round(cursorNormX);
    }

    public int getCursorNormY() {
        return Math.round(cursorNormY);
    }

    public void updateFrameMeta(int sw, int sh, int curNx, int curNy, boolean curInside) {
        if (sw > 0 && sh > 0) {
            this.pcWidth = sw;
            this.pcHeight = sh;
        }
        if (curInside && (System.currentTimeMillis() - lastUserMoveMs) > 250L) {
            this.cursorNormX = curNx;
            this.cursorNormY = curNy;
        }
        postInvalidate();
    }

    private void performSubtleHaptic() {
        try {
            Vibrator v = (Vibrator) getContext().getSystemService(Context.VIBRATOR_SERVICE);
            if (v != null && v.hasVibrator()) {
                v.vibrate(25);
            }
        } catch (Exception ignored) {}
    }

    private float getDrawWidth(int vw, int vh) {
        float fit = Math.min(vw / (float) pcWidth, vh / (float) pcHeight);
        return pcWidth * fit * zoom;
    }

    private float getDrawHeight(int vw, int vh) {
        float fit = Math.min(vw / (float) pcWidth, vh / (float) pcHeight);
        return pcHeight * fit * zoom;
    }

    private void clampPan(int vw, int vh) {
        if (vw <= 0 || vh <= 0) return;
        float dw = getDrawWidth(vw, vh);
        float dh = getDrawHeight(vw, vh);
        if (dw <= vw) {
            panX = 0f;
        } else {
            float maxPanX = (dw - vw) / 2f;
            panX = Math.max(-maxPanX, Math.min(maxPanX, panX));
        }
        if (dh <= vh) {
            panY = 0f;
        } else {
            float maxPanY = (dh - vh) / 2f;
            panY = Math.max(-maxPanY, Math.min(maxPanY, panY));
        }
    }

    private void ensureCursorVisibleInZoom() {
        if (zoom <= 1.05f) return;
        int vw = getWidth(), vh = getHeight();
        if (vw <= 0 || vh <= 0) return;
        float dw = getDrawWidth(vw, vh);
        float dh = getDrawHeight(vw, vh);
        float drawLeft = (vw - dw) / 2f + panX;
        float drawTop = (vh - dh) / 2f + panY;
        float sx = drawLeft + (cursorNormX / 65535f) * dw;
        float sy = drawTop + (cursorNormY / 65535f) * dh;
        float marginX = vw * 0.14f;
        float marginY = vh * 0.14f;
        if (sx < marginX) panX += (marginX - sx);
        else if (sx > vw - marginX) panX -= (sx - (vw - marginX));
        if (sy < marginY) panY += (marginY - sy);
        else if (sy > vh - marginY) panY -= (sy - (vh - marginY));
        clampPan(vw, vh);
    }

    private int[] viewToNorm(float vx, float vy) {
        int vw = getWidth(), vh = getHeight();
        if (vw <= 0 || vh <= 0) return new int[]{ 32768, 32768 };
        float dw = getDrawWidth(vw, vh);
        float dh = getDrawHeight(vw, vh);
        float drawLeft = (vw - dw) / 2f + panX;
        float drawTop = (vh - dh) / 2f + panY;
        float u = (vx - drawLeft) / dw;
        float v = (vy - drawTop) / dh;
        int nx = Math.max(0, Math.min(65535, Math.round(u * 65535f)));
        int ny = Math.max(0, Math.min(65535, Math.round(v * 65535f)));
        return new int[]{ nx, ny };
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        canvas.drawColor(0xFF060911);
        int vw = getWidth(), vh = getHeight();
        if (vw <= 0 || vh <= 0 || rdpClient == null) return;

        clampPan(vw, vh);
        float dw = getDrawWidth(vw, vh);
        float dh = getDrawHeight(vw, vh);
        float drawLeft = (vw - dw) / 2f + panX;
        float drawTop = (vh - dh) / 2f + panY;

        synchronized (rdpClient.getDrawLock()) {
            Bitmap bmp = rdpClient.getActiveBitmap();
            if (bmp != null && !bmp.isRecycled()) {
                float sx = dw / bmp.getWidth();
                float sy = dh / bmp.getHeight();
                drawMatrix.reset();
                drawMatrix.postScale(sx, sy);
                drawMatrix.postTranslate(drawLeft, drawTop);
                canvas.drawBitmap(bmp, drawMatrix, bmpPaint);
            }
        }

        if (trackpadMode) {
            float cx = drawLeft + (cursorNormX / 65535f) * dw;
            float cy = drawTop + (cursorNormY / 65535f) * dh;
            canvas.drawCircle(cx, cy, holdLeftButton ? 16f : 12f, cursorOuterPaint);
            canvas.drawCircle(cx, cy, 4f, cursorInnerPaint);
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent ev) {
        int action = ev.getActionMasked();
        int ptrCount = ev.getPointerCount();

        switch (action) {
            case MotionEvent.ACTION_DOWN: {
                handler.removeCallbacks(longPressRunnable);
                activeMode = 1;
                downX = lastX = ev.getX();
                downY = lastY = ev.getY();
                downTimeMs = System.currentTimeMillis();
                singleMoved = false;
                longPressTriggered = false;
                handler.postDelayed(longPressRunnable, 420);
                return true;
            }
            case MotionEvent.ACTION_POINTER_DOWN: {
                handler.removeCallbacks(longPressRunnable);
                if (ptrCount == 2) {
                    activeMode = 2;
                    twoStartMs = System.currentTimeMillis();
                    twoStartSpan = twoPrevSpan = pointerSpan(ev);
                    twoStartMidX = twoPrevMidX = (ev.getX(0) + ev.getX(1)) * 0.5f;
                    twoStartMidY = twoPrevMidY = (ev.getY(0) + ev.getY(1)) * 0.5f;
                    twoPinching = false;
                    twoScrolling = false;
                    scrollAccumX = 0f;
                    scrollAccumY = 0f;
                }
                return true;
            }
            case MotionEvent.ACTION_MOVE: {
                if (activeMode == 1 && ptrCount == 1) {
                    float x = ev.getX();
                    float y = ev.getY();
                    float dx = x - lastX;
                    float dy = y - lastY;
                    if (!singleMoved && Math.hypot(x - downX, y - downY) > touchSlop) {
                        singleMoved = true;
                        handler.removeCallbacks(longPressRunnable);
                        if (!trackpadMode && callback != null) {
                            int[] norm = viewToNorm(downX, downY);
                            cursorNormX = norm[0];
                            cursorNormY = norm[1];
                            callback.onSendMouseBtn(RdpClient.BTN_LEFT, RdpClient.ACT_DOWN, true, norm[0], norm[1]);
                            longPressTriggered = true;
                        }
                    }
                    if (singleMoved && callback != null) {
                        if (trackpadMode) {
                            int vw = Math.max(1, getWidth());
                            int vh = Math.max(1, getHeight());
                            float dw = getDrawWidth(vw, vh);
                            float dh = getDrawHeight(vw, vh);
                            float normDx = (dx * sensitivity / dw) * 65535f;
                            float normDy = (dy * sensitivity / dh) * 65535f;
                            cursorNormX = Math.max(0f, Math.min(65535f, cursorNormX + normDx));
                            cursorNormY = Math.max(0f, Math.min(65535f, cursorNormY + normDy));
                            lastUserMoveMs = System.currentTimeMillis();
                            callback.onSendMouseMove(Math.round(cursorNormX), Math.round(cursorNormY));
                            ensureCursorVisibleInZoom();
                            invalidate();
                        } else {
                            int[] norm = viewToNorm(x, y);
                            cursorNormX = norm[0];
                            cursorNormY = norm[1];
                            lastUserMoveMs = System.currentTimeMillis();
                            callback.onSendMouseMove(norm[0], norm[1]);
                        }
                    }
                    lastX = x;
                    lastY = y;
                } else if (activeMode == 2 && ptrCount >= 2) {
                    float span = pointerSpan(ev);
                    float midX = (ev.getX(0) + ev.getX(1)) * 0.5f;
                    float midY = (ev.getY(0) + ev.getY(1)) * 0.5f;

                    if (!twoPinching && !twoScrolling) {
                        if (Math.abs(span - twoStartSpan) > touchSlop * 2.5f) {
                            twoPinching = true;
                        } else if (Math.hypot(midX - twoStartMidX, midY - twoStartMidY) > touchSlop * 1.4f) {
                            twoScrolling = true;
                        }
                    }

                    if (twoPinching) {
                        applyPinchAndPan(span / Math.max(1f, twoPrevSpan), midX, midY,
                                midX - twoPrevMidX, midY - twoPrevMidY);
                    } else if (twoScrolling) {
                        float dmx = midX - twoPrevMidX;
                        float dmy = midY - twoPrevMidY;
                        if (!trackpadMode && zoom > 1.05f) {
                            panX += dmx;
                            panY += dmy;
                            clampPan(getWidth(), getHeight());
                            invalidate();
                        } else if (callback != null) {
                            scrollAccumX += dmx;
                            scrollAccumY += dmy;
                            int wheelY = Math.round(scrollAccumY * 2.2f);
                            int wheelX = Math.round(scrollAccumX * 2.2f);
                            if (Math.abs(wheelY) >= 24 || Math.abs(wheelX) >= 24) {
                                callback.onSendWheel(-wheelX, wheelY);
                                scrollAccumX = 0f;
                                scrollAccumY = 0f;
                            }
                        }
                    }

                    twoPrevSpan = span;
                    twoPrevMidX = midX;
                    twoPrevMidY = midY;
                }
                return true;
            }
            case MotionEvent.ACTION_POINTER_UP: {
                if (activeMode == 2 && ptrCount == 2) {
                    long dt = System.currentTimeMillis() - twoStartMs;
                    if (!twoPinching && !twoScrolling && dt < 320L && callback != null) {
                        if (trackpadMode) {
                            callback.onSendMouseBtn(RdpClient.BTN_RIGHT, RdpClient.ACT_CLICK, false, 0, 0);
                        } else {
                            int[] norm = viewToNorm(twoStartMidX, twoStartMidY);
                            callback.onSendMouseBtn(RdpClient.BTN_RIGHT, RdpClient.ACT_CLICK, true, norm[0], norm[1]);
                        }
                    }
                    activeMode = 0; // wait for final UP before accepting new 1-finger move
                }
                return true;
            }
            case MotionEvent.ACTION_UP: {
                handler.removeCallbacks(longPressRunnable);
                if (activeMode == 1 && callback != null) {
                    if (longPressTriggered) {
                        if (trackpadMode) {
                            callback.onSendMouseBtn(RdpClient.BTN_LEFT, RdpClient.ACT_UP, false, 0, 0);
                        } else {
                            int[] norm = viewToNorm(ev.getX(), ev.getY());
                            callback.onSendMouseBtn(RdpClient.BTN_LEFT, RdpClient.ACT_UP, true, norm[0], norm[1]);
                        }
                    } else if (!singleMoved) {
                        long now = System.currentTimeMillis();
                        boolean isDouble = (now - lastTapUpMs) < 270L && Math.hypot(ev.getX() - lastTapUpX, ev.getY() - lastTapUpY) < touchSlop * 4f;
                        int act = isDouble ? RdpClient.ACT_DBLCLICK : RdpClient.ACT_CLICK;
                        lastTapUpMs = isDouble ? 0L : now;
                        lastTapUpX = ev.getX();
                        lastTapUpY = ev.getY();

                        if (trackpadMode) {
                            callback.onSendMouseBtn(RdpClient.BTN_LEFT, act, false, 0, 0);
                        } else {
                            int[] norm = viewToNorm(ev.getX(), ev.getY());
                            cursorNormX = norm[0];
                            cursorNormY = norm[1];
                            callback.onSendMouseBtn(RdpClient.BTN_LEFT, act, true, norm[0], norm[1]);
                        }
                    }
                }
                activeMode = 0;
                longPressTriggered = false;
                return true;
            }
            case MotionEvent.ACTION_CANCEL: {
                handler.removeCallbacks(longPressRunnable);
                if (longPressTriggered && trackpadMode && callback != null) {
                    callback.onSendMouseBtn(RdpClient.BTN_LEFT, RdpClient.ACT_UP, false, 0, 0);
                }
                activeMode = 0;
                longPressTriggered = false;
                return true;
            }
        }
        return super.onTouchEvent(ev);
    }

    private void applyPinchAndPan(float scaleFactor, float focalX, float focalY, float panDx, float panDy) {
        int vw = getWidth(), vh = getHeight();
        if (vw <= 0 || vh <= 0) return;
        float oldDw = getDrawWidth(vw, vh);
        float oldDh = getDrawHeight(vw, vh);
        float oldLeft = (vw - oldDw) / 2f + panX;
        float oldTop = (vh - oldDh) / 2f + panY;

        float u = (focalX - oldLeft) / Math.max(1f, oldDw);
        float v = (focalY - oldTop) / Math.max(1f, oldDh);

        float newZoom = Math.max(1.0f, Math.min(4.5f, zoom * scaleFactor));
        if (newZoom < 1.04f) newZoom = 1.0f;
        zoom = newZoom;

        float newDw = getDrawWidth(vw, vh);
        float newDh = getDrawHeight(vw, vh);
        float newLeft = focalX - u * newDw + panDx;
        float newTop = focalY - v * newDh + panDy;
        panX = newLeft - (vw - newDw) / 2f;
        panY = newTop - (vh - newDh) / 2f;
        clampPan(vw, vh);
        if (callback != null) callback.onZoomChanged(zoom);
        invalidate();
    }

    private static float pointerSpan(MotionEvent ev) {
        float dx = ev.getX(1) - ev.getX(0);
        float dy = ev.getY(1) - ev.getY(0);
        return (float) Math.hypot(dx, dy);
    }

    @Override
    public boolean onCheckIsTextEditor() {
        return true;
    }

    @Override
    public InputConnection onCreateInputConnection(EditorInfo outAttrs) {
        outAttrs.inputType = InputType.TYPE_CLASS_TEXT
                | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD
                | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
        outAttrs.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_ACTION_NONE;
        return new BaseInputConnection(this, false) {
            @Override
            public boolean commitText(CharSequence text, int newCursorPosition) {
                if (callback != null && text != null && text.length() > 0) {
                    int mods = callback.consumeStickyModifiers();
                    if (mods != 0 && text.length() == 1) {
                        int vk = charToVk(text.charAt(0));
                        if (vk != 0) {
                            callback.onSendKey(vk, RdpClient.ACT_TAP, mods);
                            return true;
                        }
                    }
                    callback.onSendText(text.toString());
                }
                return true;
            }

            @Override
            public boolean deleteSurroundingText(int beforeLength, int afterLength) {
                if (callback != null) {
                    int mods = callback.consumeStickyModifiers();
                    int n = Math.max(1, Math.min(8, beforeLength));
                    for (int i = 0; i < n; i++) {
                        callback.onSendKey(RdpClient.VK_BACK, RdpClient.ACT_TAP, mods);
                    }
                }
                return true;
            }

            @Override
            public boolean sendKeyEvent(KeyEvent event) {
                return handleKeyEvent(event);
            }
        };
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK ||
            event.getKeyCode() == KeyEvent.KEYCODE_VOLUME_UP ||
            event.getKeyCode() == KeyEvent.KEYCODE_VOLUME_DOWN) {
            return super.dispatchKeyEvent(event);
        }
        if (handleKeyEvent(event)) return true;
        return super.dispatchKeyEvent(event);
    }

    private boolean handleKeyEvent(KeyEvent event) {
        if (callback == null || event.getAction() != KeyEvent.ACTION_DOWN) {
            return event.getAction() == KeyEvent.ACTION_UP;
        }
        int mods = callback.consumeStickyModifiers();
        if (event.isCtrlPressed()) mods |= RdpClient.MOD_CTRL;
        if (event.isAltPressed()) mods |= RdpClient.MOD_ALT;
        if (event.isShiftPressed()) mods |= RdpClient.MOD_SHIFT;

        int vk = androidKeyToVk(event.getKeyCode());
        if (vk != 0) {
            callback.onSendKey(vk, RdpClient.ACT_TAP, mods);
            return true;
        }
        int uni = event.getUnicodeChar();
        if (uni > 0) {
            String s = new String(Character.toChars(uni));
            if (mods != 0 && s.length() == 1) {
                int cvk = charToVk(s.charAt(0));
                if (cvk != 0) {
                    callback.onSendKey(cvk, RdpClient.ACT_TAP, mods);
                    return true;
                }
            }
            callback.onSendText(s);
            return true;
        }
        return false;
    }

    private static int charToVk(char ch) {
        if (ch >= 'a' && ch <= 'z') return 'A' + (ch - 'a');
        if (ch >= 'A' && ch <= 'Z') return ch;
        if (ch >= '0' && ch <= '9') return ch;
        if (ch == ' ') return RdpClient.VK_SPACE;
        if (ch == '\t') return RdpClient.VK_TAB;
        if (ch == '\n' || ch == '\r') return RdpClient.VK_RETURN;
        return 0;
    }

    private static int androidKeyToVk(int kc) {
        switch (kc) {
            case KeyEvent.KEYCODE_DEL: return RdpClient.VK_BACK;
            case KeyEvent.KEYCODE_FORWARD_DEL: return RdpClient.VK_DELETE;
            case KeyEvent.KEYCODE_ENTER:
            case KeyEvent.KEYCODE_NUMPAD_ENTER: return RdpClient.VK_RETURN;
            case KeyEvent.KEYCODE_TAB: return RdpClient.VK_TAB;
            case KeyEvent.KEYCODE_ESCAPE: return RdpClient.VK_ESCAPE;
            case KeyEvent.KEYCODE_SPACE: return RdpClient.VK_SPACE;
            case KeyEvent.KEYCODE_DPAD_LEFT: return RdpClient.VK_LEFT;
            case KeyEvent.KEYCODE_DPAD_UP: return RdpClient.VK_UP;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return RdpClient.VK_RIGHT;
            case KeyEvent.KEYCODE_DPAD_DOWN: return RdpClient.VK_DOWN;
            case KeyEvent.KEYCODE_MOVE_HOME: return RdpClient.VK_HOME;
            case KeyEvent.KEYCODE_MOVE_END: return RdpClient.VK_END;
            case KeyEvent.KEYCODE_PAGE_UP: return RdpClient.VK_PRIOR;
            case KeyEvent.KEYCODE_PAGE_DOWN: return RdpClient.VK_NEXT;
            case KeyEvent.KEYCODE_INSERT: return RdpClient.VK_INSERT;
            case KeyEvent.KEYCODE_SYSRQ: return RdpClient.VK_SNAPSHOT;
            case KeyEvent.KEYCODE_F4: return RdpClient.VK_F4;
            case KeyEvent.KEYCODE_F5: return RdpClient.VK_F5;
            case KeyEvent.KEYCODE_F11: return RdpClient.VK_F11;
            default:
                if (kc >= KeyEvent.KEYCODE_F1 && kc <= KeyEvent.KEYCODE_F12) {
                    return 0x70 + (kc - KeyEvent.KEYCODE_F1);
                }
                return 0;
        }
    }
}
