/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Base64.h>
#include <AK/HashMap.h>
#include <AK/JsonArray.h>
#include <AK/JsonObject.h>
#include <AK/JsonValue.h>
#include <LibCore/EventLoop.h>
#include <Hub/Application.h>
#include <Hub/ConnectionFromUI.h>
#include <Hub/Proxies.h>
#include <LibWebView/Application.h>

namespace Hub {

static HashMap<u64, PictureInPictureWindowInUI*> s_picture_in_picture_windows;

PictureInPictureWindowInUI::PictureInPictureWindowInUI(View& view, u64 owner_view_id, Gfx::IntSize video_size, Gfx::IntSize initial_size)
    : m_view(view)
    , m_view_id(view.view_id())
    , m_size(initial_size)
{
    s_picture_in_picture_windows.set(m_view_id, this);
    report_page_close_of(view);
    if (auto* ui = ConnectionFromUI::the())
        ui->async_pip_open(m_view_id, owner_view_id, video_size);
}

PictureInPictureWindowInUI::~PictureInPictureWindowInUI()
{
    s_picture_in_picture_windows.remove(m_view_id);
    if (auto* ui = ConnectionFromUI::the())
        ui->async_pip_close(m_view_id);
}

PictureInPictureWindowInUI* PictureInPictureWindowInUI::find(u64 view_id)
{
    return s_picture_in_picture_windows.get(view_id).value_or(nullptr);
}

void PictureInPictureWindowInUI::did_resize(Gfx::IntSize size)
{
    m_size = size;
    if (on_resize)
        on_resize(size);
}

void PictureInPictureWindowInUI::did_close(bool video_keeps_playing)
{
    if (on_close)
        on_close(video_keeps_playing ? VideoKeepsPlaying::Yes : VideoKeepsPlaying::No);
}

void PictureInPictureWindowInUI::hide()
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_pip_hide(m_view_id);
}

void PictureInPictureWindowInUI::set_video_size(Gfx::IntSize video_size)
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_pip_set_video_size(m_view_id, video_size);
}

void MediaSessionPlatformBackendInUI::update(Optional<WebView::NowPlayingState> const& state)
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_media_session_update(state);
}

void MediaSessionPlatformBackendInUI::is_any_playing_changed(bool is_any_playing)
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_media_is_any_playing_change(is_any_playing);
}

static NotificationBackendInUI* s_notification_backend;

NotificationBackendInUI::NotificationBackendInUI()
{
    s_notification_backend = this;
}

NotificationBackendInUI::~NotificationBackendInUI()
{
    s_notification_backend = nullptr;
}

NotificationBackendInUI* NotificationBackendInUI::the()
{
    return s_notification_backend;
}

void NotificationBackendInUI::show(WebView::PlatformNotification const& notification)
{
    Optional<Gfx::ShareableBitmap> icon;
    if (notification.icon)
        icon = notification.icon->to_shareable_bitmap();
    if (auto* ui = ConnectionFromUI::the())
        ui->async_notification_show(notification.id, notification.page_id.value(), notification.replaces, notification.data, notification.attribution, move(icon));
}

void NotificationBackendInUI::close(u64 id)
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_notification_close(id);
}

static GeolocationProviderInUI* s_geolocation_provider = nullptr;

GeolocationProviderInUI::GeolocationProviderInUI()
{
    s_geolocation_provider = this;
    if (auto const* info = Application::the().ui_info(); info && info->location_authorization.has_value())
        m_authorization = *info->location_authorization;
    // NB: The UI's provider tells the Hub whenever the authorization changes, but only once it exists.
    if (auto* ui = ConnectionFromUI::the())
        ui->async_geolocation_start();
}

GeolocationProviderInUI::~GeolocationProviderInUI()
{
    s_geolocation_provider = nullptr;
}

GeolocationProviderInUI* GeolocationProviderInUI::the()
{
    return s_geolocation_provider;
}

ErrorOr<Core::GeolocationProvider::RequestId, Core::GeolocationError> GeolocationProviderInUI::request_current_position(SuccessCallback on_success, ErrorCallback on_error)
{
    auto id = m_next_id++;
    m_clients.set(id, make_ref_counted<Client>(Kind::CurrentPosition, move(on_success), move(on_error)));
    if (auto* ui = ConnectionFromUI::the())
        ui->async_geolocation_request_position(id);
    return id;
}

