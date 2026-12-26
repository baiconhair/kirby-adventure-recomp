package org.nesrecomp.kirby

object KirbyBridge {
    const val BTN_A: Int = 0x80
    const val BTN_B: Int = 0x40
    const val BTN_SELECT: Int = 0x20
    const val BTN_START: Int = 0x10
    const val BTN_UP: Int = 0x08
    const val BTN_DOWN: Int = 0x04
    const val BTN_LEFT: Int = 0x02
    const val BTN_RIGHT: Int = 0x01

    const val ASPECT_STOCK: Int = 0 // 4:3 (256x240)
    const val ASPECT_16_9: Int = 1  // 16:9 (426x240)
    const val ASPECT_FIT: Int = 4   // Fit (device full screen)

    const val ZOOM_100: Int = 0 // 100% (240p)
    const val ZOOM_115: Int = 1 // 115% (208p)
    const val ZOOM_125: Int = 2 // 125% (192p)

    const val MARGIN_OFF: Int = 0    // Black margins outside world bounds
    const val MARGIN_FADE: Int = 1   // Gradual 90% dark fade
    const val MARGIN_BORDER: Int = 2 // Boundary divider + dim
    const val MARGIN_MIST: Int = 3   // Desaturate + sky tint
    const val MARGIN_RAW: Int = 4    // Raw 16px edge repeat

    @JvmStatic external fun nativeSetTouchButtons(mask: Int)
    @JvmStatic external fun nativeTriggerStartTap()
    @JvmStatic external fun nativeSetMenuPaused(paused: Boolean)
    @JvmStatic external fun nativeSetAspectMode(mode: Int)
    @JvmStatic external fun nativeGetAspectMode(): Int
    @JvmStatic external fun nativeSetZoomMode(mode: Int)
    @JvmStatic external fun nativeGetZoomMode(): Int
    @JvmStatic external fun nativeSetOverclock(enabled: Boolean)
    @JvmStatic external fun nativeGetOverclock(): Boolean
    @JvmStatic external fun nativeSetWideActors(enabled: Boolean)
    @JvmStatic external fun nativeGetWideActors(): Boolean
    @JvmStatic external fun nativeSetSmoothSprites(enabled: Boolean)
    @JvmStatic external fun nativeGetSmoothSprites(): Boolean
    @JvmStatic external fun nativeSetWaterReflections(enabled: Boolean)
    @JvmStatic external fun nativeGetWaterReflections(): Boolean
    @JvmStatic external fun nativeSetUnderwaterTranslucency(enabled: Boolean)
    @JvmStatic external fun nativeGetUnderwaterTranslucency(): Boolean
    @JvmStatic external fun nativeSetEmissiveLights(enabled: Boolean)
    @JvmStatic external fun nativeGetEmissiveLights(): Boolean
    @JvmStatic external fun nativeSetCleanScrolling(enabled: Boolean)
    @JvmStatic external fun nativeGetCleanScrolling(): Boolean
    @JvmStatic external fun nativeSetExpandHud(enabled: Boolean)
    @JvmStatic external fun nativeGetExpandHud(): Boolean
    @JvmStatic external fun nativeSetMarginStyle(style: Int)
    @JvmStatic external fun nativeGetMarginStyle(): Int
    @JvmStatic external fun nativeSetLinearFilter(enabled: Boolean)
    @JvmStatic external fun nativeGetLinearFilter(): Boolean
    @JvmStatic external fun nativeSetStereoSfx(enabled: Boolean)
    @JvmStatic external fun nativeGetStereoSfx(): Boolean
    @JvmStatic external fun nativeSetStereoSfxWidth(widthPct: Int)
    @JvmStatic external fun nativeGetStereoSfxWidth(): Int
    @JvmStatic external fun nativeSetJumpBuffer(frames: Int)
    @JvmStatic external fun nativeGetJumpBuffer(): Int
    @JvmStatic external fun nativeSetCoyoteTime(frames: Int)
    @JvmStatic external fun nativeGetCoyoteTime(): Int
    @JvmStatic external fun nativeSetHoverButton(mode: Int)
    @JvmStatic external fun nativeGetHoverButton(): Int
    @JvmStatic external fun nativeHasSavestate(slot: Int): Boolean
    @JvmStatic external fun nativeSavestate(slot: Int, isSave: Boolean): Boolean
    @JvmStatic external fun nativeCanUndoSavestate(): Boolean
    @JvmStatic external fun nativeUndoSavestate(): Boolean
    @JvmStatic external fun nativeImportSrm(srmPath: String): Boolean
    @JvmStatic external fun nativeFlushSram()
    @JvmStatic external fun nativeGetSramPath(): String?
    @JvmStatic external fun nativeVerifyRomCrc32(romPath: String): Boolean
    @JvmStatic external fun nativeRequestQuit()
}
