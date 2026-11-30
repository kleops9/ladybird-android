/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

// Only include this header from .cpp files, see CURL.h.

#include <AK/Optional.h>
#include <AK/RefCounted.h>
#include <AK/RefPtr.h>
#include <AK/String.h>
#include <LibHTTP/NetworkIsolationKey.h>
#include <LibURL/URL.h>
#include <RequestServer/CURL.h>
#include <RequestServer/HostLocation.h>

namespace RequestServer {

// Keeps the pages of sites on the internet from reaching devices on the user's network, as in
// https://wicg.github.io/local-network-access/, but without a prompt. Top-level navigations may go there, and so may the
// pages that they load from there.
// NB: This looks at the addresses that curl connects to, so it holds whatever the names in URLs resolve to.
class LocalNetworkGuard : public RefCounted<LocalNetworkGuard> {
public:
    // Pages of opaque origins have no network isolation key, and neither do some requests that pages only cause. Nothing
    // guards the browser's own requests, which have none either.
    enum class CausedBy : u8 {
        Page,
        Browser,
    };
    static RefPtr<LocalNetworkGuard> create(URL::URL const&, Optional<HTTP::NetworkIsolationKey> const&, CausedBy);

    // The host is the registrable domain of one that the user navigated to. Returns whether it was new. The UI process passes on the hosts that the other RequestServers of the session
    // reach, as the one that makes a navigation need not be the one that makes the requests of its document.
    static bool remember_host(String const&, HostLocation);

    // The handle must not outlive the guard, and must not use a proxy, whose address this would take for the server's.
    void install(CURL*);

private:
    enum class Access : u8 {
        Refused,
        // The hosts of the site get to be ones that its pages may reach.
        Navigation,
        Allowed,
    };

    LocalNetworkGuard(String host, bool is_domain, bool is_authenticated, bool is_same_site, Access);

    void did_reach_host(HostLocation) const;
    bool may_connect_to(bool address_is_local);

    static curl_socket_t open_socket(void*, curlsocktype, curl_sockaddr*);
    static int before_request(void*, char* address, char*, int, int);

    String m_host;
    String m_domain;
    bool m_is_domain { false };
    bool m_is_authenticated { false };
    bool m_is_same_site { false };
    Access m_access { Access::Refused };
};

}