void GeolocationProviderInUI::cancel_current_position_request(RequestId id)
{
    if (!m_clients.remove(id))
        return;
    if (auto* ui = ConnectionFromUI::the())
        ui->async_geolocation_cancel_position_request(id);
}

ErrorOr<Core::GeolocationProvider::WatchId, Core::GeolocationError> GeolocationProviderInUI::start_watching_position(SuccessCallback on_success, ErrorCallback on_error)
{
    auto id = m_next_id++;
    m_clients.set(id, make_ref_counted<Client>(Kind::Watch, move(on_success), move(on_error)));
    if (auto* ui = ConnectionFromUI::the())
        ui->async_geolocation_start_watching(id);
    return id;
}

void GeolocationProviderInUI::stop_watching_position(WatchId id)
{
    if (!m_clients.remove(id))
        return;
    if (auto* ui = ConnectionFromUI::the())
        ui->async_geolocation_stop_watching(id);
}

void GeolocationProviderInUI::did_receive_position(u64 id, Core::GeolocationCoordinates coordinates)
{
    RefPtr<Client> client = m_clients.get(id).value_or(nullptr);
    if (!client)
        return;
    if (client->kind == Kind::CurrentPosition)
        m_clients.remove(id);
    client->on_success(move(coordinates));
}

void GeolocationProviderInUI::did_receive_error(u64 id, Core::GeolocationError error)
{
    RefPtr<Client> client = m_clients.get(id).value_or(nullptr);
    if (!client)
        return;
    if (client->kind == Kind::CurrentPosition)
        m_clients.remove(id);
    client->on_error(move(error));
}

void GeolocationProviderInUI::did_change_authorization(Core::GeolocationAuthorization authorization)
{
    m_authorization = authorization;
    if (on_authorization_change)
        on_authorization_change();
}

static CaptureAuthorizerInUI* s_capture_authorizer = nullptr;

CaptureAuthorizerInUI::CaptureAuthorizerInUI(WebView::CaptureAuthorization microphone, WebView::CaptureAuthorization camera)
    : m_microphone({ .authorization = microphone })
    , m_camera({ .authorization = camera })
{
    s_capture_authorizer = this;
}

CaptureAuthorizerInUI::~CaptureAuthorizerInUI()
{
    s_capture_authorizer = nullptr;
}

CaptureAuthorizerInUI* CaptureAuthorizerInUI::the()
{
    return s_capture_authorizer;
}

CaptureAuthorizerInUI::Device& CaptureAuthorizerInUI::device(WebView::CaptureDevice device)
{
    return const_cast<Device&>(const_cast<CaptureAuthorizerInUI const&>(*this).device(device));
}

CaptureAuthorizerInUI::Device const& CaptureAuthorizerInUI::device(WebView::CaptureDevice device) const
{
    switch (device) {
    case WebView::CaptureDevice::Microphone:
        return m_microphone;
    case WebView::CaptureDevice::Camera:
        return m_camera;
    }
    VERIFY_NOT_REACHED();
}

void CaptureAuthorizerInUI::request_authorization(WebView::CaptureDevice device, Function<void(WebView::CaptureAuthorization)> on_complete)
{
    // NB: With no UI to ask, nothing would ever answer, and every later request would wait behind this one.
    auto* ui = ConnectionFromUI::the();
    if (!ui) {
        on_complete(authorization(device));
        return;
    }

    // Requests made while the system is asking share its answer.
    auto& pending_requests = this->device(device).pending_requests;
    pending_requests.append(move(on_complete));
    if (pending_requests.size() > 1)
        return;
    ui->async_capture_request_authorization(device);
}

void CaptureAuthorizerInUI::did_change_authorization(WebView::CaptureDevice device, WebView::CaptureAuthorization authorization)
{
    auto& changed = this->device(device);
    changed.authorization = authorization;
    if (authorization == WebView::CaptureAuthorization::NotDetermined)
        return;
    auto pending_requests = move(changed.pending_requests);
    for (auto& on_complete : pending_requests)
        on_complete(authorization);
}

static DefaultBrowserInUI* s_default_browser = nullptr;

DefaultBrowserInUI::DefaultBrowserInUI()
{
    s_default_browser = this;
}

DefaultBrowserInUI::~DefaultBrowserInUI()
{
    s_default_browser = nullptr;
}

