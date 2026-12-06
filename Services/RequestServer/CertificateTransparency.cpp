/*
 * Copyright (c) 2026, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/ByteString.h>
#include <AK/Format.h>
#include <AK/HashTable.h>
#include <AK/ScopeGuard.h>
#include <AK/Time.h>
#include <AK/Vector.h>
#include <LibCore/File.h>
#include <RequestServer/CertificateTransparency.h>
#include <openssl/ct.h>
#include <openssl/err.h>
#include <openssl/obj_mac.h>
#include <openssl/ssl.h>
#include <openssl/tls1.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#include <stdlib.h>
#include <string.h>

namespace RequestServer {

// As old as Chrome lets its list of logs get.
static constexpr auto maximum_age_of_log_list = AK::Duration::from_seconds(70 * 24 * 60 * 60);

// The list is a file in OpenSSL's format, made by UI/Android/update-ct-logs.py, which starts with its time.
static CTLOG_STORE const* log_list()
{
    static CTLOG_STORE const* const list = [] -> CTLOG_STORE const* {
        auto const* path = getenv("LADYBIRD_CT_LOGS");
        if (!path)
            return nullptr;
        auto read_timestamp = [&] -> ErrorOr<Optional<i64>> {
            auto file = TRY(Core::File::open({ path, strlen(path) }, Core::File::OpenMode::Read));
            auto contents = TRY(file->read_until_eof());
            StringView text { contents };
            auto first_line = text.substring_view(0, text.find('\n').value_or(text.length()));
            static constexpr auto prefix = "# timestamp "sv;
            if (!first_line.starts_with(prefix))
                return OptionalNone {};
            return first_line.substring_view(prefix.length()).to_number<i64>();
        };
        auto timestamp = read_timestamp();
        if (timestamp.is_error() || !timestamp.value().has_value()) {
            warnln("Certificate Transparency is off: there's no list of logs in '{}'", path);
            return nullptr;
        }
        auto age = UnixDateTime::now() - UnixDateTime::from_seconds_since_epoch(*timestamp.value());
        if (age > maximum_age_of_log_list) {
            dbgln("Certificate Transparency is off: the list of logs is too old");
            return nullptr;
        }
        auto* store = CTLOG_STORE_new();
        if (!store || CTLOG_STORE_load_file(store, path) != 1) {
            warnln("Certificate Transparency is off: OpenSSL can't read the list of logs");
            CTLOG_STORE_free(store);
            ERR_clear_error();
            return nullptr;
        }
        return store;
    }();
    return list;
}

// The description of a log in the list is its operator, and the time it was retired at in milliseconds, or 0.
struct LogDescription {
    StringView log_operator;
    u64 retired_at { 0 };
};

static Optional<LogDescription> describe_log(CTLOG const* log)
{
    auto const* name = CTLOG_get0_name(log);
    if (!name)
        return {};
    StringView description { name, strlen(name) };
    auto separator = description.find('|');
    if (!separator.has_value())
        return {};
    auto retired_at = description.substring_view(*separator + 1).to_number<u64>();
    if (!retired_at.has_value())
        return {};
    return LogDescription { description.substring_view(0, *separator), *retired_at };
}

static size_t required_timestamps(X509 const* certificate)
{
    int days = 0;
    int seconds = 0;
    if (!certificate || ASN1_TIME_diff(&days, &seconds, X509_get0_notBefore(certificate), X509_get0_notAfter(certificate)) != 1)
        return 3;
    return days > 180 || (days == 180 && seconds > 0) ? 3 : 2;
}

struct SeenLogs {
    HashTable<ByteString> logs;
    HashTable<ByteString> operators;
    bool any_is_current { false };
};

static void add_valid_timestamps(SeenLogs& seen, CT_POLICY_EVAL_CTX* context, STACK_OF(SCT) const* timestamps)
{
    (void)SCT_LIST_validate(timestamps, context);
    auto const* log_store = CT_POLICY_EVAL_CTX_get0_log_store(context);
    for (int i = 0; i < sk_SCT_num(timestamps); ++i) {
        auto const* timestamp = sk_SCT_value(timestamps, i);
        if (SCT_get_validation_status(timestamp) != SCT_VALIDATION_STATUS_VALID)
            continue;
        unsigned char* log_id = nullptr;
        auto log_id_length = SCT_get0_log_id(timestamp, &log_id);
        auto const* log = CTLOG_STORE_get0_log_by_id(log_store, log_id, log_id_length);
        if (!log)
            continue;
        auto description = describe_log(log);
        if (!description.has_value())
            continue;
        if (description->retired_at != 0 && SCT_get_timestamp(timestamp) >= description->retired_at)
            continue;
        seen.any_is_current |= description->retired_at == 0;
        seen.logs.set(ByteString { ReadonlyBytes { log_id, log_id_length } });
        seen.operators.set(description->log_operator);
    }
}

static int validate(CT_POLICY_EVAL_CTX const* openssl_context, STACK_OF(SCT) const* timestamps, void*)
{
    // NB: OpenSSL only knows lists that belong to one SSL_CTX, so one for each connection. Reading it takes milliseconds.
    auto* context = CT_POLICY_EVAL_CTX_new();
    if (!context)
        return 0;
    ScopeGuard free_context = [&] { CT_POLICY_EVAL_CTX_free(context); };
    auto* certificate = CT_POLICY_EVAL_CTX_get0_cert(openssl_context);
    if (!certificate
        || CT_POLICY_EVAL_CTX_set1_cert(context, certificate) != 1
        || CT_POLICY_EVAL_CTX_set1_issuer(context, CT_POLICY_EVAL_CTX_get0_issuer(openssl_context)) != 1)
        return 0;
    CT_POLICY_EVAL_CTX_set_shared_CTLOG_STORE(context, const_cast<CTLOG_STORE*>(log_list()));
    CT_POLICY_EVAL_CTX_set_time(context, CT_POLICY_EVAL_CTX_get_time(openssl_context));
    SeenLogs seen;

    // NB: OpenSSL gives no timestamps at all if it can't make sense of those from one source, such as a stapled OCSP
    //     response. So this reads the ones in the certificate itself, which almost all certificates have.
    auto* embedded_timestamps = static_cast<STACK_OF(SCT)*>(X509_get_ext_d2i(certificate, NID_ct_precert_scts, nullptr, nullptr));
    if (embedded_timestamps) {
        for (int i = 0; i < sk_SCT_num(embedded_timestamps); ++i)
            (void)SCT_set_source(sk_SCT_value(embedded_timestamps, i), SCT_SOURCE_X509V3_EXTENSION);
        add_valid_timestamps(seen, context, embedded_timestamps);
        SCT_LIST_free(embedded_timestamps);
    }
    if (timestamps)
        add_valid_timestamps(seen, context, timestamps);
    ERR_clear_error();

    auto is_enough = seen.any_is_current && seen.operators.size() >= 2 && seen.logs.size() >= required_timestamps(certificate);
    if (!is_enough)
        dbgln("RequestServer: A certificate has valid timestamps of {} logs by {} operators only", seen.logs.size(), seen.operators.size());
    return is_enough ? 1 : 0;
}

void require_certificate_transparency(SSL_CTX* ssl_context)
{
    if (!log_list())
        return;
    // NB: OpenSSL only asks about chains that it verified. If this refuses one, the result of the verification becomes an
    //     error, which curl looks at once the handshake is done.
    if (SSL_CTX_set_ct_validation_callback(ssl_context, &validate, nullptr) != 1)
        warnln("Certificate Transparency is off: OpenSSL doesn't take the policy");
    // This had OpenSSL ask for OCSP responses, which nothing else here looks at.
    SSL_CTX_set_tlsext_status_type(ssl_context, -1);
}

}

void requestserver_require_certificate_transparency(SSL_CTX* ssl_context)
{
    RequestServer::require_certificate_transparency(ssl_context);
}
