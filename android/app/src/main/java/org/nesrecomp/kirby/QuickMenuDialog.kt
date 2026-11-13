package org.nesrecomp.kirby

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
    private var isWideActors = KirbyBridge.nativeGetWideActors()
    private var isSmoothSprites = KirbyBridge.nativeGetSmoothSprites()
    private var isCleanScrolling = KirbyBridge.nativeGetCleanScrolling()
    private var spritesCarouselPage = 0 // 0 = Smooth Sprites, 1 = Clean Scrolling
    private var isLinearFilter = KirbyBridge.nativeGetLinearFilter()
    private var currentSlot = 1
    private var shouldUnpauseOnDismiss = true

    private val dp = context.resources.displayMetrics.density

    // UI References
    private lateinit var lblAspect: TextView
    private lateinit var btnZoom: LinearLayout
    private lateinit var lblZoom: TextView
    private lateinit var lblOverclock: TextView
    private lateinit var btnWideActors: LinearLayout
    private lateinit var lblWideActors: TextView
    private lateinit var lblCarouselSubtitle: TextView
    private lateinit var lblCarouselDots: TextView
    private lateinit var lblCarouselValue: TextView
    private lateinit var lblLinearFilter: TextView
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
        super.onDetachedFromWindow()
        if (shouldUnpauseOnDismiss) {
            KirbyBridge.nativeSetMenuPaused(false)
        }
    }

    override fun dismiss() {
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
            text = "Menu Rápido — Kirby Recomp"
            textSize = 13.5f
            typeface = Typeface.DEFAULT_BOLD
            setTextColor(Color.WHITE)
        }
        val sub = TextView(context).apply {
            text = "Motor C e Áudio pausados enquanto aberto"
            textSize = 10.5f
            setTextColor(Color.parseColor("#9CA3AF"))
        }
        titleCol.addView(title)
        titleCol.addView(sub)
        header.addView(titleCol)

        val btnClose = Button(context).apply {
            text = "Voltar ao Jogo"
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

        // 1. (0, 0) Formato de Tela
        val btnAspect = createOptionCard("Formato de Tela") {
            cycleAspect()
        }
        lblAspect = TextView(context).apply {
            textSize = 11.5f
            typeface = Typeface.DEFAULT_BOLD
        }
        updateAspectLabel()
        btnAspect.addView(lblAspect)
        grid.addView(btnAspect, createGridParam(0, 0))

        // 2. (0, 1) Zoom da Câmera
        btnZoom = createOptionCard("Zoom da Câmera") {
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

        // 3. (1, 0) Modo No-Slowdown
        val btnOverclock = createOptionCard("Modo No-Slowdown") {
            isOverclock = !isOverclock
            KirbyBridge.nativeSetOverclock(isOverclock)
            updateOverclockLabel()
        }
        lblOverclock = TextView(context).apply {
            textSize = 11.5f
            typeface = Typeface.DEFAULT_BOLD
        }
        updateOverclockLabel()
        btnOverclock.addView(lblOverclock)
        grid.addView(btnOverclock, createGridParam(1, 0))

        // 4. (1, 1) Wide Actors
        btnWideActors = createOptionCard("Wide Actors") {
            if (aspectMode != KirbyBridge.ASPECT_STOCK) {
                isWideActors = !isWideActors
                KirbyBridge.nativeSetWideActors(isWideActors)
                updateWideActorsLabel()
            }
        }
        lblWideActors = TextView(context).apply {
            textSize = 11.5f
            typeface = Typeface.DEFAULT_BOLD
        }
        updateWideActorsLabel()
        btnWideActors.addView(lblWideActors)
        grid.addView(btnWideActors, createGridParam(1, 1))

        // 5. (2, 0) Smooth Sprites / Clean Scrolling Card Carousel
        val btnCarousel = createEnhancementCarouselCard()
        grid.addView(btnCarousel, createGridParam(2, 0))

        // 6. (2, 1) Filtro de Textura
        val btnFilter = createOptionCard("Filtro de Textura") {
            isLinearFilter = !isLinearFilter
            KirbyBridge.nativeSetLinearFilter(isLinearFilter)
            updateFilterLabel()
        }
        lblLinearFilter = TextView(context).apply {
            textSize = 11.5f
            typeface = Typeface.DEFAULT_BOLD
        }
        updateFilterLabel()
        btnFilter.addView(lblLinearFilter)
        grid.addView(btnFilter, createGridParam(2, 1))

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
            text = "Opacidade Touch:"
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
        updateSlotButtons()
        saveRow.addView(slotGroup)

        // Spacer
        saveRow.addView(View(context).apply {
            layoutParams = LinearLayout.LayoutParams((8f * dp).toInt(), 0)
        })

        // Save Button
        val btnSave = createActionButton("💾 Salvar", Color.parseColor("#F472B6"), Color.parseColor("#33F472B6")) {
            KirbyBridge.nativeSavestate(currentSlot, true)
            onToastRequested("Estado salvo no Slot $currentSlot!")
            dismiss()
        }
        saveRow.addView(btnSave)

        // Load Button
        val btnLoad = createActionButton("📂 Carregar", Color.parseColor("#38BDF8"), Color.parseColor("#3338BDF8")) {
            KirbyBridge.nativeSavestate(currentSlot, false)
            onToastRequested("Estado carregado do Slot $currentSlot!")
            dismiss()
        }
        saveRow.addView(btnLoad)

        // Export SRM Button (keep engine paused until SAF completes)
        val btnExportSrm = createActionButton("⬆️ Exportar .SRM", Color.parseColor("#FBBF24"), Color.parseColor("#33FBBF24")) {
            shouldUnpauseOnDismiss = false
            dismiss()
            onExportSrmRequested()
        }
        saveRow.addView(btnExportSrm)

        // Import SRM Button (keep engine paused until SAF completes)
        val btnImportSrm = createActionButton("⬇️ Importar .SRM", Color.parseColor("#34D399"), Color.parseColor("#3334D399")) {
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

    private fun createEnhancementCarouselCard(): LinearLayout {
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

        lblCarouselSubtitle = TextView(context).apply {
            textSize = 9.5f
            setTextColor(Color.parseColor("#9CA3AF"))
            layoutParams = LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f)
        }
        topRow.addView(lblCarouselSubtitle)

        lblCarouselDots = TextView(context).apply {
            textSize = 9.5f
            setTextColor(Color.parseColor("#9CA3AF"))
            setPadding((6f * dp).toInt(), 0, (2f * dp).toInt(), 0)
            isClickable = true
            isFocusable = true
            setOnClickListener { switchCarouselPage() }
        }
        topRow.addView(lblCarouselDots)
        card.addView(topRow)

        lblCarouselValue = TextView(context).apply {
            textSize = 11.5f
            typeface = Typeface.DEFAULT_BOLD
        }
        card.addView(lblCarouselValue)

        val gestureDetector = GestureDetector(context, object : GestureDetector.SimpleOnGestureListener() {
            override fun onDown(e: MotionEvent): Boolean = true

            override fun onSingleTapUp(e: MotionEvent): Boolean {
                toggleActiveCarouselOption()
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
                    switchCarouselPage()
                    return true
                }
                return false
            }
        })

        card.setOnTouchListener { _, ev -> gestureDetector.onTouchEvent(ev) }
        card.setOnClickListener { toggleActiveCarouselOption() }
        updateCarouselCard()
        return card
    }

    private fun switchCarouselPage() {
        spritesCarouselPage = (spritesCarouselPage + 1) % 2
        updateCarouselCard()
    }

    private fun toggleActiveCarouselOption() {
        if (spritesCarouselPage == 0) {
            isSmoothSprites = !isSmoothSprites
            KirbyBridge.nativeSetSmoothSprites(isSmoothSprites)
        } else {
            isCleanScrolling = !isCleanScrolling
            KirbyBridge.nativeSetCleanScrolling(isCleanScrolling)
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
        updateWideActorsLabel()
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
            lblZoom.text = "Inativo (Requer Widescreen)"
            lblZoom.setTextColor(Color.parseColor("#6B7280"))
            btnZoom.alpha = 0.5f
        } else {
            btnZoom.alpha = 1.0f
            when (zoomMode) {
                KirbyBridge.ZOOM_115 -> {
                    lblZoom.text = "Moderado (115%)"
                    lblZoom.setTextColor(Color.parseColor("#34D399")) // Emerald
                }
                KirbyBridge.ZOOM_125 -> {
                    lblZoom.text = "Próximo (125%)"
                    lblZoom.setTextColor(Color.parseColor("#F472B6")) // Pink
                }
                else -> {
                    lblZoom.text = "Original (100%)"
                    lblZoom.setTextColor(Color.parseColor("#9CA3AF")) // Gray
                }
            }
        }
    }

    private fun updateAspectLabel() {
        when (aspectMode) {
            KirbyBridge.ASPECT_FIT -> {
                lblAspect.text = "Fit (Tela Cheia)"
                lblAspect.setTextColor(Color.parseColor("#F472B6"))
            }
            KirbyBridge.ASPECT_16_9 -> {
                lblAspect.text = "16:9 Fixo (426x240)"
                lblAspect.setTextColor(Color.parseColor("#38BDF8"))
            }
            else -> {
                lblAspect.text = "4:3 Original NES"
                lblAspect.setTextColor(Color.parseColor("#FBBF24"))
            }
        }
    }

    private fun updateOverclockLabel() {
        if (isOverclock) {
            lblOverclock.text = "Ativo (60 FPS No-Lag)"
            lblOverclock.setTextColor(Color.parseColor("#34D399")) // Emerald
        } else {
            lblOverclock.text = "Desativado (NES Stock)"
            lblOverclock.setTextColor(Color.parseColor("#9CA3AF"))
        }
    }

    private fun updateWideActorsLabel() {
        if (aspectMode == KirbyBridge.ASPECT_STOCK) {
            lblWideActors.text = "Inativo (Requer Widescreen)"
            lblWideActors.setTextColor(Color.parseColor("#6B7280"))
            btnWideActors.alpha = 0.5f
        } else {
            btnWideActors.alpha = 1.0f
            if (isWideActors) {
                lblWideActors.text = "Ativo (Spawning Margens)"
                lblWideActors.setTextColor(Color.parseColor("#C084FC")) // Purple
            } else {
                lblWideActors.text = "Desativado (Margens Stock)"
                lblWideActors.setTextColor(Color.parseColor("#9CA3AF"))
            }
        }
    }

    private fun updateCarouselCard() {
        if (spritesCarouselPage == 0) {
            lblCarouselSubtitle.text = "Smooth Sprites"
            lblCarouselDots.text = "‹ ●○ ›"
            if (isSmoothSprites) {
                lblCarouselValue.text = "Ativo (Fade Bordas)"
                lblCarouselValue.setTextColor(Color.parseColor("#22D3EE")) // Cyan
            } else {
                lblCarouselValue.text = "Desativado (Corte Seco)"
                lblCarouselValue.setTextColor(Color.parseColor("#9CA3AF"))
            }
        } else {
            lblCarouselSubtitle.text = "Clean Scrolling"
            lblCarouselDots.text = "‹ ○● ›"
            if (isCleanScrolling) {
                lblCarouselValue.text = "Ativo (Sem Artefatos)"
                lblCarouselValue.setTextColor(Color.parseColor("#38BDF8")) // Sky Blue
            } else {
                lblCarouselValue.text = "Desativado (NES Stock)"
                lblCarouselValue.setTextColor(Color.parseColor("#9CA3AF"))
            }
        }
    }

    private fun updateFilterLabel() {
        if (isLinearFilter) {
            lblLinearFilter.text = "Suave (Linear)"
            lblLinearFilter.setTextColor(Color.parseColor("#FBBF24"))
        } else {
            lblLinearFilter.text = "Pixel Perfect (Nearest)"
            lblLinearFilter.setTextColor(Color.parseColor("#F472B6"))
        }
    }

    private fun selectSlot(s: Int) {
        currentSlot = s
        updateSlotButtons()
    }

    private fun updateSlotButtons() {
        for (i in 1..4) {
            val btn = slotButtons[i - 1]
            if (i == currentSlot) {
                btn.setTextColor(Color.WHITE)
                btn.background = GradientDrawable().apply {
                    setColor(Color.parseColor("#EC4899"))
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