DefaultBrowserInUI* DefaultBrowserInUI::the()
{
    return s_default_browser;
}

void DefaultBrowserInUI::make_default(Function<void(WebView::MakeDefaultBrowserResult const&)> on_complete)
{
    // With no UI to ask, nothing would ever answer, and every later request would wait behind this one.
    auto* ui = ConnectionFromUI::the();
    if (!ui) {
        on_complete({ .failed = true, .system_message = {} });
        return;
    }

    // Requests made while the system is asking share its answer.
    m_pending_requests.append(move(on_complete));
    if (m_pending_requests.size() > 1)
        return;
    ui->async_default_browser_make_default();
}

void DefaultBrowserInUI::did_make_default(WebView::MakeDefaultBrowserResult const& result)
{
    auto pending_requests = move(m_pending_requests);
    for (auto& on_complete : pending_requests)
        on_complete(result);
}

static GamepadSourceInUI* s_gamepad_source = nullptr;

GamepadSourceInUI::GamepadSourceInUI()
{
    s_gamepad_source = this;
}

GamepadSourceInUI::~GamepadSourceInUI()
{
    s_gamepad_source = nullptr;
}

GamepadSourceInUI* GamepadSourceInUI::the()
{
    return s_gamepad_source;
}

bool GamepadSourceInUI::start()
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_gamepad_start(WebView::Application::web_content_options().is_test_mode == WebView::IsTestMode::Yes);
    return true;
}

void GamepadSourceInUI::set_polling(bool polling)
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_gamepad_set_polling(polling);
}

void GamepadSourceInUI::rumble(Web::Gamepad::GamepadHandle handle, u16 low_frequency_magnitude, u16 high_frequency_magnitude, u32 duration_ms)
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_gamepad_rumble(handle, low_frequency_magnitude, high_frequency_magnitude, duration_ms);
}

void GamepadSourceInUI::rumble_triggers(Web::Gamepad::GamepadHandle handle, u16 left_magnitude, u16 right_magnitude, u32 duration_ms)
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_gamepad_rumble_triggers(handle, left_magnitude, right_magnitude, duration_ms);
}

// The credentials that the UI gave, which the Hub keeps while it runs. Nothing until the UI gave them.
static Optional<Vector<WebView::PublicKeyCredentialSource>> s_platform_credentials;
static bool s_platform_can_verify_user = false;
static PlatformAuthenticatorInUI* s_platform_authenticator = nullptr;

static JsonObject credential_to_json(WebView::PublicKeyCredentialSource const& credential)
{
    JsonObject object;
    object.set("id"sv, MUST(encode_base64url(credential.id, AK::OmitPadding::Yes)));
    object.set("rpId"sv, credential.rp_id);
    object.set("privateKey"sv, MUST(encode_base64url(credential.private_key, AK::OmitPadding::Yes)));
    if (credential.user_handle.has_value())
        object.set("userHandle"sv, MUST(encode_base64url(*credential.user_handle, AK::OmitPadding::Yes)));
    object.set("isResidentCredential"sv, credential.is_resident_credential);
    object.set("signCount"sv, credential.sign_count.value_or(0));
    if (credential.user_name.has_value())
        object.set("userName"sv, credential.user_name->to_utf8());
    if (credential.user_display_name.has_value())
        object.set("userDisplayName"sv, credential.user_display_name->to_utf8());
    if (credential.creation_time.has_value())
        object.set("creationTime"sv, credential.creation_time->milliseconds_since_epoch());
    if (credential.last_used_time.has_value())
        object.set("lastUsedTime"sv, credential.last_used_time->milliseconds_since_epoch());
    return object;
}

