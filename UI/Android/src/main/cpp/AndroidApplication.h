/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/String.h>
#include <Hub/HubClientEndpoint.h>
#include <LibGfx/ShareableBitmap.h>
#include <LibWebCommon/MediaSession/MediaSessionState.h>
#include <LibWebCommon/NotificationsAPI/NotificationData.h>

namespace Ladybird {

// What the Hub asks of the app as a whole, which LadybirdActivity.kt does.
struct AndroidApplication {
    static void open_url_in_new_tab(String const& url, bool activate, bool is_private);
    static void set_clipboard_text(String const&);
    static String clipboard_text();
    static void download_changed(Hub::DownloadState const&);
    static void did_upgrade_to_https(String const& host, bool is_private);
    static void media_playing_changed(bool is_any_playing);
    // What plays now, for Android's media controls: that of the page that last started playing, or none.
    static void media_session_changed(Optional<Web::MediaSession::MediaSessionState> const&);

    // What the Hub asks of the location, mirrored in LadybirdActivity.kt.
    enum class GeolocationRequest : int {
        Start,
        Position,
        CancelPosition,
        Watch,
        StopWatching,
    };
    static void geolocation_request(GeolocationRequest, u64 id);

    static void show_notification(u64 id, Optional<u64> replaces, Web::NotificationsAPI::NotificationData const&, String const& attribution, Optional<Gfx::ShareableBitmap> const& icon);
    static void close_notification(u64 id);

    static void request_microphone_authorization();
};

}
