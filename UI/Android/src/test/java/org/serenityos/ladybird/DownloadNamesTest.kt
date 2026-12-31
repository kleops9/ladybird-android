package org.serenityos.ladybird

import org.junit.Assert.assertEquals
import org.junit.Test

class DownloadNamesTest {
    private fun nameFor(name: String) = Downloads.suggestedFileName("https://example.com/", "attachment; filename=\"$name\"", "")

    @Test
    fun keepsShortNames() = assertEquals("report.final.pdf", nameFor("report.final.pdf"))

    @Test
    fun keepsTheExtensionOfALongName() = assertEquals("a".repeat(116) + ".pdf", nameFor("a".repeat(200) + ".pdf"))

    @Test
    fun shortensANameWithoutAnExtension() {
        assertEquals("a".repeat(120), nameFor("a".repeat(200)))
        // What follows the last dot is too long to be one.
        assertEquals("a." + "b".repeat(118), nameFor("a." + "b".repeat(200)))
    }

    @Test
    fun doesNotCutACharacterInHalf() = assertEquals("a".repeat(115) + ".pdf", nameFor("a".repeat(115) + "🐞".repeat(20) + ".pdf"))
}
