/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <LibGfx/AndroidHardwareBufferHandle.h>
#include <LibIPC/Decoder.h>
#include <LibIPC/Encoder.h>
#include <LibIPC/File.h>

#ifdef AK_OS_ANDROID
#    include <android/hardware_buffer.h>
#    include <poll.h>
#    include <sys/socket.h>
#    include <unistd.h>
#endif

namespace Gfx {

AndroidHardwareBufferHandle::AndroidHardwareBufferHandle(AHardwareBuffer* buffer, IntSize size)
    : m_buffer(buffer)
    , m_size(size)
{
}

AndroidHardwareBufferHandle::AndroidHardwareBufferHandle(AndroidHardwareBufferHandle&& other)
    : m_buffer(exchange(other.m_buffer, nullptr))
    , m_size(other.m_size)
{
}

AndroidHardwareBufferHandle& AndroidHardwareBufferHandle::operator=(AndroidHardwareBufferHandle&& other)
{
    if (this != &other) {
        AndroidHardwareBufferHandle released { move(*this) };
        m_buffer = exchange(other.m_buffer, nullptr);
        m_size = other.m_size;
    }
    return *this;
}

#ifdef AK_OS_ANDROID
ErrorOr<AndroidHardwareBufferHandle> AndroidHardwareBufferHandle::allocate(IntSize size)
{
    if (size.is_empty())
        return Error::from_string_literal("A hardware buffer needs pixels");
    AHardwareBuffer_Desc description {};
    description.width = static_cast<u32>(size.width());
    description.height = static_cast<u32>(size.height());
    description.layers = 1;
    description.format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
    description.usage = AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY;
    AHardwareBuffer* buffer = nullptr;
    if (auto result = AHardwareBuffer_allocate(&description, &buffer); result != 0)
        return Error::from_errno(-result);
    return AndroidHardwareBufferHandle { buffer, size };
}

AndroidHardwareBufferHandle AndroidHardwareBufferHandle::adopt(AHardwareBuffer* buffer)
{
    VERIFY(buffer);
    AHardwareBuffer_Desc description {};
    AHardwareBuffer_describe(buffer, &description);
    return AndroidHardwareBufferHandle { buffer, IntSize(static_cast<int>(description.width), static_cast<int>(description.height)) };
}

AndroidHardwareBufferHandle::~AndroidHardwareBufferHandle()
{
    if (m_buffer)
        AHardwareBuffer_release(m_buffer);
}

AndroidHardwareBufferHandle AndroidHardwareBufferHandle::clone() const
{
    VERIFY(m_buffer);
    AHardwareBuffer_acquire(m_buffer);
    return AndroidHardwareBufferHandle { m_buffer, m_size };
}
#else
ErrorOr<AndroidHardwareBufferHandle> AndroidHardwareBufferHandle::allocate(IntSize)
{
    return Error::from_string_literal("Hardware buffers are Android's");
}

AndroidHardwareBufferHandle AndroidHardwareBufferHandle::adopt(AHardwareBuffer*)
{
    VERIFY_NOT_REACHED();
}

AndroidHardwareBufferHandle::~AndroidHardwareBufferHandle()
{
    VERIFY(!m_buffer);
}

AndroidHardwareBufferHandle AndroidHardwareBufferHandle::clone() const
{
    VERIFY_NOT_REACHED();
}
#endif

}

namespace IPC {

template<>
ErrorOr<void> encode(Encoder& encoder, Gfx::AndroidHardwareBufferHandle const& handle)
{
#ifdef AK_OS_ANDROID
    // NB: Android sends a hardware buffer through a socket of its own, which keeps the message's boundaries. The buffer
    //     waits in the socket until the receiving process takes it, so only the other end of the socket goes over IPC.
    int sockets[2];
    if (::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sockets) < 0)
        return Error::from_errno(errno);
    auto result = AHardwareBuffer_sendHandleToUnixSocket(handle.buffer(), sockets[1]);
    ::close(sockets[1]);
    if (result != 0) {
        ::close(sockets[0]);
        return Error::from_errno(-result);
    }
    TRY(encoder.encode(IPC::File::adopt_fd(sockets[0])));
    return {};
#else
    (void)encoder;
    (void)handle;
    return Error::from_string_literal("Hardware buffers are Android's");
#endif
}

template<>
ErrorOr<Gfx::AndroidHardwareBufferHandle> decode(Decoder& decoder)
{
    auto socket = TRY(decoder.decode<IPC::File>());
#ifdef AK_OS_ANDROID
    // NB: The buffer is in the socket before the message is sent. A sender that put none there must not have this wait.
    pollfd poll_fd { .fd = socket.fd(), .events = POLLIN, .revents = 0 };
    if (::poll(&poll_fd, 1, 0) != 1)
        return Error::from_string_literal("No hardware buffer in its socket");
    AHardwareBuffer* buffer = nullptr;
    if (auto result = AHardwareBuffer_recvHandleFromUnixSocket(socket.fd(), &buffer); result != 0)
        return Error::from_errno(-result);
    return Gfx::AndroidHardwareBufferHandle::adopt(buffer);
#else
    (void)socket;
    return Error::from_string_literal("Hardware buffers are Android's");
#endif
}

}