static Optional<WebView::PublicKeyCredentialSource> credential_from_json(JsonObject const& object)
{
    auto decode_member = [&](StringView key) -> Optional<ByteBuffer> {
        auto encoded = object.get_string(key);
        if (!encoded.has_value())
            return {};
        auto decoded = decode_base64url(*encoded);
        if (decoded.is_error())
            return {};
        return decoded.release_value();
    };
    auto utf16_member = [&](StringView key) -> Optional<Utf16String> {
        if (auto string = object.get_string(key); string.has_value())
            return Utf16String::from_utf8(*string);
        return {};
    };
    auto time_member = [&](StringView key) -> Optional<UnixDateTime> {
        if (auto milliseconds = object.get_i64(key); milliseconds.has_value())
            return UnixDateTime::from_milliseconds_since_epoch(*milliseconds);
        return {};
    };

    auto id = decode_member("id"sv);
    auto rp_id = object.get_string("rpId"sv);
    auto private_key = decode_member("privateKey"sv);
    if (!id.has_value() || id->is_empty() || !rp_id.has_value() || !private_key.has_value())
        return {};
    return WebView::PublicKeyCredentialSource {
        .id = id.release_value(),
        .private_key = private_key.release_value(),
        .rp_id = *rp_id,
        .user_handle = decode_member("userHandle"sv),
        .is_resident_credential = object.get_bool("isResidentCredential"sv).value_or(false),
        .sign_count = object.get_u32("signCount"sv).value_or(0),
        .backup_eligibility = false,
        .backup_state = false,
        .user_name = utf16_member("userName"sv),
        .user_display_name = utf16_member("userDisplayName"sv),
        .creation_time = time_member("creationTime"sv),
        .last_used_time = time_member("lastUsedTime"sv),
    };
}

static Optional<Vector<WebView::PublicKeyCredentialSource>> parse_credentials(StringView json)
{
    auto value = JsonValue::from_string(json);
    if (value.is_error() || !value.value().is_array())
        return {};
    Vector<WebView::PublicKeyCredentialSource> credentials;
    for (auto const& item : value.value().as_array().values()) {
        if (!item.is_object())
            continue;
        if (auto credential = credential_from_json(item.as_object()); credential.has_value())
            credentials.append(credential.release_value());
    }
    return credentials;
}

PlatformAuthenticatorInUI::PlatformAuthenticatorInUI()
{
    s_platform_authenticator = this;
}

PlatformAuthenticatorInUI::~PlatformAuthenticatorInUI()
{
    s_platform_authenticator = nullptr;
}

PlatformAuthenticatorInUI* PlatformAuthenticatorInUI::the()
{
    return s_platform_authenticator;
}

void PlatformAuthenticatorInUI::set_state(bool can_verify_user, Optional<ByteString> credentials_json)
{
    s_platform_can_verify_user = can_verify_user;
    if (!s_platform_credentials.has_value() && credentials_json.has_value())
        s_platform_credentials = parse_credentials(*credentials_json);
}

bool PlatformAuthenticatorInUI::can_verify_user()
{
    return s_platform_can_verify_user && ConnectionFromUI::the();
}

u64 PlatformAuthenticatorInUI::verify_user(String const& action, RequestPin, Function<void(bool)> on_complete)
{
    // NB: The user answers one prompt at a time. A page in another tab does not get to take away the prompt that the
    //     user is looking at, so a new user verification fails while one is open.
    auto* ui = ConnectionFromUI::the();
    if (m_open_verification_id != 0 || !ui) {
        Core::EventLoop::current().deferred_invoke([on_complete = move(on_complete)] mutable {
            on_complete(false);
        });
        return 0;
    }
    m_open_verification_id = m_next_verification_id++;
    m_on_verified = move(on_complete);
    ui->async_platform_authenticator_verify_user(m_open_verification_id, action);
    return m_open_verification_id;
}

void PlatformAuthenticatorInUI::did_verify_user(u64 verification_id, bool is_verified)
{
    if (verification_id == 0 || verification_id != m_open_verification_id)
        return;
    m_open_verification_id = 0;
    if (auto on_verified = move(m_on_verified))
        on_verified(is_verified);
}

void PlatformAuthenticatorInUI::cancel_user_verification(u64 user_verification_id)
{
    if (user_verification_id == 0 || user_verification_id != m_open_verification_id)
        return;
    if (auto* ui = ConnectionFromUI::the())
        ui->async_platform_authenticator_cancel_user_verification(user_verification_id);
    did_verify_user(user_verification_id, false);
}

Optional<Vector<WebView::PublicKeyCredentialSource>> PlatformAuthenticatorInUI::load_credentials()
{
    if (!s_platform_credentials.has_value())
        return {};
    return *s_platform_credentials;
}

bool PlatformAuthenticatorInUI::store_credential(WebView::PublicKeyCredentialSource const& credential)
{
    // NB: Before the UI gave its credentials, saving the new one alone would lose the others.
    if (!s_platform_credentials.has_value() || !ConnectionFromUI::the())
        return false;
    s_platform_credentials->remove_all_matching([&](auto const& stored) { return stored.id == credential.id; });
    s_platform_credentials->append(credential);
    save_credentials();
    return true;
}

