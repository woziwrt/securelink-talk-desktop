/*
 * SecureLink: sign this computer in as another device of an account, approved by the owner's phone
 * (server side: instalator/files/link.php of the SecureLink installer; design navrhy/PAROVANI-ZARIZENI.md).
 *
 *   1. the person types the name of their circle (its server <name>.securelink.cc, or the full host name)
 *   2. the computer makes up a secret, asks the server for a pairing (POST /link/new with the secret's SHA-256)
 *      and shows a QR code with the pairing id only – never the secret
 *   3. the owner's phone scans it and approves with its own account; the computer polls GET /link/<id>?s=<secret>
 *   4. the server answers with a one-time sign-in link once → the usual remote provisioning signs the computer in
 *
 * HTTPS trusts only the CA packaged with the app (our CA, rootca.pem), like everything else the app fetches.
 *
 * Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */
#ifndef SECURELINK_PAIRING_H_
#define SECURELINK_PAIRING_H_

#include <QNetworkAccessManager>
#include <QObject>
#include <QQuickImageProvider>
#include <QTimer>

class SecureLinkPairing : public QObject {
	Q_OBJECT
	// idle · starting · waiting (QR shown) · approved (signing in) · declined · expired · error
	Q_PROPERTY(QString state READ getState NOTIFY stateChanged)
	Q_PROPERTY(QString qrSource READ getQrSource NOTIFY stateChanged)
	Q_PROPERTY(QString circleHost READ getCircleHost NOTIFY stateChanged)
	Q_PROPERTY(QString errorText READ getErrorText NOTIFY stateChanged)

public:
	explicit SecureLinkPairing(QObject *parent = nullptr);
	static QString hostForCircle(const QString &circle); // "copservis" → copservis.securelink.cc; "" when not ours

	Q_INVOKABLE void start(const QString &circle);
	Q_INVOKABLE void cancel();

	QString getState() const { return mState; }
	QString getQrSource() const;
	QString getCircleHost() const { return mHost; }
	QString getErrorText() const { return mError; }

signals:
	void stateChanged();

private:
	void setState(const QString &state, const QString &error = QString());
	void poll();
	QNetworkRequest request(const QString &path) const;

	QNetworkAccessManager mNetwork;
	QTimer mPollTimer;
	QString mState = "idle";
	QString mHost;
	QString mId;
	QString mSecret;
	QString mError;
	qint64 mExpires = 0;
};

// image://securelinkqr/<text, percent-encoded> → the QR code of <text>, black on white
class SecureLinkQrProvider : public QQuickImageProvider {
public:
	static constexpr char ProviderId[] = "securelinkqr";
	SecureLinkQrProvider() : QQuickImageProvider(QQuickImageProvider::Image) {
	}
	QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};

#endif
