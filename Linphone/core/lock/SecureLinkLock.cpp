/*
 * SecureLink app lock on the computer. See SecureLinkLock.hpp. Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */
#include "SecureLinkLock.hpp"

#include "core/App.hpp"
#include "model/core/CoreModel.hpp"
#include "tool/Utils.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QEvent>
#include <QPasswordDigestor>
#include <QRandomGenerator>
#include <QRegularExpression>

static constexpr int IdleSeconds = 300;     // no mouse or keyboard for 5 minutes → lock
static constexpr int MaxWrongPins = 5;      // then the PIN pad is blocked for a minute (as on the iPhone)
static constexpr int BlockSeconds = 60;
static constexpr int Rounds = 200000;       // PBKDF2-SHA256, as the iPhone's SecureLink PIN
static constexpr char Section[] = "securelink_lock";

SecureLinkLock *SecureLinkLock::getInstance() {
	static SecureLinkLock *instance = new SecureLinkLock(qApp);
	return instance;
}

SecureLinkLock::SecureLinkLock(QObject *parent) : QObject(parent) {
	mIdleTimer.setInterval(15000);
	connect(&mIdleTimer, &QTimer::timeout, this, &SecureLinkLock::checkIdle);
	mBlockTimer.setInterval(1000);
	connect(&mBlockTimer, &QTimer::timeout, this, [this] {
		if (getBlockedSeconds() <= 0) mBlockTimer.stop();
		emit changed();
	});
}

void SecureLinkLock::start() {
	if (mStarted) return;
	mStarted = true;
	loadConfig();
	mMode = readConfig("mode");
	if (mMode != "pin" && mMode != "system") mMode.clear();
	// the system lock moved to a computer without it (should not happen): never lock without a way to unlock
	if (mMode == "system" && !systemAuthAvailable()) mMode = readConfig("pin").isEmpty() ? QString() : QString("pin");
	qApp->installEventFilter(this);
	mIdleTimer.start();
	watchScreenLock();
	if (isEnabled()) setLocked(true); // locked at every start
	if (getBlockedSeconds() > 0) mBlockTimer.start();
	emit changed();
}

// --- settings in the core's configuration (encrypted on disk, SecureLinkVfs) ---------------------------------------

QString SecureLinkLock::readConfig(const char *key) const {
	return mValues.value(QString::fromLatin1(key));
}

void SecureLinkLock::loadConfig() {
	QMap<QString, QString> values;
	App::postModelBlock([&values]() {
		auto core = CoreModel::getInstance()->getCore();
		if (!core) return;
		for (const char *key : {"mode", "pin", "wrong", "blocked_until"})
			values[QString::fromLatin1(key)] = Utils::coreStringToAppString(core->getConfig()->getString(Section, key, ""));
	});
	mValues = values;
}

void SecureLinkLock::writeConfig(const char *key, const QString &value) {
	mValues[QString::fromLatin1(key)] = value;
	if (!CoreModel::getInstance()) return;
	App::postModelAsync([key, value]() {
		auto core = CoreModel::getInstance()->getCore();
		if (!core) return;
		auto config = core->getConfig();
		if (value.isEmpty()) config->cleanEntry(Section, key);
		else config->setString(Section, key, Utils::appStringToCoreString(value));
		config->sync();
	});
}

QByteArray SecureLinkLock::derive(const QString &pin, const QByteArray &salt) {
	return QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha256, pin.toUtf8(), salt, Rounds, 32);
}

// --- state ------------------------------------------------------------------------------------------------------------

bool SecureLinkLock::isSystemAvailable() const {
	return systemAuthAvailable();
}

QString SecureLinkLock::getSystemName() const {
	return systemAuthName();
}

int SecureLinkLock::getBlockedSeconds() const {
	qint64 until = readConfig("blocked_until").toLongLong();
	qint64 left = until - QDateTime::currentSecsSinceEpoch();
	return left > 0 ? int(left) : 0;
}

void SecureLinkLock::setLocked(bool locked) {
	if (mLocked == locked) return;
	mLocked = locked;
	if (!locked) mLastActivity = QDateTime::currentDateTime();
	lInfo() << "[SecureLinkLock]" << (locked ? "locked" : "unlocked");
	emit changed();
}

void SecureLinkLock::setError(const QString &error) {
	mError = error;
	emit changed();
}

void SecureLinkLock::clearError() {
	setError(QString());
}

void SecureLinkLock::lockNow() {
	if (isEnabled()) setLocked(true);
}

void SecureLinkLock::activity() {
	mLastActivity = QDateTime::currentDateTime();
}

void SecureLinkLock::checkIdle() {
	if (!isEnabled() || mLocked) return;
	// not in the middle of a call: the call window stays usable anyway, but a lock screen popping up mid-call is a surprise
	auto calls = App::getInstance() ? App::getInstance()->getCallList() : nullptr;
	if (calls && calls->getHaveCall()) {
		mLastActivity = QDateTime::currentDateTime();
		return;
	}
	if (mLastActivity.secsTo(QDateTime::currentDateTime()) >= IdleSeconds) {
		lInfo() << "[SecureLinkLock] no mouse or keyboard for" << IdleSeconds << "s – locking";
		setLocked(true);
	}
}

