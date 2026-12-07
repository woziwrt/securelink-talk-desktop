/*
 * SecureLink "My account" and "Help" data for the computer. See SecureLinkInfo.hpp.
 * Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */
#include "SecureLinkInfo.hpp"

#include "config.h"
#include "core/App.hpp"
#include "core/securelink/SecureLinkAccounts.hpp"
#include "model/core/CoreModel.hpp"
#include "tool/Utils.hpp"

#include <QCoreApplication>
#include <QPermissions>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>
#include <QTcpSocket>
#include <QTimer>

#include <memory>
#include <string>

static constexpr int ConnectTimeoutMs = 5000;

SecureLinkInfo::SecureLinkInfo(QObject *parent) : QObject(parent) {
}

void SecureLinkInfo::reload() {
	QMap<QString, QString> values;
	QVariantList circles;
	if (CoreModel::getInstance()) {
		App::postModelBlock([&values, &circles]() {
			auto core = CoreModel::getInstance()->getCore();
			if (!core) return;
			// the default account first: its values are also the single properties (one circle, as before)
			auto accounts = core->getAccountList();
			auto def = core->getDefaultAccount();
			if (def) {
				accounts.remove(def);
				accounts.push_front(def);
			}
			for (const auto &account : accounts) {
				QVariantMap circle;
				circle["name"] = Utils::coreStringToAppString(SecureLinkAccounts::circleName(core, account)).trimmed();
				for (const char *key :
				     {"org_name", "support_email", "emergency_name", "emergency_phone", "emergency_email"})
					circle[QString::fromLatin1(key)] =
					    Utils::coreStringToAppString(SecureLinkAccounts::value(core, account, key)).trimmed();
				if (circles.isEmpty())
					for (auto it = circle.cbegin(); it != circle.cend(); ++it)
						values[it.key()] = it.value().toString();
				circles << circle;
			}
		});
	}
	mValues = values;
	mCircles = circles;
	emit changed();
}

QString SecureLinkInfo::telUrl(const QString &phone) const {
	QString digits = phone;
	digits.remove(QRegularExpression("[^0-9+]"));
	return digits.isEmpty() ? QString() : "tel:" + digits;
}

bool SecureLinkInfo::microphoneAllowed() {
#ifdef _WIN32
	// the Windows privacy settings (as CallCore warns during a call)
	const QString store = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\microphone";
	if (QSettings("HKEY_LOCAL_MACHINE\\SOFTWARE\\Policies\\Microsoft\\Windows\\AppPrivacy", QSettings::NativeFormat)
	        .value("LetAppsAccessMicrophone", 0)
	        .toInt() == 2)
		return false;
	for (const QString &key : {"HKEY_LOCAL_MACHINE\\" + store, "HKEY_CURRENT_USER\\" + store,
	                           "HKEY_CURRENT_USER\\" + store + "\\NonPackaged"})
		if (QSettings(key, QSettings::NativeFormat).value("Value").toString() == "Deny") return false;
	return true;
#else
	// macOS asks once; denied or not asked yet both mean no microphone in a call now
	return qApp->checkPermission(QMicrophonePermission{}) == Qt::PermissionStatus::Granted;
#endif
}