void PlatformAuthenticatorInUI::update_credential(WebView::PublicKeyCredentialSource const& credential)
{
    if (!s_platform_credentials.has_value())
        return;
    for (auto& stored : *s_platform_credentials) {
        if (stored.id == credential.id) {
            stored = credential;
            save_credentials();
            return;
        }
    }
}

bool PlatformAuthenticatorInUI::remove_credential(ReadonlyBytes credential_id)
{
    if (!s_platform_credentials.has_value() || !ConnectionFromUI::the())
        return false;
    auto removed = s_platform_credentials->remove_all_matching([&](auto const& stored) { return stored.id.bytes() == credential_id; });
    if (removed)
        save_credentials();
    return true;
}

void PlatformAuthenticatorInUI::save_credentials()
{
    JsonArray array;
    for (auto const& credential : *s_platform_credentials)
        array.must_append(credential_to_json(credential));
    if (auto* ui = ConnectionFromUI::the())
        ui->async_platform_authenticator_save_credentials(array.serialized().to_byte_string());
}

static TranslatorInUI* s_translator = nullptr;

TranslatorInUI::TranslatorInUI()
{
    s_translator = this;
}

TranslatorInUI::~TranslatorInUI()
{
    s_translator = nullptr;
}

TranslatorInUI* TranslatorInUI::the()
{
    return s_translator;
}

void TranslatorInUI::detect_language(Web::TranslationLanguageSample const& sample, Function<void(Optional<String>)> on_complete)
{
    auto request_id = m_next_request_id++;
    m_pending_detections.set(request_id, move(on_complete));
    if (auto* ui = ConnectionFromUI::the())
        ui->async_translator_detect_language(request_id, sample);
}

void TranslatorInUI::did_detect_language(u64 request_id, Optional<String> language)
{
    if (auto on_complete = m_pending_detections.take(request_id); on_complete.has_value())
        (*on_complete)(move(language));
}

void TranslatorInUI::target_languages(String const& source_language, Vector<String> const& candidates, Function<void(Vector<TargetLanguage>)> on_complete)
{
    auto request_id = m_next_request_id++;
    m_pending_target_languages.set(request_id, move(on_complete));
    if (auto* ui = ConnectionFromUI::the())
        ui->async_translator_target_languages(request_id, source_language, candidates);
}

void TranslatorInUI::did_get_target_languages(u64 request_id, Vector<TargetLanguage> target_languages)
{
    if (auto on_complete = m_pending_target_languages.take(request_id); on_complete.has_value())
        (*on_complete)(move(target_languages));
}

// NB: The Hub never waits for the UI, so it picks the session's ID itself.
WebView::Translator::SessionId TranslatorInUI::create_session(String const& source_language, String const& target_language, bool prefer_higher_quality)
{
    auto session_id = m_next_session_id++;
    if (auto* ui = ConnectionFromUI::the())
        ui->async_translator_create_session(session_id, source_language, target_language, prefer_higher_quality);
    return session_id;
}

void TranslatorInUI::choose_session_model_again(SessionId session_id, bool prefer_higher_quality)
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_translator_choose_session_model_again(session_id, prefer_higher_quality);
}

void TranslatorInUI::close_session(SessionId session_id)
{
    m_pending_translations.remove_all_matching([&](auto, auto const& translation) {
        return translation.session_id == session_id;
    });
    if (auto* ui = ConnectionFromUI::the())
        ui->async_translator_close_session(session_id);
}

void TranslatorInUI::translate(SessionId session_id, Web::TranslationUnit unit, Function<void(Optional<Vector<Web::TranslationRun>>)> on_complete)
{
    auto request_id = m_next_request_id++;
    m_pending_translations.set(request_id, { session_id, move(on_complete) });
    if (auto* ui = ConnectionFromUI::the())
        ui->async_translator_translate(request_id, session_id, unit);
}

void TranslatorInUI::did_translate(u64 request_id, Optional<Vector<Web::TranslationRun>> runs)
{
    if (auto translation = m_pending_translations.take(request_id); translation.has_value())
        translation->on_complete(move(runs));
}

void TranslatorInUI::open_language_download_settings()
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_translator_open_language_download_settings();
}

