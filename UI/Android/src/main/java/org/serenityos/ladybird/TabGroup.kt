/**
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

package org.serenityos.ladybird

import android.content.Context

/**
 * Tabs kept together under a name and a color, as in Chrome. Tabs name the group they're in with [Tab.groupId], and
 * the tabs of a group stay next to each other in the list of tabs. A group goes away with its last tab.
 */
class TabGroup(
    val id: Long,
    var name: String,
    /** An index into [COLORS]. */
    var color: Int,
    /** A group holds tabs of one kind: normal or incognito. Incognito groups aren't saved. */
    val isIncognito: Boolean = false,
) {
    fun colorValue(context: Context) = context.getColor(COLORS[color.mod(COLORS.size)])

    /** The group's name, or how many tabs it has if it has none. */
    fun displayName(context: Context, tabCount: Int): String =
        name.ifBlank { context.resources.getQuantityString(R.plurals.open_tabs, tabCount, tabCount) }

    companion object {
        /** Chrome's tab group colors, lighter in the dark theme. */
        val COLORS = intArrayOf(
            R.color.group_grey, R.color.group_blue, R.color.group_red, R.color.group_yellow, R.color.group_green,
            R.color.group_pink, R.color.group_purple, R.color.group_cyan, R.color.group_orange,
        )
        val COLOR_NAMES = intArrayOf(
            R.string.group_color_grey, R.string.group_color_blue, R.string.group_color_red, R.string.group_color_yellow,
            R.string.group_color_green, R.string.group_color_pink, R.string.group_color_purple, R.string.group_color_cyan,
            R.string.group_color_orange,
        )
    }
}
