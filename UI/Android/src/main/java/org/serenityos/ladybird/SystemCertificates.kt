/**
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

package org.serenityos.ladybird

import android.util.Base64
import android.util.Log
import java.io.File
import java.security.KeyStore
import kotlin.concurrent.thread

/** The certificate authorities that Android trusts, in the one file that the engine's network code reads. */
object SystemCertificates {
    private var refresh: Thread? = null

    /**
     * Writes them again for the next start. This must not run while the Hub is started: the child that becomes the Hub
     * shares the app's memory until then, with Android's record of who owns which file descriptor, and either process
     * is aborted when both open files at once.
     */
    fun refreshInBackground(file: File) {
        refresh = thread(name = "Certificates") { write(file) }
    }

    fun waitForRefresh() {
        refresh?.join()
        refresh = null
    }

    /**
     * Writes Android's own certificates, without those that the user turned off or added, as for any app that doesn't
     * ask for them. They come from AndroidCAStore, as their files are in a module that Android updates by itself.
     */
    @Synchronized
    fun write(file: File) {
        try {
            val store = KeyStore.getInstance("AndroidCAStore").apply { load(null) }
            val pem = StringBuilder()
            for (alias in store.aliases().asSequence().filter { it.startsWith("system:") }.sorted()) {
                val certificate = store.getCertificate(alias) ?: continue
                pem.append("-----BEGIN CERTIFICATE-----\n")
                pem.append(Base64.encodeToString(certificate.encoded, Base64.DEFAULT))
                pem.append("-----END CERTIFICATE-----\n")
            }
            if (pem.isEmpty())
                return
            val temporary = File(file.parentFile, "${file.name}.tmp")
            temporary.writeText(pem.toString())
            temporary.renameTo(file)
        } catch (e: Exception) {
            Log.w("Ladybird", "Couldn't read the system's certificates", e)
        }
    }
}
