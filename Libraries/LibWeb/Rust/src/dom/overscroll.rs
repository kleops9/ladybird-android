/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

//! What the UI asks of the style of a page before it lets the user pull down to refresh.

use crate::css::css_enums::overscroll_behavior;
use crate::dom::abstract_element::AbstractElement;
use crate::dom::entry_node::EntryNode;

/// Whether the computed overscroll-behavior-y of `element` is another one than auto.
/// https://drafts.csswg.org/css-overscroll-1/#propdef-overscroll-behavior
#[unsafe(no_mangle)]
pub extern "C" fn rust_dom_element_keeps_overscroll(element: EntryNode<'_>) -> bool {
    let (main_thread, element) = element.enter();
    AbstractElement::of_element(element)
        .installed_style(&main_thread)
        .is_some_and(|style| {
            style.computed_values().misc_interaction().overscroll_behavior_y != overscroll_behavior::AUTO
        })
}
