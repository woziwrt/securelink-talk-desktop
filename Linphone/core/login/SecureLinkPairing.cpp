/*
 * SecureLink: sign this computer in as another device of an account, approved by the owner's phone.
 * See SecureLinkPairing.hpp. Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */
#include "SecureLinkPairing.hpp"

#include "config.h"
#include "core/path/Paths.hpp"
#include "model/core/CoreModel.hpp"
#include "tool/qrcodegen/qrcodegen.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QPainter>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSysInfo>
#include <QUrl>

static constexpr int PollIntervalMs = 2000;

SecureLinkPairing::SecureLinkPairing(QObject *parent) : QObject(parent) {
	mPollTimer.setInterval(PollIntervalMs);
	connect(&mPollTimer, &QTimer::timeout, this, &SecureLinkPairing::poll);
}

QString SecureLinkPairing::hostForCircle(const QString &circle) {
	QString c = circle.trimmed().toLower();
	if (c.startsWith("https://")) c = QUrl(c).host();
	// a bare circle name: its server is <name>.securelink.cc (CLIENT_HOST of the circle)
	static const QRegularExpression name("^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$");
	if (name.match(c).hasMatch()) return c + ".securelink.cc";
	// a full host name, but only ours (as the provisioning check in CoreModel::setFetchConfig)
	static const QRegularExpression host("^[a-z0-9.-]+$");
	if (host.match(c).hasMatch() && (c == "securelink.cc" || c.endsWith(".securelink.cc"))) return c;
	return QString();
}

QNetworkRequest SecureLinkPairing::request(const QString &path) const {
	QNetworkRequest r(QUrl("https://" + mHost + path));
	// trust only the CA packaged with the app (our own), not the system's list
	QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
	ssl.setCaCertificates(QSslCertificate::fromPath(Paths::getAppRootCaFilePath(), QSsl::Pem));
	r.setSslConfiguration(ssl);
	r.setTransferTimeout(15000);
	r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
	return r;
}

void SecureLinkPairing::setState(const QString &state, const QString &error) {
	mState = state;
	mError = error;
	if (state != "waiting") mPollTimer.stop();
	emit stateChanged();
}

QString SecureLinkPairing::getQrSource() const {
	if (mState != "waiting" || mId.isEmpty()) return QString();
	// the QR code carries the server and the pairing id – never the secret
	QString text = "securelink-link://" + mHost + "/l/" + mId;
	return "image://" + QString(SecureLinkQrProvider::ProviderId) + "/" + QString::fromLatin1(QUrl::toPercentEncoding(text));
}

void SecureLinkPairing::start(const QString &circle) {
	cancel();
	mHost = hostForCircle(circle);
	if (mHost.isEmpty()) {
		//: "Unknown circle name. Ask your administrator for it."
		setState("error", tr("securelink_pairing_bad_circle"));
		return;
	}
	QByteArray raw(16, 0);
	QRandomGenerator::system()->generate(reinterpret_cast<quint32 *>(raw.data()),
	                                     reinterpret_cast<quint32 *>(raw.data() + raw.size()));
	mSecret = QString::fromLatin1(raw.toHex());
	QString sh = QString::fromLatin1(QCryptographicHash::hash(mSecret.toLatin1(), QCryptographicHash::Sha256).toHex());
#if defined(Q_OS_WIN)
	QString platform = "windows";
#elif defined(Q_OS_MACOS)
	QString platform = "mac";
#else
	QString platform = "linux";
#endif
	QJsonObject body{{"name", QSysInfo::machineHostName().left(60)}, {"platform", platform}, {"sh", sh}};
	setState("starting");
	QNetworkReply *reply = mNetwork.post(request("/link/new"), QJsonDocument(body).toJson(QJsonDocument::Compact));
	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		reply->deleteLater();
		if (mState != "starting") return;
		int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
		if (code == 200 && o.value("id").toString().size() == 32) {
			mId = o.value("id").toString();
			mExpires = static_cast<qint64>(o.value("expires").toDouble());
			setState("waiting");
			mPollTimer.start();
		} else if (code == 429) {
			//: "Too many attempts from this network. Try again in an hour."
			setState("error", tr("securelink_pairing_too_many"));
		} else {
			//: "The circle's server did not answer. Check the circle name and the connection."
			setState("error", tr("securelink_pairing_no_server"));
		}
	});
}

void SecureLinkPairing::poll() {
	if (mState != "waiting") return;
	if (mExpires && QDateTime::currentSecsSinceEpoch() > mExpires) {
		setState("expired");
		return;
	}
	QNetworkReply *reply =
	    mNetwork.get(request("/link/" + mId + "?s=" + mSecret)); // the secret goes only to the circle's server
	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		reply->deleteLater();
		if (mState != "waiting") return;
		int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (code == 202 || code == 0) return; // waiting for the phone, or a network hiccup: ask again
		if (code == 410) return setState("declined");
		if (code == 404) return setState("expired");
		QString prov = QJsonDocument::fromJson(reply->readAll()).object().value("prov").toString();
		if (code != 200 || prov.isEmpty()) return;
		setState("approved");
		// the usual remote provisioning (CoreModel::setFetchConfig checks the host is ours), in the core's thread
		auto core = CoreModel::getInstance();
		QMetaObject::invokeMethod(core.get(), [prov]() { CoreModel::getInstance()->setFetchConfig(prov); },
		                          Qt::QueuedConnection);
	});
}

void SecureLinkPairing::cancel() {
	mPollTimer.stop();
	mId.clear();
	mSecret.clear();
	mExpires = 0;
	if (mState != "idle") setState("idle");
}

QImage SecureLinkQrProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize) {
	const QString text = QUrl::fromPercentEncoding(id.toLatin1());
	const qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText(text.toUtf8().constData(), qrcodegen::QrCode::Ecc::MEDIUM);
	const int border = 4, modules = qr.getSize() + 2 * border;
	const int side = qMax(requestedSize.width() > 0 ? requestedSize.width() : 300, modules);
	const int scale = side / modules;
	QImage image(modules * scale, modules * scale, QImage::Format_RGB32);
	image.fill(Qt::white);
	QPainter painter(&image);
	for (int y = 0; y < qr.getSize(); ++y)
		for (int x = 0; x < qr.getSize(); ++x)
			if (qr.getModule(x, y))
				painter.fillRect((x + border) * scale, (y + border) * scale, scale, scale, Qt::black);
	painter.end();
	if (size) *size = image.size();
	return image;
}
