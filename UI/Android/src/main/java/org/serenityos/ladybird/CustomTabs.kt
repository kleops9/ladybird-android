/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

package org.serenityos.ladybird

import android.app.ActivityOptions
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.util.Log
import androidx.browser.customtabs.CustomTabsIntent
import androidx.browser.customtabs.CustomTabsService
import androidx.browser.customtabs.CustomTabsSessionToken
import androidx.core.content.IntentCompat
import androidx.core.os.BundleCompat

/**
 * A page that another app opened in a custom tab: in the browser, but with the app's color and its own menu items,
 * and a close button that goes back to the app.
 */
class CustomTab(
    /** The color the app asked for the toolbar, for the light or dark theme the browser shows. */
    val toolbarColor: Int?,
    val menuItems: List<MenuItem>,
    val isShareable: Boolean,
) {
    class MenuItem(val title: String, private val action: PendingIntent) {
        /** Tells the app that the user chose its item on [url], the way Chrome does: as the data of the intent. */
        fun send(context: Context, url: String) {
            // Since Android 14, the app's item may only open its own screens if the browser lends it the right to.
            val options = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE)
                @Suppress("DEPRECATION")
                ActivityOptions.makeBasic().setPendingIntentBackgroundActivityStartMode(ActivityOptions.MODE_BACKGROUND_ACTIVITY_START_ALLOWED).toBundle()
            else
                null
            try {
                action.send(context, 0, Intent().setData(Uri.parse(url)), null, null, null, options)
            } catch (e: PendingIntent.CanceledException) {
                Log.w("Ladybird", "The menu item of a custom tab is gone: ${e.message}")
            }
        }
    }

    companion object {
        /** Whether another app asked for [intent] to open in a custom tab, which it says by naming a session, even none. */
        fun isCustomTabIntent(intent: Intent) = runCatching { intent.hasExtra(CustomTabsIntent.EXTRA_SESSION) }.getOrDefault(false)

        /** What the app asked of its custom tab. Any app can send anything, so what doesn't parse is left out. */
        fun fromIntent(intent: Intent, isNight: Boolean): CustomTab {
            val colorScheme = if (isNight) CustomTabsIntent.COLOR_SCHEME_DARK else CustomTabsIntent.COLOR_SCHEME_LIGHT
            val toolbarColor = runCatching { CustomTabsIntent.getColorSchemeParams(intent, colorScheme).toolbarColor }.getOrNull()
                ?.let { it or 0xFF000000.toInt() }
            val menuItems = mutableListOf<MenuItem>()
            runCatching {
                // The app's action button goes first, among its menu items, as the toolbar has no room for it.
                IntentCompat.getParcelableExtra(intent, CustomTabsIntent.EXTRA_ACTION_BUTTON_BUNDLE, Bundle::class.java)
                    ?.let { menuItem(it, CustomTabsIntent.KEY_DESCRIPTION) }?.let { menuItems.add(it) }
                IntentCompat.getParcelableArrayListExtra(intent, CustomTabsIntent.EXTRA_MENU_ITEMS, Bundle::class.java)
                    ?.mapNotNull { menuItem(it, CustomTabsIntent.KEY_MENU_ITEM_TITLE) }?.let { menuItems.addAll(it.take(MAX_MENU_ITEMS)) }
            }.onFailure { Log.w("Ladybird", "The menu of a custom tab doesn't parse: ${it.message}") }
            val shareState = runCatching { intent.getIntExtra(CustomTabsIntent.EXTRA_SHARE_STATE, CustomTabsIntent.SHARE_STATE_DEFAULT) }
                .getOrDefault(CustomTabsIntent.SHARE_STATE_DEFAULT)
            return CustomTab(toolbarColor, menuItems, isShareable = shareState != CustomTabsIntent.SHARE_STATE_OFF)
        }

        private fun menuItem(bundle: Bundle, titleKey: String): MenuItem? {
            val title = bundle.getString(titleKey)?.trim()?.takeIf { it.isNotEmpty() } ?: return null
            val action = BundleCompat.getParcelable(bundle, CustomTabsIntent.KEY_PENDING_INTENT, PendingIntent::class.java) ?: return null
            return MenuItem(title.take(MAX_TITLE_LENGTH), action)
        }

        // As in Chrome, so that an app can't fill the menu, or the screen with one item.
        private const val MAX_MENU_ITEMS = 5
        private const val MAX_TITLE_LENGTH = 64
    }
}

/**
 * Tells apps that the browser opens custom tabs: they look for this service before they ask for one. The browser
 * neither warms up nor loads pages ahead for them, which would tell sites of pages the user didn't open.
 */
class CustomTabsConnection : CustomTabsService() {
    override fun warmup(flags: Long) = true
    override fun newSession(sessionToken: CustomTabsSessionToken) = true
    override fun mayLaunchUrl(sessionToken: CustomTabsSessionToken, url: Uri?, extras: Bundle?, otherLikelyBundles: MutableList<Bundle>?) = true
    override fun extraCommand(commandName: String, args: Bundle?): Bundle? = null
    override fun updateVisuals(sessionToken: CustomTabsSessionToken, bundle: Bundle?) = false
    override fun requestPostMessageChannel(sessionToken: CustomTabsSessionToken, postMessageOrigin: Uri) = false
    override fun postMessage(sessionToken: CustomTabsSessionToken, message: String, extras: Bundle?) = RESULT_FAILURE_DISALLOWED
    override fun validateRelationship(sessionToken: CustomTabsSessionToken, relation: Int, origin: Uri, extras: Bundle?) = false
    override fun receiveFile(sessionToken: CustomTabsSessionToken, uri: Uri, purpose: Int, extras: Bundle?) = false
}
