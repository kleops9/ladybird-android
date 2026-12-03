/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

package org.serenityos.ladybird

import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri

/**
 * Links that other apps open, such as mailto:, tel:, geo: and Android's intent: links. A page may only reach what any
 * web page may: activities of other apps that say they're browsable, given no access to the browser's own files.
 */
object ExternalApps {
    /** Schemes that are the browser's own, or that would hand over files. */
    private val refusedSchemes = setOf("http", "https", "about", "blob", "data", "file", "content", "javascript", "filesystem", "android-app")

    /** Schemes of apps that the manifest's <queries> makes visible, so a lack of an app to open them is certain. */
    private val visibleSchemes = setOf("mailto", "tel", "sms", "smsto", "mms", "mmsto", "geo", "market")

    /** The packages of Android's own chooser of apps, which resolving finds where several apps open a link. */
    private val choosers = setOf("android", "com.android.intentresolver")

    class Resolution(val intent: Intent, val applicationName: String?)

    /** The intent that opens the link, or null if a page may not open it. */
    fun intentFor(context: Context, url: String): Intent? {
        val scheme = Uri.parse(url).scheme?.lowercase() ?: return null
        if (scheme in refusedSchemes)
            return null
        val intent = if (scheme == "intent") {
            runCatching { Intent.parseUri(url, Intent.URI_INTENT_SCHEME) }.getOrNull() ?: return null
        } else {
            Intent(Intent.ACTION_VIEW, Uri.parse(url))
        }
        if (intent.data?.scheme?.lowercase().let { it == "content" || it == "file" })
            return null
        if (intent.`package` == context.packageName)
            return null
        intent.addCategory(Intent.CATEGORY_BROWSABLE)
        intent.component = null
        intent.selector = null
        intent.clipData = null
        // Replaces flags of the link, which could grant access to the browser's files.
        intent.flags = Intent.FLAG_ACTIVITY_NEW_TASK
        return intent
    }

    /** The page that an intent: link names for when no app opens it, if it's a web page. */
    fun fallbackUrl(url: String): String? {
        if (!url.startsWith("intent:", ignoreCase = true))
            return null
        val intent = runCatching { Intent.parseUri(url, Intent.URI_INTENT_SCHEME) }.getOrNull() ?: return null
        val fallback = intent.getStringExtra("browser_fallback_url") ?: return null
        val scheme = Uri.parse(fallback).scheme?.lowercase()
        return fallback.takeIf { scheme == "http" || scheme == "https" }
    }

    /**
     * The app that opens the link: its name, or null for an app that can't be named, such as when several do or
     * Android doesn't let the browser see it. Null if a page may not open the link, or if no app surely does.
     */
    fun resolve(context: Context, url: String): Resolution? {
        val intent = intentFor(context, url) ?: return null
        val info = context.packageManager.resolveActivity(intent, PackageManager.MATCH_DEFAULT_ONLY)
        if (info == null) {
            val scheme = Uri.parse(url).scheme?.lowercase()
            if (scheme in visibleSchemes || fallbackUrl(url) != null)
                return null
            return Resolution(intent, null)
        }
        val packageName = info.activityInfo.packageName
        if (packageName == context.packageName)
            return null
        if (packageName in choosers)
            return Resolution(intent, null)
        return Resolution(intent, info.loadLabel(context.packageManager).toString())
    }
}
