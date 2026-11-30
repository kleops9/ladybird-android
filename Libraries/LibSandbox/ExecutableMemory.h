/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Error.h>

namespace Sandbox {

// Keeps every thread of the process from making memory executable from now on, so that an attacker who can write to its
// memory can't bring code of their own. Libraries can't be loaded from then on either.
ErrorOr<void> forbid_new_executable_memory();

}
