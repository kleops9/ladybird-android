/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <LibCore/Platform/MemoryPressure.h>
#include <LibCore/Timer.h>
#include <LibWebView/Application.h>
#include <LibWebView/ProcessManager.h>
#include <LibWebView/TabDiscarder.h>
#include <LibWebView/ViewImplementation.h>

namespace WebView {

#if defined(AK_OS_ANDROID)
static constexpr auto check_interval = AK::Duration::from_seconds(1);

// Since version 12, Android ends processes that apps started once all apps have more than 32 of them, and often picks this
// one. A tab has about four, and this leaves room for one that has many frames.
static constexpr size_t process_count_to_discard_tabs_at = 23;
static constexpr auto minimum_time_hidden_with_many_processes = AK::Duration::from_seconds(2);
#else
static constexpr auto check_interval = AK::Duration::from_seconds(5);
#endif

// A tab that the user saw a short while ago is likely to be one they come back to soon.
static constexpr auto minimum_time_hidden_under_memory_pressure = AK::Duration::from_seconds(10 * 60);

static TabDiscarder* s_the;

Optional<AK::Duration> TabDiscarder::minimum_time_hidden_after_inactivity()
{
    // NB: Without a discarder, as when the browser runs headless, no tab is discarded.
    if (!s_the)
        return {};
    auto minutes = Application::settings().tab_settings().discard_hidden_tabs_after_minutes;
    if (minutes == 0)
        return {};
    return AK::Duration::from_seconds(static_cast<i64>(minutes) * 60);
}

TabDiscarder::TabDiscarder()
    : m_timer(Core::Timer::create_repeating(check_interval, [this] { check_tabs(); }))
{
    VERIFY(!s_the);
    s_the = this;
    m_timer->start();
}

TabDiscarder::~TabDiscarder()
{
    s_the = nullptr;
}

void TabDiscarder::did_hide_a_tab()
{
    if (s_the && !s_the->m_timer->is_active())
        s_the->m_timer->start();
}

void TabDiscarder::check_tabs()
{
    auto has_hidden_tab = false;
    ViewImplementation::for_each_view([&](ViewImplementation& view) {
        // NB: A tab that the UI was asked to discard isn't asked about again until the user has seen it.
        if (!view.supports_discarding() || !view.hidden_since().has_value() || view.discard_requested())
            return IterationDecision::Continue;
        has_hidden_tab = true;
        return IterationDecision::Break;
    });
    if (!has_hidden_tab) {
        m_timer->stop();
        return;
    }

    auto now = MonotonicTime::now();

    // NB: The memory of a discarded tab comes back as its processes exit, so one tab is discarded at a time, and the
    //     next check sees whether the system still needs more. The tab the user saw least recently goes first, but a
    //     tab whose processes all host other tabs too frees little, so one that lets a process exit goes before it.
    auto minimum_time_hidden_under_pressure = minimum_time_hidden_under_memory_pressure;
    auto is_under_pressure = Core::Platform::system_memory_pressure() == Core::Platform::MemoryPressure::Critical;
#if defined(AK_OS_ANDROID)
    size_t process_count = 0;
    Application::process_manager().for_each_process([&](Process&) { ++process_count; });
    if (process_count >= process_count_to_discard_tabs_at) {
        is_under_pressure = true;
        minimum_time_hidden_under_pressure = minimum_time_hidden_with_many_processes;
    }
#endif
    if (is_under_pressure) {
        ViewImplementation* least_recently_seen = nullptr;
        ViewImplementation* least_recently_seen_ending_a_process = nullptr;
        auto seen_less_recently = [](ViewImplementation& view, ViewImplementation* other) {
            return !other || *view.hidden_since() < *other->hidden_since();
        };
        ViewImplementation::for_each_view([&](ViewImplementation& view) {
            if (!view.may_be_discarded(ViewImplementation::DiscardReason::MemoryPressure, minimum_time_hidden_under_pressure, now))
                return IterationDecision::Continue;
            if (seen_less_recently(view, least_recently_seen))
                least_recently_seen = &view;
            if (seen_less_recently(view, least_recently_seen_ending_a_process) && view.discarding_ends_a_process())
                least_recently_seen_ending_a_process = &view;
            return IterationDecision::Continue;
        });
        if (auto* view = least_recently_seen_ending_a_process ? least_recently_seen_ending_a_process : least_recently_seen) {
            dbgln("Discarding tab {}, as the system is about to run out of memory or processes", view->url());
            view->request_discard(ViewImplementation::DiscardReason::MemoryPressure);
        }
    }

    auto minimum_time_hidden = minimum_time_hidden_after_inactivity();
    if (!minimum_time_hidden.has_value())
        return;

    Vector<ViewImplementation&> inactive_views;
    ViewImplementation::for_each_view([&](ViewImplementation& view) {
        if (view.may_be_discarded(ViewImplementation::DiscardReason::Inactivity, *minimum_time_hidden, now))
            inactive_views.append(view);
        return IterationDecision::Continue;
    });
    for (auto& view : inactive_views) {
        dbgln("Discarding tab {}, as it was hidden for {} min", view.url(), minimum_time_hidden->to_seconds() / 60);
        view.request_discard(ViewImplementation::DiscardReason::Inactivity);
    }
}

}
