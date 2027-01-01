/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

package org.serenityos.ladybird

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.os.RemoteException
import android.widget.Toast

/**
 * Hands text of a page to Android, which takes no more than about a megabyte at once and throws an exception for longer
 * text. The user is told then, rather than the browser closing with all its tabs.
 */
internal object TextHandover {
    /** Puts the text into the clipboard, and returns whether it's there. */
    fun copy(context: Context, label: String, text: String) = handOver(context) {
        context.getSystemService(ClipboardManager::class.java).setPrimaryClip(ClipData.newPlainText(label, text))
    }

    /** Opens the chooser for an app to share text with, and returns whether it opened. */
    fun share(context: Context, chooser: Intent) = handOver(context) { context.startActivity(chooser) }

    private fun handOver(context: Context, action: () -> Unit): Boolean {
        try {
            action()
            return true
        } catch (e: RuntimeException) {
            // Android wraps the TransactionTooLargeException, or another one if its buffer was nearly full already.
            if (e.cause !is RemoteException)
                throw e
            Toast.makeText(context, R.string.text_too_long, Toast.LENGTH_LONG).show()
            return false
        }
    }
}
