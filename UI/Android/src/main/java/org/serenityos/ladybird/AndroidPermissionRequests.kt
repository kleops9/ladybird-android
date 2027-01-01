/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

package org.serenityos.ladybird

/**
 * What waits for the user to answer Android's prompts for permissions. Android shows one prompt at a time and turns away
 * whatever asks meanwhile, as if the user had said no, so everything that asks for a permission takes its turn here.
 *
 * [isGranted] says whether the app has a permission, and [prompt] has Android ask for some, or returns false if it can't.
 * Everything happens on the main thread.
 */
class AndroidPermissionRequests(private val isGranted: (String) -> Boolean, private val prompt: (List<String>) -> Boolean) {
    enum class Answer {
        GRANTED,
        DENIED,
        /** The user never answered, such as when Android dropped the prompt. They can be asked again. */
        UNANSWERED,
    }

    private class Request(val permissions: List<String>, val then: (Answer) -> Unit)

    private val waiting = ArrayDeque<Request>()
    /** The one that Android asks the user about. */
    private var asking: Request? = null

    /** Asks for [permissions] unless the app has one of them already, then answers whether it has one. */
    fun request(permissions: List<String>, then: (Answer) -> Unit) {
        waiting.addLast(Request(permissions, then))
        askNext()
    }

    /** Android's answer to the prompt: what it says of each permission, or nothing if the user didn't get to answer. */
    fun onResult(result: Map<String, Boolean>) {
        val request = asking ?: return
        asking = null
        request.then(when {
            hasOneOf(request.permissions) || result.values.any { it } -> Answer.GRANTED
            result.isEmpty() -> Answer.UNANSWERED
            else -> Answer.DENIED
        })
        askNext()
    }

    /** The activity that Android would tell of the answer is gone. */
    fun abandon() {
        val requests = listOfNotNull(asking) + waiting
        asking = null
        waiting.clear()
        requests.forEach { it.then(Answer.UNANSWERED) }
    }

    private fun askNext() {
        // The answer to one can be the answer to those after it too, which then need no prompt.
        while (asking == null) {
            val request = waiting.removeFirstOrNull() ?: return
            if (hasOneOf(request.permissions)) {
                request.then(Answer.GRANTED)
                continue
            }
            asking = request
            if (!prompt(request.permissions)) {
                asking = null
                request.then(Answer.UNANSWERED)
            }
        }
    }

    private fun hasOneOf(permissions: List<String>) = permissions.isEmpty() || permissions.any(isGranted)
}