bool SecureLinkLock::eventFilter(QObject *watched, QEvent *event) {
	switch (event->type()) {
		case QEvent::MouseButtonPress:
		case QEvent::KeyPress:
		case QEvent::Wheel:
		case QEvent::TouchBegin:
			activity();
			break;
		default:
			break;
	}
	return QObject::eventFilter(watched, event);
}

// --- setup ------------------------------------------------------------------------------------------------------------

bool SecureLinkLock::setupPin(const QString &pin, const QString &again) {
	static const QRegularExpression digits("^[0-9]{4,8}$");
	if (!digits.match(pin).hasMatch()) {
		//: "The PIN has 4 to 8 digits."
		setError(tr("securelink_lock_pin_format"));
		return false;
	}
	if (pin != again) {
		//: "The two PINs differ."
		setError(tr("securelink_lock_pin_mismatch"));
		return false;
	}
	QByteArray salt(16, 0);
	QRandomGenerator::system()->generate(reinterpret_cast<quint32 *>(salt.data()),
	                                     reinterpret_cast<quint32 *>(salt.data() + salt.size()));
	writeConfig("pin", QString::fromLatin1((salt + derive(pin, salt)).toHex()));
	writeConfig("mode", "pin");
	writeConfig("wrong", "");
	writeConfig("blocked_until", "");
	mMode = "pin";
	setError(QString());
	lInfo() << "[SecureLinkLock] PIN lock on";
	return true;
}

void SecureLinkLock::setupSystem() {
	if (!systemAuthAvailable()) return;
	//: "Turn on the SecureLink lock"
	systemAuthenticate(tr("securelink_lock_system_setup_reason"), [this](bool ok, QString error) {
		if (!ok) {
			setError(error);
			return;
		}
		writeConfig("mode", "system");
		writeConfig("pin", "");
		mMode = "system";
		setError(QString());
		lInfo() << "[SecureLinkLock] system lock on (" << systemAuthName() << ")";
	});
}

void SecureLinkLock::disable() {
	if (mLocked) return;
	writeConfig("mode", "");
	writeConfig("pin", "");
	writeConfig("wrong", "");
	writeConfig("blocked_until", "");
	mMode.clear();
	setError(QString());
	lInfo() << "[SecureLinkLock] lock off";
}

// --- unlock -----------------------------------------------------------------------------------------------------------

bool SecureLinkLock::unlockWithPin(const QString &pin) {
	if (mMode != "pin") return false;
	if (getBlockedSeconds() > 0) return false;
	QByteArray stored = QByteArray::fromHex(readConfig("pin").toLatin1());
	bool ok = false;
	if (stored.size() == 48) {
		QByteArray salt = stored.left(16), expected = stored.mid(16), got = derive(pin, salt);
		unsigned char diff = got.size() == 32 ? 0 : 1;
		for (int i = 0; i < 32 && i < got.size(); ++i)
			diff |= uchar(got[i]) ^ uchar(expected[i]);
		ok = diff == 0;
	}
	if (ok) {
		writeConfig("wrong", "");
		setError(QString());
		setLocked(false);
		return true;
	}
	int wrong = readConfig("wrong").toInt() + 1;
	if (wrong >= MaxWrongPins) {
		writeConfig("wrong", "");
		writeConfig("blocked_until", QString::number(QDateTime::currentSecsSinceEpoch() + BlockSeconds));
		mBlockTimer.start();
		//: "Too many wrong PINs. Try again in a minute."
		setError(tr("securelink_lock_pin_blocked"));
	} else {
		writeConfig("wrong", QString::number(wrong));
		//: "Wrong PIN."
		setError(tr("securelink_lock_pin_wrong"));
	}
	return false;
}

void SecureLinkLock::unlockWithSystem() {
	if (mMode != "system" || mAuthenticating) return;
	mAuthenticating = true;
	//: "Unlock SecureLink"
	systemAuthenticate(tr("securelink_lock_system_unlock_reason"), [this](bool ok, QString error) {
		mAuthenticating = false;
		if (ok) {
			setError(QString());
			setLocked(false);
		} else setError(error);
	});
}

#ifndef Q_OS_MACOS
// Windows and Linux: the SecureLink PIN only for now (Windows Hello later)
bool SecureLinkLock::systemAuthAvailable() {
	return false;
}
QString SecureLinkLock::systemAuthName() {
	return QString();
}
void SecureLinkLock::systemAuthenticate(const QString &, std::function<void(bool, QString)> done) {
	done(false, QString());
}
void SecureLinkLock::watchScreenLock() {
}
void SecureLinkLock::systemCancel() {
}
#endif

void SecureLinkLock::setScreenLocked(bool locked) {
	if (mScreenLocked == locked) return;
	mScreenLocked = locked;
	emit changed();
	if (!locked) emit screenUnlocked();
}
