/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Types.h>

namespace RequestServer {

// What a connection to a host tells the RequestServers of a session about it, see LocalNetworkGuard.
enum class HostLocation : u8 {
    // It had an address on the internet, without TLS.
    Internet,
    // A host of this registrable domain had an address on the local network, and the user navigated to it.
    NavigatedLocalNetwork,
};

}
