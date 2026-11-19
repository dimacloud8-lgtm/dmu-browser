package com.dmmstudio.dmu.core

/** Split-view state: two tabs shown together, side by side or one above the other. */
enum class SplitOrientation { SideBySide, TopBottom }

data class SplitLayout(
    val orientation: SplitOrientation = SplitOrientation.SideBySide,
    val ratio: Float = 0.5f,
    val primaryId: Long = -1,
    val secondaryId: Long = -1,
) {
    companion object {
        const val MIN_RATIO = 0.2f
        const val MAX_RATIO = 0.8f
        val OFF = SplitLayout()
    }

    val active: Boolean get() = primaryId >= 0 && secondaryId >= 0 && primaryId != secondaryId

    fun open(primary: Long, secondary: Long): SplitLayout =
        if (primary == secondary || primary < 0 || secondary < 0) OFF else copy(primaryId = primary, secondaryId = secondary)

    fun withRatio(value: Float): SplitLayout = copy(ratio = value.coerceIn(MIN_RATIO, MAX_RATIO))
    fun toggleOrientation(): SplitLayout =
        copy(orientation = if (orientation == SplitOrientation.SideBySide) SplitOrientation.TopBottom else SplitOrientation.SideBySide)

    /** Exchanges the panes; the divider keeps its screen position, so the ratio mirrors. */
    fun swap(): SplitLayout = copy(primaryId = secondaryId, secondaryId = primaryId, ratio = (1f - ratio).coerceIn(MIN_RATIO, MAX_RATIO))

    /** Called when a tab is closed: the split ends, and the surviving tab stays open on its own. */
    fun onTabClosed(id: Long): SplitLayout = if (id == primaryId || id == secondaryId) OFF.copy(orientation = orientation, ratio = ratio) else this

    /** Pane to receive a link opened "in the other pane"; null when the split is not active. */
    fun otherOf(id: Long): Long? = if (!active) null else if (id == primaryId) secondaryId else if (id == secondaryId) primaryId else null
}
