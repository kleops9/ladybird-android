/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Types.h>
#include <LibGfx/Size.h>

struct AHardwareBuffer;

namespace Ladybird {

// Copies the top left `size` of an RGBA hardware buffer into RGBA memory with rows `destination_pitch` apart, through the
// GPU, as only the GPU and the system's compositor read the buffers that frames are painted into. Returns false if the
// GPU could not read it. Only for the main thread.
bool read_hardware_buffer(AHardwareBuffer*, Gfx::IntSize size, u8* destination, size_t destination_pitch);

}