void SecureLinkInfo::runCheck() {
	if (mChecking) return;
	mChecking = true;
	mCheckLines.clear();
	emit checkChanged();

	struct Server {
		QString host;
		int port;
	};
	QStringList registration;
	QList<Server> servers;
	if (CoreModel::getInstance()) {
		App::postModelBlock([&registration, &servers]() {
			auto core = CoreModel::getInstance()->getCore();
			if (!core) return;
			const bool more = core->getAccountList().size() > 1;
			for (const auto &account : core->getAccountList()) {
				auto state = account->getState();
				QString text;
				switch (state) {
					case linphone::RegistrationState::Ok:
						//: "connected"
						text = SecureLinkInfo::tr("securelink_check_registered");
						break;
					case linphone::RegistrationState::Progress:
					case linphone::RegistrationState::Refreshing:
						//: "connecting…"
						text = SecureLinkInfo::tr("securelink_check_connecting");
						break;
					case linphone::RegistrationState::Failed:
						//: "failed"
						text = SecureLinkInfo::tr("securelink_check_failed");
						break;
					default:
						//: "not connected"
						text = SecureLinkInfo::tr("securelink_check_not_connected");
				}
				//: "Sign-in to the server: %1"
				// more circles: each line says whose server it is
				const QString circle =
				    more ? Utils::coreStringToAppString(SecureLinkAccounts::circleName(core, account)) + ": "
					     : QString();
				registration << QString(state == linphone::RegistrationState::Ok ? "✓ " : "✗ ") + circle +
				                    SecureLinkInfo::tr("securelink_check_registration").arg(text);
				auto server = account->getParams() ? account->getParams()->getServerAddress() : nullptr;
				if (server && !server->getDomain().empty()) {
					Server s{Utils::coreStringToAppString(server->getDomain()), server->getPort() > 0 ? server->getPort() : 5061};
					bool known = false;
					for (const auto &other : servers)
						known = known || (other.host == s.host && other.port == s.port);
					if (!known) servers << s;
				}
			}
		});
	}
	if (registration.isEmpty())
		//: "✗ Sign-in to the server: no account"
		registration << SecureLinkInfo::tr("securelink_check_no_account");

	QStringList tail;
	tail << (microphoneAllowed()
	             //: "✓ Microphone allowed"
	             ? SecureLinkInfo::tr("securelink_check_mic_ok")
	             //: "✗ Microphone not allowed – calls will not work"
	             : SecureLinkInfo::tr("securelink_check_mic_denied"));
	//: "Version %1"
	tail << SecureLinkInfo::tr("securelink_check_version").arg(APPLICATION_SEMVER);

	// every server once: can this computer reach it now (TCP, as the phone's check)?
	auto serverLines = std::make_shared<QStringList>();
	auto pending = std::make_shared<int>(servers.size());
	QPointer<SecureLinkInfo> self(this);
	auto finish = [self, registration, tail, serverLines]() {
		if (!self) return;
		self->mCheckLines = registration + *serverLines + tail;
		self->mChecking = false;
		emit self->checkChanged();
	};
	if (servers.isEmpty()) {
		//: "✗ Server: the account's address is unknown"
		*serverLines << SecureLinkInfo::tr("securelink_check_server_unknown");
		finish();
		return;
	}
	for (int i = 0; i < servers.size(); ++i)
		*serverLines << QString();
	for (int i = 0; i < servers.size(); ++i) {
		const QString name = servers[i].host + ":" + QString::number(servers[i].port);
		auto socket = new QTcpSocket(this);
		auto done = std::make_shared<bool>(false);
		auto settle = [socket, done, pending, serverLines, i, finish](const QString &line) {
			if (*done) return;
			*done = true;
			(*serverLines)[i] = line;
			socket->abort();
			socket->deleteLater();
			if (--(*pending) == 0) finish();
		};
		connect(socket, &QTcpSocket::connected, this, [settle, name]() {
			//: "✓ Server %1 reachable"
			settle(SecureLinkInfo::tr("securelink_check_server_ok").arg(name));
		});
		connect(socket, &QTcpSocket::errorOccurred, this, [settle, name, socket](QAbstractSocket::SocketError) {
			//: "✗ Server %1 unreachable: %2"
			settle(SecureLinkInfo::tr("securelink_check_server_error").arg(name, socket->errorString()));
		});
		QTimer::singleShot(ConnectTimeoutMs, this, [settle, name]() {
			//: "✗ Server %1 does not answer (5 s)"
			settle(SecureLinkInfo::tr("securelink_check_server_timeout").arg(name));
		});
		socket->connectToHost(servers[i].host, quint16(servers[i].port));
	}
}
