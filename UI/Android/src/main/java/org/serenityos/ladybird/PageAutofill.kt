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
 * Lets the user's password manager fill and save the forms of a page, through Android's Autofill framework.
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

    /** The user submits a form that has a password. */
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
        val firstIndex = structure.addChildCount(form.fields.size)
        form.fields.forEachIndexed { i, field ->
            val child = structure.newChild(firstIndex + i)
            val id = virtualId(form, field)
            child.setAutofillId(parentId, id)
            child.setId(id, null, null, null)
            child.setClassName("android.widget.EditText")
            // Not every password manager looks for the site of a field on the view around it.
            child.setWebDomain(form.site)
            child.setHtmlInfo(htmlInfo(child, field))
            val hints = autofillHints(field.autocomplete)
            if (hints.isNotEmpty())
                child.setAutofillHints(hints.toTypedArray())
            child.setHint(field.placeholder)
            child.setInputType(WebView.androidInputType(field.type))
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

    private fun htmlInfo(structure: ViewStructure, field: Field): ViewStructure.HtmlInfo {
        val builder = structure.newHtmlInfoBuilder("input")
        builder.addAttribute("type", field.type)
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

        // No two fields of any page ever share an ID, so that an answer that comes late can't fill another field.
        private var nextVirtualId = 1

        /** The hints of Android for the tokens of an autocomplete attribute. */
        private fun autofillHints(autocomplete: String): List<String> =
            autocomplete.lowercase().split(' ', '\t', '\n').mapNotNull {
                when (it) {
                    "", "on", "off" -> null
                    "username" -> View.AUTOFILL_HINT_USERNAME
                    "current-password" -> View.AUTOFILL_HINT_PASSWORD
                    "new-password" -> "newPassword"
                    "email" -> View.AUTOFILL_HINT_EMAIL_ADDRESS
                    "tel" -> View.AUTOFILL_HINT_PHONE
                    else -> it
                }
            }
    }
}
