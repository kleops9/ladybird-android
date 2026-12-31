/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

package org.serenityos.ladybird

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class ContentBlockingSiteTest {
    @Test
    fun keepsTheWholeHost() {
        assertEquals("www.example.com", EngineSettings.contentBlockingSiteOf("https://www.example.com/news?a=1#top"))
        assertEquals("example.com", EngineSettings.contentBlockingSiteOf("http://example.com"))
        assertEquals("a.b.example.com", EngineSettings.contentBlockingSiteOf("https://a.b.example.com:8443/"))
    }

    @Test
    fun writesTheHostAsTheEngineDoes() {
        assertEquals("www.example.com", EngineSettings.contentBlockingSiteOf("HTTPS://WWW.Example.com./"))
        assertEquals("example.com", EngineSettings.contentBlockingSiteOf("https://user:secret@example.com/@other.example"))
        assertEquals("127.0.0.1", EngineSettings.contentBlockingSiteOf("http://127.0.0.1:8080/"))
        assertEquals("[::1]", EngineSettings.contentBlockingSiteOf("http://[::1]:8080/"))
    }

    @Test
    fun hasNoSiteForOtherPages() {
        assertNull(EngineSettings.contentBlockingSiteOf("about:newtab"))
        assertNull(EngineSettings.contentBlockingSiteOf("data:text/html,https://example.com/"))
        assertNull(EngineSettings.contentBlockingSiteOf("https:///"))
    }
}
