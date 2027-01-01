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

    const val ASPECT_STOCK: Int = 0 // 4:3 Original (256x240)
    const val ASPECT_16_9: Int = 1  // 16:9 Widescreen (426x240)
    const val ASPECT_21_9: Int = 2  // 21:9 Ultrawide (560x240)
    const val ASPECT_FIT: Int = 4   // Fit (device full screen)

    const val ZOOM_100: Int = 0 // 100% (240p)
    const val ZOOM_115: Int = 1 // 115% (208p)
    const val ZOOM_125: Int = 2 // 125% (192p)

    const val PALETTE_RAW: Int = 0  // Default (Stock NES)
    const val PALETTE_2C02: Int = 1 // Bright (Nestopia)
    const val PALETTE_FBX: Int = 2  // Warm (CRT)

    const val PILLARBOX_OFF: Int = 0      // Off (Black bars)
    const val PILLARBOX_BLUR: Int = 1     // Ambient Blur
    const val PILLARBOX_GRADIENT: Int = 2 // Color Match
    const val PILLARBOX_BEZEL: Int = 3    // CRT Bezel

    const val ABILITY_COLORS_OFF: Int = 0 // Off (Stock NES)
    const val ABILITY_COLORS_NES: Int = 1 // NES Palette
    const val ABILITY_COLORS_RGB: Int = 2 // Expanded RGB

    const val MARGIN_OFF: Int = 0    // Black margins outside world bounds
    const val MARGIN_FADE: Int = 1   // Gradual 90% dark fade
    const val MARGIN_BORDER: Int = 2 // Boundary divider + dim
    const val MARGIN_MIST: Int = 3   // Desaturate + sky tint
    const val MARGIN_RAW: Int = 4    // Raw 16px edge repeat

    const val HOVER_UP: Int = 0   // Up Only (NES)
    const val HOVER_BOTH: Int = 1 // Jump + Up (Both)
    const val HOVER_JUMP: Int = 2 // Jump Only (A)

    const val KEEP_ABILITY_OFF: Int = 0    // Off (Original NES)
    const val KEEP_ABILITY_MODERN: Int = 1 // Modern (Chance)
    const val KEEP_ABILITY_ALWAYS: Int = 2 // Always (Never Lose)

    @JvmStatic external fun nativeSetTouchButtons(mask: Int)
    @JvmStatic external fun nativeTriggerStartTap()
    @JvmStatic external fun nativeSetMenuPaused(paused: Boolean)
    @JvmStatic external fun nativeSetAspectMode(mode: Int)
    @JvmStatic external fun nativeGetAspectMode(): Int
    @JvmStatic external fun nativeSetZoomMode(mode: Int)
    @JvmStatic external fun nativeGetZoomMode(): Int
    @JvmStatic external fun nativeSetCrtAspect(enabled: Boolean)
    @JvmStatic external fun nativeGetCrtAspect(): Boolean
    @JvmStatic external fun nativeSetOverscanCrop(enabled: Boolean)
    @JvmStatic external fun nativeGetOverscanCrop(): Boolean
    @JvmStatic external fun nativeSetPalette(kind: Int)
    @JvmStatic external fun nativeGetPalette(): Int
    @JvmStatic external fun nativeSetPillarboxBorder(style: Int)
    @JvmStatic external fun nativeGetPillarboxBorder(): Int
    @JvmStatic external fun nativeSetBorderIntensity(pct: Int)
    @JvmStatic external fun nativeGetBorderIntensity(): Int
    @JvmStatic external fun nativeSetIntegerScale(enabled: Boolean)
    @JvmStatic external fun nativeGetIntegerScale(): Boolean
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
    @JvmStatic external fun nativeSetEnvWindCurrents(enabled: Boolean)
    @JvmStatic external fun nativeGetEnvWindCurrents(): Boolean
    @JvmStatic external fun nativeSetEnvWaterCaustics(enabled: Boolean)
    @JvmStatic external fun nativeGetEnvWaterCaustics(): Boolean
    @JvmStatic external fun nativeSetEnvSnowfall(enabled: Boolean)
    @JvmStatic external fun nativeGetEnvSnowfall(): Boolean
    @JvmStatic external fun nativeSetEnvIceAurora(enabled: Boolean)
    @JvmStatic external fun nativeGetEnvIceAurora(): Boolean
    @JvmStatic external fun nativeSetEnvStarfield(enabled: Boolean)
    @JvmStatic external fun nativeGetEnvStarfield(): Boolean
    @JvmStatic external fun nativeSetAbilityColors(mode: Int)
    @JvmStatic external fun nativeGetAbilityColors(): Int
    @JvmStatic external fun nativeSetAnimatedStars(enabled: Boolean)
    @JvmStatic external fun nativeGetAnimatedStars(): Boolean
    @JvmStatic external fun nativeSetCleanScrolling(enabled: Boolean)
    @JvmStatic external fun nativeGetCleanScrolling(): Boolean
    @JvmStatic external fun nativeSetExpandHud(enabled: Boolean)
    @JvmStatic external fun nativeGetExpandHud(): Boolean
    @JvmStatic external fun nativeSetMarginStyle(style: Int)
    @JvmStatic external fun nativeGetMarginStyle(): Int
    @JvmStatic external fun nativeSetLinearFilter(enabled: Boolean)
    @JvmStatic external fun nativeGetLinearFilter(): Boolean
    @JvmStatic external fun nativeSetVolume(volumePct: Int)
    @JvmStatic external fun nativeGetVolume(): Int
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
    @JvmStatic external fun nativeSetKeepAbilityOnHit(mode: Int)
    @JvmStatic external fun nativeGetKeepAbilityOnHit(): Int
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
