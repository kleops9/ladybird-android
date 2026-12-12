/**
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

package org.serenityos.ladybird

import android.graphics.Rect
import android.util.SparseArray
import android.view.View
import android.view.ViewStructure
import android.view.autofill.AutofillManager
import android.view.autofill.AutofillValue

/**
 * Lets the user's password manager fill and save the forms of a page, through Android's Autofill framework: logins,
 * addresses and payment cards.
 *
 * Only the form that has the focus is shown to the password manager. Its fields are virtual children of the WebView, and
 * each carries the site of the form's own document, so that a form in a frame is filled for the site of the frame.
 */
class PageAutofill(private val view: WebView) {
    data class DocumentId(val namespaceId: Long, val localId: Long)

    /** A field of a page. [rect] is in the pixels of the WebView. */
    class Field(
        val id: Long, val type: String, val name: String, val htmlId: String, val autocomplete: String,
        val placeholder: String, val value: String, val rect: Rect, val isFocused: Boolean
    )

    class Form(val document: DocumentId, val site: String, val fields: List<Field>)

    private data class FieldKey(val document: DocumentId, val id: Long)

    private val manager: AutofillManager? get() = view.context.getSystemService(AutofillManager::class.java)

    /** The last form that had the focus. It stays after it lost the focus, as a password manager can ask for it later. */
    private var form: Form? = null
    private var focusedVirtualId: Int? = null

    // What is known of the fields of a session, which is one login, possibly over several steps and pages.
    private val virtualIds = HashMap<FieldKey, Int>()
    private val keys = SparseArray<FieldKey>()
    private val values = SparseArray<String>()
    private val passwordIds = HashSet<Int>()
    private var navigations = 0

    private fun virtualId(form: Form, field: Field): Int {
        val key = FieldKey(form.document, field.id)
        return virtualIds.getOrPut(key) {
            nextVirtualId++.also { keys.put(it, key) }
        }
    }

    /** Whether the user can ask for the focused field to be filled. */
    val canRequest get() = manager?.isEnabled == true && focusedVirtualId != null

    fun request() {
        val form = form ?: return
        val id = focusedVirtualId ?: return
        val field = form.fields.find { virtualId(form, it) == id } ?: return
        manager?.requestAutofill(view, id, boundsOnScreen(field))
    }

    /** The focused form, its values or the focused field changed, or no form has the focus any more. */
    fun onFormChange(newForm: Form?) {
        if (newForm == null) {
            exitFocusedField()
            return
        }
        // The password manager must not take the fields of two sites for those of one.
        form?.let { if (it.site != newForm.site) cancel() }

        val previous = form
        form = newForm
        reportValues(newForm)

        val focused = newForm.fields.find { it.isFocused }
        val focusedId = focused?.let { virtualId(newForm, it) }
        if (focusedId != focusedVirtualId) {
            exitFocusedField()
            if (focused != null && focusedId != null) {
                focusedVirtualId = focusedId
                manager?.notifyViewEntered(view, focusedId, boundsOnScreen(focused))
            }
        }
        if (previous != null)
            reportHiddenFields(previous, newForm)
    }

    /** The user submits a form that has a password, an address or a payment card. */
    fun onFormSubmit(submittedForm: Form) {
        if (form?.site != submittedForm.site)
            return
        reportValues(submittedForm)
        finish()
    }

    /** The page went somewhere, which after a password was entered usually means that it logged the user in. */
    fun onNavigation() {
        if (keys.size() == 0)
            return
        if (passwordIds.any { !values[it].isNullOrEmpty() }) {
            finish()
            return
        }
        // A login can ask for the user name and the password on pages of their own, but not for more than a few.
        exitFocusedField()
        if (++navigations > MAXIMUM_NAVIGATIONS)
            cancel()
    }

    /** The user went elsewhere, so there is nothing to save. */
    fun cancel() {
        if (keys.size() != 0)
            manager?.cancel()
        reset()
    }

    private fun finish() {
        // Nothing that the user does in an incognito tab is kept.
        if (view.isIncognito) {
            cancel()
            return
        }
        manager?.commit()
        reset()
    }

    private fun reset() {
        form = null
        focusedVirtualId = null
        virtualIds.clear()
        keys.clear()
        values.clear()
        passwordIds.clear()
        navigations = 0
    }

    private fun exitFocusedField() {
        focusedVirtualId?.let { manager?.notifyViewExited(view, it) }
        focusedVirtualId = null
    }

    private fun reportValues(form: Form) {
        for (field in form.fields) {
            val id = virtualId(form, field)
            // A field that shows its password has the type of a text field, and still has the password.
            if (field.type == "password")
                passwordIds.add(id)
            val previous = values[id]
            values.put(id, field.value)
            if (previous != null && previous != field.value)
                manager?.notifyValueChanged(view, id, AutofillValue.forText(field.value))
        }
    }

