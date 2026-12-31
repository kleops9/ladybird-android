/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Optional.h>
#include <AK/RefCounted.h>
#include <AK/RefPtr.h>
#include <AK/String.h>
#include <LibURL/URL.h>
#include <RequestServer/HostLocation.h>
#include <curl/curl.h>

namespace RequestServer {

// Keeps the pages of sites on the internet from reaching devices on the user's network, as in
// https://wicg.github.io/local-network-access/, but without a prompt. Top-level navigations may go there, and so may the
// pages that they load from there.
// NB: This looks at the addresses that curl connects to, so it holds whatever the names in URLs resolve to.
class LocalNetworkGuard : public RefCounted<LocalNetworkGuard> {
public:
    // What the guard needs of the network isolation key of a request.
    struct IsolationKey {
        String top_level_site;
        bool is_cross_site_main_frame_navigation { false };
        // Whether the request is any top-level navigation, also one that a document of the same site initiated.
        bool is_main_frame_navigation { false };
    };

    // Pages of opaque origins have no network isolation key, and neither do some requests that pages only cause. Nothing
    // guards the browser's own requests, which have none either.
    enum class CausedBy : u8 {
        Page,
        Browser,
    };
    static RefPtr<LocalNetworkGuard> create(URL::URL const&, Optional<IsolationKey> const&, CausedBy);

    // The host is one that the user navigated to, or the registrable domain of one that they came to from another site. Returns whether it was new. The UI process passes on the hosts that the other RequestServers of the session
    // reach, as the one that makes a navigation need not be the one that makes the requests of its document.
    static bool remember_host(String const&, HostLocation);

    // The handle must not outlive the guard, and must not use a proxy, whose address this would take for the server's.
    void install(CURL*);

private:
    enum class Access : u8 {
        Refused,
        // The hosts of the site get to be ones that its pages may reach.
        Navigation,
        // Only the host itself gets to be one that the pages of its site may reach, as those can navigate by themselves.
        SameSiteNavigation,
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

// The guard as the service, which is in Rust, sees it (Rust/src/network_guards.rs). Strings are UTF-8.
extern "C" {
// Implemented by the service: the guard reached a host that the other RequestServers of the session should know of.
void requestserver_service_did_reach_host(u8 const* host, size_t host_length, u8 location);

// The guard of a request, or null if nothing guards it. The service releases it once no handle uses it.
void* requestserver_local_network_guard_create(u8 const* url, size_t url_length, bool has_isolation_key, u8 const* top_level_site, size_t top_level_site_length, bool is_cross_site_main_frame_navigation, bool is_main_frame_navigation, bool caused_by_browser);
void requestserver_local_network_guard_install(void* guard, CURL* handle);
void requestserver_local_network_guard_release(void* guard);
bool requestserver_local_network_guard_remember_host(u8 const* host, size_t host_length, u8 location);
}
