package org.nesrecomp.kirby

import android.app.AlertDialog
import android.app.Dialog
import android.content.Context
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.os.Bundle
import android.view.GestureDetector
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.view.Window
import android.widget.*
import kotlin.math.abs
import kotlin.math.roundToInt

class QuickMenuDialog(
    context: Context,
    private val overlayView: TouchOverlayView,
    private val onExportSrmRequested: () -> Unit,
    private val onImportSrmRequested: () -> Unit,
    private val onToastRequested: (String) -> Unit
) : Dialog(context) {

    private var aspectMode = KirbyBridge.nativeGetAspectMode()
    private var zoomMode = KirbyBridge.nativeGetZoomMode()
    private var isOverclock = KirbyBridge.nativeGetOverclock()
    private var jumpBufferFrames = KirbyBridge.nativeGetJumpBuffer()
    private var coyoteTimeFrames = KirbyBridge.nativeGetCoyoteTime()
    private var hoverButtonMode = KirbyBridge.nativeGetHoverButton()
    private var gameplayCarouselPage = 0 // 0 = No-Slowdown Mode, 1 = Jump Buffer, 2 = Coyote Time, 3 = Hover Button
    private var isWideActors = KirbyBridge.nativeGetWideActors()
    private var isExpandHud = KirbyBridge.nativeGetExpandHud()
    private var marginStyle = KirbyBridge.nativeGetMarginStyle()
    private var widescreenCarouselPage = 0 // 0 = Wide Actors, 1 = Expand HUD, 2 = Margin Style
    private var isSmoothSprites = KirbyBridge.nativeGetSmoothSprites()
    private var isCleanScrolling = KirbyBridge.nativeGetCleanScrolling()
    private var isWaterReflections = KirbyBridge.nativeGetWaterReflections()
    private var isUnderwaterTranslucency = KirbyBridge.nativeGetUnderwaterTranslucency()
    private var isEmissiveLights = KirbyBridge.nativeGetEmissiveLights()
    private var spritesCarouselPage = 0 // 0 = Smooth Sprites, 1 = Clean Scrolling, 2 = Water Reflections, 3 = Water Transparency, 4 = Emissive Lighting
    private var isLinearFilter = KirbyBridge.nativeGetLinearFilter()
    private var isStereoSfx = KirbyBridge.nativeGetStereoSfx()
    private var stereoSfxWidth = KirbyBridge.nativeGetStereoSfxWidth()
    private var filterCarouselPage = 0 // 0 = Texture Filtering, 1 = Stereo SFX, 2 = Stereo SFX Width
    private var currentSlot = 1
    private val slotHasData = BooleanArray(4)
    private var shouldUnpauseOnDismiss = true
    private var confirmLoadDialog: AlertDialog? = null

    private val dp = context.resources.displayMetrics.density

    private class CarouselViews(
        val card: LinearLayout,
        val lblSubtitle: TextView,
        val lblDots: TextView,
        val lblValue: TextView
    )

    // UI References
    private lateinit var lblAspect: TextView
    private lateinit var btnZoom: LinearLayout
    private lateinit var lblZoom: TextView
    private lateinit var gameplayCarousel: CarouselViews
    private lateinit var wsCarousel: CarouselViews
    private lateinit var spritesCarousel: CarouselViews
    private lateinit var filterCarousel: CarouselViews
    private lateinit var lblOpacityVal: TextView
    private val slotButtons = mutableListOf<Button>()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        requestWindowFeature(Window.FEATURE_NO_TITLE)
        window?.setBackgroundDrawableResource(android.R.color.transparent)

        KirbyBridge.nativeSetMenuPaused(true)

        val rootCard = createCardView()
        setContentView(rootCard)

        val maxW = (context.resources.displayMetrics.widthPixels * 0.94f).toInt()
        window?.setLayout(minOf((540f * dp).toInt(), maxW), ViewGroup.LayoutParams.WRAP_CONTENT)
    }

    override fun onDetachedFromWindow() {
        confirmLoadDialog?.dismiss()
        confirmLoadDialog = null
        super.onDetachedFromWindow()
        if (shouldUnpauseOnDismiss) {
            KirbyBridge.nativeSetMenuPaused(false)
        }
    }

    override fun dismiss() {
        confirmLoadDialog?.dismiss()
        confirmLoadDialog = null
        super.dismiss()
        if (shouldUnpauseOnDismiss) {
            KirbyBridge.nativeSetMenuPaused(false)
        }
    }

    private fun createCardView(): View {
        val root = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            val pad = (14f * dp).toInt()
            setPadding(pad, pad, pad, pad)
            background = GradientDrawable().apply {
                setColor(Color.parseColor("#EE171717")) // AMOLED 93% black
                cornerRadius = 20f * dp
                setStroke((1.5f * dp).toInt(), Color.parseColor("#33FFFFFF"))
            }
        }

        // ==================== HEADER ====================
        val header = LinearLayout(context).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(0, 0, 0, (10f * dp).toInt())
        }

        val star = TextView(context).apply {
            text = "★ "
            textSize = 15f
            setTextColor(Color.parseColor("#FBBF24")) // Amber
        }
        header.addView(star)

        val titleCol = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            layoutParams = LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f)
        }
        val title = TextView(context).apply {
            text = "Quick Menu — Kirby Recomp"
            textSize = 13.5f
            typeface = Typeface.DEFAULT_BOLD
            setTextColor(Color.WHITE)
        }
        val sub = TextView(context).apply {
            text = "Engine and audio paused"
            textSize = 10.5f
            setTextColor(Color.parseColor("#9CA3AF"))
        }
        titleCol.addView(title)
        titleCol.addView(sub)
        header.addView(titleCol)

        val btnClose = Button(context).apply {
            text = "Resume"
            textSize = 11f
            typeface = Typeface.DEFAULT_BOLD
            setTextColor(Color.WHITE)
            isAllCaps = false
            minWidth = 0
            minimumWidth = 0
            minHeight = 0
            minimumHeight = 0
            background = GradientDrawable().apply {
                setColor(Color.parseColor("#26FFFFFF"))
                cornerRadius = 10f * dp
            }
            setPadding((12f * dp).toInt(), (6f * dp).toInt(), (12f * dp).toInt(), (6f * dp).toInt())
            setOnClickListener { dismiss() }
        }
        header.addView(btnClose)
        root.addView(header)

        // Divider
        root.addView(createDivider())

        // ==================== 6 SETTINGS GRID (2 COLUMNS) ====================
        val grid = GridLayout(context).apply {
            columnCount = 2
            rowCount = 3
            setPadding(0, (6f * dp).toInt(), 0, (6f * dp).toInt())
        }

        // 1. (0, 0) Aspect Ratio
        val btnAspect = createOptionCard("Aspect Ratio") {
            cycleAspect()
        }
        lblAspect = TextView(context).apply {
            textSize = 11.5f
            typeface = Typeface.DEFAULT_BOLD
        }
        updateAspectLabel()
        btnAspect.addView(lblAspect)
        grid.addView(btnAspect, createGridParam(0, 0))

        // 2. (0, 1) Camera Zoom
        btnZoom = createOptionCard("Camera Zoom") {
            if (aspectMode != KirbyBridge.ASPECT_STOCK) {
                cycleZoom()
            }
        }
        lblZoom = TextView(context).apply {
            textSize = 11.5f
            typeface = Typeface.DEFAULT_BOLD
        }
        updateZoomLabel()
        btnZoom.addView(lblZoom)
        grid.addView(btnZoom, createGridParam(0, 1))

        // 3. (1, 0) Gameplay Carousel (No-Slowdown Mode / Jump Buffer / Coyote Time)
        gameplayCarousel = createCarouselCard(
            onSwitchPage = { step -> switchGameplayCarouselPage(step) },
            onActivate = { toggleActiveGameplayOption() }
        )
        updateGameplayCarouselCard()
        grid.addView(gameplayCarousel.card, createGridParam(1, 0))

        // 4. (1, 1) Widescreen Extras Carousel (Wide Actors / Expand HUD / Margin Style)
        wsCarousel = createCarouselCard(
            onSwitchPage = { step -> switchWidescreenCarouselPage(step) },
            onActivate = { toggleActiveWidescreenOption() }
        )
        updateWidescreenCarouselCard()
        grid.addView(wsCarousel.card, createGridParam(1, 1))

        // 5. (2, 0) Smooth Sprites / Clean Scrolling / Water Reflections Card Carousel
        spritesCarousel = createCarouselCard(
            onSwitchPage = { step -> switchCarouselPage(step) },
            onActivate = { toggleActiveCarouselOption() }
        )
        updateCarouselCard()
        grid.addView(spritesCarousel.card, createGridParam(2, 0))

        // 6. (2, 1) Texture Filtering / Stereo SFX / Stereo SFX Width Carousel
        filterCarousel = createCarouselCard(
            onSwitchPage = { step -> switchFilterCarouselPage(step) },
            onActivate = { toggleActiveFilterOption() }
        )
        updateFilterCarouselCard()
        grid.addView(filterCarousel.card, createGridParam(2, 1))

        root.addView(grid)

        // ==================== HORIZONTAL TOUCH OPACITY BAR ====================
        val opacityCard = LinearLayout(context).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            val padH = (10f * dp).toInt()
            val padV = (6f * dp).toInt()
            setPadding(padH, padV, padH, padV)
            background = GradientDrawable().apply {
                setColor(Color.parseColor("#14FFFFFF"))
                cornerRadius = 12f * dp
                setStroke((1f * dp).toInt(), Color.parseColor("#1FFFFFFF"))
            }
            layoutParams = LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT
            ).apply {
                val m = (3f * dp).toInt()
                setMargins(m, (2f * dp).toInt(), m, (6f * dp).toInt())
            }
        }
        val lblOpTitle = TextView(context).apply {
            text = "Touch Opacity:"
            textSize = 10f
            setTextColor(Color.parseColor("#9CA3AF"))
        }
        opacityCard.addView(lblOpTitle)

        lblOpacityVal = TextView(context).apply {
            text = "${(overlayView.baseOpacity * 100).roundToInt()}%"
            textSize = 11f
            typeface = Typeface.DEFAULT_BOLD
            setTextColor(Color.WHITE)
            minWidth = (36f * dp).toInt()
            gravity = Gravity.END
        }

        val seekBar = SeekBar(context).apply {
            max = 85 // 15% to 100%
            progress = ((overlayView.baseOpacity * 100).roundToInt() - 15).coerceIn(0, 85)
            layoutParams = LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f)
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(sb: SeekBar?, progress: Int, fromUser: Boolean) {
                    val percent = progress + 15
                    lblOpacityVal.text = "$percent%"
                    overlayView.baseOpacity = percent / 100f
                    if (fromUser) {
                        val prefs = context.getSharedPreferences("kirby_prefs", Context.MODE_PRIVATE)
                        prefs.edit().putFloat("touch_base_opacity", overlayView.baseOpacity).apply()
                    }
                }
                override fun onStartTrackingTouch(sb: SeekBar?) {}
                override fun onStopTrackingTouch(sb: SeekBar?) {
                    val prefs = context.getSharedPreferences("kirby_prefs", Context.MODE_PRIVATE)
                    prefs.edit().putFloat("touch_base_opacity", overlayView.baseOpacity).apply()
                }
            })
        }
        opacityCard.addView(seekBar)
        opacityCard.addView(lblOpacityVal)
        root.addView(opacityCard)

        // Divider
        root.addView(createDivider())

        // ==================== SAVESTATES & SRM ROW (SCROLL-PROTECTED) ====================
        val scrollWrapper = HorizontalScrollView(context).apply {
            isHorizontalScrollBarEnabled = false
            isFillViewport = true
            setPadding(0, (8f * dp).toInt(), 0, 0)
        }

        val saveRow = LinearLayout(context).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            layoutParams = ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT
            )
        }

        // Slot Selector 1..4
        val slotGroup = LinearLayout(context).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            background = GradientDrawable().apply {
                setColor(Color.parseColor("#33000000"))
                cornerRadius = 10f * dp
                setStroke((1f * dp).toInt(), Color.parseColor("#26FFFFFF"))
            }
            setPadding((4f * dp).toInt(), (2f * dp).toInt(), (4f * dp).toInt(), (2f * dp).toInt())
        }
        val slotLabel = TextView(context).apply {
            text = "Slot: "
            textSize = 11f
            setTextColor(Color.parseColor("#9CA3AF"))
        }
        slotGroup.addView(slotLabel)

        for (s in 1..4) {
            val btnSlot = Button(context).apply {
                text = "$s"
                textSize = 11.5f
                typeface = Typeface.DEFAULT_BOLD
                minWidth = 0
                minimumWidth = 0
                minHeight = 0
                minimumHeight = 0
                val sz = (28f * dp).toInt()
                layoutParams = LinearLayout.LayoutParams(sz, sz).apply {
                    setMargins((2f * dp).toInt(), 0, (2f * dp).toInt(), 0)
                }
                setPadding(0, 0, 0, 0)
                isAllCaps = false
                setOnClickListener { selectSlot(s) }
            }
            slotButtons.add(btnSlot)
            slotGroup.addView(btnSlot)
        }
        refreshSlotData()
        updateSlotButtons()
        saveRow.addView(slotGroup)

        // Spacer
        saveRow.addView(View(context).apply {
            layoutParams = LinearLayout.LayoutParams((8f * dp).toInt(), 0)
        })

        // Save Button
        val btnSave = createActionButton("💾 Save", Color.parseColor("#F472B6"), Color.parseColor("#33F472B6")) {
            KirbyBridge.nativeSavestate(currentSlot, true)
            onToastRequested("Saved to Slot $currentSlot!")
            dismiss()
        }
        saveRow.addView(btnSave)

        // Load Button (with empty-slot guard and confirmation dialog)
        val btnLoad = createActionButton("📂 Load", Color.parseColor("#38BDF8"), Color.parseColor("#3338BDF8")) {
            if (!slotHasData[currentSlot - 1]) {
                onToastRequested("Slot $currentSlot is empty")
                return@createActionButton
            }
            confirmLoadDialog?.dismiss()
            confirmLoadDialog = AlertDialog.Builder(context)
                .setTitle("Load Slot $currentSlot?")
                .setMessage("Current progress will be replaced (a backup is saved automatically).")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Load") { _, _ ->
                    KirbyBridge.nativeSavestate(currentSlot, false)
                    onToastRequested("Loaded Slot $currentSlot")
                    dismiss()
                }
                .setOnDismissListener {
                    confirmLoadDialog = null
                }
                .show()
        }
        saveRow.addView(btnLoad)

        // Compact Icon-Only Undo Button (enabled only during the 30s window after a load)
        lateinit var btnUndo: Button
        fun refreshUndoButton() {
            val canUndo = KirbyBridge.nativeCanUndoSavestate()
            btnUndo.isEnabled = canUndo
            btnUndo.alpha = if (canUndo) 1.0f else 0.35f
            btnUndo.setTextColor(Color.parseColor(if (canUndo) "#FBBF24" else "#9CA3AF"))
            btnUndo.background = GradientDrawable().apply {
                setColor(Color.parseColor(if (canUndo) "#33FBBF24" else "#1FFFFFFF"))
                cornerRadius = 10f * dp
                setStroke((1f * dp).toInt(), Color.parseColor(if (canUndo) "#FBBF24" else "#33FFFFFF"))
            }
        }
        btnUndo = Button(context).apply {
            text = "↺"
            textSize = 14f
            typeface = Typeface.DEFAULT_BOLD
            contentDescription = "Undo Load State"
            isAllCaps = false
            minWidth = 0
            minimumWidth = 0
            minHeight = 0
            minimumHeight = 0
            setPadding(0, 0, 0, 0)
            val sz = (32f * dp).toInt()
            layoutParams = LinearLayout.LayoutParams(sz, sz).apply {
                setMargins((4f * dp).toInt(), 0, (4f * dp).toInt(), 0)
            }
            setOnClickListener {
                if (!KirbyBridge.nativeCanUndoSavestate()) {
                    refreshUndoButton()
                    onToastRequested("Undo expired")
                    return@setOnClickListener
                }
                if (KirbyBridge.nativeUndoSavestate()) {
                    onToastRequested("Undid load state")
                    dismiss()
                } else {
                    refreshUndoButton()
                    onToastRequested("Undo expired")
                }
            }
        }
        refreshUndoButton()
        saveRow.addView(btnUndo)

        // Export SRM Button (keep engine paused until SAF completes)
        val btnExportSrm = createActionButton("⬆️ Export .SRM", Color.parseColor("#FBBF24"), Color.parseColor("#33FBBF24")) {
            shouldUnpauseOnDismiss = false
            dismiss()
            onExportSrmRequested()
        }
        saveRow.addView(btnExportSrm)

        // Import SRM Button (keep engine paused until SAF completes)
        val btnImportSrm = createActionButton("⬇️ Import .SRM", Color.parseColor("#34D399"), Color.parseColor("#3334D399")) {
            shouldUnpauseOnDismiss = false
            dismiss()
            onImportSrmRequested()
        }
        saveRow.addView(btnImportSrm)

        scrollWrapper.addView(saveRow)
        root.addView(scrollWrapper)

        return root
    }

    private fun createOptionCard(subtitle: String, onClick: () -> Unit): LinearLayout {
        return LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            val pad = (8f * dp).toInt()
            setPadding(pad, pad, pad, pad)
            background = GradientDrawable().apply {
                setColor(Color.parseColor("#14FFFFFF"))
                cornerRadius = 12f * dp
                setStroke((1f * dp).toInt(), Color.parseColor("#1FFFFFFF"))
            }
            isClickable = true
            isFocusable = true
            setOnClickListener { onClick() }

            val sub = TextView(context).apply {
                text = subtitle
                textSize = 9.5f
                setTextColor(Color.parseColor("#9CA3AF"))
            }
            addView(sub)
        }
    }

    private fun createCarouselCard(
        onSwitchPage: (Int) -> Unit,
        onActivate: () -> Unit
    ): CarouselViews {
        val card = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            val pad = (8f * dp).toInt()
            setPadding(pad, pad, pad, pad)
            background = GradientDrawable().apply {
                setColor(Color.parseColor("#14FFFFFF"))
                cornerRadius = 12f * dp
                setStroke((1f * dp).toInt(), Color.parseColor("#1FFFFFFF"))
            }
            isClickable = true
            isFocusable = true
        }

        val topRow = LinearLayout(context).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }

        val lblSubtitle = TextView(context).apply {
            textSize = 9.5f
            setTextColor(Color.parseColor("#9CA3AF"))
            layoutParams = LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f)
        }
        topRow.addView(lblSubtitle)

        val lblDots = TextView(context).apply {
            textSize = 9.5f
            setTextColor(Color.parseColor("#9CA3AF"))
            setPadding((6f * dp).toInt(), 0, (2f * dp).toInt(), 0)
            isClickable = true
            isFocusable = true
            setOnClickListener { onSwitchPage(1) }
        }
        topRow.addView(lblDots)
        card.addView(topRow)

        val lblValue = TextView(context).apply {
            textSize = 11.5f
            typeface = Typeface.DEFAULT_BOLD
        }
        card.addView(lblValue)

        val gestureDetector = GestureDetector(context, object : GestureDetector.SimpleOnGestureListener() {
            override fun onDown(e: MotionEvent): Boolean = true

            override fun onSingleTapUp(e: MotionEvent): Boolean {
                onActivate()
                return true
            }

            override fun onFling(
                e1: MotionEvent?,
                e2: MotionEvent,
                velocityX: Float,
                velocityY: Float
            ): Boolean {
                if (e1 == null) return false
                val dx = e2.x - e1.x
                val dy = e2.y - e1.y
                if (abs(dx) > abs(dy) && abs(dx) > 16f * dp) {
                    onSwitchPage(if (dx < 0f) 1 else -1)
                    return true
                }
                return false
            }
        })

        card.setOnTouchListener { _, ev -> gestureDetector.onTouchEvent(ev) }
        card.setOnClickListener { onActivate() }
        return CarouselViews(card, lblSubtitle, lblDots, lblValue)
    }

    private fun switchWidescreenCarouselPage(step: Int) {
        widescreenCarouselPage = (widescreenCarouselPage + step + 3) % 3
        updateWidescreenCarouselCard()
    }

    private fun toggleActiveWidescreenOption() {
        if (aspectMode == KirbyBridge.ASPECT_STOCK) return
        when (widescreenCarouselPage) {
            0 -> {
                isWideActors = !isWideActors
                KirbyBridge.nativeSetWideActors(isWideActors)
            }
            1 -> {
                isExpandHud = !isExpandHud
                KirbyBridge.nativeSetExpandHud(isExpandHud)
            }
            else -> {
                marginStyle = (marginStyle + 1) % 5
                KirbyBridge.nativeSetMarginStyle(marginStyle)
            }
        }
        updateWidescreenCarouselCard()
    }

    private fun switchCarouselPage(step: Int) {
        spritesCarouselPage = (spritesCarouselPage + step + 5) % 5
        updateCarouselCard()
    }

    private fun toggleActiveCarouselOption() {
        when (spritesCarouselPage) {
            0 -> {
                isSmoothSprites = !isSmoothSprites
                KirbyBridge.nativeSetSmoothSprites(isSmoothSprites)
            }
            1 -> {
                isCleanScrolling = !isCleanScrolling
                KirbyBridge.nativeSetCleanScrolling(isCleanScrolling)
            }
            2 -> {
                isWaterReflections = !isWaterReflections
                KirbyBridge.nativeSetWaterReflections(isWaterReflections)
            }
            3 -> {
                isUnderwaterTranslucency = !isUnderwaterTranslucency
                KirbyBridge.nativeSetUnderwaterTranslucency(isUnderwaterTranslucency)
            }
            else -> {
                isEmissiveLights = !isEmissiveLights
                KirbyBridge.nativeSetEmissiveLights(isEmissiveLights)
            }
        }
        updateCarouselCard()
    }

    private fun createActionButton(textStr: String, textColorInt: Int, bgTintColor: Int, onClick: () -> Unit): Button {
        return Button(context).apply {
            text = textStr
            textSize = 10.5f
            typeface = Typeface.DEFAULT_BOLD
            setTextColor(textColorInt)
            isAllCaps = false
            minWidth = 0
            minimumWidth = 0
            minHeight = 0
            minimumHeight = 0
            background = GradientDrawable().apply {
                setColor(bgTintColor)
                cornerRadius = 10f * dp
                setStroke((1f * dp).toInt(), textColorInt)
            }
            val padH = (9f * dp).toInt()
            val padV = (5f * dp).toInt()
            setPadding(padH, padV, padH, padV)
            layoutParams = LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, (32f * dp).toInt()).apply {
                setMargins((4f * dp).toInt(), 0, 0, 0)
            }
            setOnClickListener { onClick() }
        }
    }

    private fun createGridParam(row: Int, col: Int): GridLayout.LayoutParams {
        return GridLayout.LayoutParams(GridLayout.spec(row, 1f), GridLayout.spec(col, 1f)).apply {
            width = 0
            val m = (3f * dp).toInt()
            setMargins(m, m, m, m)
        }
    }

    private fun createDivider(): View {
        return View(context).apply {
            layoutParams = LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, (1f * dp).toInt())
            setBackgroundColor(Color.parseColor("#1FFFFFFF"))
        }
    }

    private fun cycleAspect() {
        aspectMode = when (aspectMode) {
            KirbyBridge.ASPECT_FIT -> KirbyBridge.ASPECT_16_9
            KirbyBridge.ASPECT_16_9 -> KirbyBridge.ASPECT_STOCK
            else -> KirbyBridge.ASPECT_FIT
        }
        KirbyBridge.nativeSetAspectMode(aspectMode)

        // Rule 3.2: 4:3 automatically disables Wide Actors
        if (aspectMode == KirbyBridge.ASPECT_STOCK) {
            isWideActors = false
            KirbyBridge.nativeSetWideActors(false)
        }
        updateAspectLabel()
        updateZoomLabel()
        updateWidescreenCarouselCard()
    }

    private fun cycleZoom() {
        zoomMode = when (zoomMode) {
            KirbyBridge.ZOOM_115 -> KirbyBridge.ZOOM_125
            KirbyBridge.ZOOM_125 -> KirbyBridge.ZOOM_100
            else -> KirbyBridge.ZOOM_115
        }
        KirbyBridge.nativeSetZoomMode(zoomMode)
        updateZoomLabel()
    }

    private fun updateZoomLabel() {
        if (aspectMode == KirbyBridge.ASPECT_STOCK) {
            lblZoom.text = "Inactive (Requires Widescreen)"
            lblZoom.setTextColor(Color.parseColor("#6B7280"))
            btnZoom.alpha = 0.5f
        } else {
            btnZoom.alpha = 1.0f
            when (zoomMode) {
                KirbyBridge.ZOOM_115 -> {
                    lblZoom.text = "Medium (115%)"
                    lblZoom.setTextColor(Color.parseColor("#34D399")) // Emerald
                }
                KirbyBridge.ZOOM_125 -> {
                    lblZoom.text = "Close (125%)"
                    lblZoom.setTextColor(Color.parseColor("#F472B6")) // Pink
                }
                else -> {
                    lblZoom.text = "Stock (100%)"
                    lblZoom.setTextColor(Color.parseColor("#9CA3AF")) // Gray
                }
            }
        }
    }

    private fun updateAspectLabel() {
        when (aspectMode) {
            KirbyBridge.ASPECT_FIT -> {
                lblAspect.text = "Fit (Full Screen)"
                lblAspect.setTextColor(Color.parseColor("#F472B6"))
            }
            KirbyBridge.ASPECT_16_9 -> {
                lblAspect.text = "16:9 Fixed (426x240)"
                lblAspect.setTextColor(Color.parseColor("#38BDF8"))
            }
            else -> {
                lblAspect.text = "4:3 Stock NES"
                lblAspect.setTextColor(Color.parseColor("#FBBF24"))
            }
        }
    }

    private fun switchGameplayCarouselPage(step: Int) {
        gameplayCarouselPage = (gameplayCarouselPage + step + 4) % 4
        updateGameplayCarouselCard()
    }

    private fun nextAssistFramePreset(current: Int): Int {
        return when (current) {
            0 -> 4
            4 -> 6
            6 -> 8
            else -> 0
        }
    }

    private fun applyAssistFrameLabel(lbl: TextView, frames: Int) {
        when (frames) {
            0 -> {
                lbl.text = "Off (Stock NES)"
                lbl.setTextColor(Color.parseColor("#9CA3AF"))
            }
            4 -> {
                lbl.text = "4 frames (Tight)"
                lbl.setTextColor(Color.parseColor("#38BDF8"))
            }
            6 -> {
                lbl.text = "6 frames (Default)"
                lbl.setTextColor(Color.parseColor("#34D399"))
            }
            8 -> {
                lbl.text = "8 frames (Generous)"
                lbl.setTextColor(Color.parseColor("#FBBF24"))
            }
            else -> {
                lbl.text = "$frames frames"
                lbl.setTextColor(Color.parseColor("#38BDF8"))
            }
        }
    }

    private fun toggleActiveGameplayOption() {
        when (gameplayCarouselPage) {
            0 -> {
                isOverclock = !isOverclock
                KirbyBridge.nativeSetOverclock(isOverclock)
            }
            1 -> {
                jumpBufferFrames = nextAssistFramePreset(jumpBufferFrames)
                KirbyBridge.nativeSetJumpBuffer(jumpBufferFrames)
            }
            2 -> {
                coyoteTimeFrames = nextAssistFramePreset(coyoteTimeFrames)
                KirbyBridge.nativeSetCoyoteTime(coyoteTimeFrames)
            }
            else -> {
                hoverButtonMode = (hoverButtonMode + 1) % 3
                KirbyBridge.nativeSetHoverButton(hoverButtonMode)
            }
        }
        updateGameplayCarouselCard()
    }

    private fun updateGameplayCarouselCard() {
        when (gameplayCarouselPage) {
            0 -> {
                gameplayCarousel.lblSubtitle.text = "No-Slowdown Mode"
                gameplayCarousel.lblDots.text = "‹ ●○○○ ›"
                if (isOverclock) {
                    gameplayCarousel.lblValue.text = "On (60 FPS No-Lag)"
                    gameplayCarousel.lblValue.setTextColor(Color.parseColor("#34D399")) // Emerald
                } else {
                    gameplayCarousel.lblValue.text = "Off (Stock NES)"
                    gameplayCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            1 -> {
                gameplayCarousel.lblSubtitle.text = "Jump Buffer"
                gameplayCarousel.lblDots.text = "‹ ○●○○ ›"
                applyAssistFrameLabel(gameplayCarousel.lblValue, jumpBufferFrames)
            }
            2 -> {
                gameplayCarousel.lblSubtitle.text = "Coyote Time"
                gameplayCarousel.lblDots.text = "‹ ○○●○ ›"
                applyAssistFrameLabel(gameplayCarousel.lblValue, coyoteTimeFrames)
            }
            else -> {
                gameplayCarousel.lblSubtitle.text = "Hover Button"
                gameplayCarousel.lblDots.text = "‹ ○○○● ›"
                when (hoverButtonMode) {
                    1 -> {
                        gameplayCarousel.lblValue.text = "Jump + Up (Both)"
                        gameplayCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8")) // Sky
                    }
                    2 -> {
                        gameplayCarousel.lblValue.text = "Jump Only (A)"
                        gameplayCarousel.lblValue.setTextColor(Color.parseColor("#34D399")) // Emerald
                    }
                    else -> {
                        gameplayCarousel.lblValue.text = "Up Only (Stock NES)"
                        gameplayCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                    }
                }
            }
        }
    }

    private fun updateWidescreenCarouselCard() {
        val isStock = (aspectMode == KirbyBridge.ASPECT_STOCK)
        wsCarousel.card.alpha = if (isStock) 0.5f else 1.0f

        when (widescreenCarouselPage) {
            0 -> {
                wsCarousel.lblSubtitle.text = "Wide Actors"
                wsCarousel.lblDots.text = "‹ ●○○ ›"
                if (isStock) {
                    wsCarousel.lblValue.text = "Inactive (Requires Widescreen)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#6B7280"))
                } else if (isWideActors) {
                    wsCarousel.lblValue.text = "On (Margin Spawning)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#C084FC")) // Purple
                } else {
                    wsCarousel.lblValue.text = "Off (Stock 4:3 Margins)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            1 -> {
                wsCarousel.lblSubtitle.text = "Expand HUD"
                wsCarousel.lblDots.text = "‹ ○●○ ›"
                if (isStock) {
                    wsCarousel.lblValue.text = "Inactive (Requires Widescreen)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#6B7280"))
                } else if (isExpandHud) {
                    wsCarousel.lblValue.text = "On (Extended HUD)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#FBBF24")) // Amber
                } else {
                    wsCarousel.lblValue.text = "Off (Black)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            else -> {
                wsCarousel.lblSubtitle.text = "Margin Style"
                wsCarousel.lblDots.text = "‹ ○○● ›"
                if (isStock) {
                    wsCarousel.lblValue.text = "Inactive (Requires Widescreen)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#6B7280"))
                } else {
                    when (marginStyle) {
                        KirbyBridge.MARGIN_FADE -> {
                            wsCarousel.lblValue.text = "Fade 90% (Smooth)"
                            wsCarousel.lblValue.setTextColor(Color.parseColor("#34D399")) // Emerald
                        }
                        KirbyBridge.MARGIN_BORDER -> {
                            wsCarousel.lblValue.text = "Border + Dim"
                            wsCarousel.lblValue.setTextColor(Color.parseColor("#60A5FA")) // Blue
                        }
                        KirbyBridge.MARGIN_MIST -> {
                            wsCarousel.lblValue.text = "Mist (Desaturated)"
                            wsCarousel.lblValue.setTextColor(Color.parseColor("#A78BFA")) // Violet
                        }
                        KirbyBridge.MARGIN_RAW -> {
                            wsCarousel.lblValue.text = "Raw (16px Edge Repeat)"
                            wsCarousel.lblValue.setTextColor(Color.parseColor("#F472B6")) // Pink
                        }
                        else -> {
                            wsCarousel.lblValue.text = "Off (Black)"
                            wsCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                        }
                    }
                }
            }
        }
    }

    private fun updateCarouselCard() {
        when (spritesCarouselPage) {
            0 -> {
                spritesCarousel.lblSubtitle.text = "Smooth Sprites"
                spritesCarousel.lblDots.text = "‹ ●○○○○ ›"
                if (isSmoothSprites) {
                    spritesCarousel.lblValue.text = "On (Edge Fade)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#22D3EE")) // Cyan
                } else {
                    spritesCarousel.lblValue.text = "Off (Hard Clip)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            1 -> {
                spritesCarousel.lblSubtitle.text = "Clean Scrolling"
                spritesCarousel.lblDots.text = "‹ ○●○○○ ›"
                if (isCleanScrolling) {
                    spritesCarousel.lblValue.text = "On (Clean Edges)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8")) // Sky Blue
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            2 -> {
                spritesCarousel.lblSubtitle.text = "Water Reflections"
                spritesCarousel.lblDots.text = "‹ ○○●○○ ›"
                if (isWaterReflections) {
                    spritesCarousel.lblValue.text = "On (Water + Scene)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8")) // Sky Blue
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            3 -> {
                spritesCarousel.lblSubtitle.text = "Water Transparency"
                spritesCarousel.lblDots.text = "‹ ○○○●○ ›"
                if (isUnderwaterTranslucency) {
                    spritesCarousel.lblValue.text = "On (Submerged)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8")) // Sky Blue
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            else -> {
                spritesCarousel.lblSubtitle.text = "Emissive Lighting"
                spritesCarousel.lblDots.text = "‹ ○○○○● ›"
                if (isEmissiveLights) {
                    spritesCarousel.lblValue.text = "On (8-Bit Glow)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#FACC15")) // Warm Gold
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
        }
    }

    private fun switchFilterCarouselPage(step: Int) {
        filterCarouselPage = (filterCarouselPage + step + 3) % 3
        updateFilterCarouselCard()
    }

    private fun toggleActiveFilterOption() {
        when (filterCarouselPage) {
            0 -> {
                isLinearFilter = !isLinearFilter
                KirbyBridge.nativeSetLinearFilter(isLinearFilter)
            }
            1 -> {
                isStereoSfx = !isStereoSfx
                KirbyBridge.nativeSetStereoSfx(isStereoSfx)
            }
            else -> {
                stereoSfxWidth = when {
                    stereoSfxWidth < 65 -> 75
                    stereoSfxWidth < 90 -> 100
                    else -> 50
                }
                KirbyBridge.nativeSetStereoSfxWidth(stereoSfxWidth)
            }
        }
        updateFilterCarouselCard()
    }

    private fun updateFilterCarouselCard() {
        when (filterCarouselPage) {
            0 -> {
                filterCarousel.card.alpha = 1.0f
                filterCarousel.lblSubtitle.text = "Texture Filtering"
                filterCarousel.lblDots.text = "‹ ●○○ ›"
                if (isLinearFilter) {
                    filterCarousel.lblValue.text = "Smooth (Linear)"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#FBBF24"))
                } else {
                    filterCarousel.lblValue.text = "Pixel Perfect (Nearest)"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#F472B6"))
                }
            }
            1 -> {
                filterCarousel.card.alpha = 1.0f
                filterCarousel.lblSubtitle.text = "Stereo SFX"
                filterCarousel.lblDots.text = "‹ ○●○ ›"
                if (isStereoSfx) {
                    filterCarousel.lblValue.text = "On (Stereo)"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#34D399"))
                } else {
                    filterCarousel.lblValue.text = "Off (Mono)"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            else -> {
                filterCarousel.card.alpha = if (isStereoSfx) 1.0f else 0.55f
                filterCarousel.lblSubtitle.text = "Stereo SFX Width"
                filterCarousel.lblDots.text = "‹ ○○● ›"
                val desc = when {
                    stereoSfxWidth <= 55 -> "${stereoSfxWidth}% (Subtle)"
                    stereoSfxWidth >= 90 -> "${stereoSfxWidth}% (Wide)"
                    else -> "${stereoSfxWidth}% (Balanced)"
                }
                if (isStereoSfx) {
                    filterCarousel.lblValue.text = desc
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#22D3EE"))
                } else {
                    filterCarousel.lblValue.text = "$desc [Mono]"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
        }
    }

    private fun selectSlot(s: Int) {
        currentSlot = s
        updateSlotButtons()
    }

    private fun refreshSlotData() {
        for (i in 1..4) {
            slotHasData[i - 1] = KirbyBridge.nativeHasSavestate(i)
        }
    }

    private fun updateSlotButtons() {
        for (i in 1..4) {
            val btn = slotButtons[i - 1]
            val hasData = slotHasData[i - 1]
            if (i == currentSlot) {
                btn.setTextColor(Color.WHITE)
                btn.background = GradientDrawable().apply {
                    setColor(Color.parseColor(if (hasData) "#9D174D" else "#EC4899"))
                    if (hasData) {
                        setStroke((1f * dp).toInt(), Color.parseColor("#F472B6"))
                    }
                    cornerRadius = 8f * dp
                }
            } else if (hasData) {
                btn.setTextColor(Color.parseColor("#F3F4F6"))
                btn.background = GradientDrawable().apply {
                    setColor(Color.parseColor("#CC0A0A0A"))
                    setStroke((1f * dp).toInt(), Color.parseColor("#44FFFFFF"))
                    cornerRadius = 8f * dp
                }
            } else {
                btn.setTextColor(Color.parseColor("#9CA3AF"))
                btn.background = GradientDrawable().apply {
                    setColor(Color.parseColor("#1FFFFFFF"))
                    cornerRadius = 8f * dp
                }
            }
        }
    }
}
