/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Array.h>
#include <AK/Types.h>
#include <LibSandbox/ExecutableMemory.h>
#include <errno.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <stddef.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace Sandbox {

#if defined(__aarch64__)

// Android filters the system calls of apps, and kills those that make one it doesn't allow, so a child tries it first.
static bool system_lets_processes_filter_system_calls()
{
    auto pid = fork();
    if (pid < 0)
        return false;
    if (pid == 0) {
        u32 action = SECCOMP_RET_ERRNO;
        _exit(syscall(__NR_seccomp, SECCOMP_GET_ACTION_AVAIL, 0, &action) == 0 ? 0 : 1);
    }
    int status = 0;
    pid_t waited_pid;
    do {
        waited_pid = waitpid(pid, &status, 0);
    } while (waited_pid < 0 && errno == EINTR);
    return waited_pid == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

ErrorOr<void> forbid_new_executable_memory()
{
    if (!system_lets_processes_filter_system_calls())
        return Error::from_string_literal("The system doesn't let the process filter its system calls");

    static constexpr u32 architecture_offset = offsetof(seccomp_data, arch);
    static constexpr u32 number_offset = offsetof(seccomp_data, nr);
    // The protection is the third argument of all three calls. Its low half comes first, as AArch64 is little-endian here.
    static constexpr u32 protection_offset = offsetof(seccomp_data, args) + 2 * sizeof(u64);

    // NB: Other architectures only run under a translator, which needs to make memory executable itself.
    sock_filter filter[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, architecture_offset),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_AARCH64, 1, 0),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, number_offset),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_mmap, 3, 0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_mprotect, 2, 0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_pkey_mprotect, 1, 0),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, protection_offset),
        BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, PROT_EXEC, 0, 1),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EACCES),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    sock_fprog program { .len = static_cast<u16>(array_size(filter)), .filter = filter };

    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) < 0)
        return Error::from_syscall("prctl(PR_SET_NO_NEW_PRIVS)"sv, errno);
    auto result = syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &program);
    if (result < 0)
        return Error::from_syscall("seccomp"sv, errno);
    if (result > 0)
        return Error::from_string_literal("A thread of the process has a filter of its own");

    // Under a translator, the filter is none.
    auto* page = mmap(nullptr, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (page != MAP_FAILED) {
        munmap(page, 4096);
        return Error::from_string_literal("Memory can still be made executable");
    }
    return {};
}

#else

ErrorOr<void> forbid_new_executable_memory()
{
    return Error::from_string_literal("Not implemented for this architecture");
}

#endif

}
