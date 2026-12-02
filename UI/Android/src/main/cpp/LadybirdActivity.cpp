/*
 * Copyright (c) 2023, Andrew Kaster <akaster@serenityos.org>
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include "ALooperEventLoopImplementation.h"
#include "AndroidApplication.h"
#include "HubConnection.h"
#include "JNIHelpers.h"
#include "RemoteViewAndroid.h"
#include <AK/ByteString.h>
#include <AK/Format.h>
#include <AK/JsonObject.h>
#include <AK/JsonValue.h>
#include <AK/OwnPtr.h>
#include <AK/Time.h>
#include <LibCore/EventLoop.h>
#include <LibCore/GeolocationAuthorization.h>
#include <LibCore/GeolocationProvider.h>
#include <LibCore/System.h>
#include <LibWebView/Utilities.h>
#include <jni.h>
#include <math.h>
#include <stdlib.h>
#include <sys/auxv.h>

JavaVM* global_vm;
static OwnPtr<Core::EventLoop> s_main_event_loop;
static RefPtr<Ladybird::HubConnection> s_hub_connection;
static jobject s_java_instance;
static jmethodID s_schedule_event_loop_method;
static jmethodID s_open_url_in_new_tab_method;
static jmethodID s_set_clipboard_text_method;
static jmethodID s_clipboard_text_method;
static jmethodID s_download_changed_method;
static jmethodID s_media_playing_changed_method;
static jmethodID s_media_session_changed_method;
static jmethodID s_did_upgrade_to_https_method;
static jmethodID s_geolocation_request_method;
static jmethodID s_location_authorization_method;
static jmethodID s_show_notification_method;
static jmethodID s_close_notification_method;
static jmethodID s_request_microphone_method;
static jmethodID s_microphone_authorization_method;
static Hub::UIInfo s_ui_info;
static u64 s_next_settings_change_id { 1 };

// In dark mode, the engine darkens the pages that have no dark color scheme of their own, as Chrome's auto dark mode
// does. Pages that list a dark color scheme keep their own colors.
static void set_force_dark(bool enabled)
{
    JsonObject content;
    content.set("enableForceDark"sv, enabled);
    JsonObject changes;
    changes.set("content"sv, move(content));
    s_hub_connection->async_update_settings(s_next_settings_change_id++, JsonValue { changes }.serialized().to_byte_string());
}

static ByteString byte_string_from_jstring(JNIEnv* env, jstring string)
{
    if (!string)
        return {};
    char const* raw = env->GetStringUTFChars(string, nullptr);
    ByteString result { raw };
    env->ReleaseStringUTFChars(string, raw);
    return result;
}

namespace Ladybird {

void AndroidApplication::open_url_in_new_tab(String const& url, bool activate, bool is_private)
{
    JavaEnvironment env(global_vm);
    auto jurl = env.jstring_from_ak_string(url);
    env.get()->CallVoidMethod(s_java_instance, s_open_url_in_new_tab_method, jurl, activate, is_private);
    env.get()->DeleteLocalRef(jurl);
}

void AndroidApplication::set_clipboard_text(String const& text)
{
    JavaEnvironment env(global_vm);
    auto jtext = env.jstring_from_ak_string(text);
    env.get()->CallVoidMethod(s_java_instance, s_set_clipboard_text_method, jtext);
    env.get()->DeleteLocalRef(jtext);
}

String AndroidApplication::clipboard_text()
{
    JavaEnvironment env(global_vm);
    auto jtext = static_cast<jstring>(env.get()->CallObjectMethod(s_java_instance, s_clipboard_text_method));
    if (!jtext)
        return {};
    auto text = byte_string_from_jstring(env.get(), jtext);
    env.get()->DeleteLocalRef(jtext);
    return String::from_utf8_with_replacement_character(text);
}

// Download states, mirrored in LadybirdActivity.kt.
void AndroidApplication::download_changed(Hub::DownloadState const& download)
{
    JavaEnvironment env(global_vm);
    auto jurl = env.jstring_from_ak_string(download.url.to_string());
    auto jdestination = env.jstring_from_ak_string(String::from_utf8_with_replacement_character(download.destination));
    env.get()->CallVoidMethod(s_java_instance, s_download_changed_method,
        static_cast<jlong>(download.id), jurl, jdestination, static_cast<jint>(download.status),
        static_cast<jlong>(download.downloaded_size), static_cast<jlong>(download.total_size.value_or(0)),
        download.is_private == WebView::IsPrivate::Yes);
    env.get()->DeleteLocalRef(jurl);
    env.get()->DeleteLocalRef(jdestination);
}

void AndroidApplication::did_upgrade_to_https(String const& host, bool is_private)
{
    JavaEnvironment env(global_vm);
    auto jhost = env.jstring_from_ak_string(host);
    env.get()->CallVoidMethod(s_java_instance, s_did_upgrade_to_https_method, jhost, static_cast<jboolean>(is_private));
    env.get()->DeleteLocalRef(jhost);
}

// The pixels of a bitmap as Java's ARGB ints, if it's no larger than maximum_size on either side.
static jintArray argb_pixels(JNIEnv* env, Gfx::Bitmap const& bitmap, int maximum_size)
{
    auto width = bitmap.width();
    auto height = bitmap.height();
    if (width <= 0 || height <= 0 || width > maximum_size || height > maximum_size)
        return nullptr;
    auto pixels = env->NewIntArray(width * height);
    auto* elements = env->GetIntArrayElements(pixels, nullptr);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x)
            elements[y * width + x] = static_cast<jint>(bitmap.get_pixel(x, y).value());
    }
    env->ReleaseIntArrayElements(pixels, elements, 0);
    return pixels;
}

void AndroidApplication::media_playing_changed(bool is_any_playing)
{
    JavaEnvironment env(global_vm);
    env.get()->CallVoidMethod(s_java_instance, s_media_playing_changed_method, static_cast<jboolean>(is_any_playing));
}

void AndroidApplication::media_session_changed(Optional<Web::MediaSession::MediaSessionState> const& state)
{
    JavaEnvironment env(global_vm);
    auto* jenv = env.get();
    if (!state.has_value()) {
        jenv->CallVoidMethod(s_java_instance, s_media_session_changed_method, JNI_FALSE, nullptr, nullptr, nullptr, nullptr, 0, 0, JNI_FALSE, -1ll, 0ll, 1.0f, 0);
        return;
    }

    jintArray artwork = nullptr;
    int artwork_width = 0;
    int artwork_height = 0;
    if (state->artwork) {
        artwork = argb_pixels(jenv, *state->artwork, Web::MediaSession::artwork_maximum_side);
        if (artwork) {
            artwork_width = state->artwork->width();
            artwork_height = state->artwork->height();
        }
    }

    auto playing = state->playback_state == Web::Bindings::MediaSessionPlaybackState::Playing;
    // Android takes the position at a time on its own clock, so this is the position now. Live streams have no end.
    jlong duration_ms = -1;
    jlong position_ms = 0;
    jfloat rate = 1.0f;
    if (state->position.has_value()) {
        auto const& position = *state->position;
        auto seconds = position.position;
        if (playing)
            seconds += (MonotonicTime::now().to_seconds_f64() - position.last_position_updated_time.to_seconds_f64()) * position.playback_rate;
        if (isfinite(position.duration) && position.duration >= 0) {
            duration_ms = static_cast<jlong>(position.duration * 1000);
            seconds = min(seconds, position.duration);
        }
        position_ms = static_cast<jlong>(max(seconds, 0.0) * 1000);
        rate = static_cast<jfloat>(position.playback_rate);
    }

    // Bit n is the action with the value n, as in LadybirdActivity.kt.
    jint actions = 0;
    for (auto action : state->supported_actions) {
        if (to_underlying(action) < 31)
            actions |= 1 << to_underlying(action);
    }

    auto title = env.jstring_from_ak_string(state->title);
    auto artist = env.jstring_from_ak_string(state->artist);
    auto album = env.jstring_from_ak_string(state->album);
    jenv->CallVoidMethod(s_java_instance, s_media_session_changed_method, JNI_TRUE, title, artist, album, artwork, artwork_width, artwork_height,
        static_cast<jboolean>(playing), duration_ms, position_ms, rate, actions);
    jenv->DeleteLocalRef(title);
    jenv->DeleteLocalRef(artist);
    jenv->DeleteLocalRef(album);
    if (artwork)
        jenv->DeleteLocalRef(artwork);
}

void AndroidApplication::geolocation_request(GeolocationRequest request, u64 id)
{
    JavaEnvironment env(global_vm);
    env.get()->CallVoidMethod(s_java_instance, s_geolocation_request_method, static_cast<jint>(request), static_cast<jlong>(id));
}

void AndroidApplication::show_notification(u64 id, Optional<u64> replaces, Web::NotificationsAPI::NotificationData const& data, String const& attribution, Optional<Gfx::ShareableBitmap> const& icon)
{
    JavaEnvironment env(global_vm);
    auto* jenv = env.get();

    // The icon as ARGB pixels. A page picks its size, which Android shows small anyway.
    jintArray pixels = nullptr;
    int width = 0;
    int height = 0;
    if (icon.has_value() && icon->is_valid()) {
        pixels = argb_pixels(jenv, *icon->bitmap(), 512);
        if (pixels) {
            width = icon->bitmap()->width();
            height = icon->bitmap()->height();
        }
    }

    auto title = env.jstring_from_ak_string(data.title.to_utf8());
    auto body = env.jstring_from_ak_string(data.body.to_utf8());
    auto jattribution = env.jstring_from_ak_string(attribution);
    jint silent = data.silent.has_value() ? (*data.silent ? 1 : 0) : -1;
    jenv->CallVoidMethod(s_java_instance, s_show_notification_method, static_cast<jlong>(id), replaces.has_value() ? static_cast<jlong>(*replaces) : -1,
        title, body, jattribution, silent, static_cast<jboolean>(data.renotify), pixels, width, height);
    jenv->DeleteLocalRef(title);
    jenv->DeleteLocalRef(body);
    jenv->DeleteLocalRef(jattribution);
    if (pixels)
        jenv->DeleteLocalRef(pixels);
}

void AndroidApplication::request_microphone_authorization()
{
    JavaEnvironment env(global_vm);
    env.get()->CallVoidMethod(s_java_instance, s_request_microphone_method);
}

void AndroidApplication::close_notification(u64 id)
{
    JavaEnvironment env(global_vm);
    env.get()->CallVoidMethod(s_java_instance, s_close_notification_method, static_cast<jlong>(id));
}

}

extern "C" JNIEXPORT jboolean JNICALL Java_org_serenityos_ladybird_LadybirdActivity_initNativeCode(JNIEnv*, jobject, jstring, jstring, jstring, jstring, jstring, jstring, jstring, jobject, jboolean);
extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_execMainEventLoop(JNIEnv*, jobject);
extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_setDarkMode(JNIEnv*, jobject, jboolean);
extern "C" JNIEXPORT jstring JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativeSettingsJson(JNIEnv*, jobject);
extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativeUpdateSettings(JNIEnv*, jobject, jstring);
extern "C" JNIEXPORT jstring JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativeSitePermissionDecisions(JNIEnv*, jobject);
extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativeSetSitePermissionDecision(JNIEnv*, jobject, jstring, jstring, jstring);
extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativeClearBrowsingData(JNIEnv*, jobject, jlong, jboolean, jboolean, jboolean);
extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativePauseAllMedia(JNIEnv*, jobject, jboolean);
extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativeSetUpgradesToHttps(JNIEnv*, jobject, jboolean);
extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativeResumePausedMedia(JNIEnv*, jobject);
extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativeMediaSessionAction(JNIEnv*, jclass, jint, jdouble, jdouble);

extern "C" JNIEXPORT jboolean JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_initNativeCode(JNIEnv* env, jobject thiz, jstring native_library_dir, jstring resource_dir, jstring data_dir, jstring cache_dir, jstring downloads_dir, jstring certificates_path, jstring tag_name, jobject timer_service, jboolean dark_mode)
{
    // Android can destroy the activity and make it again in the same process, such as when the system's colors change.
    // The engine lives as long as the process does, and then talks to the new activity.
    if (s_java_instance)
        env->DeleteGlobalRef(s_java_instance);
    s_java_instance = env->NewGlobalRef(thiz);
    if (s_hub_connection)
        return true;

    auto native_library_directory = byte_string_from_jstring(env, native_library_dir);
    auto resource_directory = byte_string_from_jstring(env, resource_dir);
    auto data_directory = byte_string_from_jstring(env, data_dir);
    auto cache_directory = byte_string_from_jstring(env, cache_dir);

    // This was loaded before the environment was set up.
    AK::set_debug_enabled(getenv("LADYBIRD_DEBUG_LOG") != nullptr);
    AK::set_log_tag_name(byte_string_from_jstring(env, tag_name).characters());

    // Every helper process inherits these. An app has no home directory of its own, so the XDG directories point into
    // the app's data and cache directories, and the helpers find their libraries next to them in the APK.
    setenv("LADYBIRD_RESOURCE_ROOT", resource_directory.characters(), 1);
    setenv("HOME", data_directory.characters(), 1);
    setenv("XDG_CONFIG_HOME", ByteString::formatted("{}/config", data_directory).characters(), 1);
    setenv("XDG_DATA_HOME", ByteString::formatted("{}/data", data_directory).characters(), 1);
    setenv("XDG_STATE_HOME", ByteString::formatted("{}/state", data_directory).characters(), 1);
    setenv("XDG_CACHE_HOME", cache_directory.characters(), 1);
    setenv("XDG_RUNTIME_DIR", ByteString::formatted("{}/runtime", cache_directory).characters(), 1);
    setenv("TMPDIR", cache_directory.characters(), 1);
    setenv("XDG_DOWNLOAD_DIR", byte_string_from_jstring(env, downloads_dir).characters(), 1);
    setenv("LD_LIBRARY_PATH", native_library_directory.characters(), 1);
    (void)Core::System::mkdir(ByteString::formatted("{}/runtime", cache_directory), 0700);

    env->GetJavaVM(&global_vm);
    VERIFY(global_vm);

    jclass clazz = env->GetObjectClass(s_java_instance);
    VERIFY(clazz);
    s_schedule_event_loop_method = env->GetMethodID(clazz, "scheduleEventLoop", "()V");
    s_open_url_in_new_tab_method = env->GetMethodID(clazz, "openUrlInNewTabFromHub", "(Ljava/lang/String;ZZ)V");
    s_set_clipboard_text_method = env->GetMethodID(clazz, "setClipboardText", "(Ljava/lang/String;)V");
    s_clipboard_text_method = env->GetMethodID(clazz, "clipboardText", "()Ljava/lang/String;");
    s_download_changed_method = env->GetMethodID(clazz, "onDownloadChanged", "(JLjava/lang/String;Ljava/lang/String;IJJZ)V");
    s_media_playing_changed_method = env->GetMethodID(clazz, "onMediaPlayingChanged", "(Z)V");
    s_media_session_changed_method = env->GetMethodID(clazz, "onMediaSessionChanged", "(ZLjava/lang/String;Ljava/lang/String;Ljava/lang/String;[IIIZJJFI)V");
    s_did_upgrade_to_https_method = env->GetMethodID(clazz, "onUpgradedToHttps", "(Ljava/lang/String;Z)V");
    s_geolocation_request_method = env->GetMethodID(clazz, "onGeolocationRequest", "(IJ)V");
    s_location_authorization_method = env->GetMethodID(clazz, "locationAuthorization", "()I");
    s_show_notification_method = env->GetMethodID(clazz, "onShowNotification", "(JJLjava/lang/String;Ljava/lang/String;Ljava/lang/String;IZ[III)V");
    s_close_notification_method = env->GetMethodID(clazz, "onCloseNotification", "(J)V");
    VERIFY(s_media_playing_changed_method && s_media_session_changed_method && s_did_upgrade_to_https_method && s_geolocation_request_method && s_location_authorization_method);
    s_request_microphone_method = env->GetMethodID(clazz, "onMicrophoneAuthorizationRequest", "()V");
    s_microphone_authorization_method = env->GetMethodID(clazz, "microphoneAuthorization", "()I");
    VERIFY(s_show_notification_method && s_close_notification_method && s_request_microphone_method && s_microphone_authorization_method);
    VERIFY(s_schedule_event_loop_method && s_open_url_in_new_tab_method && s_set_clipboard_text_method && s_clipboard_text_method && s_download_changed_method);
    env->DeleteLocalRef(clazz);

    // An activity before this one may have got this far, but failed to start the Hub.
    if (!s_main_event_loop) {
        auto* event_loop_manager = new Ladybird::ALooperEventLoopManager(env->NewGlobalRef(timer_service));
        event_loop_manager->on_did_post_event = [] {
            Ladybird::JavaEnvironment env(global_vm);
            env.get()->CallVoidMethod(s_java_instance, s_schedule_event_loop_method);
        };
        Core::EventLoopManager::install(*event_loop_manager);
        s_main_event_loop = make<Core::EventLoop>();
    }

    // The app runs as app_process, so the Ladybird binaries are found from the APK's native library directory instead.
    WebView::platform_init(native_library_directory);

    s_ui_info = {};
    s_ui_info.interface_color_scheme = dark_mode ? Web::CSS::PreferredColorScheme::Dark : Web::CSS::PreferredColorScheme::Light;
    s_ui_info.supports_private_browsing_windows = true;
    // Flicks continue with Android's own fling, which the app reports as the momentum of the gesture.
    s_ui_info.reports_scroll_momentum = true;
    s_ui_info.preferred_languages = { "en"_string };
    // Android's location, which the app may ask the user for when a site has been allowed it.
    s_ui_info.has_location_source = true;
    // Android's microphone, which the app asks the user for once a site they allowed it starts to capture.
    s_ui_info.microphone_authorization = static_cast<WebView::MicrophoneAuthorization>(env->CallIntMethod(s_java_instance, s_microphone_authorization_method));
    s_ui_info.location_authorization = static_cast<Core::GeolocationAuthorization>(env->CallIntMethod(s_java_instance, s_location_authorization_method));
    Ladybird::RemoteViewAndroid::set_websites_prefer_dark(dark_mode);

    Vector<ByteString> hub_arguments;
    if (auto certificates = byte_string_from_jstring(env, certificates_path); !certificates.is_empty())
        hub_arguments.append(ByteString::formatted("--certificate={}", certificates));

    auto connection = Ladybird::HubConnection::launch(native_library_directory, s_ui_info, move(hub_arguments));
    if (connection.is_error()) {
        warnln("Unable to start the Hub: {}", connection.error());
        return false;
    }
    s_hub_connection = connection.release_value();
    set_force_dark(dark_mode);
    return true;
}

extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_execMainEventLoop(JNIEnv*, jobject)
{
    if (s_main_event_loop)
        s_main_event_loop->pump(Core::EventLoop::WaitMode::PollForEvents);
}

// Pages follow the app's dark mode, as do the browser's own pages.
extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_setDarkMode(JNIEnv*, jobject, jboolean dark_mode)
{
    if (!s_hub_connection)
        return;
    auto color_scheme = dark_mode ? Web::CSS::PreferredColorScheme::Dark : Web::CSS::PreferredColorScheme::Light;
    if (s_ui_info.interface_color_scheme != color_scheme) {
        s_ui_info.interface_color_scheme = color_scheme;
        s_hub_connection->async_ui_info_changed(s_ui_info);
        set_force_dark(dark_mode);
    }
    Ladybird::RemoteViewAndroid::set_websites_prefer_dark(dark_mode);
}

// The engine's settings, which the Hub keeps, as JSON.
extern "C" JNIEXPORT jstring JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativeSettingsJson(JNIEnv* env, jobject)
{
    ByteString json = s_hub_connection ? s_hub_connection->settings_json() : ByteString { "{}"sv };
    Ladybird::JavaEnvironment java { global_vm };
    (void)env;
    return java.jstring_from_ak_string(MUST(String::from_byte_string(json)));
}

// Changes to the engine's settings, as JSON with the members to change. The Hub merges them into its settings.
extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativeUpdateSettings(JNIEnv* env, jobject, jstring changes)
{
    if (!s_hub_connection)
        return;
    s_hub_connection->async_update_settings(s_next_settings_change_id++, byte_string_from_jstring(env, changes));
}

// The sites that the user allowed or blocked a permission for, as JSON: [{ "origin", "permission", "decision" }].
extern "C" JNIEXPORT jstring JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativeSitePermissionDecisions(JNIEnv*, jobject)
{
    ByteString json = s_hub_connection ? s_hub_connection->site_permission_decisions() : ByteString { "[]"sv };
    Ladybird::JavaEnvironment java { global_vm };
    return java.jstring_from_ak_string(MUST(String::from_byte_string(json)));
}

// An empty decision forgets the site's decision, so that it's asked again.
extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativeSetSitePermissionDecision(JNIEnv* env, jobject, jstring origin, jstring permission, jstring decision)
{
    if (s_hub_connection)
        s_hub_connection->async_set_site_permission_decision(byte_string_from_jstring(env, origin), byte_string_from_jstring(env, permission), byte_string_from_jstring(env, decision));
}

extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativeClearBrowsingData(JNIEnv*, jobject, jlong since_milliseconds, jboolean history, jboolean cached_files, jboolean site_data)
{
    if (s_hub_connection)
        s_hub_connection->async_clear_browsing_data(since_milliseconds, history, cached_files, site_data);
}

extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativePauseAllMedia(JNIEnv*, jobject, jboolean resume_later)
{
    if (s_hub_connection)
        s_hub_connection->async_media_pause_all(resume_later);
}

extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativeResumePausedMedia(JNIEnv*, jobject)
{
    if (s_hub_connection)
        s_hub_connection->async_media_resume_paused();
}

// An action from Android's media controls for what plays now. NaN stands for an offset or a time that isn't given.
extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativeMediaSessionAction(JNIEnv*, jclass, jint action, jdouble seek_offset, jdouble seek_time)
{
    if (!s_hub_connection || action < 0 || action > to_underlying(Web::Bindings::MediaSessionAction::Voiceactivity))
        return;
    auto optional = [](double value) -> Optional<double> { return isnan(value) ? Optional<double> {} : value; };
    s_hub_connection->async_media_session_action(static_cast<Web::Bindings::MediaSessionAction>(action), optional(seek_offset), optional(seek_time), {});
}

extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativeGeolocationAuthorizationChanged(JNIEnv*, jobject, jint);
extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativeGeolocationPosition(JNIEnv*, jobject, jlong, jdoubleArray);
extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativeGeolocationError(JNIEnv*, jobject, jlong, jint, jstring);

// Authorizations as Core::GeolocationAuthorization has them.
extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativeGeolocationAuthorizationChanged(JNIEnv*, jobject, jint authorization)
{
    if (s_hub_connection)
        s_hub_connection->async_geolocation_authorization_changed(static_cast<Core::GeolocationAuthorization>(authorization));
}

// Latitude, longitude, accuracy, altitude, altitude accuracy, heading and speed, where NaN is a value Android doesn't have.
extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativeGeolocationPosition(JNIEnv* env, jobject, jlong id, jdoubleArray values)
{
    if (!s_hub_connection || env->GetArrayLength(values) != 7)
        return;
    double v[7];
    env->GetDoubleArrayRegion(values, 0, 7, v);
    auto optional = [](double value) -> Optional<double> {
        if (__builtin_isnan(value))
            return {};
        return value;
    };
    Core::GeolocationCoordinates coordinates {
        .latitude = v[0],
        .longitude = v[1],
        .accuracy = v[2],
        .altitude = optional(v[3]),
        .altitude_accuracy = optional(v[4]),
        .heading = optional(v[5]),
        .speed = optional(v[6]),
    };
    s_hub_connection->async_geolocation_position(static_cast<u64>(id), coordinates);
}

// Error types as Core::GeolocationError::Type has them.
extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativeGeolocationError(JNIEnv* env, jobject, jlong id, jint type, jstring message)
{
    if (!s_hub_connection)
        return;
    Core::GeolocationError error {
        .type = static_cast<Core::GeolocationError::Type>(type),
        .message = String::from_utf8_with_replacement_character(byte_string_from_jstring(env, message)),
    };
    s_hub_connection->async_geolocation_error(static_cast<u64>(id), error);
}

extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativeNotificationEvent(JNIEnv*, jobject, jlong, jint);
extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_nativeMicrophoneAuthorizationChanged(JNIEnv*, jobject, jint);

// Authorizations as WebView::MicrophoneAuthorization has them.
extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativeMicrophoneAuthorizationChanged(JNIEnv*, jobject, jint authorization)
{
    if (s_hub_connection)
        s_hub_connection->async_microphone_authorization_changed(static_cast<WebView::MicrophoneAuthorization>(authorization));
}

// What became of a notification, mirrored in SiteNotifications.kt.
extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativeNotificationEvent(JNIEnv*, jobject, jlong id, jint event)
{
    if (!s_hub_connection)
        return;
    switch (event) {
    case 0:
        s_hub_connection->async_notification_shown(static_cast<u64>(id));
        break;
    case 1:
        s_hub_connection->async_notification_failed(static_cast<u64>(id));
        break;
    case 2:
        s_hub_connection->async_notification_clicked(static_cast<u64>(id));
        break;
    case 3:
        s_hub_connection->async_notification_closed(static_cast<u64>(id), true);
        break;
    }
}

extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_nativeSetUpgradesToHttps(JNIEnv*, jobject, jboolean upgrades)
{
    if (s_hub_connection)
        s_hub_connection->async_set_upgrades_to_https(upgrades);
}

// Whether the CPU tags memory, and the system lets processes use it.
extern "C" JNIEXPORT jboolean JNICALL Java_org_serenityos_ladybird_LadybirdActivity_00024Companion_nativeSupportsMemoryTagging(JNIEnv*, jobject);
extern "C" JNIEXPORT jboolean JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_00024Companion_nativeSupportsMemoryTagging(JNIEnv*, jobject)
{
#if defined(__aarch64__)
    static constexpr unsigned long hwcap2_mte = 1ul << 18;
    return (getauxval(AT_HWCAP2) & hwcap2_mte) != 0;
#else
    return false;
#endif
}

// Sets what the engine's processes find in their environment, before the Hub starts. Nothing removes it.
extern "C" JNIEXPORT void JNICALL Java_org_serenityos_ladybird_LadybirdActivity_00024Companion_nativeSetEnvironment(JNIEnv*, jobject, jstring, jstring);
extern "C" JNIEXPORT void JNICALL
Java_org_serenityos_ladybird_LadybirdActivity_00024Companion_nativeSetEnvironment(JNIEnv* env, jobject, jstring name, jstring value)
{
    auto name_string = byte_string_from_jstring(env, name);
    if (value)
        setenv(name_string.characters(), byte_string_from_jstring(env, value).characters(), 1);
    else
        unsetenv(name_string.characters());
}
