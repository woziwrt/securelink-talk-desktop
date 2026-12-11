/*
 * SecureLink "block and wipe" on the computer, the last circle. See SecureLinkWipe.hpp.
 * Copyright (C) 2026 Securelink s.r.o. GPLv3.
 */

#include "SecureLinkWipe.hpp"

#include "core/App.hpp"
#include "core/path/Paths.hpp"
#include "model/tool/SecureLinkVfs.hpp"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QThread>

#include <linphone++/linphone.hh>

namespace {
bool gRequested = false;
const char *MarkerName = "securelink-wipe-pending";

// the marker lives in the data folder and goes last: while it is there, the next start finishes the wipe
QString markerPath() {
	return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(MarkerName);
}

// The app's own folders: data (messages, keys, attachments, logs, the Windows key file), configuration (linphonerc
// with the lock PIN) and cache (plain copies of attachments). On Windows the last two are inside the first.
QStringList appDirs() {
	QStringList dirs;
	for (auto location :
	     {QStandardPaths::AppLocalDataLocation, QStandardPaths::AppConfigLocation, QStandardPaths::CacheLocation})
		dirs << QStandardPaths::writableLocation(location);
	dirs.removeDuplicates();
	return dirs;
}

// never anything that is not the app's own: the path must go through a folder named securelink…
// (macOS ~/Library/Application Support/securelink-talk, ~/Library/Preferences/securelink-talk,
// ~/Library/Caches/securelink-talk; Windows %LOCALAPPDATA%\securelink-talk)
bool isOurs(const QString &dir) {
	return !dir.isEmpty() && QDir::fromNativeSeparators(dir).contains("/securelink", Qt::CaseInsensitive);
}

// Deletes everything in the app's folders, the marker last. Returns the number of items that could not go.
int removeAll() {
	int failed = 0;
	for (const QString &dir : appDirs()) {
		if (!isOurs(dir)) {
			qWarning() << "[SecureLink Wipe] not the app's own folder, kept:" << dir;
			continue;
		}
		QDir folder(dir);
		if (!folder.exists()) continue;
		for (const QFileInfo &item :
		     folder.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
			if (item.fileName() == MarkerName) continue;
			const bool ok = item.isDir() && !item.isSymLink() ? QDir(item.absoluteFilePath()).removeRecursively()
			                                                  : QFile::remove(item.absoluteFilePath());
			if (!ok) {
				++failed;
				qWarning() << "[SecureLink Wipe] could not delete" << item.absoluteFilePath();
			}
		}
	}
	if (failed == 0) QFile::remove(markerPath());
	return failed;
}
} // namespace

void SecureLinkWipe::everything(const std::shared_ptr<linphone::Core> &core) {
	if (gRequested) return;
	gRequested = true;
	qWarning() << "[SecureLink Wipe] the last circle is wiped by its administrator – nothing stays on this computer";
	QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
	QFile marker(markerPath());
	if (marker.open(QIODevice::WriteOnly)) marker.close();
	// the key first: from now on no file the app wrote can be read, even if the deletion below never happens
	SecureLinkVfs::forgetKeyNow(Paths::getAppLocalDirPath());
	// the logs of earlier runs held account names, numbers and addresses: gone now (as the phones)
	linphone::Core::resetLogCollection();
	if (core) {
		for (const auto &account : core->getAccountList())
			core->removeAccountWithData(account);
		core->clearAllAuthInfo();
	}
	App::postCoreAsync([]() {
		QSettings().clear(); // window size and place, nothing else, but it goes too
		QCoreApplication::quit();
	});
}

bool SecureLinkWipe::finishAfterExit() {
	if (!gRequested) return false;
	// liblinphone keeps the log file open until the process ends; on Windows an open file cannot be deleted
	// (Windows VM, 11 Dec 2026: the 5 MB log stayed)
	linphone::Core::resetLogCollection();
	linphone::Core::enableLogCollection(linphone::LogCollectionState::Disabled);
	const int failed = removeAll();
	qWarning() << "[SecureLink Wipe] app folders deleted" << (failed ? "except some items (next start)" : "");
	// start again as freshly installed: the person at this computer sees the sign-in screen, not a closed app
	QProcess::startDetached(QCoreApplication::applicationFilePath(), {});
	return true;
}

void SecureLinkWipe::finishPendingAtStart() {
	if (!QFileInfo::exists(markerPath())) return;
	qWarning() << "[SecureLink Wipe] a wipe did not finish last time – finishing it now";
	SecureLinkVfs::forgetKeyNow(Paths::getAppLocalDirPath());
	// the wiped app starts this one at its very end: give it up to 10 s to let its last files go
	for (int attempt = 0; attempt < 20 && removeAll() > 0; ++attempt)
		QThread::msleep(500);
	// one try only: a file that stays locked must not wipe every later start too (it is unreadable without the key)
	QFile::remove(markerPath());
}
