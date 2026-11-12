package org.nesrecomp.kirby

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.hardware.input.InputManager
import android.net.Uri
import android.os.Bundle
import android.view.Gravity
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.widget.*
import org.libsdl.app.SDLActivity
import java.io.File
import java.io.FileOutputStream

class KirbyActivity : SDLActivity() {

    companion object {
        private const val REQ_OPEN_ROM = 1001
        private const val REQ_EXPORT_SRM = 1002
        private const val REQ_IMPORT_SRM = 1003
    }

    private lateinit var touchOverlay: TouchOverlayView
    private var quickMenuDialog: QuickMenuDialog? = null
    private var romPickerView: View? = null

    private var inputManager: InputManager? = null
    private var inputDeviceListener: InputManager.InputDeviceListener? = null

    private val romFile: File
        get() = File(filesDir, "kirby.nes")

    override fun getLibraries(): Array<String> {
        return arrayOf("SDL2", "main")
    }

    override fun getMainFunction(): String {
        return "SDL_main"
    }

    override fun getArguments(): Array<String> {
        return arrayOf(romFile.absolutePath)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        // Setup InputDeviceListener with cleanup reference
        inputManager = getSystemService(Context.INPUT_SERVICE) as? InputManager
        inputDeviceListener = object : InputManager.InputDeviceListener {
            override fun onInputDeviceAdded(deviceId: Int) { checkGamepadConnected() }
            override fun onInputDeviceRemoved(deviceId: Int) { checkGamepadConnected() }
            override fun onInputDeviceChanged(deviceId: Int) { checkGamepadConnected() }
        }
        inputDeviceListener?.let { inputManager?.registerInputDeviceListener(it, null) }

        val prefs = getSharedPreferences("kirby_prefs", Context.MODE_PRIVATE)
        val savedOpacity = prefs.getFloat("touch_base_opacity", 0.55f)

        // Setup Touch Overlay
        touchOverlay = TouchOverlayView(this).apply {
            layoutParams = ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT
            )
            baseOpacity = savedOpacity
            onOpenQuickMenu = { showQuickMenu() }
        }
        mLayout.addView(touchOverlay)
        checkGamepadConnected()

