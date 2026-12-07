/*
 * SecureLink: one HTTPS request to a circle's server, trusting only the CA packaged with the app (rootca.pem).
 *
 * Our servers speak TLS 1.3 only. Qt's TLS backend on macOS (Secure Transport) stops at TLS 1.2, so there the request
 * goes through the system's NSURLSession instead; on Windows and Linux through Qt (Schannel / OpenSSL do TLS 1.3).
 *
 * Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */
#ifndef SECURELINK_HTTP_H_
#define SECURELINK_HTTP_H_

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>

namespace SecureLinkHttp {
// status: the HTTP status, 0 when the server did not answer (network, TLS, timeout).
using Done = std::function<void(int status, const QByteArray &body)>;

// GET when body is empty, otherwise POST of a JSON body. `done` runs in the thread of `context` (the main thread),
// and not at all once `context` is gone.
void send(QObject *context, const QUrl &url, const QByteArray &jsonBody, Done done);

// GET with an Authorization header (empty = none), Accept: text/vcard. `done` also gets the WWW-Authenticate header of
// a 401, for the digest login (SecureLinkAccounts directories). Same threads as send().
using GetDone = std::function<void(int status, const QByteArray &body, const QByteArray &wwwAuthenticate)>;
void get(QObject *context, const QUrl &url, const QByteArray &authorization, GetDone done);
} // namespace SecureLinkHttp

#endif
