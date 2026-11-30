/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/String.h>
#include <LibWebCommon/HTML/AutofillForm.h>

namespace WebView {

// A form along with the site of its document, as the browser process knows it.
struct AutofillFormOfSite {
    Web::HTML::AutofillForm form;
    String scheme;
    String host;
};

}