        // First launch ROM check
        if (!romFile.exists() || !KirbyBridge.nativeVerifyRomCrc32(romFile.absolutePath)) {
            showRomPickerScreen()
        }
    }

    override fun onDestroy() {
        KirbyBridge.nativeRequestQuit()
        inputDeviceListener?.let { inputManager?.unregisterInputDeviceListener(it) }
        inputDeviceListener = null
        super.onDestroy()
    }

    private fun checkGamepadConnected() {
        var hasPad = false
        val deviceIds = InputDevice.getDeviceIds()
        for (id in deviceIds) {
            val dev = InputDevice.getDevice(id) ?: continue
            val sources = dev.sources
            if ((sources and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
                (sources and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) {
                hasPad = true
                break
            }
        }
        touchOverlay.isGamepadActive = hasPad
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        val src = event.source
        if ((src and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
            (src and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK ||
            (src and InputDevice.SOURCE_KEYBOARD) == InputDevice.SOURCE_KEYBOARD) {
            touchOverlay.notifyGamepadEvent()
        }

        if (event.keyCode == KeyEvent.KEYCODE_BACK && event.action == KeyEvent.ACTION_UP) {
            if (romPickerView != null) {
                finish()
                return true
            }
            toggleQuickMenu()
            return true
        }
        return super.dispatchKeyEvent(event)
    }

    override fun dispatchGenericMotionEvent(ev: MotionEvent): Boolean {
        val src = ev.source
        if ((src and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK ||
            (src and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD) {
            val lx = kotlin.math.abs(ev.getAxisValue(MotionEvent.AXIS_X))
            val ly = kotlin.math.abs(ev.getAxisValue(MotionEvent.AXIS_Y))
            val hatX = kotlin.math.abs(ev.getAxisValue(MotionEvent.AXIS_HAT_X))
            val hatY = kotlin.math.abs(ev.getAxisValue(MotionEvent.AXIS_HAT_Y))
            // Only trigger gamepad mode if movement exceeds deadzone (avoids stick drift false-positives)
            if (lx > 0.2f || ly > 0.2f || hatX > 0.2f || hatY > 0.2f) {
                touchOverlay.notifyGamepadEvent()
            }
        }
        return super.dispatchGenericMotionEvent(ev)
    }

    private fun toggleQuickMenu() {
        if (romPickerView != null) return
        if (quickMenuDialog?.isShowing == true) {
            quickMenuDialog?.dismiss()
        } else {
            showQuickMenu()
        }
    }

    private fun showQuickMenu() {
        if (romPickerView != null || quickMenuDialog?.isShowing == true) return
        quickMenuDialog = QuickMenuDialog(
            context = this,
            overlayView = touchOverlay,
            onExportSrmRequested = {
                val intent = Intent(Intent.ACTION_CREATE_DOCUMENT).apply {
                    addCategory(Intent.CATEGORY_OPENABLE)
                    type = "application/octet-stream"
                    putExtra(Intent.EXTRA_TITLE, "kirbys_adventure_usa.srm")
                }
                startActivityForResult(intent, REQ_EXPORT_SRM)
            },
            onImportSrmRequested = {
                val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                    addCategory(Intent.CATEGORY_OPENABLE)
                    type = "*/*"
                }
                startActivityForResult(intent, REQ_IMPORT_SRM)
            },
            onToastRequested = { msg ->
                Toast.makeText(this, msg, Toast.LENGTH_SHORT).show()
            }
        )
        quickMenuDialog?.show()
    }

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        when (requestCode) {
            REQ_OPEN_ROM -> {
                val uri = data?.data
                if (resultCode == Activity.RESULT_OK && uri != null) {
                    handlePickedRomUri(uri)
                }
            }
            REQ_EXPORT_SRM -> {
                val uri = data?.data
                try {
                    if (resultCode == Activity.RESULT_OK && uri != null) {
                        handleExportSrmUri(uri)
                    }
                } finally {
                    // Resume engine after SAF export completes or cancels
                    KirbyBridge.nativeSetMenuPaused(false)
                }
            }
            REQ_IMPORT_SRM -> {
                val uri = data?.data
                try {
                    if (resultCode == Activity.RESULT_OK && uri != null) {
                        handleImportSrmUri(uri)
                    }
                } finally {
                    // Resume engine after SAF import completes or cancels
                    KirbyBridge.nativeSetMenuPaused(false)
                }
            }
        }
    }

    private fun showRomPickerScreen() {
        val dp = resources.displayMetrics.density
        val root = FrameLayout(this).apply {
            setBackgroundColor(Color.parseColor("#F0050508")) // AMOLED blur backdrop
            layoutParams = ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT
            )
            isClickable = true
            isFocusable = true
        }

        val card = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            val pad = (20f * dp).toInt()
            setPadding(pad, pad, pad, pad)
            background = GradientDrawable().apply {
                setColor(Color.parseColor("#EE171717"))
                cornerRadius = 24f * dp
                setStroke((1.5f * dp).toInt(), Color.parseColor("#33FFFFFF"))
            }
            layoutParams = FrameLayout.LayoutParams(
                (440f * dp).toInt(),
                ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.CENTER
            )
        }

        val icon = TextView(this).apply {
            text = "⭐"
            textSize = 28f
            gravity = Gravity.CENTER
            val sz = (52f * dp).toInt()
            layoutParams = LinearLayout.LayoutParams(sz, sz).apply {
                setMargins(0, 0, 0, (12f * dp).toInt())
            }
            background = GradientDrawable().apply {
                setColor(Color.parseColor("#33F472B6"))
                cornerRadius = 16f * dp
                setStroke((1f * dp).toInt(), Color.parseColor("#80F472B6"))
            }
        }
        card.addView(icon)

        val title = TextView(this).apply {
            text = "Bem-vindo ao Kirby's Adventure Recomp"
            textSize = 15f
            typeface = Typeface.DEFAULT_BOLD
            setTextColor(Color.WHITE)
            gravity = Gravity.CENTER
        }
        card.addView(title)

        val desc = TextView(this).apply {
            text = "Esta versão executa o código 6502 recompilado nativamente em ARM64. Para iniciar, selecione sua cópia legal da ROM Kirby's Adventure (USA).nes."
            textSize = 11f
            setTextColor(Color.parseColor("#D1D5DB"))
            gravity = Gravity.CENTER
            val padTop = (8f * dp).toInt()
            setPadding(0, padTop, 0, padTop)
        }
        card.addView(desc)

        val infoBox = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            val p = (10f * dp).toInt()
            setPadding(p, p, p, p)
            background = GradientDrawable().apply {
                setColor(Color.parseColor("#33000000"))
                cornerRadius = 12f * dp
                setStroke((1f * dp).toInt(), Color.parseColor("#1FFFFFFF"))
            }
            layoutParams = LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT
            ).apply {
                setMargins(0, (6f * dp).toInt(), 0, (14f * dp).toInt())
            }
        }
        infoBox.addView(TextView(this).apply {
            text = "• Formato esperado: iNES (.nes) PRG0 / PRG1"
            textSize = 10.5f
            setTextColor(Color.parseColor("#F472B6"))
        })
        infoBox.addView(TextView(this).apply {
            text = "• CRC32 verificado: 0xD7794AFC"
            textSize = 10.5f
            setTextColor(Color.parseColor("#34D399"))
        })
        infoBox.addView(TextView(this).apply {
            text = "• Armazenamento: Copiado p/ pasta interna privada após 1º uso"
            textSize = 10.5f
            setTextColor(Color.parseColor("#38BDF8"))
        })
        card.addView(infoBox)

        val btnPick = Button(this).apply {
            text = "📁 Selecionar arquivo .NES (Android SAF)"
            textSize = 12f
            typeface = Typeface.DEFAULT_BOLD
            setTextColor(Color.WHITE)
            isAllCaps = false
            minWidth = 0
            minimumWidth = 0
            minHeight = 0
            minimumHeight = 0
            background = GradientDrawable().apply {
                setColor(Color.parseColor("#DB2777")) // Pink 600
                cornerRadius = 14f * dp
            }
            val padH = (16f * dp).toInt()
            val padV = (10f * dp).toInt()
            setPadding(padH, padV, padH, padV)
            layoutParams = LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT
            )
            setOnClickListener {
                val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                    addCategory(Intent.CATEGORY_OPENABLE)
                    type = "*/*"
                }
                startActivityForResult(intent, REQ_OPEN_ROM)
            }
        }
        card.addView(btnPick)

        root.addView(card)
        romPickerView = root
        mLayout.addView(root)
    }

    private fun handlePickedRomUri(uri: Uri) {
        val temp = File(cacheDir, "rom_temp.nes")
        try {
            contentResolver.openInputStream(uri)?.use { input ->
                FileOutputStream(temp).use { output ->
                    input.copyTo(output)
                }
            }
            if (KirbyBridge.nativeVerifyRomCrc32(temp.absolutePath)) {
                // Atomic rename on same filesystem to avoid incomplete reads
                if (romFile.exists()) romFile.delete()
                val moved = temp.renameTo(romFile)
                if (!moved) {
                    temp.copyTo(romFile, overwrite = true)
                    temp.delete()
                }
                romPickerView?.let { mLayout.removeView(it) }
                romPickerView = null
                Toast.makeText(this, "ROM validada com sucesso! Iniciando jogo...", Toast.LENGTH_SHORT).show()
            } else {
                Toast.makeText(this, "CRC32 inválido! Selecione a ROM 'Kirby's Adventure (USA).nes' (CRC32 0xD7794AFC)", Toast.LENGTH_LONG).show()
                temp.delete()
            }
        } catch (e: Exception) {
            Toast.makeText(this, "Erro ao ler arquivo da ROM: ${e.message}", Toast.LENGTH_LONG).show()
            temp.delete()
        }
    }

    private fun handleExportSrmUri(uri: Uri) {
        KirbyBridge.nativeFlushSram()
        val sramPath = KirbyBridge.nativeGetSramPath()
        val sramFile = if (!sramPath.isNullOrEmpty()) File(sramPath) else File(filesDir, "saves/kirbys_adventure_usa.srm")
        if (!sramFile.exists()) {
            Toast.makeText(this, "Nenhum arquivo .SRM encontrado para exportar.", Toast.LENGTH_SHORT).show()
            return
        }
        try {
            contentResolver.openOutputStream(uri)?.use { out ->
                sramFile.inputStream().use { inp ->
                    inp.copyTo(out)
                }
            }
            Toast.makeText(this, "Save .SRM exportado com sucesso!", Toast.LENGTH_SHORT).show()
        } catch (e: Exception) {
            Toast.makeText(this, "Falha ao exportar SRM: ${e.message}", Toast.LENGTH_SHORT).show()
        }
    }

    private fun handleImportSrmUri(uri: Uri) {
        val temp = File(cacheDir, "imported.srm")
        try {
            contentResolver.openInputStream(uri)?.use { inp ->
                FileOutputStream(temp).use { out ->
                    inp.copyTo(out)
                }
            }
            if (temp.length() != 8192L) {
                Toast.makeText(this, "Arquivo inválido! O arquivo .SRM do Kirby deve conter exatamente 8192 bytes.", Toast.LENGTH_LONG).show()
                return
            }
            if (KirbyBridge.nativeImportSrm(temp.absolutePath)) {
                Toast.makeText(this, "Save .SRM importado com sucesso! Reiniciando sessão...", Toast.LENGTH_SHORT).show()
            } else {
                Toast.makeText(this, "Falha ao importar Save .SRM.", Toast.LENGTH_SHORT).show()
            }
        } catch (e: Exception) {
            Toast.makeText(this, "Erro ao importar SRM: ${e.message}", Toast.LENGTH_SHORT).show()
        } finally {
            temp.delete()
        }
    }

    override fun onPause() {
        super.onPause()
        KirbyBridge.nativeFlushSram()
    }
}
