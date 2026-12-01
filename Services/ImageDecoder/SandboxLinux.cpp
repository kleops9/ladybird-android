/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <ImageDecoder/Sandbox.h>
#include <LibSandbox/Sandbox.h>
#include <LibSandbox/Seccomp.h>

namespace ImageDecoder {

ErrorOr<void> apply_sandbox(StringView)
{
    TRY(Sandbox::install_no_new_privileges());
    TRY(Sandbox::configure_runtime());
#if defined(AK_OS_ANDROID)
    Vector<Sandbox::PathRule> paths;
    TRY(Sandbox::add_android_system_paths(paths));
    TRY(Sandbox::restrict_filesystem(paths.span()));
#else
    TRY(Sandbox::restrict_filesystem());
#endif

    Sandbox::SeccompPolicy policy;
    policy.deny_readonly_filesystem_probes();
    policy.allow_file_descriptor_operations();
    policy.allow_ipc();
    policy.allow_common_runtime();
    TRY(policy.install());

    return {};
}

}
