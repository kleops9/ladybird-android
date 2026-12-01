/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/AtomicRefCounted.h>
#include <AK/ByteString.h>
#include <AK/Error.h>
#include <AK/NonnullOwnPtr.h>
#include <AK/NonnullRefPtr.h>
#include <AK/Noncopyable.h>
#include <AK/Span.h>
#include <AK/StringView.h>
#include <AK/Vector.h>
#include <LibSandbox/Sandbox.h>
#include <limits.h>
#include <sys/stat.h>

namespace Sandbox {

namespace Detail {

static constexpr u32 file_broker_magic = 0x4c424652u;

enum class FileBrokerOperation : u32 {
    Open,
    Access,
    Stat,
    SymlinkStat,
    ReadLink,
    MakeDirectory,
    RemoveFile,
    RemoveDirectory,
    Rename,
    // The address travels in the first path field, and the socket as the first descriptor.
    BindSocket,
    // Likewise.
    ConnectSocket,
};

struct FileBrokerRequest {
    u32 magic;
    u32 operation;
    i32 flags;
    u32 mode;
    u32 path_length;
    u32 second_path_length;
    // Bit 0 says a descriptor for resolving the first path was attached, bit 1 the same for the second path.
    u32 directory_fd_mask;
    char path[PATH_MAX];
    char second_path[PATH_MAX];
};

struct FileBrokerResponse {
    u32 magic;
    i32 error;
    u32 link_length;
    struct stat stat_result;
    char link[PATH_MAX];
};

#if defined(AK_OS_ANDROID)
// How a helper tells its HostedFileBroker the rules to go by. The last message has no path.
struct FileBrokerRuleMessage {
    u32 magic;
    u32 access;
    u32 is_directory;
    char requested_path[PATH_MAX];
    char resolved_path[PATH_MAX];
};
#endif

// The socket that the SIGSYS handler sends its requests to.
int file_broker_socket();

// Sends every system call that takes a path to the broker or refuses it, and allows everything else, so that the helper
// is confined from the moment the broker runs. The helper's own policy stacks on top of this when it installs it.
[[nodiscard]] ErrorOr<void> install_file_system_filter();

}

// A path rule after its symbolic links were followed. The two paths are the same if there were none.
struct ResolvedPathRule {
    ByteString requested_path;
    ByteString resolved_path;
    PathRule::Access access { PathRule::Access::ReadOnly };
    bool is_directory { false };
};

enum class FileBrokerAccess {
    // Knowing that the path exists, which every directory above an allowed path needs for its path to be resolved.
    Metadata,
    Read,
    Write,
    // Making, removing or renaming the entry itself, which only a writable directory above it allows.
    ChangeEntry,
};

// Decides on canonical paths, which contain no symbolic links.
[[nodiscard]] bool file_broker_allows(ReadonlySpan<ResolvedPathRule>, StringView canonical_path, FileBrokerAccess);

// Seccomp can't read the paths that a process passes to the kernel, so it can't tell which files a process opens. On a
// kernel without Landlock, the seccomp policy instead traps every system call that takes a
// path, and a process forked from the helper does the work if the path is one the helper may use. The helper must have
// only one thread, and must not have installed its seccomp policy yet. The broker exits when the helper does.
[[nodiscard]] ErrorOr<void> start_file_broker(ReadonlySpan<PathRule>);

#if defined(AK_OS_ANDROID)
// Android counts every process that an app forks towards a limit that's shared by all apps, and ends apps' processes beyond
// it, so a broker of its own for every helper would cost too much. The process that launches the helpers has a thread for
// each of them instead. The helper tells it the rules before anything from the web reaches it, and they can't change later.
class HostedFileBroker {
    AK_MAKE_NONCOPYABLE(HostedFileBroker);
    AK_MAKE_NONMOVABLE(HostedFileBroker);

public:
    AK_ALLOC_WITH_KMALLOC;

    // The helper finds the number of its descriptor in this environment variable.
    static constexpr auto environment_variable = "LADYBIRD_FILE_BROKER_FD";

    static ErrorOr<NonnullOwnPtr<HostedFileBroker>> create();
    ~HostedFileBroker();

    int helper_fd() const { return m_helper_fd; }
    // Whether the helper may connect sockets, to any internet address and to the socket with which bionic has netd mark
    // internet sockets. It can't connect any by itself.
    enum class MayConnectSockets {
        No,
        Yes,
    };

    // Once the helper is running. Its descriptor is closed here.
    ErrorOr<void> start(pid_t helper_pid, ByteString helper_name, MayConnectSockets);

private:
    struct Context;

    HostedFileBroker(NonnullRefPtr<Context>, int helper_fd);

    static void* run(void*);

    NonnullRefPtr<Context> m_context;
    int m_helper_fd { -1 };
};
#endif

// Tells the seccomp policy to trap system calls that take a path, in place of allowing them.
[[nodiscard]] bool file_broker_is_active();

}
