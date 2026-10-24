package org.nesrecomp.kirby

import android.animation.ValueAnimator
import android.content.Context
import android.graphics.*
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.util.AttributeSet
import android.view.MotionEvent
import android.view.View
import kotlin.math.*

class TouchOverlayView @JvmOverloads constructor(
    context: Context,
    attrs: AttributeSet? = null,
    defStyleAttr: Int = 0
) : View(context, attrs, defStyleAttr) {

    var onOpenQuickMenu: (() -> Unit)? = null
    var isGamepadActive: Boolean = false
        set(value) {
            field = value
            if (value && activePointers.isEmpty()) {
                fadeTo(0f, 200)
            }
        }

    var baseOpacity: Float = 0.85f
        set(value) {
            field = value.coerceIn(0.15f, 1.0f)
            if (activePointers.isNotEmpty() || !isIdle) {
                currentAlpha = field
                targetAlpha = field
                invalidate()
            }
        }

    private var currentAlpha: Float = baseOpacity
    private var targetAlpha: Float = baseOpacity
    private var isIdle: Boolean = false
    private val handler = Handler(Looper.getMainLooper())
    private val idleRunnable = Runnable { applyIdleOpacity() }

    // NES Input State
    private var dpadBits = 0
    private var btnBits = 0
    private var prevSentMask = -1

    // Multi-touch Pointer Ownership
    private val activePointers = mutableMapOf<Int, Int>() // pointerId -> mask
    private var dpadPointerId: Int? = null
    private var selectPointerId: Int? = null
    private var startPointerId: Int? = null
    private var dpadThumbOffset = PointF(0f, 0f)

    // Start Hold Tracking (0.3s)
    private var startHoldStartTime = 0L
    private var startHoldTriggered = false
    private val startHoldThresholdMs = 300L
    private val startHoldCheckRunnable = object : Runnable {
        override fun run() {
            if (startPointerId != null && !startHoldTriggered) {
                val elapsed = System.currentTimeMillis() - startHoldStartTime
                if (elapsed >= startHoldThresholdMs) {
                    startHoldTriggered = true
                    vibrate(18)
                    btnBits = btnBits and KirbyBridge.BTN_START.inv()
                    sendCurrentButtons()
                    invalidate()
                    onOpenQuickMenu?.invoke()
                } else {
                    invalidate()
                    handler.postDelayed(this, 16)
                }
            }
        }
    }

    // Geometry Cache (pixels)
    private val dp = resources.displayMetrics.density

    // D-Pad Geometry
    private val dpadHitRadius = 93f * dp     // 186dp diameter hitbox (145% of 128dp)
    private val dpadVisualRadius = 64f * dp  // 128dp visual cross
    private var dpadCenter = PointF(0f, 0f)

    // Action Buttons B & A
    private val actionHitRadius = 52f * dp    // 104dp diameter hitbox (145% of 72dp)
    private val actionVisualRadius = 36f * dp // 72dp visual
    private var btnBCenter = PointF(0f, 0f)
    private var btnACenter = PointF(0f, 0f)

    // Top Utility Buttons: Select & Start
    private val utilHitRadius = 35f * dp     // 70dp diameter hitbox (145% of 48dp)
    private val utilVisualRadius = 24f * dp   // 48dp visual
    private var btnSelectCenter = PointF(0f, 0f)
    private var btnStartCenter = PointF(0f, 0f)

    // Reusable RectF for onDraw to prevent garbage collection allocation spikes
    private val tmpRect = RectF()

    // Icons
    private val iconA: Bitmap? = BitmapFactory.decodeResource(resources, R.drawable.btn_a_sleek)
    private val iconB: Bitmap? = BitmapFactory.decodeResource(resources, R.drawable.btn_b_sleek)
    private val iconSelect: Bitmap? = BitmapFactory.decodeResource(resources, R.drawable.btn_select_sleek)
    private val iconStart: Bitmap? = BitmapFactory.decodeResource(resources, R.drawable.btn_start_sleek)

    // Paints
    private val fillPaint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val strokePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
    }
    private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        textAlign = Paint.Align.CENTER
        typeface = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
        textSize = 11f * dp
    }
    private val bitmapPaint = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)

    // Haptics
    private val vibrator: Vibrator? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
        val vm = context.getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager
        vm?.defaultVibrator
    } else {
        @Suppress("DEPRECATION")
        context.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
    }

    private var alphaAnimator: ValueAnimator? = null

    init {
        isClickable = true
        isFocusable = false
        resetIdleTimer()
    }

    override fun onDetachedFromWindow() {
        super.onDetachedFromWindow()
        handler.removeCallbacksAndMessages(null)
        alphaAnimator?.cancel()
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        val padX = 14f * dp
        val padY = 12f * dp

        // D-Pad at bottom-left
        dpadCenter.set(padX + dpadHitRadius, h - (padY + dpadHitRadius))

        // Action Buttons at bottom-right
        // B (Atacar) is lower-left of the thumb arc
        btnBCenter.set(w - (padX + actionHitRadius * 2.8f), h - (padY + actionHitRadius * 1.1f))
        // A (Pular) is upper-right of the thumb arc
        btnACenter.set(w - (padX + actionHitRadius * 1.05f), h - (padY + actionHitRadius * 2.3f))

        // Select at top-left
        btnSelectCenter.set(padX + utilHitRadius * 1.1f, padY + utilHitRadius * 1.1f)

        // Start at top-right
        btnStartCenter.set(w - (padX + utilHitRadius * 1.1f), padY + utilHitRadius * 1.1f)
    }

    private fun resetIdleTimer() {
        handler.removeCallbacks(idleRunnable)
        if (isIdle || currentAlpha < baseOpacity) {
            fadeTo(baseOpacity, 120)
        }
        isIdle = false
        handler.postDelayed(idleRunnable, 3500)
    }

    private fun applyIdleOpacity() {
        if (activePointers.isNotEmpty()) return
        isIdle = true
        val target = if (isGamepadActive) 0f else (baseOpacity / 2f)
        fadeTo(target, 350)
    }

    private fun fadeTo(target: Float, durationMs: Long) {
        if (targetAlpha == target && alphaAnimator?.isRunning == true) return
        targetAlpha = target
        alphaAnimator?.cancel()
        alphaAnimator = ValueAnimator.ofFloat(currentAlpha, target).apply {
            duration = durationMs
            addUpdateListener {
                currentAlpha = it.animatedValue as Float
                invalidate()
            }
            start()
        }
    }

    fun notifyGamepadEvent() {
        post {
            isGamepadActive = true
            handler.removeCallbacks(idleRunnable)
            if (activePointers.isEmpty()) {
                fadeTo(0f, 150)
            }
        }
    }

    private fun vibrate(durationMs: Long) {
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                vibrator?.vibrate(VibrationEffect.createOneShot(durationMs, VibrationEffect.DEFAULT_AMPLITUDE))
            } else {
                @Suppress("DEPRECATION")
                vibrator?.vibrate(durationMs)
            }
        } catch (_: Exception) {}
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        // Touching the screen clears active physical gamepad status
        isGamepadActive = false
        resetIdleTimer()

        val action = event.actionMasked
        val pointerIndex = event.actionIndex
        val pointerId = event.getPointerId(pointerIndex)

        when (action) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                handlePointerDown(pointerId, event.getX(pointerIndex), event.getY(pointerIndex))
            }
            MotionEvent.ACTION_MOVE -> {
                for (i in 0 until event.pointerCount) {
                    val pid = event.getPointerId(i)
                    handlePointerMove(pid, event.getX(i), event.getY(i))
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                handlePointerUp(pointerId, event.getX(pointerIndex), event.getY(pointerIndex))
            }
            MotionEvent.ACTION_CANCEL -> {
                handleCancel()
            }
        }
        sendCurrentButtons()
        invalidate()
        return true
    }

    private fun handlePointerDown(pid: Int, x: Float, y: Float) {
        // 1. D-Pad Hit Test (Guarded against second finger hijacking)
        val dpadDist = hypot(x - dpadCenter.x, y - dpadCenter.y)
        if (dpadPointerId == null && dpadDist <= dpadHitRadius) {
            dpadPointerId = pid
            val nextBits = computeDpadBits(x, y)
            if (nextBits != dpadBits && nextBits != 0) vibrate(10)
            dpadBits = nextBits
            activePointers[pid] = 0 // Track for idle state, mask 0 so recomputeBtnBits is clean
            return
        }

        // 2. Select Hit Test (Tracked separately so ACTION_MOVE won't release it)
        if (selectPointerId == null && hypot(x - btnSelectCenter.x, y - btnSelectCenter.y) <= utilHitRadius) {
            selectPointerId = pid
            btnBits = btnBits or KirbyBridge.BTN_SELECT
            activePointers[pid] = KirbyBridge.BTN_SELECT
            vibrate(12)
            return
        }

        // 3. Start Hit Test (Guarded against second finger hijacking)
        if (startPointerId == null && hypot(x - btnStartCenter.x, y - btnStartCenter.y) <= utilHitRadius) {
            startPointerId = pid
            startHoldStartTime = System.currentTimeMillis()
            startHoldTriggered = false
            activePointers[pid] = 0 // Do not send Start immediately
            handler.post(startHoldCheckRunnable)
            return
        }

        // 4. Action Buttons A & B Hit Test (Circular 145% with multi-touch & slide)
        var mask = 0
        if (hypot(x - btnACenter.x, y - btnACenter.y) <= actionHitRadius) mask = mask or KirbyBridge.BTN_A
        if (hypot(x - btnBCenter.x, y - btnBCenter.y) <= actionHitRadius) mask = mask or KirbyBridge.BTN_B
        if (mask != 0) {
            activePointers[pid] = mask
            recomputeBtnBits()
            vibrate(10)
        }
    }

    private fun handlePointerMove(pid: Int, x: Float, y: Float) {
        // D-Pad tracking
        if (pid == dpadPointerId) {
            val nextBits = computeDpadBits(x, y)
            if (nextBits != dpadBits && nextBits != 0) vibrate(8)
            dpadBits = nextBits
            return
        }

        // Ignore Select and Start pointers during A/B slide tracking
        if (pid == selectPointerId || pid == startPointerId) {
            return
        }

        // Action buttons A & B slide tracking
        if (activePointers.containsKey(pid)) {
            var mask = 0
            if (hypot(x - btnACenter.x, y - btnACenter.y) <= actionHitRadius) mask = mask or KirbyBridge.BTN_A
            if (hypot(x - btnBCenter.x, y - btnBCenter.y) <= actionHitRadius) mask = mask or KirbyBridge.BTN_B
            if (mask != activePointers[pid]) {
                activePointers[pid] = mask
                recomputeBtnBits()
            }
        }
    }

    private fun handlePointerUp(pid: Int, x: Float, y: Float) {
        if (pid == dpadPointerId) {
            dpadPointerId = null
            dpadBits = 0
            dpadThumbOffset.set(0f, 0f)
        }

        if (pid == selectPointerId) {
            selectPointerId = null
            btnBits = btnBits and KirbyBridge.BTN_SELECT.inv()
        }

        if (pid == startPointerId) {
            handler.removeCallbacks(startHoldCheckRunnable)
            val elapsed = System.currentTimeMillis() - startHoldStartTime
            if (!startHoldTriggered && elapsed < startHoldThresholdMs) {
                // Short tap (< 0.3s): pulse START to NES game
                KirbyBridge.nativeTriggerStartTap()
                vibrate(10)
            }
            startPointerId = null
            startHoldTriggered = false
        }

        activePointers.remove(pid)
        recomputeBtnBits()

        if (activePointers.isEmpty()) {
            resetIdleTimer()
        }
    }

    private fun handleCancel() {
        handler.removeCallbacks(startHoldCheckRunnable)
        startPointerId = null
        startHoldTriggered = false
        selectPointerId = null
        dpadPointerId = null
        dpadBits = 0
        dpadThumbOffset.set(0f, 0f)
        btnBits = 0
        activePointers.clear()
        sendCurrentButtons()
        resetIdleTimer()
        invalidate()
    }

    private fun recomputeBtnBits() {
        var mask = 0
        if (selectPointerId != null) {
            mask = mask or KirbyBridge.BTN_SELECT
        }
        for ((pid, pMask) in activePointers) {
            if (pid != dpadPointerId && pid != selectPointerId && pid != startPointerId) {
                mask = mask or pMask
            }
        }
        btnBits = mask
    }

    private fun computeDpadBits(x: Float, y: Float): Int {
        val dx = x - dpadCenter.x
        val dy = y - dpadCenter.y
        val dist = hypot(dx, dy)

        // Visual thumb dot displacement
        val clampDist = min(dist, dpadHitRadius * 0.35f)
        val ang = atan2(dy, dx)
        if (dist > 3f) {
            dpadThumbOffset.set(cos(ang) * (clampDist * 0.45f), sin(ang) * (clampDist * 0.45f))
        } else {
            dpadThumbOffset.set(0f, 0f)
        }

        // Deadzone: 14% of radius
        if (dist < dpadHitRadius * 0.14f) {
            return 0
        }

        val cone = (67.5 * Math.PI / 180.0)
        var bits = 0
        if (abs(ang) <= cone) bits = bits or KirbyBridge.BTN_RIGHT
        if (abs(ang - Math.PI / 2.0) <= cone) bits = bits or KirbyBridge.BTN_DOWN
        if (abs(ang + Math.PI / 2.0) <= cone) bits = bits or KirbyBridge.BTN_UP
        if (abs(ang) >= (Math.PI - cone)) bits = bits or KirbyBridge.BTN_LEFT
        return bits
    }

    private fun sendCurrentButtons() {
        val total = dpadBits or btnBits
        if (total != prevSentMask) {
            prevSentMask = total
            KirbyBridge.nativeSetTouchButtons(total)
        }
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        if (currentAlpha <= 0.005f) return

        val alphaInt = (currentAlpha * 255f).roundToInt().coerceIn(0, 255)
        bitmapPaint.alpha = alphaInt

        // ==================== 1. DRAW D-PAD ====================
        drawDpad(canvas, alphaInt)

        // ==================== 2. DRAW ACTION BUTTONS (B and A) ====================
        drawActionButton(canvas, btnBCenter, actionVisualRadius, iconB, "Atacar", (btnBits and KirbyBridge.BTN_B) != 0, alphaInt)
        drawActionButton(canvas, btnACenter, actionVisualRadius, iconA, "Pular", (btnBits and KirbyBridge.BTN_A) != 0, alphaInt)

        // ==================== 3. DRAW UTILITY BUTTONS (Select & Start) ====================
        drawUtilButton(canvas, btnSelectCenter, utilVisualRadius, iconSelect, "Descartar", selectPointerId != null, alphaInt)
        drawStartButton(canvas, btnStartCenter, utilVisualRadius, iconStart, "Pausar · Menu", startPointerId != null, alphaInt)
    }

    private fun drawDpad(canvas: Canvas, alphaInt: Int) {
        val cx = dpadCenter.x
        val cy = dpadCenter.y
        val r = dpadVisualRadius
        val armW = 40f * dp
        val armL = 44f * dp

        // Outer circular background
        fillPaint.color = Color.argb((alphaInt * 0.28f).toInt(), 0, 0, 0)
        canvas.drawCircle(cx, cy, r, fillPaint)

        strokePaint.color = Color.argb((alphaInt * 0.22f).toInt(), 255, 255, 255)
        strokePaint.strokeWidth = 1.5f * dp
        canvas.drawCircle(cx, cy, r, strokePaint)

        // Helper to draw arm rect using pre-allocated tmpRect
        fun drawArm(left: Float, top: Float, right: Float, bottom: Float, pressed: Boolean) {
            tmpRect.set(left, top, right, bottom)
            if (pressed) {
                fillPaint.color = Color.argb((alphaInt * 0.65f).toInt(), 244, 114, 182) // #f472b6 Pink highlight
                strokePaint.color = Color.argb(alphaInt, 255, 255, 255)
            } else {
                fillPaint.color = Color.argb((alphaInt * 0.16f).toInt(), 255, 255, 255)
                strokePaint.color = Color.argb((alphaInt * 0.35f).toInt(), 255, 255, 255)
            }
            canvas.drawRoundRect(tmpRect, 10f * dp, 10f * dp, fillPaint)
            canvas.drawRoundRect(tmpRect, 10f * dp, 10f * dp, strokePaint)
        }

        // UP
        drawArm(cx - armW / 2, cy - r, cx + armW / 2, cy - r + armL, (dpadBits and KirbyBridge.BTN_UP) != 0)
        // DOWN
        drawArm(cx - armW / 2, cy + r - armL, cx + armW / 2, cy + r, (dpadBits and KirbyBridge.BTN_DOWN) != 0)
        // LEFT
        drawArm(cx - r, cy - armW / 2, cx - r + armL, cy + armW / 2, (dpadBits and KirbyBridge.BTN_LEFT) != 0)
        // RIGHT
        drawArm(cx + r - armL, cy - armW / 2, cx + r, cy + armW / 2, (dpadBits and KirbyBridge.BTN_RIGHT) != 0)

        // Center hub
        fillPaint.color = Color.argb((alphaInt * 0.55f).toInt(), 20, 20, 20)
        tmpRect.set(cx - 16f * dp, cy - 16f * dp, cx + 16f * dp, cy + 16f * dp)
        canvas.drawRoundRect(tmpRect, 6f * dp, 6f * dp, fillPaint)

        // Thumb dot with live displacement
        val dotX = cx + dpadThumbOffset.x
        val dotY = cy + dpadThumbOffset.y
        fillPaint.color = Color.argb((alphaInt * 0.40f).toInt(), 255, 255, 255)
        canvas.drawCircle(dotX, dotY, 6f * dp, fillPaint)
    }

    private fun drawActionButton(
        canvas: Canvas,
        center: PointF,
        visualR: Float,
        icon: Bitmap?,
        label: String,
        pressed: Boolean,
        alphaInt: Int
    ) {
        val cx = center.x
        val cy = center.y

        // Hitbox subtle halo when pressed
        if (pressed) {
            fillPaint.color = Color.argb((alphaInt * 0.35f).toInt(), 244, 114, 182)
            canvas.drawCircle(cx, cy, visualR * 1.15f, fillPaint)
        }

        // Visual Icon
        if (icon != null) {
            val scale = if (pressed) 0.88f else 1.0f
            val iconDstW = visualR * 2f * scale
            val iconDstH = visualR * 2f * scale
            tmpRect.set(cx - iconDstW / 2, cy - iconDstH / 2, cx + iconDstW / 2, cy + iconDstH / 2)
            canvas.drawBitmap(icon, null, tmpRect, bitmapPaint)
        }

        // Label below
        textPaint.color = Color.argb((alphaInt * 0.85f).toInt(), 255, 255, 255)
        canvas.drawText(label, cx, cy + visualR + 13f * dp, textPaint)
    }

    private fun drawUtilButton(
        canvas: Canvas,
        center: PointF,
        visualR: Float,
        icon: Bitmap?,
        label: String,
        pressed: Boolean,
        alphaInt: Int
    ) {
        val cx = center.x
        val cy = center.y

        if (pressed) {
            fillPaint.color = Color.argb((alphaInt * 0.30f).toInt(), 244, 114, 182)
            canvas.drawCircle(cx, cy, visualR * 1.12f, fillPaint)
        }

        if (icon != null) {
            val scale = if (pressed) 0.90f else 1.0f
            val iconDstW = visualR * 2f * scale
            val iconDstH = visualR * 2f * scale
            tmpRect.set(cx - iconDstW / 2, cy - iconDstH / 2, cx + iconDstW / 2, cy + iconDstH / 2)
            canvas.drawBitmap(icon, null, tmpRect, bitmapPaint)
        }

        textPaint.color = Color.argb((alphaInt * 0.70f).toInt(), 255, 255, 255)
        canvas.drawText(label, cx, cy + visualR + 11f * dp, textPaint)
    }

    private fun drawStartButton(
        canvas: Canvas,
        center: PointF,
        visualR: Float,
        icon: Bitmap?,
        label: String,
        holding: Boolean,
        alphaInt: Int
    ) {
        val cx = center.x
        val cy = center.y

        // Hold progress indicator ring
        if (holding) {
            val elapsed = System.currentTimeMillis() - startHoldStartTime
            val progress = (elapsed.toFloat() / startHoldThresholdMs).coerceIn(0f, 1f)
            strokePaint.color = Color.argb(alphaInt, 251, 191, 36) // Amber #fbbf24
            strokePaint.strokeWidth = 3f * dp
            val ringR = visualR * 1.18f
            tmpRect.set(cx - ringR, cy - ringR, cx + ringR, cy + ringR)
            canvas.drawArc(tmpRect, -90f, progress * 360f, false, strokePaint)
        }

        if (icon != null) {
            val scale = if (holding) 0.90f else 1.0f
            val iconDstW = visualR * 2f * scale
            val iconDstH = visualR * 2f * scale
            tmpRect.set(cx - iconDstW / 2, cy - iconDstH / 2, cx + iconDstW / 2, cy + iconDstH / 2)
            canvas.drawBitmap(icon, null, tmpRect, bitmapPaint)
        }

        textPaint.color = Color.argb((alphaInt * 0.70f).toInt(), 255, 255, 255)
        canvas.drawText(label, cx, cy + visualR + 11f * dp, textPaint)
    }
}
