/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// The Hub's handlers of the messages that the Android port added to HubServer.ipc. They're built on every platform, as
// the endpoint has them, but only the Android UI sends these messages.

#include <AK/JsonArray.h>
#include <AK/JsonObject.h>
#include <AK/LexicalPath.h>
#include <Hub/Application.h>
#include <Hub/ConnectionFromUI.h>
#include <Hub/PlatformAuthenticatorInUI.h>
#include <LibCore/StandardPaths.h>
#include <LibURL/Parser.h>
#include <LibWebView/Application.h>
#include <LibWebView/MediaSessionCoordinator.h>
#include <LibWebView/PermissionManager.h>
#include <LibWebView/RequestServerManager.h>

namespace Hub {

void ConnectionFromUI::platform_authenticator_set_state(bool can_verify_user, Optional<ByteString> credentials_json)
{
    PlatformAuthenticatorInUI::set_state(can_verify_user, move(credentials_json));
}

void ConnectionFromUI::platform_authenticator_user_verified(u64 verification_id, bool is_verified)
{
    if (auto* authenticator = PlatformAuthenticatorInUI::the())
        authenticator->did_verify_user(verification_id, is_verified);
}

void ConnectionFromUI::set_upgrades_to_https(bool upgrades)
{
    auto& request_server_manager = WebView::RequestServerManager::the();
    request_server_manager.set_upgrades_to_https(upgrades);
    request_server_manager.on_upgrade_to_https = [](WebView::BrowsingSession const& session, String const& host) {
        if (auto* ui = ConnectionFromUI::the())
            ui->async_did_upgrade_to_https(host, session.is_private() == WebView::IsPrivate::Yes);
    };
}

void ConnectionFromUI::view_allow_host_without_https(u64 view_id, String host)
{
    if (auto* view = find_view(view_id))
        view->session().hosts_allowed_without_https.set(host.bytes_as_string_view().trim("."sv, TrimMode::Right).to_ascii_lowercase_string());
}

void ConnectionFromUI::media_pause_all(bool resume_later)
{
    using ResumeLater = WebView::MediaSessionCoordinator::ResumeLater;
    Application::the().media_session_coordinator().pause_all(resume_later ? ResumeLater::Yes : ResumeLater::No);
}

void ConnectionFromUI::media_resume_paused()
{
    Application::the().media_session_coordinator().resume_paused();
}

static StringView permission_decision_name(WebView::PermissionDecision decision)
{
    switch (decision) {
    case WebView::PermissionDecision::Allow:
        return "allow"sv;
    case WebView::PermissionDecision::AllowOnce:
        return "allow-once"sv;
    case WebView::PermissionDecision::Block:
        return "block"sv;
    }
    VERIFY_NOT_REACHED();
}

Messages::HubServer::SitePermissionDecisionsResponse ConnectionFromUI::site_permission_decisions()
{
    JsonArray decisions;
    for (auto name : Web::Permissions::PERMISSION_NAMES) {
        for (auto const& site : WebView::Application::default_session().permission_manager->site_decisions(name)) {
            JsonObject entry;
            entry.set("origin"sv, site.origin.serialize());
            entry.set("permission"sv, Web::Permissions::to_string(name));
            entry.set("decision"sv, permission_decision_name(site.decision));
            decisions.must_append(move(entry));
        }
    }
    return JsonValue { move(decisions) }.serialized().to_byte_string();
}

void ConnectionFromUI::set_site_permission_decision(ByteString origin, ByteString permission, ByteString decision)
{
    auto url = URL::Parser::basic_parse(origin);
    auto name = Web::Permissions::permission_name_from_string(permission);
    if (!url.has_value() || !name.has_value())
        return;

    Optional<WebView::PermissionDecision> new_decision;
    if (decision == "allow"sv)
        new_decision = WebView::PermissionDecision::Allow;
    else if (decision == "block"sv)
        new_decision = WebView::PermissionDecision::Block;
    else if (!decision.is_empty())
        return;

    WebView::Application::default_session().permission_manager->set_decision(*name, url->origin(), new_decision);
    // The pages' permission rows show the change.
    WebView::ViewImplementation::for_each_view([](WebView::ViewImplementation& view) {
        static_cast<View&>(view).push_state_to_ui();
        return IterationDecision::Continue;
    });
}

void ConnectionFromUI::clear_browsing_data(i64 since_milliseconds, bool history, bool cached_files, bool site_data)
{
    using Delete = WebView::Application::ClearBrowsingDataOptions::Delete;
    WebView::Application::ClearBrowsingDataOptions options;
    options.since = since_milliseconds > 0 ? UnixDateTime::from_milliseconds_since_epoch(since_milliseconds) : UnixDateTime::earliest();
    options.delete_history = history ? Delete::Yes : Delete::No;
    options.delete_cached_files = cached_files ? Delete::Yes : Delete::No;
    options.delete_site_data = site_data ? Delete::Yes : Delete::No;
    WebView::Application::the().clear_browsing_data(options)->when_rejected([](Error const& error) {
        dbgln("Unable to clear browsing data: {}", error);
    });
}

void ConnectionFromUI::view_request_page_content(u64 view_id, u64 request_id)
{
    if (auto* view = find_view(view_id))
        view->request_page_content(request_id);
    else
        async_view_page_content(view_id, request_id, Optional<URL::URL> {}, Optional<URL::URL> {}, String {}, String {});
}

void ConnectionFromUI::view_autofill(u64 view_id, Web::HTML::CrossProcessId document_id, Vector<Web::HTML::AutofillValue> values)
{
    if (auto* view = find_view(view_id))
        view->autofill(document_id, move(values));
}

void ConnectionFromUI::view_take_full_screenshot(u64 view_id, u64 request_id)
{
    auto* view = find_view(view_id);
    if (!view) {
        async_view_did_take_full_screenshot(view_id, request_id, {});
        return;
    }
    // NB: The picture goes to the cache rather than the downloads, where the UI deletes it once it has printed it.
    auto destination = LexicalPath::join(Core::StandardPaths::cache_directory(), ByteString::formatted("page-{}-{}.png", view_id, request_id));
    view->take_screenshot(WebView::ViewImplementation::ScreenshotType::Full, move(destination))
        ->when_resolved([view_id, request_id](auto const& path) {
            if (auto* ui = ConnectionFromUI::the())
                ui->async_view_did_take_full_screenshot(view_id, request_id, path.string());
        })
        .when_rejected([view_id, request_id](auto const& error) {
            dbgln("Unable to picture the page: {}", error);
            if (auto* ui = ConnectionFromUI::the())
                ui->async_view_did_take_full_screenshot(view_id, request_id, {});
        });
}

}
