/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Utf16String.h>
#include <AK/Vector.h>
#include <LibIPC/Forward.h>
#include <LibWebCommon/Export.h>
#include <LibWebCommon/Forward.h>
#include <LibWebCommon/HTML/CrossProcessId.h>
#include <LibWebCommon/PixelUnits.h>

namespace Web::HTML {

// A text field of a page, as a password manager gets to see it.
struct AutofillField {
    UniqueNodeID id { 0 };
    Utf16String type;
    Utf16String name;
    Utf16String html_id;
    Utf16String autocomplete;
    Utf16String placeholder;
    Utf16String value;
    bool is_focused { false };
    // NB: In the viewport of the local root in WebContent, and in that of the view from the browser process on.
    DevicePixelRect rect;

    bool operator==(AutofillField const&) const = default;
};

// The fields that are filled together: those of a form, or those of a document that belong to no form.
struct AutofillForm {
    CrossProcessId document_id;
    Vector<AutofillField> fields;

    bool operator==(AutofillForm const&) const = default;
};

// NB: WebContent reports no more than these, and the browser process takes no more from it.
static constexpr size_t maximum_autofill_fields = 64;
static constexpr size_t maximum_autofill_text_length = 1024;

struct AutofillValue {
    UniqueNodeID field_id { 0 };
    Utf16String value;
};

}

namespace IPC {

template<>
WEBCOMMON_API ErrorOr<void> encode(Encoder&, Web::HTML::AutofillField const&);

template<>
WEBCOMMON_API ErrorOr<Web::HTML::AutofillField> decode(Decoder&);

template<>
WEBCOMMON_API ErrorOr<void> encode(Encoder&, Web::HTML::AutofillForm const&);

template<>
WEBCOMMON_API ErrorOr<Web::HTML::AutofillForm> decode(Decoder&);

template<>
WEBCOMMON_API ErrorOr<void> encode(Encoder&, Web::HTML::AutofillValue const&);

template<>
WEBCOMMON_API ErrorOr<Web::HTML::AutofillValue> decode(Decoder&);

}
