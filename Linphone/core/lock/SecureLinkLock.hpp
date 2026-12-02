/*
 * SecureLink: the app lock on the computer (Martin 1. 12. 2026: "at least a PIN", Touch ID where the Mac has it).
 *
 * The files on disk are encrypted (SecureLinkVfs) – that protects a computer that is switched off or stolen. The lock
 * protects the one left unlocked: the window is covered until the person unlocks with
 *   - the SecureLink PIN (4–8 digits, PBKDF2-SHA256 with salt in the encrypted settings; 5 wrong → 1 min blocked), or
 *   - the system: Touch ID or the Mac's password (LocalAuthentication; macOS asks for the password where there is no
 *     Touch ID – our own Macs). Windows Hello later.
 * It locks at start, after 5 minutes without mouse or keyboard, and on the Mac when the screen locks or sleeps.
 * Notifications do not tell who wrote while it is locked.
 *
 * Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */
#ifndef SECURELINK_LOCK_H_
#define SECURELINK_LOCK_H_

#include <QDateTime>
#include <QMap>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

class SecureLinkLock : public QObject {
	Q_OBJECT
	Q_PROPERTY(QString mode READ getMode NOTIFY changed)          // "" (off) · "pin" · "system"
	Q_PROPERTY(bool enabled READ isEnabled NOTIFY changed)
	Q_PROPERTY(bool locked READ isLocked NOTIFY changed)
	Q_PROPERTY(bool systemAvailable READ isSystemAvailable CONSTANT)
	Q_PROPERTY(QString systemName READ getSystemName CONSTANT)    // "Touch ID" · "heslo Macu" · ""
	Q_PROPERTY(int blockedSeconds READ getBlockedSeconds NOTIFY changed)
	Q_PROPERTY(QString error READ getError NOTIFY changed)
	// the Mac's own lock screen is up: its Touch ID belongs to macOS, the app must not ask for it then
	Q_PROPERTY(bool screenLocked READ isScreenLocked NOTIFY changed)

public:
	static SecureLinkLock *getInstance();

	// called once the core runs (the settings live in its encrypted configuration)
	void start();

	QString getMode() const { return mMode; }
	bool isEnabled() const { return !mMode.isEmpty(); }
	bool isLocked() const { return mLocked; }
	bool isSystemAvailable() const;
	QString getSystemName() const;
	int getBlockedSeconds() const;
	QString getError() const { return mError; }

	Q_INVOKABLE bool setupPin(const QString &pin, const QString &again);
	Q_INVOKABLE void setupSystem();  // asks the system once (Touch ID / password) before switching to it
	Q_INVOKABLE void disable();      // only reachable while unlocked (Settings)
	Q_INVOKABLE void lockNow();
	Q_INVOKABLE bool unlockWithPin(const QString &pin);
	Q_INVOKABLE void unlockWithSystem();
	bool isScreenLocked() const {
		return mScreenLocked;
	}
	Q_INVOKABLE void clearError();

	void activity(); // a mouse or keyboard event in the app

signals:
	void changed();
	void screenUnlocked(); // the Mac was unlocked: time to ask for Touch ID if the app is locked

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	explicit SecureLinkLock(QObject *parent = nullptr);
	void setLocked(bool locked);
	void setError(const QString &error);
	void checkIdle();
	QString readConfig(const char *key) const; // from mValues, loaded once at start
	void loadConfig();
	void writeConfig(const char *key, const QString &value);
	static QByteArray derive(const QString &pin, const QByteArray &salt);

	// platform part (SecureLinkLockMacOs.mm on the Mac)
	static bool systemAuthAvailable();
	static QString systemAuthName();
	static void systemAuthenticate(const QString &reason, std::function<void(bool ok, QString error)> done);
	void watchScreenLock();
	void setScreenLocked(bool locked);
	static void systemCancel(); // drops a Touch ID request still waiting (the screen locked meanwhile)

	QString mMode;
	bool mLocked = false;
	bool mStarted = false;
	bool mAuthenticating = false;
	bool mScreenLocked = false;
	QString mError;
	QMap<QString, QString> mValues;
	QDateTime mLastActivity = QDateTime::currentDateTime();
	QTimer mIdleTimer;
	QTimer mBlockTimer;
};

#endif
