/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/AnyOf.h>
#include <LibGC/Root.h>
#include <LibWeb/DOM/Document.h>
#include <LibWeb/DOM/ShadowRoot.h>
#include <LibWeb/HTML/AttributeNames.h>
#include <LibWeb/HTML/Autofill.h>
#include <LibWeb/HTML/HTMLFormElement.h>
#include <LibWeb/HTML/HTMLInputElement.h>
#include <LibWeb/HTML/LocalNavigable.h>
#include <LibWeb/Page/Page.h>

namespace Web::HTML {

static constexpr size_t maximum_autofill_fields = 64;
static constexpr size_t maximum_autofill_text_length = 1024;

static bool is_autofill_field(HTMLInputElement const& input)
{
    using enum HTMLInputElement::TypeAttributeState;
    return first_is_one_of(input.type_state(), Text, Telephone, URL, Email, Password, Number);
}

static Utf16String limited(Utf16String text)
{
    if (text.length_in_code_units() <= maximum_autofill_text_length)
        return text;
    return {};
}

static Optional<AutofillField> autofill_field_for(HTMLInputElement& input)
{
    // A field that the user can't see is none that a password manager should fill, or they couldn't tell that it did.
    if (!is_autofill_field(input) || !input.is_mutable() || !input.meets_focusable_area_rendering_requirements())
        return {};
    auto navigable = input.document().navigable();
    if (!navigable)
        return {};
    auto bounds = input.get_bounding_client_rect();
    if (bounds.is_empty())
        return {};

    return AutofillField {
        .id = input.unique_id(),
        .type = input.type().to_utf16_string(),
        .name = limited(input.get_attribute_value(AttributeNames::name)),
        .html_id = limited(input.get_attribute_value(AttributeNames::id)),
        .autocomplete = limited(input.get_attribute_value(AttributeNames::autocomplete)),
        .placeholder = limited(input.get_attribute_value(AttributeNames::placeholder)),
        .value = limited(input.value()),
        .is_focused = input.document().focused_area().ptr() == &input,
        .rect = input.document().page().enclosing_device_rect(navigable->to_page_rect(bounds)),
    };
}

static AutofillForm autofill_form_for(DOM::Document& document, HTMLFormElement* form)
{
    GC::RootVector<GC::Ref<HTMLInputElement>> inputs;
    auto add = [&](DOM::Node& node) {
        if (auto* input = as_if<HTMLInputElement>(node); input && input->form() == form && is_autofill_field(*input))
            inputs.append(*input);
    };

    if (form) {
        for (auto const& element : form->get_submittable_elements())
            add(*element);
    } else {
        document.for_each_shadow_including_inclusive_descendant([&](DOM::Node& node) {
            add(node);
            return inputs.size() < maximum_autofill_fields ? TraversalDecision::Continue : TraversalDecision::Break;
        });
    }

    AutofillForm result { .document_id = document.id(), .fields = {} };
    for (auto const& input : inputs) {
        if (result.fields.size() >= maximum_autofill_fields)
            break;
        if (auto field = autofill_field_for(*input); field.has_value())
            result.fields.append(field.release_value());
    }
    return result;
}

Optional<AutofillForm> autofill_form_of_focused_element(DOM::Element& element)
{
    auto* input = as_if<HTMLInputElement>(element);
    if (!input || !is_autofill_field(*input) || !element.document().is_fully_active())
        return {};
    auto form = autofill_form_for(element.document(), input->form());
    if (!any_of(form.fields, [](auto const& field) { return field.is_focused; }))
        return {};
    return form;
}

Optional<AutofillForm> autofill_form_to_save(HTMLFormElement& form_element)
{
    if (!form_element.document().is_fully_active())
        return {};
    auto form = autofill_form_for(form_element.document(), &form_element);
    if (!any_of(form.fields, [](auto const& field) { return field.type == "password"sv && !field.value.is_empty(); }))
        return {};
    return form;
}

void autofill(DOM::Document& document, ReadonlySpan<AutofillValue> values)
{
    for (auto const& value : values) {
        // NB: Each value runs scripts of the page, which can do anything, so each field is looked up and checked anew.
        if (!document.is_fully_active())
            return;
        auto* input = as_if<HTMLInputElement>(DOM::Node::from_unique_id(value.field_id));
        if (!input || !input->is_connected() || &input->document() != &document)
            continue;
        if (!is_autofill_field(*input) || !input->is_mutable() || !input->meets_focusable_area_rendering_requirements())
            continue;
        GC::Root<HTMLInputElement> root { *input };
        input->autofill(value.value);
    }
}

}
