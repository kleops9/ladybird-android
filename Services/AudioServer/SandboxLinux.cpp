/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/LexicalPath.h>
#include <AudioServer/Sandbox.h>
#include <LibCore/Directory.h>
#include <LibCore/StandardPaths.h>
#include <LibCore/System.h>
#include <LibSandbox/Sandbox.h>
#include <LibSandbox/Seccomp.h>

namespace AudioServer {

ErrorOr<void> apply_sandbox(StringView)
{
    TRY(Sandbox::install_no_new_privileges());
    TRY(Sandbox::configure_runtime());

    auto executable_path = TRY(Core::System::current_executable_path());

#if defined(AK_OS_ANDROID)
    // AAudio plays and records through the system's audio service, which it talks to over Binder and shares buffers with.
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
    policy.allow_socket_pairs();
    // The audio service shares its buffers through Android's shared memory device, which opens for writing. The broker
    // lets only the devices be written.
    policy.allow_filesystem_writes();
    policy.allow_common_runtime();
    // The system loads the libraries of audio devices as they're asked for.
    policy.allow_executable_memory_mappings();
    TRY(policy.install());
    return {};
#else
    auto build_root = LexicalPath::dirname(LexicalPath::dirname(executable_path));

    Vector<Sandbox::PathRule> paths;
    // cpptrace opens loaded ELF objects when symbolizing in-process stack traces.
    TRY(Sandbox::add_path_if_exists(paths, executable_path, Sandbox::PathRule::Access::ReadOnly));
    TRY(Sandbox::add_path_if_exists(paths, LexicalPath::join(build_root, "lib"sv).string(), Sandbox::PathRule::Access::ReadOnly));
    TRY(Sandbox::add_loaded_library_directories(paths, build_root));
    TRY(Sandbox::add_path_if_exists(paths, "/proc/self"sv, Sandbox::PathRule::Access::ReadOnly));

    // libpulse still keeps its cookie and runtime files in these, so they stay readable.
    auto pulse_runtime_path = LexicalPath::join(TRY(Core::StandardPaths::runtime_directory()), "pulse"sv).string();
    TRY(Core::Directory::create(pulse_runtime_path, Core::Directory::CreateDirectories::Yes, 0700));
    TRY(Sandbox::add_path_if_exists(paths, pulse_runtime_path, Sandbox::PathRule::Access::ReadOnly));
    TRY(Sandbox::add_path_if_exists(paths, LexicalPath::join(Core::StandardPaths::config_directory(), "pulse"sv).string(), Sandbox::PathRule::Access::ReadOnly));
    TRY(Sandbox::restrict_filesystem(paths.span()));

    Sandbox::SeccompPolicy policy;
    policy.allow_readonly_file_opens();
    policy.allow_filesystem_metadata_queries();
    policy.allow_file_descriptor_operations();
    policy.allow_ipc();
    policy.allow_socket_pairs();
    policy.broker_unix_socket_connections();
    policy.allow_pulseaudio_client_file_operations();
    policy.allow_common_runtime();
    TRY(policy.install());
    return {};
#endif
}

}
