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

// the request still waiting for a finger – dropped when the screen locks (macOS owns Touch ID then and the old
// request would hang, Martin 2 Dec 2026: "the finger is not accepted until I cancel it a few times")
static LAContext *gPending = nil;

void SecureLinkLock::systemCancel() {
	if (gPending) [gPending invalidate];
}

void SecureLinkLock::systemAuthenticate(const QString &reason, std::function<void(bool ok, QString error)> done) {
	LAContext *context = [[LAContext alloc] init];
	gPending = context;
	[context evaluatePolicy:LAPolicyDeviceOwnerAuthentication
	        localizedReason:reason.toNSString()
	                  reply:^(BOOL success, NSError *error) {
		                  QString message;
		                  // the person closed the dialog: no error text, the lock screen stays as it was
		                  if (!success && error && error.code != LAErrorUserCancel && error.code != LAErrorSystemCancel &&
		                      error.code != LAErrorAppCancel)
			                  message = QString::fromNSString(error.localizedDescription);
		                  bool ok = success;
		                  if (gPending == context) gPending = nil;
		                  QMetaObject::invokeMethod(
		                      qApp, [done, ok, message]() { done(ok, message); }, Qt::QueuedConnection);
	                  }];
}

void SecureLinkLock::watchScreenLock() {
	auto lock = [this]() {
		QMetaObject::invokeMethod(
		    this,
		    [this]() {
			    setScreenLocked(true);
			    systemCancel();
			    lockNow();
		    },
		    Qt::QueuedConnection);
	};
	auto unlocked = [this]() {
		QMetaObject::invokeMethod(this, [this]() { setScreenLocked(false); }, Qt::QueuedConnection);
	};
	// the Mac unlocked again (password or Touch ID on its own lock screen)
	[[NSDistributedNotificationCenter defaultCenter] addObserverForName:@"com.apple.screenIsUnlocked"
	                                                             object:nil
	                                                              queue:nil
	                                                         usingBlock:^(NSNotification *) {
		                                                           unlocked();
	                                                         }];
	[[[NSWorkspace sharedWorkspace] notificationCenter] addObserverForName:NSWorkspaceSessionDidBecomeActiveNotification
	                                                                object:nil
	                                                                 queue:nil
	                                                            usingBlock:^(NSNotification *) {
		                                                              unlocked();
	                                                            }];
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
