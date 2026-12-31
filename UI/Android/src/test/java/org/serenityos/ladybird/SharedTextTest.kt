/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

package org.serenityos.ladybird

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class SharedTextTest {
    @Test
    fun keepsTheBracketsOfTheAddress() {
        assertEquals("https://en.wikipedia.org/wiki/Mercury_(planet)", SharedText.linkIn("https://en.wikipedia.org/wiki/Mercury_(planet)"))
        assertEquals("https://en.wikipedia.org/wiki/Mercury_(planet)", SharedText.linkIn("Read https://en.wikipedia.org/wiki/Mercury_(planet)."))
        assertEquals("https://example.com/a[1]", SharedText.linkIn("https://example.com/a[1]!"))
    }

    @Test
    fun leavesOutWhatIsAroundTheAddress() {
        assertEquals("https://example.com/a", SharedText.linkIn("A page (https://example.com/a), and more"))
        assertEquals("https://en.wikipedia.org/wiki/Mercury_(planet)", SharedText.linkIn("(see https://en.wikipedia.org/wiki/Mercury_(planet))."))
        assertEquals("https://example.com/", SharedText.linkIn("\"https://example.com/\"?!"))
        assertEquals("HTTP://example.com", SharedText.linkIn("[HTTP://example.com]"))
    }

    @Test
    fun findsNoAddressInOtherText() {
        assertNull(SharedText.linkIn("example.com (a site)"))
        assertNull(SharedText.linkIn("https:// "))
    }
}
