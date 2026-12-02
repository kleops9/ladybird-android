/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/LexicalPath.h>
#include <CameraServer/Sandbox.h>
#include <LibCore/StandardPaths.h>
#include <LibCore/System.h>
#include <LibSandbox/Sandbox.h>
#include <LibSandbox/Seccomp.h>

#if defined(AK_OS_ANDROID)
#    include <android/hardware_buffer.h>
#endif

namespace CameraServer {

ErrorOr<void> apply_sandbox(StringView)
{
    TRY(Sandbox::install_no_new_privileges());
    TRY(Sandbox::configure_runtime());

    auto executable_path = TRY(Core::System::current_executable_path());

#if defined(AK_OS_ANDROID)
    // The camera service answers over Binder, on the threads that the backend started, and hands over its pictures in
    // graphics buffers. Reading one loads the system's graphics buffer mapper, which looks for its service by files that
    // the sandbox hides, so a buffer is read once before.
    {
        AHardwareBuffer_Desc description {};
        description.width = 16;
        description.height = 16;
        description.layers = 1;
        description.format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
        description.usage = AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
        AHardwareBuffer* buffer = nullptr;
        if (AHardwareBuffer_allocate(&description, &buffer) == 0) {
            void* address = nullptr;
            if (AHardwareBuffer_lock(buffer, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN, -1, nullptr, &address) == 0)
                AHardwareBuffer_unlock(buffer, nullptr);
            AHardwareBuffer_release(buffer);
        } else {
            warnln("CameraServer: Could not read a graphics buffer before the sandbox");
        }
    }
    Vector<Sandbox::PathRule> paths;
    Sandbox::open_android_binder();
    TRY(Sandbox::add_android_device_paths(paths));
    TRY(Sandbox::add_path_if_exists(paths, LexicalPath::dirname(executable_path), Sandbox::PathRule::Access::ReadAndExecute));
    TRY(Sandbox::add_loaded_library_directories(paths));
    TRY(Sandbox::restrict_filesystem(paths.span()));

    Sandbox::SeccompPolicy policy;
    policy.allow_android_device_operations();
    policy.allow_readonly_file_opens();
    policy.allow_filesystem_metadata_queries();
    policy.allow_file_descriptor_operations();
    policy.allow_ipc();
    policy.allow_epoll();
    policy.allow_socket_pairs();
    policy.allow_gpu_device_operations();
    // Graphics buffers and shared memory are opened for writing; the broker lets only the devices be written.
    policy.allow_filesystem_writes();
    policy.allow_common_runtime();
    // The system loads the libraries of the graphics buffer mapper as they're needed.
    policy.allow_executable_memory_mappings();
    TRY(policy.install());
    return {};
#else
    auto build_root = LexicalPath::dirname(LexicalPath::dirname(executable_path));

    Vector<Sandbox::PathRule> paths;
    // cpptrace opens loaded ELF objects when symbolizing in-process stack traces.
    TRY(Sandbox::add_path_if_exists(paths, executable_path, Sandbox::PathRule::Access::ReadOnly));
    TRY(Sandbox::add_path_if_exists(paths, LexicalPath::join(build_root, "lib"sv).string(), Sandbox::PathRule::Access::ReadOnly));
    // PipeWire's modules and plugins are among these: it loaded them before this, and looks for them again after.
    TRY(Sandbox::add_loaded_library_directories(paths, build_root));
    TRY(Sandbox::add_path_if_exists(paths, "/proc/self"sv, Sandbox::PathRule::Access::ReadOnly));
    // PipeWire's library reads its configuration whenever it is set up, which is once the sandbox is on.
    for (auto directory : { "/usr/share/pipewire"sv, "/usr/local/share/pipewire"sv, "/etc/pipewire"sv })
        TRY(Sandbox::add_path_if_exists(paths, directory, Sandbox::PathRule::Access::ReadOnly));
    TRY(Sandbox::add_path_if_exists(paths, LexicalPath::join(Core::StandardPaths::config_directory(), "pipewire"sv).string(), Sandbox::PathRule::Access::ReadOnly));
    TRY(Sandbox::restrict_filesystem(paths.span()));

    // No camera is opened here: the pictures come over the one socket the broker connects, in memory the daemon shares.
    Sandbox::SeccompPolicy policy;
    policy.allow_readonly_file_opens();
    policy.allow_filesystem_metadata_queries();
    policy.allow_file_descriptor_operations();
    policy.allow_ipc();
    policy.allow_epoll();
    policy.allow_socket_pairs();
    policy.broker_unix_socket_connections();
    // PipeWire names its threads by writing to /proc, and carries on when it can't.
    policy.refuse_writable_file_opens();
    policy.allow_common_runtime();
    TRY(policy.install());
    return {};
#endif
}

}
