/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

package org.serenityos.ladybird

/** Text that other apps share with the browser. */
internal object SharedText {
    /** A web address, which ends at the first space. */
    private val LINK = Regex("""https?://\S+""", RegexOption.IGNORE_CASE)
    private const val PUNCTUATION = ".,;:!?\"'"

    /** The first web address in [text], without the punctuation of the sentence around it. */
    fun linkIn(text: String): String? {
        var link = LINK.find(text)?.value ?: return null
        while (link.last() in PUNCTUATION || closesMoreThanItOpens(link, '(', ')') || closesMoreThanItOpens(link, '[', ']'))
            link = link.dropLast(1)
        return link
    }

    /** Whether the bracket that [link] ends in was opened before it. Those of wiki/Mercury_(planet) are the address's own. */
    private fun closesMoreThanItOpens(link: String, opening: Char, closing: Char) =
        link.last() == closing && link.count { it == closing } > link.count { it == opening }
}
