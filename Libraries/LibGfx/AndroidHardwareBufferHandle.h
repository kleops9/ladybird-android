/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Error.h>
#include <AK/Noncopyable.h>
#include <LibGfx/Size.h>
#include <LibIPC/Forward.h>

struct AHardwareBuffer;

namespace Gfx {

// A reference to an Android hardware buffer: memory that the GPU paints into, and that the system's compositor shows
// as it is, without a copy. Another process gets the buffer through a socket, as Android sends hardware buffers, and
// the socket is what goes over IPC.
// NB: The buffer's pixels are always AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM with premultiplied alpha.
class AndroidHardwareBufferHandle {
    AK_MAKE_NONCOPYABLE(AndroidHardwareBufferHandle);

public:
    // Allocates a buffer that the GPU paints into and samples, and the system's compositor shows.
    static ErrorOr<AndroidHardwareBufferHandle> allocate(IntSize);
    // Takes over the reference to the buffer that the caller holds.
    static AndroidHardwareBufferHandle adopt(AHardwareBuffer*);

    AndroidHardwareBufferHandle(AndroidHardwareBufferHandle&&);
    AndroidHardwareBufferHandle& operator=(AndroidHardwareBufferHandle&&);
    ~AndroidHardwareBufferHandle();

    // Another reference to the same buffer.
    AndroidHardwareBufferHandle clone() const;

    AHardwareBuffer* buffer() const { return m_buffer; }
    IntSize size() const { return m_size; }

private:
    AndroidHardwareBufferHandle(AHardwareBuffer*, IntSize);

    AHardwareBuffer* m_buffer { nullptr };
    IntSize m_size;
};

}

namespace IPC {

template<>
ErrorOr<void> encode(Encoder&, Gfx::AndroidHardwareBufferHandle const&);

template<>
ErrorOr<Gfx::AndroidHardwareBufferHandle> decode(Decoder&);

}