static SpellCheckerInUI* s_spell_checker = nullptr;

SpellCheckerInUI::SpellCheckerInUI(bool learns_for_every_tag, bool can_suggest)
    : m_learns_for_every_tag(learns_for_every_tag)
    , m_can_suggest(can_suggest)
{
    s_spell_checker = this;
}

SpellCheckerInUI::~SpellCheckerInUI()
{
    s_spell_checker = nullptr;
}

SpellCheckerInUI* SpellCheckerInUI::the()
{
    return s_spell_checker;
}

// NB: The Hub never waits for the UI, so it picks the document's tag itself. The UI makes its own tag on first use.
WebView::SpellChecker::DocumentTag SpellCheckerInUI::create_document_tag()
{
    return m_next_document_tag++;
}

void SpellCheckerInUI::close_document_tag(DocumentTag tag)
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_spell_checker_close_document(tag);
}

void SpellCheckerInUI::check(DocumentTag tag, Utf16String const& text, Function<void(Vector<Web::SpellingError>)> on_complete)
{
    auto request_id = m_next_request_id++;
    m_pending_checks.set(request_id, move(on_complete));
    if (auto* ui = ConnectionFromUI::the())
        ui->async_spell_checker_check(request_id, tag, text);
}

void SpellCheckerInUI::did_check(u64 request_id, Vector<Web::SpellingError> errors)
{
    if (auto on_complete = m_pending_checks.take(request_id); on_complete.has_value())
        (*on_complete)(move(errors));
}

void SpellCheckerInUI::guesses(DocumentTag tag, Utf16String const& word, Function<void(Vector<Utf16String>)> on_complete)
{
    auto request_id = m_next_request_id++;
    m_pending_guesses.set(request_id, move(on_complete));
    if (auto* ui = ConnectionFromUI::the())
        ui->async_spell_checker_guesses(request_id, tag, word);
}

void SpellCheckerInUI::did_guess(u64 request_id, Vector<Utf16String> guesses)
{
    if (auto on_complete = m_pending_guesses.take(request_id); on_complete.has_value())
        (*on_complete)(move(guesses));
}

void SpellCheckerInUI::ignore(DocumentTag tag, Utf16String const& word)
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_spell_checker_ignore(tag, word);
}

void SpellCheckerInUI::learn(DocumentTag tag, Utf16String const& word)
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_spell_checker_learn(tag, word);
}

void SpellCheckerInUI::suggest(DocumentTag tag, Utf16String const& text, u32 caret_offset, Function<void(Optional<Web::WritingSuggestion>)> on_complete)
{
    auto request_id = m_next_request_id++;
    m_pending_suggestions.set(request_id, move(on_complete));
    if (auto* ui = ConnectionFromUI::the())
        ui->async_spell_checker_suggest(request_id, tag, text, caret_offset);
}

void SpellCheckerInUI::did_suggest(u64 request_id, Optional<Web::WritingSuggestion> suggestion)
{
    if (auto on_complete = m_pending_suggestions.take(request_id); on_complete.has_value())
        (*on_complete)(move(suggestion));
}

void SpellCheckerInUI::find_text_replacement(DocumentTag tag, Utf16String const& text, Function<void(Optional<Web::TextReplacement>)> on_complete)
{
    auto request_id = m_next_request_id++;
    m_pending_text_replacements.set(request_id, move(on_complete));
    if (auto* ui = ConnectionFromUI::the())
        ui->async_spell_checker_find_text_replacement(request_id, tag, text);
}

void SpellCheckerInUI::did_find_text_replacement(u64 request_id, Optional<Web::TextReplacement> replacement)
{
    if (auto on_complete = m_pending_text_replacements.take(request_id); on_complete.has_value())
        (*on_complete)(move(replacement));
}

ExternalURLHandlerInUI::ExternalURLHandlerInUI(u64 handler_id, String application_name, bool is_ladybird)
    : ExternalURLHandler(move(application_name), is_ladybird)
    , m_handler_id(handler_id)
{
}

ExternalURLHandlerInUI::~ExternalURLHandlerInUI()
{
    if (auto* ui = ConnectionFromUI::the())
        ui->async_external_url_release_handler(m_handler_id);
}

void ExternalURLHandlerInUI::launch(URL::URL const& url, LaunchCallback callback) const
{
    Application::the().launch_external_url(m_handler_id, url, move(callback));
}

}
