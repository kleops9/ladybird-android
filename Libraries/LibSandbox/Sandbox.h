/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/ByteString.h>
#include <AK/Error.h>
#include <AK/Optional.h>
#include <AK/Platform.h>
#include <AK/RefPtr.h>
#include <AK/Span.h>
#include <AK/StringView.h>
#include <AK/Vector.h>
#include <LibSandbox/Policy.h>

namespace Core {

class ProcessLaunchSandbox;

}

namespace Sandbox {

// A policy is enforced at two points. The process that starts a helper prepares the launch before the helper exists,
// which returns what to start the helper in on a system that confines a process from outside, and nothing on the
// others. The helper then enters its sandbox once it has opened what it needs, which is where the other systems
// confine it.
[[nodiscard]] ErrorOr<RefPtr<Core::ProcessLaunchSandbox>> prepare_launch(Policy const&);

#if !defined(AK_OS_LINUX) && !defined(AK_OS_MACOS)
// On Linux and macOS, a helper enters through the apply_sandbox() of its own, which adds what only that system and
// that helper need.
[[nodiscard]] ErrorOr<void> enter(Policy const&);
#endif

#if defined(AK_OS_MACOS)
using SeatbeltPath = PathRule;

struct SeatbeltProfile {
    ReadonlySpan<SeatbeltPath> paths {};
    NetworkAccess network_access { NetworkAccess::Denied };
    ReadonlySpan<ByteString> executable_paths {};
    ReadonlySpan<StringView> iokit_user_client_classes {};

    // The bootstrap name of the Browser endpoint that the helper connects to after installing the sandbox.
    StringView mach_server_name {};
    SystemService system_services { SystemService::None };
};
#endif

[[nodiscard]] ErrorOr<void> install_no_new_privileges();
[[nodiscard]] ErrorOr<void> configure_runtime();

// Whether LADYBIRD_SANDBOX_DEBUG asks the sandbox to log what it refuses. On Linux, the file broker then confines the
// file system even where Landlock exists, because Landlock refuses a path without telling the process, and the broker
// can log it.
[[nodiscard]] bool sandbox_debugging_is_enabled();

#if defined(AK_OS_LINUX)
[[nodiscard]] ErrorOr<void> add_path_if_exists(Vector<PathRule>& paths, StringView path, PathRule::Access);
[[nodiscard]] ErrorOr<void> add_loaded_library_directories(Vector<PathRule>& paths, Optional<StringView> root = {});
[[nodiscard]] ErrorOr<void> restrict_filesystem(ReadonlySpan<PathRule> = {});
// Whether restrict_filesystem() also kept this process from signalling any process outside its own tree.
[[nodiscard]] bool signals_stay_within_the_process_tree();
[[nodiscard]] ErrorOr<void> add_gpu_driver_paths(Vector<PathRule>& paths);
#    if defined(AK_OS_ANDROID)
// What bionic reads in any process.
[[nodiscard]] ErrorOr<void> add_android_system_paths(Vector<PathRule>& paths);
// What the media and graphics helpers reach the system's services and drivers through: the system's own code and
// settings, Binder, shared memory and the GPU's device files. None of it holds anything of the user's.
[[nodiscard]] ErrorOr<void> add_android_device_paths(Vector<PathRule>& paths);
// Connects to Binder and starts the thread that serves it. Binder belongs to the process that opens it, so the file
// broker can't open it for a helper, which has to before its sandbox.
void open_android_binder();
// Finds the system's codecs and connects to their services, which a sandboxed helper couldn't: MediaCodec finds the
// services the first time it creates a codec, by files that the sandbox hides and over the hardware services' Binder,
// which belongs to the process that opens it as well. Also opens Binder.
void prepare_android_media_codecs();
#    endif
#endif

#if defined(AK_OS_MACOS)
[[nodiscard]] ErrorOr<void> add_seatbelt_path_if_exists(Vector<SeatbeltPath>& paths, StringView path, SeatbeltPath::Access);
[[nodiscard]] ErrorOr<void> apply_macos_sandbox(SeatbeltProfile const&);

// Returns the .app bundle that contains the executable, if the executable is in the bundle's Contents/MacOS directory.
[[nodiscard]] Optional<ByteString> application_bundle_for_executable(StringView executable_path);
#endif

}
