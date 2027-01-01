package org.serenityos.ladybird

import org.junit.Assert.assertEquals
import org.junit.Test

class TypedTextTest {
    private fun typed(text: String) = TypedText().apply { add(text) }

    @Test
    fun deletesAnEmojiWithOneBackspace() {
        val typed = typed("a🐞")
        assertEquals(1, typed.delete(2))
        assertEquals(1, typed.delete(1))
    }

    @Test
    fun deletesAnEmojiOfSeveralWithOneBackspace() {
        val family = "👨‍👩‍👧"
        assertEquals(1, typed("a$family").delete(family.length))
        assertEquals(1, typed("a👍🏽").delete(4))
    }

    @Test
    fun deletesEachLetter() {
        assertEquals(3, typed("abc🐞").run { delete(2); delete(3) })
        // The page takes the accent off first.
        assertEquals(2, typed("e\u0301").delete(2))
    }

    @Test
    fun countsUnitsOfTextThatItDoesNotKnow() {
        assertEquals(3, TypedText().delete(3))
        assertEquals(3, typed("🐞").delete(4))
        assertEquals(2, typed("🐞").apply { clear() }.delete(2))
        assertEquals(0, typed("a").delete(0))
    }

    @Test
    fun countsCodePoints() {
        assertEquals(1, typed("a🐞").deleteCodePoints(1))
        assertEquals(2, typed("a🐞").deleteCodePoints(2))
        assertEquals(3, typed("🐞").deleteCodePoints(3))
    }
}
