package org.serenityos.ladybird

import java.text.BreakIterator

/**
 * What the keyboard typed last into the page's field. The page owns the text, so the keyboard's edits are replayed as
 * key presses, and this tells how many a deletion takes: the keyboard counts UTF-16 units, of which an emoji has two or
 * more, but one backspace deletes all of it.
 */
class TypedText {
    private var text = ""

    fun add(typed: String) {
        text = (text + typed).takeLast(MAX_LENGTH)
    }

    /** Forgets the text, as when the cursor may be elsewhere. */
    fun clear() {
        text = ""
    }

    /** Takes [units] UTF-16 units off the end, and returns how many backspaces do that in the page. */
    fun delete(units: Int): Int {
        val known = units.coerceIn(0, text.length)
        // Of text that isn't known, each unit is most likely a character.
        return deleteFrom(text.length - known) + (units - known).coerceAtLeast(0)
    }

    /** As [delete], but counts code points. */
    fun deleteCodePoints(codePoints: Int): Int {
        val known = codePoints.coerceIn(0, text.codePointCount(0, text.length))
        return deleteFrom(text.offsetByCodePoints(text.length, -known)) + (codePoints - known).coerceAtLeast(0)
    }

    private fun deleteFrom(start: Int): Int {
        val deleted = text.substring(start)
        text = text.substring(0, start)
        return backspacesFor(deleted)
    }

    companion object {
        /** More than a keyboard deletes at once. */
        private const val MAX_LENGTH = 1000

        /** How many backspaces delete [text]: one for an emoji, however it's made up, and else one for each code point. */
        fun backspacesFor(text: String): Int {
            val characters = BreakIterator.getCharacterInstance()
            characters.setText(text)
            var count = 0
            var start = characters.first()
            var end = characters.next()
            while (end != BreakIterator.DONE) {
                val character = text.substring(start, end)
                count += if (character.any { it.isSurrogate() || it == KEYCAP }) 1 else character.codePointCount(0, character.length)
                start = end
                end = characters.next()
            }
            return count
        }

        private const val KEYCAP = '\u20E3'
    }
}
