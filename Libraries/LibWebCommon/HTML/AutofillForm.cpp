/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <LibIPC/Decoder.h>
#include <LibIPC/Encoder.h>
#include <LibWebCommon/HTML/AutofillForm.h>
#include <LibWebCommon/PixelUnitsCodecs.h>

template<>
ErrorOr<void> IPC::encode(Encoder& encoder, Web::HTML::AutofillField const& field)
{
    TRY(encoder.encode(field.id));
    TRY(encoder.encode(field.type));
    TRY(encoder.encode(field.name));
    TRY(encoder.encode(field.html_id));
    TRY(encoder.encode(field.autocomplete));
    TRY(encoder.encode(field.placeholder));
    TRY(encoder.encode(field.value));
    TRY(encoder.encode(field.is_focused));
    TRY(encoder.encode(field.rect));
    return {};
}

template<>
ErrorOr<Web::HTML::AutofillField> IPC::decode(Decoder& decoder)
{
    Web::HTML::AutofillField field;
    field.id = TRY(decoder.decode<Web::UniqueNodeID>());
    field.type = TRY(decoder.decode<Utf16String>());
    field.name = TRY(decoder.decode<Utf16String>());
    field.html_id = TRY(decoder.decode<Utf16String>());
    field.autocomplete = TRY(decoder.decode<Utf16String>());
    field.placeholder = TRY(decoder.decode<Utf16String>());
    field.value = TRY(decoder.decode<Utf16String>());
    field.is_focused = TRY(decoder.decode<bool>());
    field.rect = TRY(decoder.decode<Web::DevicePixelRect>());
    return field;
}

template<>
ErrorOr<void> IPC::encode(Encoder& encoder, Web::HTML::AutofillForm const& form)
{
    TRY(encoder.encode(form.document_id));
    TRY(encoder.encode(form.fields));
    return {};
}

template<>
ErrorOr<Web::HTML::AutofillForm> IPC::decode(Decoder& decoder)
{
    auto document_id = TRY(decoder.decode<Web::HTML::CrossProcessId>());
    auto fields = TRY(decoder.decode<Vector<Web::HTML::AutofillField>>());
    return Web::HTML::AutofillForm { document_id, move(fields) };
}

template<>
ErrorOr<void> IPC::encode(Encoder& encoder, Web::HTML::AutofillValue const& value)
{
    TRY(encoder.encode(value.field_id));
    TRY(encoder.encode(value.value));
    return {};
}

template<>
ErrorOr<Web::HTML::AutofillValue> IPC::decode(Decoder& decoder)
{
    auto field_id = TRY(decoder.decode<Web::UniqueNodeID>());
    auto value = TRY(decoder.decode<Utf16String>());
    return Web::HTML::AutofillValue { field_id, move(value) };
}
