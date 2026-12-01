/*
 * SecureLink app lock, the Mac part: Touch ID or the Mac's password (LocalAuthentication), and locking when the screen
 * locks or the Mac sleeps. See SecureLinkLock.hpp. Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */
#include "SecureLinkLock.hpp"

#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#import <LocalAuthentication/LocalAuthentication.h>

#include <QCoreApplication>
#include <QMetaObject>

// Touch ID where the Mac has it, otherwise the account password – both are "the owner of this Mac"
bool SecureLinkLock::systemAuthAvailable() {
	LAContext *context = [[LAContext alloc] init];
	return [context canEvaluatePolicy:LAPolicyDeviceOwnerAuthentication error:nil];
}

QString SecureLinkLock::systemAuthName() {
	LAContext *context = [[LAContext alloc] init];
	if (![context canEvaluatePolicy:LAPolicyDeviceOwnerAuthentication error:nil]) return QString();
	if ([context canEvaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics error:nil] &&
	    context.biometryType == LABiometryTypeTouchID)
		//: "Touch ID"
		return QCoreApplication::translate("SecureLinkLock", "securelink_lock_touch_id");
	//: "the Mac's password"
	return QCoreApplication::translate("SecureLinkLock", "securelink_lock_mac_password");
}

void SecureLinkLock::systemAuthenticate(const QString &reason, std::function<void(bool ok, QString error)> done) {
	LAContext *context = [[LAContext alloc] init];
	[context evaluatePolicy:LAPolicyDeviceOwnerAuthentication
	        localizedReason:reason.toNSString()
	                  reply:^(BOOL success, NSError *error) {
		                  QString message;
		                  // the person closed the dialog: no error text, the lock screen stays as it was
		                  if (!success && error && error.code != LAErrorUserCancel && error.code != LAErrorSystemCancel &&
		                      error.code != LAErrorAppCancel)
			                  message = QString::fromNSString(error.localizedDescription);
		                  bool ok = success;
		                  QMetaObject::invokeMethod(
		                      qApp, [done, ok, message]() { done(ok, message); }, Qt::QueuedConnection);
	                  }];
}

void SecureLinkLock::watchScreenLock() {
	auto lock = [this]() { QMetaObject::invokeMethod(this, [this]() { lockNow(); }, Qt::QueuedConnection); };
	// the screen saver with password, Ctrl+Cmd+Q, the lid closed
	[[NSDistributedNotificationCenter defaultCenter] addObserverForName:@"com.apple.screenIsLocked"
	                                                             object:nil
	                                                              queue:nil
	                                                         usingBlock:^(NSNotification *) {
		                                                           lock();
	                                                         }];
	NSNotificationCenter *workspace = [[NSWorkspace sharedWorkspace] notificationCenter];
	for (NSNotificationName name in @[ NSWorkspaceWillSleepNotification, NSWorkspaceScreensDidSleepNotification,
	                                   NSWorkspaceSessionDidResignActiveNotification ]) {
		[workspace addObserverForName:name
		                       object:nil
		                        queue:nil
		                   usingBlock:^(NSNotification *) {
			                   lock();
		                   }];
	}
}
