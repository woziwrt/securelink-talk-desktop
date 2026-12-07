/*
 * SecureLink HTTPS request through Qt (Windows, Linux). See SecureLinkHttp.hpp.
 * Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */
#include "SecureLinkHttp.hpp"

#include "core/path/Paths.hpp"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSslCertificate>
#include <QSslConfiguration>

void SecureLinkHttp::send(QObject *context, const QUrl &url, const QByteArray &jsonBody, Done done) {
	static QNetworkAccessManager *network = new QNetworkAccessManager();
	QNetworkRequest r(url);
	// trust only the CA packaged with the app (our own), not the system's list
	QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
	ssl.setCaCertificates(QSslCertificate::fromPath(Paths::getAppRootCaFilePath(), QSsl::Pem));
	r.setSslConfiguration(ssl);
	r.setTransferTimeout(15000);
	r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
	QNetworkReply *reply = jsonBody.isEmpty() ? network->get(r) : network->post(r, jsonBody);
	QPointer<QObject> guard(context);
	QObject::connect(reply, &QNetworkReply::finished, context, [reply, guard, done]() {
		reply->deleteLater();
		if (!guard) return;
		done(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), reply->readAll());
	});
}

void SecureLinkHttp::get(QObject *context, const QUrl &url, const QByteArray &authorization, GetDone done) {
	static QNetworkAccessManager *network = new QNetworkAccessManager();
	QNetworkRequest r(url);
	QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
	ssl.setCaCertificates(QSslCertificate::fromPath(Paths::getAppRootCaFilePath(), QSsl::Pem));
	r.setSslConfiguration(ssl);
	r.setTransferTimeout(30000);
	r.setRawHeader("Accept", "text/vcard");
	if (!authorization.isEmpty()) r.setRawHeader("Authorization", authorization);
	QNetworkReply *reply = network->get(r);
	QPointer<QObject> guard(context);
	QObject::connect(reply, &QNetworkReply::finished, context, [reply, guard, done]() {
		reply->deleteLater();
		if (!guard) return;
		done(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), reply->readAll(),
		     reply->rawHeader("WWW-Authenticate"));
	});
}
