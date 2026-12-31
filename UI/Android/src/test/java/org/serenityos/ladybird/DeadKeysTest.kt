package org.serenityos.ladybird

import org.junit.Assert.assertEquals
import org.junit.Test

class DeadKeysTest {
    private val keys = DeadKeys { accent, character -> if (accent == '´'.code && character == 'e'.code) 'é'.code else 0 }

    private fun type(vararg characters: Int) = characters.flatMap { keys.type(it) }.joinToString("") { String(Character.toChars(it)) }

    @Test
    fun typesNothingUntilTheCharacterAfterTheAccent() {
        assertEquals("", type(ACUTE))
        assertEquals("é", type('e'.code))
        assertEquals("e", type('e'.code))
    }

    @Test
    fun keepsTheAccentWhileShiftGoesDown() = assertEquals("é", type(ACUTE, 0, 'e'.code))

    @Test
    fun typesBothIfTheyDontGoTogether() = assertEquals("´xe", type(ACUTE, 'x'.code, 'e'.code))

    @Test
    fun typesTheAccentItself() {
        assertEquals("´", type(ACUTE, ' '.code))
        assertEquals("´e", type(ACUTE, ACUTE, 'e'.code))
        assertEquals("`é", type(GRAVE, ACUTE, 'e'.code))
    }

    @Test
    fun forgetsTheAccent() {
        keys.type(ACUTE)
        keys.reset()
        assertEquals("e", type('e'.code))
    }

    private companion object {
        // As KeyEvent.getUnicodeChar() marks dead keys.
        const val ACUTE = Int.MIN_VALUE or 0xB4
        const val GRAVE = Int.MIN_VALUE or 0x60
    }
}
