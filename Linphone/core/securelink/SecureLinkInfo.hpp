/*
 * SecureLink: what the iPhone app shows in "My account" and "Help", for the computer (Petr 1. 12. 2026).
 *  - the circle's contacts from the profile ([app] or [securelink_account]): support e-mail, and whom to call when a
 *    device is lost (emergency_name / emergency_phone / emergency_email)
 *  - "Check the connection": what is true now, in lines the person can read out to the administrator
 *
 * Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */
#ifndef SECURELINK_INFO_H_
#define SECURELINK_INFO_H_

#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

class SecureLinkInfo : public QObject {
	Q_OBJECT
	Q_PROPERTY(QString circleName READ getCircleName NOTIFY changed)
	Q_PROPERTY(QString supportEmail READ getSupportEmail NOTIFY changed)
	Q_PROPERTY(QString emergencyName READ getEmergencyName NOTIFY changed)
	Q_PROPERTY(QString emergencyPhone READ getEmergencyPhone NOTIFY changed)
	Q_PROPERTY(QString emergencyEmail READ getEmergencyEmail NOTIFY changed)
	// one entry per circle (QVariantMap: name, support_email, emergency_name, emergency_phone, emergency_email), the
	// default account's first – a computer may hold more circles (SecureLinkAccounts)
	Q_PROPERTY(QVariantList circles READ getCircles NOTIFY changed)
	Q_PROPERTY(QStringList checkLines READ getCheckLines NOTIFY checkChanged)
	Q_PROPERTY(bool checking READ isChecking NOTIFY checkChanged)

public:
	explicit SecureLinkInfo(QObject *parent = nullptr);

	QString getCircleName() const { return mValues.value("org_name"); }
	QString getSupportEmail() const { return mValues.value("support_email"); }
	QString getEmergencyName() const { return mValues.value("emergency_name"); }
	QString getEmergencyPhone() const { return mValues.value("emergency_phone"); }
	QString getEmergencyEmail() const { return mValues.value("emergency_email"); }
	QVariantList getCircles() const {
		return mCircles;
	}
	QStringList getCheckLines() const { return mCheckLines; }
	bool isChecking() const { return mChecking; }

	Q_INVOKABLE void reload();     // read the profile values again (the pages call it when they open)
	Q_INVOKABLE void runCheck();   // "Check the connection"
	Q_INVOKABLE QString telUrl(const QString &phone) const; // "+420 723 676 989" → tel:+420723676989

signals:
	void changed();
	void checkChanged();

private:
	static bool microphoneAllowed();
	QMap<QString, QString> mValues;
	QVariantList mCircles;
	QStringList mCheckLines;
	bool mChecking = false;
};

#endif
