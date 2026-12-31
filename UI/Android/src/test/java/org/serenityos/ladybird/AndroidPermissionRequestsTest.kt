/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

package org.serenityos.ladybird

import org.junit.Assert.assertEquals
import org.junit.Test
import org.serenityos.ladybird.AndroidPermissionRequests.Answer

class AndroidPermissionRequestsTest {
    private val granted = mutableSetOf<String>()
    private val prompts = mutableListOf<List<String>>()
    private val answers = mutableListOf<Pair<String, Answer>>()
    private var canPrompt = true
    private val requests = AndroidPermissionRequests({ it in granted }, { prompts.add(it); canPrompt })

    private fun request(name: String) = requests.request(listOf(name)) { answers.add(name to it) }

    @Test
    fun asksForOneAtATime() {
        request("camera")
        request("location")
        assertEquals(listOf(listOf("camera")), prompts)

        requests.onResult(mapOf("camera" to false))
        assertEquals(listOf(listOf("camera"), listOf("location")), prompts)
        requests.onResult(mapOf("location" to true))
        assertEquals(listOf("camera" to Answer.DENIED, "location" to Answer.GRANTED), answers)
    }

    @Test
    fun goesOnAfterRequestsThatNeedNoPrompt() {
        request("camera")
        request("camera")
        request("camera")
        request("location")
        granted.add("camera")
        requests.onResult(mapOf("camera" to true))
        assertEquals(List(3) { "camera" to Answer.GRANTED }, answers)
        assertEquals(listOf(listOf("camera"), listOf("location")), prompts)
    }

    @Test
    fun tellsAPromptThatWentAwayFromARefusal() {
        request("location")
        requests.onResult(emptyMap())
        assertEquals(listOf("location" to Answer.UNANSWERED), answers)

        // The user can be asked again.
        request("location")
        assertEquals(2, prompts.size)
    }

    @Test
    fun answersWhatWaitsForAnActivityThatIsGone() {
        request("camera")
        request("location")
        requests.abandon()
        assertEquals(listOf("camera" to Answer.UNANSWERED, "location" to Answer.UNANSWERED), answers)

        request("microphone")
        assertEquals(listOf("microphone"), prompts.last())
    }

    @Test
    fun answersWhatItCannotAskFor() {
        canPrompt = false
        request("camera")
        request("location")
        assertEquals(listOf("camera" to Answer.UNANSWERED, "location" to Answer.UNANSWERED), answers)
    }

    @Test
    fun takesARequestFromAnAnswer() {
        requests.request(listOf("camera")) { request("microphone") }
        request("location")
        requests.onResult(mapOf("camera" to true))
        requests.onResult(mapOf("location" to true))
        requests.onResult(mapOf("microphone" to true))
        assertEquals(listOf("location" to Answer.GRANTED, "microphone" to Answer.GRANTED), answers)
        assertEquals(3, prompts.size)
    }
}
