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

    // Display carousel (4 pages): Aspect Ratio / CRT Aspect Ratio / Crop Overscan (224p) / Color Palette
    private var aspectMode = KirbyBridge.nativeGetAspectMode()
    private var isCrtAspect = KirbyBridge.nativeGetCrtAspect()
    private var isOverscanCrop = KirbyBridge.nativeGetOverscanCrop()
    private var colorPalette = KirbyBridge.nativeGetPalette()
    private var displayCarouselPage = 0

    // Camera & Borders carousel (3 pages): Camera Zoom / Side Borders / Border Intensity
    private var zoomMode = KirbyBridge.nativeGetZoomMode()
    private var pillarboxBorder = KirbyBridge.nativeGetPillarboxBorder()
    private var borderIntensity = KirbyBridge.nativeGetBorderIntensity()
    private var cameraCarouselPage = 0

    // Gameplay carousel (5 pages): No-Slowdown Mode / Jump Buffer / Coyote Time / Hover Button / Keep Ability on Hit
    private var isOverclock = KirbyBridge.nativeGetOverclock()
    private var jumpBufferFrames = KirbyBridge.nativeGetJumpBuffer()
    private var coyoteTimeFrames = KirbyBridge.nativeGetCoyoteTime()
    private var hoverButtonMode = KirbyBridge.nativeGetHoverButton()
    private var keepAbilityOnHitMode = KirbyBridge.nativeGetKeepAbilityOnHit()
    private var gameplayCarouselPage = 0

    // Widescreen Extras carousel (3 pages): Wide Actors / Expand HUD / Margin Style
    private var isWideActors = KirbyBridge.nativeGetWideActors()
    private var isExpandHud = KirbyBridge.nativeGetExpandHud()
    private var marginStyle = KirbyBridge.nativeGetMarginStyle()
    private var widescreenCarouselPage = 0

    // Visual Enhancements carousel (12 pages): Smooth Sprites / Clean Scrolling / Water Reflections /
    //   Underwater Transparency / Emissive Lighting / Wind & Currents / Bubbles & Caustics /
    //   Outdoor Snowfall / Ice Aurora & Shimmer / Starfield Twinkle / Kirby Ability Colors /
    //   Animated Gravity Stars (7-5)
    private var isSmoothSprites = KirbyBridge.nativeGetSmoothSprites()
    private var isCleanScrolling = KirbyBridge.nativeGetCleanScrolling()
    private var isWaterReflections = KirbyBridge.nativeGetWaterReflections()
    private var isUnderwaterTranslucency = KirbyBridge.nativeGetUnderwaterTranslucency()
    private var isEmissiveLights = KirbyBridge.nativeGetEmissiveLights()
    private var isEnvWindCurrents = KirbyBridge.nativeGetEnvWindCurrents()
    private var isEnvWaterCaustics = KirbyBridge.nativeGetEnvWaterCaustics()
    private var isEnvSnowfall = KirbyBridge.nativeGetEnvSnowfall()
    private var isEnvIceAurora = KirbyBridge.nativeGetEnvIceAurora()
    private var isEnvStarfield = KirbyBridge.nativeGetEnvStarfield()
    private var abilityColorsMode = KirbyBridge.nativeGetAbilityColors()
    private var isAnimatedStars = KirbyBridge.nativeGetAnimatedStars()
    private var spritesCarouselPage = 0

    // Scaling & Audio carousel (5 pages): Texture Filtering / Integer Scaling / Master Volume /
    //   Spatial Stereo SFX / Stereo SFX Width
    private var isLinearFilter = KirbyBridge.nativeGetLinearFilter()
    private var isIntegerScale = KirbyBridge.nativeGetIntegerScale()
    private var masterVolume = KirbyBridge.nativeGetVolume()
    private var isStereoSfx = KirbyBridge.nativeGetStereoSfx()
    private var stereoSfxWidth = KirbyBridge.nativeGetStereoSfxWidth()
    private var filterCarouselPage = 0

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
    private lateinit var displayCarousel: CarouselViews
    private lateinit var cameraCarousel: CarouselViews
    private lateinit var gameplayCarousel: CarouselViews
    private lateinit var wsCarousel: CarouselViews
    private lateinit var spritesCarousel: CarouselViews
    private lateinit var filterCarousel: CarouselViews
    private lateinit var lblHint: TextView
    private lateinit var lblOpacityVal: TextView
    private val slotButtons = mutableListOf<Button>()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        requestWindowFeature(Window.FEATURE_NO_TITLE)
        window?.setBackgroundDrawableResource(android.R.color.transparent)

        KirbyBridge.nativeSetMenuPaused(true)

        val scrollHost = ScrollView(context).apply {
            isVerticalScrollBarEnabled = false
            overScrollMode = View.OVER_SCROLL_NEVER
            addView(createCardView())
        }
        setContentView(scrollHost)

        val maxW = (context.resources.displayMetrics.widthPixels * 0.94f).toInt()
        window?.setLayout(minOf((560f * dp).toInt(), maxW), ViewGroup.LayoutParams.WRAP_CONTENT)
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

    private fun buildDots(activeIdx: Int, count: Int): String {
        if (count > 7) return "‹ ${activeIdx + 1}/$count ›"
        val sb = StringBuilder(count + 4)
        sb.append("‹ ")
        for (i in 0 until count) {
            sb.append(if (i == activeIdx) '●' else '○')
        }
        sb.append(" ›")
        return sb.toString()
    }

    private fun setHint(text: String, isWarning: Boolean = false) {
        if (!::lblHint.isInitialized) return
        lblHint.text = text
        lblHint.setTextColor(Color.parseColor(if (isWarning) "#FBBF24" else "#9CA3AF"))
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
            setPadding(0, (6f * dp).toInt(), 0, (4f * dp).toInt())
        }

        // 1. (0, 0) Display Carousel (Aspect Ratio / CRT Aspect Ratio / Crop Overscan / Color Palette)
        displayCarousel = createCarouselCard(
            onSwitchPage = { step -> switchDisplayCarouselPage(step) },
            onActivate = { toggleActiveDisplayOption() }
        )
        updateDisplayCarouselCard()
        grid.addView(displayCarousel.card, createGridParam(0, 0))

        // 2. (0, 1) Camera & Borders Carousel (Camera Zoom / Side Borders / Border Intensity)
        cameraCarousel = createCarouselCard(
            onSwitchPage = { step -> switchCameraCarouselPage(step) },
            onActivate = { toggleActiveCameraOption() }
        )
        updateCameraCarouselCard()
        grid.addView(cameraCarousel.card, createGridParam(0, 1))

        // 3. (1, 0) Gameplay Carousel (No-Slowdown Mode / Jump Buffer / Coyote Time / Hover Button)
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

        // 5. (2, 0) Visual Enhancements Carousel (Smooth Sprites / Clean Scrolling / Reflections /
        //    Water Transparency / Emissive Lighting / Wind & Currents / Bubbles & Caustics /
        //    Outdoor Snowfall / Ice Aurora & Shimmer / Starfield Twinkle / Kirby Ability Colors /
        //    Animated Gravity Stars 7-5)
        spritesCarousel = createCarouselCard(
            onSwitchPage = { step -> switchCarouselPage(step) },
            onActivate = { toggleActiveCarouselOption() }
        )
        updateCarouselCard()
        grid.addView(spritesCarousel.card, createGridParam(2, 0))

        // 6. (2, 1) Scaling & Audio Carousel (Texture Filtering / Integer Scaling / Master Volume /
        //    Spatial Stereo SFX / Stereo SFX Width)
        filterCarousel = createCarouselCard(
            onSwitchPage = { step -> switchFilterCarouselPage(step) },
            onActivate = { toggleActiveFilterOption() }
        )
        updateFilterCarouselCard()
        grid.addView(filterCarousel.card, createGridParam(2, 1))

        root.addView(grid)

        // ==================== LIVE DESCRIPTION / DISABLED-REASON HINT ====================
        lblHint = TextView(context).apply {
            text = "Swipe cards or tap ‹ › to browse options."
            textSize = 10f
            setTextColor(Color.parseColor("#9CA3AF"))
            maxLines = 2
            val padH = (6f * dp).toInt()
            val padV = (2f * dp).toInt()
            setPadding(padH, padV, padH, (5f * dp).toInt())
        }
        root.addView(lblHint)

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
                setMargins(m, (1f * dp).toInt(), m, (6f * dp).toInt())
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
            maxLines = 1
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
            maxLines = 1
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

    // ==================== 1. DISPLAY CAROUSEL ====================

    private fun switchDisplayCarouselPage(step: Int) {
        displayCarouselPage = (displayCarouselPage + step + 4) % 4
        updateDisplayCarouselCard()
        showDisplayCarouselHint()
    }

    private fun showDisplayCarouselHint() {
        when (displayCarouselPage) {
            0 -> setHint("Expand view to 16:9, 21:9, or Fit Screen while keeping original gameplay intact.")
            1 -> setHint("Applies 4:3 CRT TV pixel proportions in both Original and Widescreen modes.")
            2 -> setHint("Hides top/bottom 8px (224p) on 240p screens (Original, menus, or Zoom 100%).")
            else -> setHint("NES color palette: Default (Raw), Bright (Nestopia 2C02), or Warm (CRT FBX).")
        }
    }

    private fun toggleActiveDisplayOption() {
        when (displayCarouselPage) {
            0 -> {
                aspectMode = when (aspectMode) {
                    KirbyBridge.ASPECT_FIT -> KirbyBridge.ASPECT_16_9
                    KirbyBridge.ASPECT_16_9 -> KirbyBridge.ASPECT_21_9
                    KirbyBridge.ASPECT_21_9 -> KirbyBridge.ASPECT_STOCK
                    else -> KirbyBridge.ASPECT_FIT
                }
                KirbyBridge.nativeSetAspectMode(aspectMode)
                if (aspectMode == KirbyBridge.ASPECT_STOCK) {
                    isWideActors = false
                    KirbyBridge.nativeSetWideActors(false)
                }
                updateCameraCarouselCard()
                updateWidescreenCarouselCard()
            }
            1 -> {
                isCrtAspect = !isCrtAspect
                KirbyBridge.nativeSetCrtAspect(isCrtAspect)
            }
            2 -> {
                isOverscanCrop = !isOverscanCrop
                KirbyBridge.nativeSetOverscanCrop(isOverscanCrop)
            }
            else -> {
                colorPalette = (colorPalette + 1) % 3
                KirbyBridge.nativeSetPalette(colorPalette)
            }
        }
        updateDisplayCarouselCard()
        showDisplayCarouselHint()
    }

    private fun updateDisplayCarouselCard() {
        displayCarousel.card.alpha = 1.0f
        displayCarousel.lblDots.text = buildDots(displayCarouselPage, 4)
        when (displayCarouselPage) {
            0 -> {
                displayCarousel.lblSubtitle.text = "Aspect Ratio"
                when (aspectMode) {
                    KirbyBridge.ASPECT_FIT -> {
                        displayCarousel.lblValue.text = "Fit (Full Screen)"
                        displayCarousel.lblValue.setTextColor(Color.parseColor("#F472B6"))
                    }
                    KirbyBridge.ASPECT_16_9 -> {
                        displayCarousel.lblValue.text = "16:9 Widescreen"
                        displayCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8"))
                    }
                    KirbyBridge.ASPECT_21_9 -> {
                        displayCarousel.lblValue.text = "21:9 Ultrawide"
                        displayCarousel.lblValue.setTextColor(Color.parseColor("#A78BFA"))
                    }
                    3 -> {
                        displayCarousel.lblValue.text = "32:9 Superwide"
                        displayCarousel.lblValue.setTextColor(Color.parseColor("#A78BFA"))
                    }
                    else -> {
                        displayCarousel.lblValue.text = "4:3 Original"
                        displayCarousel.lblValue.setTextColor(Color.parseColor("#FBBF24"))
                    }
                }
            }
            1 -> {
                displayCarousel.lblSubtitle.text = "CRT Aspect Ratio"
                if (isCrtAspect) {
                    displayCarousel.lblValue.text = "On (4:3 TV Proportions)"
                    displayCarousel.lblValue.setTextColor(Color.parseColor("#34D399"))
                } else {
                    displayCarousel.lblValue.text = "Off (Pixel-Perfect)"
                    displayCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            2 -> {
                displayCarousel.lblSubtitle.text = "Crop Overscan (224p)"
                if (isOverscanCrop) {
                    displayCarousel.lblValue.text = "On (224p CRT Overscan)"
                    displayCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8"))
                } else {
                    displayCarousel.lblValue.text = "Off (240p Full)"
                    displayCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            else -> {
                displayCarousel.lblSubtitle.text = "Color Palette"
                when (colorPalette) {
                    KirbyBridge.PALETTE_2C02 -> {
                        displayCarousel.lblValue.text = "Bright (Nestopia)"
                        displayCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8"))
                    }
                    KirbyBridge.PALETTE_FBX -> {
                        displayCarousel.lblValue.text = "Warm (CRT)"
                        displayCarousel.lblValue.setTextColor(Color.parseColor("#FBBF24"))
                    }
                    else -> {
                        displayCarousel.lblValue.text = "Default (Raw)"
                        displayCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                    }
                }
            }
        }
    }

    // ==================== 2. CAMERA & BORDERS CAROUSEL ====================

    private fun switchCameraCarouselPage(step: Int) {
        cameraCarouselPage = (cameraCarouselPage + step + 3) % 3
        updateCameraCarouselCard()
        showCameraCarouselHint()
    }

    private fun showCameraCarouselHint() {
        when (cameraCarouselPage) {
            0 -> {
                if (aspectMode == KirbyBridge.ASPECT_STOCK) {
                    setHint("Camera Zoom requires Widescreen (switch Aspect Ratio from 4:3 Original).", true)
                } else {
                    setHint("Vertical gameplay zoom in widescreen (100% = 240p, 115% = 208p, 125% = 192p).")
                }
            }
            1 -> setHint("Fills lateral black bars (e.g. 4:3 or 16:9 on wider screens) procedurally.")
            else -> {
                if (pillarboxBorder == KirbyBridge.PILLARBOX_OFF) {
                    setHint("Border Intensity requires Side Borders (select Blur, Color Match, or Bezel).", true)
                } else {
                    setHint("Brightness and prominence of procedural side borders (0-100%).")
                }
            }
        }
    }

    private fun nextPercentPreset(current: Int): Int {
        return when {
            current < 25 -> 25
            current < 50 -> 50
            current < 75 -> 75
            current < 100 -> 100
            else -> 0
        }
    }

    private fun toggleActiveCameraOption() {
        when (cameraCarouselPage) {
            0 -> {
                if (aspectMode == KirbyBridge.ASPECT_STOCK) {
                    setHint("Camera Zoom requires Widescreen (switch Aspect Ratio from 4:3 Original).", true)
                    return
                }
                zoomMode = when (zoomMode) {
                    KirbyBridge.ZOOM_115 -> KirbyBridge.ZOOM_125
                    KirbyBridge.ZOOM_125 -> KirbyBridge.ZOOM_100
                    else -> KirbyBridge.ZOOM_115
                }
                KirbyBridge.nativeSetZoomMode(zoomMode)
            }
            1 -> {
                pillarboxBorder = (pillarboxBorder + 1) % 4
                KirbyBridge.nativeSetPillarboxBorder(pillarboxBorder)
            }
            else -> {
                if (pillarboxBorder == KirbyBridge.PILLARBOX_OFF) {
                    setHint("Border Intensity requires Side Borders (select Blur, Color Match, or Bezel).", true)
                    return
                }
                borderIntensity = nextPercentPreset(borderIntensity)
                KirbyBridge.nativeSetBorderIntensity(borderIntensity)
            }
        }
        updateCameraCarouselCard()
        showCameraCarouselHint()
    }

    private fun updateCameraCarouselCard() {
        cameraCarousel.lblDots.text = buildDots(cameraCarouselPage, 3)
        when (cameraCarouselPage) {
            0 -> {
                cameraCarousel.lblSubtitle.text = "Camera Zoom"
                if (aspectMode == KirbyBridge.ASPECT_STOCK) {
                    cameraCarousel.card.alpha = 0.5f
                    cameraCarousel.lblValue.text = "Inactive (Requires Widescreen)"
                    cameraCarousel.lblValue.setTextColor(Color.parseColor("#6B7280"))
                } else {
                    cameraCarousel.card.alpha = 1.0f
                    when (zoomMode) {
                        KirbyBridge.ZOOM_115 -> {
                            cameraCarousel.lblValue.text = "Medium (115%)"
                            cameraCarousel.lblValue.setTextColor(Color.parseColor("#34D399"))
                        }
                        KirbyBridge.ZOOM_125 -> {
                            cameraCarousel.lblValue.text = "Close (125%)"
                            cameraCarousel.lblValue.setTextColor(Color.parseColor("#F472B6"))
                        }
                        else -> {
                            cameraCarousel.lblValue.text = "Stock (100%)"
                            cameraCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                        }
                    }
                }
            }
            1 -> {
                cameraCarousel.card.alpha = 1.0f
                cameraCarousel.lblSubtitle.text = "Side Borders"
                when (pillarboxBorder) {
                    KirbyBridge.PILLARBOX_BLUR -> {
                        cameraCarousel.lblValue.text = "Ambient Blur"
                        cameraCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8"))
                    }
                    KirbyBridge.PILLARBOX_GRADIENT -> {
                        cameraCarousel.lblValue.text = "Color Match"
                        cameraCarousel.lblValue.setTextColor(Color.parseColor("#C084FC"))
                    }
                    KirbyBridge.PILLARBOX_BEZEL -> {
                        cameraCarousel.lblValue.text = "CRT Bezel"
                        cameraCarousel.lblValue.setTextColor(Color.parseColor("#FBBF24"))
                    }
                    else -> {
                        cameraCarousel.lblValue.text = "Off (Black)"
                        cameraCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                    }
                }
            }
            else -> {
                cameraCarousel.lblSubtitle.text = "Border Intensity"
                if (pillarboxBorder == KirbyBridge.PILLARBOX_OFF) {
                    cameraCarousel.card.alpha = 0.5f
                    cameraCarousel.lblValue.text = "Inactive (Side Borders Off)"
                    cameraCarousel.lblValue.setTextColor(Color.parseColor("#6B7280"))
                } else {
                    cameraCarousel.card.alpha = 1.0f
                    cameraCarousel.lblValue.text = "${borderIntensity}%"
                    cameraCarousel.lblValue.setTextColor(Color.parseColor("#22D3EE"))
                }
            }
        }
    }

    // ==================== 3. GAMEPLAY CAROUSEL ====================

    private fun switchGameplayCarouselPage(step: Int) {
        gameplayCarouselPage = (gameplayCarouselPage + step + 5) % 5
        updateGameplayCarouselCard()
        showGameplayCarouselHint()
    }

    private fun showGameplayCarouselHint() {
        when (gameplayCarouselPage) {
            0 -> setHint("Removes original NES slowdown without altering audio pitch or timing.")
            1 -> setHint("Remembers an A press before landing (0 = off / original NES, 6 recommended).")
            2 -> setHint("Grace window to jump after stepping off a ledge (0 = off / original NES, 6 recommended).")
            3 -> setHint("Hover trigger: Up Only (NES), Jump + Up (Both), or Jump Only (mid-air A).")
            else -> setHint("Keep copy ability on damage: Off (NES), Modern (escalating chance), or Always (never lose).")
        }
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
                lbl.text = "6 frames (Recommended)"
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
            3 -> {
                hoverButtonMode = (hoverButtonMode + 1) % 3
                KirbyBridge.nativeSetHoverButton(hoverButtonMode)
            }
            else -> {
                keepAbilityOnHitMode = (keepAbilityOnHitMode + 1) % 3
                KirbyBridge.nativeSetKeepAbilityOnHit(keepAbilityOnHitMode)
            }
        }
        updateGameplayCarouselCard()
        showGameplayCarouselHint()
    }

    private fun updateGameplayCarouselCard() {
        gameplayCarousel.lblDots.text = buildDots(gameplayCarouselPage, 5)
        when (gameplayCarouselPage) {
            0 -> {
                gameplayCarousel.lblSubtitle.text = "No-Slowdown Mode"
                if (isOverclock) {
                    gameplayCarousel.lblValue.text = "On (60 FPS No-Lag)"
                    gameplayCarousel.lblValue.setTextColor(Color.parseColor("#34D399"))
                } else {
                    gameplayCarousel.lblValue.text = "Off (Stock NES)"
                    gameplayCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            1 -> {
                gameplayCarousel.lblSubtitle.text = "Jump Buffer"
                applyAssistFrameLabel(gameplayCarousel.lblValue, jumpBufferFrames)
            }
            2 -> {
                gameplayCarousel.lblSubtitle.text = "Coyote Time"
                applyAssistFrameLabel(gameplayCarousel.lblValue, coyoteTimeFrames)
            }
            3 -> {
                gameplayCarousel.lblSubtitle.text = "Hover Button"
                when (hoverButtonMode) {
                    KirbyBridge.HOVER_BOTH -> {
                        gameplayCarousel.lblValue.text = "Jump + Up (Both)"
                        gameplayCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8"))
                    }
                    KirbyBridge.HOVER_JUMP -> {
                        gameplayCarousel.lblValue.text = "Jump Only (A)"
                        gameplayCarousel.lblValue.setTextColor(Color.parseColor("#34D399"))
                    }
                    else -> {
                        gameplayCarousel.lblValue.text = "Up Only (NES)"
                        gameplayCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                    }
                }
            }
            else -> {
                gameplayCarousel.lblSubtitle.text = "Keep Ability on Hit"
                when (keepAbilityOnHitMode) {
                    KirbyBridge.KEEP_ABILITY_MODERN -> {
                        gameplayCarousel.lblValue.text = "Modern (Chance)"
                        gameplayCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8"))
                    }
                    KirbyBridge.KEEP_ABILITY_ALWAYS -> {
                        gameplayCarousel.lblValue.text = "Always (Never Lose)"
                        gameplayCarousel.lblValue.setTextColor(Color.parseColor("#34D399"))
                    }
                    else -> {
                        gameplayCarousel.lblValue.text = "Off (Original NES)"
                        gameplayCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                    }
                }
            }
        }
    }

    // ==================== 4. WIDESCREEN EXTRAS CAROUSEL ====================

    private fun switchWidescreenCarouselPage(step: Int) {
        widescreenCarouselPage = (widescreenCarouselPage + step + 3) % 3
        updateWidescreenCarouselCard()
        showWidescreenCarouselHint()
    }

    private fun showWidescreenCarouselHint() {
        if (aspectMode == KirbyBridge.ASPECT_STOCK) {
            val name = when (widescreenCarouselPage) {
                0 -> "Wide Actors"
                1 -> "Expand HUD"
                else -> "Margin Style"
            }
            setHint("$name requires Widescreen (switch Aspect Ratio from 4:3 Original).", true)
            return
        }
        when (widescreenCarouselPage) {
            0 -> setHint("Lets enemies and objects appear in extra widescreen margins (paused in demo).")
            1 -> setHint("Extends the bottom HUD border across widescreen side margins.")
            else -> setHint("How widescreen fills empty space past a stage's start or end.")
        }
    }

    private fun toggleActiveWidescreenOption() {
        if (aspectMode == KirbyBridge.ASPECT_STOCK) {
            showWidescreenCarouselHint()
            return
        }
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
        showWidescreenCarouselHint()
    }

    private fun updateWidescreenCarouselCard() {
        val isStock = (aspectMode == KirbyBridge.ASPECT_STOCK)
        wsCarousel.card.alpha = if (isStock) 0.5f else 1.0f
        wsCarousel.lblDots.text = buildDots(widescreenCarouselPage, 3)

        when (widescreenCarouselPage) {
            0 -> {
                wsCarousel.lblSubtitle.text = "Wide Actors"
                if (isStock) {
                    wsCarousel.lblValue.text = "Inactive (Requires Widescreen)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#6B7280"))
                } else if (isWideActors) {
                    wsCarousel.lblValue.text = "On (Margin Spawning)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#C084FC"))
                } else {
                    wsCarousel.lblValue.text = "Off (Original)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            1 -> {
                wsCarousel.lblSubtitle.text = "Expand HUD"
                if (isStock) {
                    wsCarousel.lblValue.text = "Inactive (Requires Widescreen)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#6B7280"))
                } else if (isExpandHud) {
                    wsCarousel.lblValue.text = "On (Extended HUD)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#FBBF24"))
                } else {
                    wsCarousel.lblValue.text = "Off (Black)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            else -> {
                wsCarousel.lblSubtitle.text = "Margin Style"
                if (isStock) {
                    wsCarousel.lblValue.text = "Inactive (Requires Widescreen)"
                    wsCarousel.lblValue.setTextColor(Color.parseColor("#6B7280"))
                } else {
                    when (marginStyle) {
                        KirbyBridge.MARGIN_FADE -> {
                            wsCarousel.lblValue.text = "Fade 90% (Smooth)"
                            wsCarousel.lblValue.setTextColor(Color.parseColor("#34D399"))
                        }
                        KirbyBridge.MARGIN_BORDER -> {
                            wsCarousel.lblValue.text = "Border + Dim"
                            wsCarousel.lblValue.setTextColor(Color.parseColor("#60A5FA"))
                        }
                        KirbyBridge.MARGIN_MIST -> {
                            wsCarousel.lblValue.text = "Mist (Desaturated)"
                            wsCarousel.lblValue.setTextColor(Color.parseColor("#A78BFA"))
                        }
                        KirbyBridge.MARGIN_RAW -> {
                            wsCarousel.lblValue.text = "Raw (Edge Repeat)"
                            wsCarousel.lblValue.setTextColor(Color.parseColor("#F472B6"))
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

    // ==================== 5. VISUAL ENHANCEMENTS CAROUSEL ====================

    private fun switchCarouselPage(step: Int) {
        spritesCarouselPage = (spritesCarouselPage + step + 12) % 12
        updateCarouselCard()
        showCarouselHint()
    }

    private fun showCarouselHint() {
        when (spritesCarouselPage) {
            0 -> setHint("Smoothly fades characters and objects in and out at screen edges.")
            1 -> setHint("Reduces flickering edges during horizontal scrolling without changing gameplay.")
            2 -> setHint("Adds real-time planar reflections on water surfaces.")
            3 -> setHint("Blends Kirby and enemies softly beneath translucent water tiles.")
            4 -> setHint("Adds subtle 8-bit dithered glow around luminous abilities, stars, and lamps.")
            5 -> setHint("Directional air streaks and underwater currents driven by stage physics.")
            6 -> setHint("Rising micro-bubbles and soft light caustics inside submerged water.")
            7 -> setHint("Gentle pixel snowfall over transparent sky in outdoor winter stages.")
            8 -> setHint("Upper-sky aurora shimmer and crystal glints in ice caverns.")
            9 -> setHint("Parallax twinkling stars in night, space, and Fountain of Dreams skies.")
            10 -> setHint("Recolors Kirby uniquely per Copy Ability without changing gameplay or enemies.")
            else -> setHint("Animates gravity-current star columns in Rainbow Resort Stage 5 (7-5).")
        }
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
            4 -> {
                isEmissiveLights = !isEmissiveLights
                KirbyBridge.nativeSetEmissiveLights(isEmissiveLights)
            }
            5 -> {
                isEnvWindCurrents = !isEnvWindCurrents
                KirbyBridge.nativeSetEnvWindCurrents(isEnvWindCurrents)
            }
            6 -> {
                isEnvWaterCaustics = !isEnvWaterCaustics
                KirbyBridge.nativeSetEnvWaterCaustics(isEnvWaterCaustics)
            }
            7 -> {
                isEnvSnowfall = !isEnvSnowfall
                KirbyBridge.nativeSetEnvSnowfall(isEnvSnowfall)
            }
            8 -> {
                isEnvIceAurora = !isEnvIceAurora
                KirbyBridge.nativeSetEnvIceAurora(isEnvIceAurora)
            }
            9 -> {
                isEnvStarfield = !isEnvStarfield
                KirbyBridge.nativeSetEnvStarfield(isEnvStarfield)
            }
            10 -> {
                abilityColorsMode = (abilityColorsMode + 1) % 3
                KirbyBridge.nativeSetAbilityColors(abilityColorsMode)
            }
            else -> {
                isAnimatedStars = !isAnimatedStars
                KirbyBridge.nativeSetAnimatedStars(isAnimatedStars)
            }
        }
        updateCarouselCard()
        showCarouselHint()
    }

    private fun updateCarouselCard() {
        spritesCarousel.lblDots.text = buildDots(spritesCarouselPage, 12)
        when (spritesCarouselPage) {
            0 -> {
                spritesCarousel.lblSubtitle.text = "Smooth Sprites"
                if (isSmoothSprites) {
                    spritesCarousel.lblValue.text = "On (Edge Fade)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#22D3EE"))
                } else {
                    spritesCarousel.lblValue.text = "Off (Hard Clip)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            1 -> {
                spritesCarousel.lblSubtitle.text = "Clean Scrolling"
                if (isCleanScrolling) {
                    spritesCarousel.lblValue.text = "On (Clean Edges)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8"))
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            2 -> {
                spritesCarousel.lblSubtitle.text = "Water Reflections"
                if (isWaterReflections) {
                    spritesCarousel.lblValue.text = "On (Water + Scene)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8"))
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            3 -> {
                spritesCarousel.lblSubtitle.text = "Water Transparency"
                if (isUnderwaterTranslucency) {
                    spritesCarousel.lblValue.text = "On (Submerged)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8"))
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            4 -> {
                spritesCarousel.lblSubtitle.text = "Emissive Lighting"
                if (isEmissiveLights) {
                    spritesCarousel.lblValue.text = "On (8-Bit Glow)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#FACC15"))
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            5 -> {
                spritesCarousel.lblSubtitle.text = "Wind & Currents"
                if (isEnvWindCurrents) {
                    spritesCarousel.lblValue.text = "On (Air & Water)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#7DD3FC"))
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            6 -> {
                spritesCarousel.lblSubtitle.text = "Bubbles & Caustics"
                if (isEnvWaterCaustics) {
                    spritesCarousel.lblValue.text = "On (Underwater)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8"))
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            7 -> {
                spritesCarousel.lblSubtitle.text = "Outdoor Snowfall"
                if (isEnvSnowfall) {
                    spritesCarousel.lblValue.text = "On (Winter Skies)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#E0F2FE"))
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            8 -> {
                spritesCarousel.lblSubtitle.text = "Ice Aurora & Shimmer"
                if (isEnvIceAurora) {
                    spritesCarousel.lblValue.text = "On (Ice Caverns)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#A78BFA"))
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            9 -> {
                spritesCarousel.lblSubtitle.text = "Starfield Twinkle"
                if (isEnvStarfield) {
                    spritesCarousel.lblValue.text = "On (Night Skies)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#FDE047"))
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            10 -> {
                spritesCarousel.lblSubtitle.text = "Kirby Ability Colors"
                when (abilityColorsMode) {
                    KirbyBridge.ABILITY_COLORS_NES -> {
                        spritesCarousel.lblValue.text = "NES Palette"
                        spritesCarousel.lblValue.setTextColor(Color.parseColor("#F472B6"))
                    }
                    KirbyBridge.ABILITY_COLORS_RGB -> {
                        spritesCarousel.lblValue.text = "Expanded RGB"
                        spritesCarousel.lblValue.setTextColor(Color.parseColor("#34D399"))
                    }
                    else -> {
                        spritesCarousel.lblValue.text = "Off (Stock NES)"
                        spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                    }
                }
            }
            else -> {
                spritesCarousel.lblSubtitle.text = "Gravity Stars (7-5)"
                if (isAnimatedStars) {
                    spritesCarousel.lblValue.text = "On (Animated 7-5)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#FBBF24"))
                } else {
                    spritesCarousel.lblValue.text = "Off (Stock NES)"
                    spritesCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
        }
    }

    // ==================== 6. SCALING & AUDIO CAROUSEL ====================

    private fun switchFilterCarouselPage(step: Int) {
        filterCarouselPage = (filterCarouselPage + step + 5) % 5
        updateFilterCarouselCard()
        showFilterCarouselHint()
    }

    private fun showFilterCarouselHint() {
        when (filterCarouselPage) {
            0 -> setHint("Nearest keeps crisp sharp pixels; Linear softens pixels (best with CRT Aspect).")
            1 -> setHint("Snaps output to whole-pixel multiples (Off fills full screen height).")
            2 -> setHint("Master audio volume for NES APU (0-100%, hardware 14 kHz filter always active).")
            3 -> setHint("Pans sound effects left or right based on where they happen on screen.")
            else -> {
                if (!isStereoSfx) {
                    setHint("Stereo SFX Width requires Spatial Stereo SFX to be On.", true)
                } else {
                    setHint("Controls stereo panning separation intensity for directional SFX.")
                }
            }
        }
    }

    private fun toggleActiveFilterOption() {
        when (filterCarouselPage) {
            0 -> {
                isLinearFilter = !isLinearFilter
                KirbyBridge.nativeSetLinearFilter(isLinearFilter)
            }
            1 -> {
                isIntegerScale = !isIntegerScale
                KirbyBridge.nativeSetIntegerScale(isIntegerScale)
            }
            2 -> {
                masterVolume = nextPercentPreset(masterVolume)
                KirbyBridge.nativeSetVolume(masterVolume)
            }
            3 -> {
                isStereoSfx = !isStereoSfx
                KirbyBridge.nativeSetStereoSfx(isStereoSfx)
            }
            else -> {
                if (!isStereoSfx) {
                    setHint("Stereo SFX Width requires Spatial Stereo SFX to be On.", true)
                    return
                }
                stereoSfxWidth = when {
                    stereoSfxWidth < 65 -> 75
                    stereoSfxWidth < 90 -> 100
                    else -> 50
                }
                KirbyBridge.nativeSetStereoSfxWidth(stereoSfxWidth)
            }
        }
        updateFilterCarouselCard()
        showFilterCarouselHint()
    }

    private fun updateFilterCarouselCard() {
        filterCarousel.lblDots.text = buildDots(filterCarouselPage, 5)
        when (filterCarouselPage) {
            0 -> {
                filterCarousel.card.alpha = 1.0f
                filterCarousel.lblSubtitle.text = "Texture Filtering"
                if (isLinearFilter) {
                    filterCarousel.lblValue.text = "Smooth (Linear)"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#FBBF24"))
                } else {
                    filterCarousel.lblValue.text = "Sharp (Nearest)"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#F472B6"))
                }
            }
            1 -> {
                filterCarousel.card.alpha = 1.0f
                filterCarousel.lblSubtitle.text = "Integer Scaling"
                if (isIntegerScale) {
                    filterCarousel.lblValue.text = "On (Whole Pixels)"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#34D399"))
                } else {
                    filterCarousel.lblValue.text = "Off (Fill Screen)"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            2 -> {
                filterCarousel.card.alpha = 1.0f
                filterCarousel.lblSubtitle.text = "Master Volume"
                if (masterVolume <= 0) {
                    filterCarousel.lblValue.text = "0% (Muted)"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                } else {
                    filterCarousel.lblValue.text = "${masterVolume}%"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#38BDF8"))
                }
            }
            3 -> {
                filterCarousel.card.alpha = 1.0f
                filterCarousel.lblSubtitle.text = "Spatial Stereo SFX"
                if (isStereoSfx) {
                    filterCarousel.lblValue.text = "On (Stereo)"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#34D399"))
                } else {
                    filterCarousel.lblValue.text = "Off (Mono)"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#9CA3AF"))
                }
            }
            else -> {
                filterCarousel.lblSubtitle.text = "Stereo SFX Width"
                if (!isStereoSfx) {
                    filterCarousel.card.alpha = 0.5f
                    filterCarousel.lblValue.text = "Inactive (Stereo SFX Off)"
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#6B7280"))
                } else {
                    filterCarousel.card.alpha = 1.0f
                    val desc = when {
                        stereoSfxWidth <= 55 -> "${stereoSfxWidth}% (Subtle)"
                        stereoSfxWidth >= 90 -> "${stereoSfxWidth}% (Wide)"
                        else -> "${stereoSfxWidth}% (Balanced)"
                    }
                    filterCarousel.lblValue.text = desc
                    filterCarousel.lblValue.setTextColor(Color.parseColor("#22D3EE"))
                }
            }
        }
    }

    // ==================== SAVESTATE SLOTS ====================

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