    private fun reportHiddenFields(previous: Form, current: Form) {
        val currentIds = current.fields.map { virtualId(current, it) }.toSet()
        for (field in previous.fields) {
            val id = virtualId(previous, field)
            if (id !in currentIds)
                manager?.notifyViewVisibilityChanged(view, id, false)
        }
    }

    fun isFieldVisible(virtualId: Int): Boolean {
        val form = form ?: return false
        return view.isShown && form.fields.any { virtualId(form, it) == virtualId }
    }

    private fun boundsOnScreen(field: Field): Rect {
        val location = IntArray(2).also { view.getLocationOnScreen(it) }
        return Rect(field.rect).apply { offset(location[0], location[1]) }
    }

    fun provideStructure(structure: ViewStructure) {
        val form = form ?: return
        val parentId = structure.autofillId ?: return
        structure.setWebDomain(form.site)
        val types = form.fields.map { field -> if (virtualId(form, field) in passwordIds) "password" else field.type }
        val allHints = hintsOf(form, types)
        val firstIndex = structure.addChildCount(form.fields.size)
        form.fields.forEachIndexed { i, field ->
            val child = structure.newChild(firstIndex + i)
            val id = virtualId(form, field)
            child.setAutofillId(parentId, id)
            child.setId(id, null, null, null)
            child.setClassName("android.widget.EditText")
            // Not every password manager looks for the site of a field on the view around it.
            child.setWebDomain(form.site)
            child.setHtmlInfo(htmlInfo(child, field, types[i]))
            val hints = allHints[i]
            if (hints.isNotEmpty())
                child.setAutofillHints(hints.toTypedArray())
            child.setHint(field.placeholder)
            child.setInputType(WebView.androidInputType(types[i]))
            child.setAutofillType(View.AUTOFILL_TYPE_TEXT)
            child.setAutofillValue(AutofillValue.forText(field.value))
            child.setDataIsSensitive(true)
            child.setVisibility(View.VISIBLE)
            child.setEnabled(true)
            child.setFocusable(true)
            child.setFocused(field.isFocused)
            child.setDimens(field.rect.left, field.rect.top, 0, 0, field.rect.width(), field.rect.height())
            child.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_YES)
        }
    }

    /**
     * The hints of each field, given its [types]. A login form that doesn't mark its fields, as many sites built with
     * frameworks don't, would leave the password manager to guess which field is which: it can tell the password by its
     * type, but not the user name, and it guesses wrong once the page shows the password as text. The fields get the
     * hints that Chrome gives them: the password ones are passwords, and the user name is the last field before the first
     * password that could hold one.
     */
    private fun hintsOf(form: Form, types: List<String>): List<List<String>> {
        val hints = form.fields.mapIndexed { i, field ->
            autofillHints(field.autocomplete).ifEmpty {
                if (types[i] == "password") listOf(View.AUTOFILL_HINT_PASSWORD) else guessedHints(field)
            }
        }.toMutableList()
        val firstPassword = types.indexOf("password")
        val hasUserName = hints.any { View.AUTOFILL_HINT_USERNAME in it || View.AUTOFILL_HINT_EMAIL_ADDRESS in it }
        if (firstPassword > 0 && !hasUserName) {
            val userName = (firstPassword - 1 downTo 0).firstOrNull { types[it] in USER_NAME_TYPES && hints[it].isEmpty() }
            if (userName != null)
                hints[userName] = listOf(View.AUTOFILL_HINT_USERNAME)
        }
        return hints
    }

    private fun htmlInfo(structure: ViewStructure, field: Field, type: String): ViewStructure.HtmlInfo {
        val builder = structure.newHtmlInfoBuilder("input")
        builder.addAttribute("type", type)
        for ((name, value) in listOf("name" to field.name, "id" to field.htmlId, "autocomplete" to field.autocomplete, "placeholder" to field.placeholder)) {
            if (value.isNotEmpty())
                builder.addAttribute(name, value)
        }
        return builder.build()
    }

    fun fill(filled: SparseArray<AutofillValue>) {
        if (!view.impl.isInitialized)
            return
        val byDocument = HashMap<DocumentId, MutableList<Pair<Long, String>>>()
        for (i in 0 until filled.size()) {
            val key = keys[filled.keyAt(i)] ?: continue
            val value = filled.valueAt(i)
            if (!value.isText)
                continue
            byDocument.getOrPut(key.document) { mutableListOf() }.add(key.id to value.textValue.toString())
        }
        for ((document, fields) in byDocument)
            view.impl.autofill(document, fields.map { it.first }.toLongArray(), fields.map { it.second }.toTypedArray())
    }

    companion object {
        private const val MAXIMUM_NAVIGATIONS = 6

        // The types of the fields that a login asks the user name in.
        private val USER_NAME_TYPES = setOf("text", "email", "tel")

        // No two fields of any page ever share an ID, so that an answer that comes late can't fill another field.
        private var nextVirtualId = 1

        /**
         * The hints of Android for the tokens of an autocomplete attribute, so that the user's password manager can fill
         * and save addresses and payment cards as well. The names that Android has no constant for are those of
         * androidx.autofill.HintConstants.
         */
        private fun autofillHints(autocomplete: String): List<String> =
            autocomplete.lowercase().split(' ', '\t', '\n').mapNotNull { token ->
                when (token) {
                    "", "on", "off" -> null
                    // Which address, phone or form it is says nothing of the value, and no password manager knows them.
                    "shipping", "billing", "home", "work", "mobile", "fax", "pager", "webauthn" -> null
                    else -> if (token.startsWith("section-")) null else AUTOCOMPLETE_HINTS[token] ?: token
                }
            }

        private val AUTOCOMPLETE_HINTS = mapOf(
            "username" to View.AUTOFILL_HINT_USERNAME,
            "current-password" to View.AUTOFILL_HINT_PASSWORD,
            "new-password" to "newPassword",
            "one-time-code" to "smsOTPCode",
            "email" to View.AUTOFILL_HINT_EMAIL_ADDRESS,
            "tel" to View.AUTOFILL_HINT_PHONE,
            "tel-national" to "phoneNational",
            "tel-country-code" to "phoneCountryCode",
            "name" to View.AUTOFILL_HINT_NAME,
            "given-name" to "personGivenName",
            "additional-name" to "personMiddleName",
            "family-name" to "personFamilyName",
            "honorific-prefix" to "personNamePrefix",
            "honorific-suffix" to "personNameSuffix",
            "street-address" to "streetAddress",
            "address-line1" to "streetAddress",
            "address-line2" to "extendedAddress",
            "address-line3" to "extendedAddress",
            "address-level1" to "addressRegion",
            "address-level2" to "addressLocality",
            "postal-code" to View.AUTOFILL_HINT_POSTAL_CODE,
            "country" to "addressCountry",
            "country-name" to "addressCountry",
            "cc-name" to "creditCardHolderName",
            "cc-given-name" to "creditCardHolderName",
            "cc-family-name" to "creditCardHolderName",
            "cc-number" to View.AUTOFILL_HINT_CREDIT_CARD_NUMBER,
            "cc-csc" to View.AUTOFILL_HINT_CREDIT_CARD_SECURITY_CODE,
            "cc-exp" to View.AUTOFILL_HINT_CREDIT_CARD_EXPIRATION_DATE,
            "cc-exp-month" to View.AUTOFILL_HINT_CREDIT_CARD_EXPIRATION_MONTH,
            "cc-exp-year" to View.AUTOFILL_HINT_CREDIT_CARD_EXPIRATION_YEAR,
            "bday" to "birthDateFull",
            "bday-day" to "birthDateDay",
            "bday-month" to "birthDateMonth",
            "bday-year" to "birthDateYear",
            "sex" to "gender",
        )

        /**
         * Hints for a field without an autocomplete attribute, from the words in its name and ID, as many checkout pages
         * have. Only words that can't mean anything else count, so that a search box isn't taken for an address.
         */
        private fun guessedHints(field: Field): List<String> {
            for (words in listOf(field.name, field.htmlId).map { it.lowercase().replace(NOT_LETTERS_OR_DIGITS, "") }) {
                if (words.isEmpty())
                    continue
                GUESSES.firstOrNull { (pattern, _) -> pattern.containsMatchIn(words) }?.let { return listOf(it.second) }
            }
            return emptyList()
        }

        private val NOT_LETTERS_OR_DIGITS = Regex("[^a-z0-9]+")

        private val GUESSES = listOf(
            Regex("cardnumber|ccnumber|ccnum|creditcard(no|number)?$|cardno") to View.AUTOFILL_HINT_CREDIT_CARD_NUMBER,
            Regex("cvc|cvv|csc|securitycode|cardverification") to View.AUTOFILL_HINT_CREDIT_CARD_SECURITY_CODE,
            Regex("(cc|card)exp(iry|iration)?(date)?$|expirationdate|expirydate") to View.AUTOFILL_HINT_CREDIT_CARD_EXPIRATION_DATE,
            Regex("(cc|card)?exp(iry|iration)?month") to View.AUTOFILL_HINT_CREDIT_CARD_EXPIRATION_MONTH,
            Regex("(cc|card)?exp(iry|iration)?year") to View.AUTOFILL_HINT_CREDIT_CARD_EXPIRATION_YEAR,
            Regex("cardholder|nameoncard|ccname|cardname") to "creditCardHolderName",
            Regex("postalcode|postcode|zipcode|^zip$|^postal$") to View.AUTOFILL_HINT_POSTAL_CODE,
            Regex("firstname|givenname|forename") to "personGivenName",
            Regex("lastname|familyname|surname") to "personFamilyName",
            Regex("streetaddress|address(line)?1$|^street$") to "streetAddress",
            Regex("address(line)?2$") to "extendedAddress",
            Regex("^city$|^town$|locality") to "addressLocality",
            Regex("^(state|province|region)$") to "addressRegion",
            Regex("^country$|countrycode") to "addressCountry",
        )
    }
}
