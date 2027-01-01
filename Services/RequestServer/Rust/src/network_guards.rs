/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

//! What keeps pages from the local network, and asks for Certificate Transparency, on Android. Both are in C++
//! (LocalNetworkGuard.cpp and CertificateTransparency.cpp), and do nothing unless the app turns them on, with
//! `LADYBIRD_GUARD_LOCAL_NETWORK` and `LADYBIRD_CT_LOGS`. Elsewhere, nothing guards anything here.

use std::cell::RefCell;
use std::rc::Weak;

use crate::curl_sys::CURL;
use crate::ipc_types::{HTTP_NetworkIsolationKey, RequestServer_HostLocation};
use crate::openssl_sys::SSL_CTX;
use crate::server::Server;

#[cfg(target_os = "android")]
mod ffi {
    use core::ffi::c_void;

    use crate::curl_sys::CURL;
    use crate::openssl_sys::SSL_CTX;

    unsafe extern "C" {
        pub fn requestserver_local_network_guard_create(
            url: *const u8,
            url_length: usize,
            has_isolation_key: bool,
            top_level_site: *const u8,
            top_level_site_length: usize,
            is_cross_site_main_frame_navigation: bool,
            is_main_frame_navigation: bool,
            caused_by_browser: bool,
        ) -> *mut c_void;
        pub fn requestserver_local_network_guard_install(guard: *mut c_void, handle: *mut CURL);
        pub fn requestserver_local_network_guard_release(guard: *mut c_void);
        pub fn requestserver_local_network_guard_remember_host(
            host: *const u8,
            host_length: usize,
            location: u8,
        ) -> bool;
        pub fn requestserver_require_certificate_transparency(ssl_context: *mut SSL_CTX);
    }
}

thread_local! {
    /// The server that tells the UI process of the hosts that guards reach.
    static SERVER: RefCell<Weak<Server>> = const { RefCell::new(Weak::new()) };
}

pub fn set_server(server: Weak<Server>) {
    SERVER.with(|slot| slot.replace(server));
}

/// Who a request is for, which decides whether it may reach the local network.
#[derive(Clone, Copy, PartialEq, Eq)]
pub enum CausedBy {
    Page,
    /// The browser's own requests, which nothing guards unless they have a network isolation key.
    Browser,
}

/// Decides which addresses the easy handles that it's installed in may connect to. It must outlive their transfers.
pub struct LocalNetworkGuard {
    #[cfg(target_os = "android")]
    guard: core::ptr::NonNull<core::ffi::c_void>,
}

impl LocalNetworkGuard {
    /// The guard of a request for `url`, or None if nothing guards it. A request through a proxy has none, as the
    /// proxy's address is all that the guard would see.
    #[cfg_attr(not(target_os = "android"), allow(unused_variables))]
    pub fn create(
        url: &str,
        key: Option<&HTTP_NetworkIsolationKey>,
        is_main_frame_navigation: bool,
        caused_by: CausedBy,
    ) -> Option<Self> {
        #[cfg(target_os = "android")]
        {
            let top_level_site = key.map(|key| key.top_level_site.to_string_lossy()).unwrap_or_default();
            // SAFETY: The strings are alive for the call, which copies what it keeps.
            let guard = unsafe {
                ffi::requestserver_local_network_guard_create(
                    url.as_ptr(),
                    url.len(),
                    key.is_some(),
                    top_level_site.as_ptr(),
                    top_level_site.len(),
                    key.is_some_and(|key| key.is_cross_site_main_frame_navigation),
                    is_main_frame_navigation,
                    caused_by == CausedBy::Browser,
                )
            };
            core::ptr::NonNull::new(guard).map(|guard| Self { guard })
        }
        #[cfg(not(target_os = "android"))]
        None
    }

    /// Has the handle ask the guard before it connects, and before it reuses a connection.
    ///
    /// # Safety
    /// `handle` must be a live easy handle, which uses no proxy, and which only transfers while this guard lives.
    #[cfg_attr(not(target_os = "android"), allow(unused_variables))]
    pub unsafe fn install(&self, handle: *mut CURL) {
        // SAFETY: The guard is alive, and the caller vouches for the handle.
        #[cfg(target_os = "android")]
        unsafe {
            ffi::requestserver_local_network_guard_install(self.guard.as_ptr(), handle)
        };
    }
}

impl Drop for LocalNetworkGuard {
    fn drop(&mut self) {
        // SAFETY: create() gave this guard a reference, which goes with it.
        #[cfg(target_os = "android")]
        unsafe {
            ffi::requestserver_local_network_guard_release(self.guard.as_ptr())
        };
    }
}

/// Remembers a host that another RequestServer of the session reached, as the UI process passes it on.
#[cfg_attr(not(target_os = "android"), allow(unused_variables))]
pub fn remember_host(host: &str, location: RequestServer_HostLocation) {
    // SAFETY: The string is alive for the call, which copies it.
    #[cfg(target_os = "android")]
    unsafe {
        ffi::requestserver_local_network_guard_remember_host(host.as_ptr(), host.len(), location as u8);
    }
}

/// Refuses certificates of the context's connections that aren't in enough logs of Certificate Transparency.
///
/// # Safety
/// `ssl_context` must be a live SSL context of the OpenSSL that is linked here.
#[cfg_attr(not(target_os = "android"), allow(unused_variables))]
pub unsafe fn require_certificate_transparency(ssl_context: *mut SSL_CTX) {
    // SAFETY: The caller vouches for the context.
    #[cfg(target_os = "android")]
    unsafe {
        ffi::requestserver_require_certificate_transparency(ssl_context)
    };
}

/// Called by a guard that reached a host, which the other RequestServers of the session are to know of.
#[cfg(target_os = "android")]
#[unsafe(no_mangle)]
pub extern "C" fn requestserver_service_did_reach_host(host: *const u8, host_length: usize, location: u8) {
    use crate::ipc_types::RequestServer_HostLocation as HostLocation;
    let location = match location {
        0 => HostLocation::Internet,
        1 => HostLocation::NavigatedLocalNetwork,
        _ => return,
    };
    // SAFETY: The guard passes a host that is alive for the call.
    let host = unsafe { std::slice::from_raw_parts(host, host_length) };
    let Ok(host) = std::str::from_utf8(host) else {
        return;
    };
    let Some(server) = SERVER.with(|slot| slot.borrow().upgrade()) else {
        return;
    };
    server.post_to_control(crate::ipc_types::request_server_control_client::messages::ReachedHost {
        host: host.into(),
        location,
    });
}
