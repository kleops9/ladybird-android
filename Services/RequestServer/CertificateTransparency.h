/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <LibCrypto/OpenSSLForward.h>

extern "C" {
typedef struct ssl_ctx_st SSL_CTX;
}

namespace RequestServer {

// Refuses certificates that aren't in enough logs of Certificate Transparency, as Chrome's policy asks for:
// https://googlechrome.github.io/CertificateTransparency/ct_policy.html
// This does nothing without a list of the logs, or with one that is too old to know of those in use.
void require_certificate_transparency(SSL_CTX*);

}

// For the service, which is in Rust (Rust/src/network_guards.rs).
extern "C" void requestserver_require_certificate_transparency(SSL_CTX*);
