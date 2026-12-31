package org.serenityos.ladybird

import android.view.KeyCharacterMap

/**
 * The dead keys of hardware keyboards, such as the accents of French and Spanish ones. A dead key types nothing by
 * itself, but goes on the character typed after it: ´ and e make é.
 */
class DeadKeys(private val combine: (accent: Int, character: Int) -> Int = KeyCharacterMap::getDeadChar) {
    /** The accent that waits for its character, or 0. */
    private var accent = 0

    /**
     * What a key that goes down types, given its [android.view.KeyEvent.getUnicodeChar]. That's nothing for a dead key,
     * and two characters where an accent doesn't go on the character after it.
     */
    fun type(unicode: Int): List<Int> {
        // Shift and its kin type nothing, and are held to type the character after the accent.
        if (unicode == 0)
            return emptyList()
        val before = accent
        accent = 0
        if (isDead(unicode)) {
            val next = unicode and KeyCharacterMap.COMBINING_ACCENT_MASK
            // Pressed twice, a dead key types its accent.
            if (before == next)
                return listOf(before)
            accent = next
            return listOfNotNull(before.takeIf { it != 0 })
        }
        if (before == 0)
            return listOf(unicode)
        if (unicode == ' '.code)
            return listOf(before)
        val combined = combine(before, unicode)
        return if (combined != 0) listOf(combined) else listOf(before, unicode)
    }

    /** Forgets the accent, as when the user goes elsewhere. */
    fun reset() {
        accent = 0
    }

    companion object {
        fun isDead(unicode: Int) = unicode and KeyCharacterMap.COMBINING_ACCENT != 0
    }
}
