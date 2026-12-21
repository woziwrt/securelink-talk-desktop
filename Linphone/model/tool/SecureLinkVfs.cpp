/*
 * SecureLink: the app's files on disk encrypted (see SecureLinkVfs.hpp).
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any
 * later version.
 */

#include "SecureLinkVfs.hpp"

#include "core/path/Paths.hpp"
#include "tool/Utils.hpp"

#include <bctoolbox/vfs.h>
#include <linphone++/content.hh>
#include <linphone++/factory.hh>
#include <linphone/api/c-factory.h>

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>

#include <map>
#include <mutex>
#include <string>
#include <vector>

#ifdef _WIN32
#include <Windows.h>
#include <dpapi.h>
#elif defined(__APPLE__)
#include <Security/Security.h>
#endif

namespace {
constexpr int KeySize = 32;
const char *EvfsCheckFile = "EVFScheck.AES256GCM_SHA256"; // written by the SDK under the data dir once encrypted

enum class KeyRead { Ok, Missing, Refused };

#ifdef _WIN32
// DPAPI: the key encrypted for this Windows user account, in a file next to the data.
QString keyFilePath(const QString &dataDir) {
	return QDir(dataDir).filePath("vfs.key");
}

KeyRead readKey(const QString &dataDir, std::vector<uint8_t> &key, QString *error) {
	QFile f(keyFilePath(dataDir));
	if (!f.exists()) return KeyRead::Missing;
	if (!f.open(QIODevice::ReadOnly)) {
		*error = QStringLiteral("cannot read %1").arg(f.fileName());
		return KeyRead::Refused;
	}
	QByteArray blob = f.readAll();
	DATA_BLOB in{(DWORD)blob.size(), (BYTE *)blob.data()};
	DATA_BLOB out{0, nullptr};
	if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
		*error = QStringLiteral("DPAPI CryptUnprotectData failed (%1)").arg(GetLastError());
		return KeyRead::Refused; // another user, or the user's DPAPI keys were reset (password reset by an admin)
	}
	key.assign(out.pbData, out.pbData + out.cbData);
	SecureZeroMemory(out.pbData, out.cbData);
	LocalFree(out.pbData);
	return key.size() == KeySize ? KeyRead::Ok : KeyRead::Refused;
}

bool writeKey(const QString &dataDir, const std::vector<uint8_t> &key, QString *error) {
	DATA_BLOB in{(DWORD)key.size(), (BYTE *)key.data()};
	DATA_BLOB out{0, nullptr};
	if (!CryptProtectData(&in, L"SecureLink Talk", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
		*error = QStringLiteral("DPAPI CryptProtectData failed (%1)").arg(GetLastError());
		return false;
	}
	QFile f(keyFilePath(dataDir));
	bool ok = f.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
	          f.write((const char *)out.pbData, out.cbData) == (qint64)out.cbData;
	f.close();
	LocalFree(out.pbData);
	if (!ok) *error = QStringLiteral("cannot write %1").arg(f.fileName());
	return ok;
}

void forgetKey(const QString &dataDir) {
	QFile::remove(keyFilePath(dataDir));
}

#elif defined(__APPLE__)
// macOS: a generic password in the user's login Keychain.
const char *KeychainService = "cc.securelink.talk.desktop";
const char *KeychainAccount = "file-encryption-key";

CFMutableDictionaryRef keychainQuery() {
	CFMutableDictionaryRef q =
	    CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	CFStringRef service = CFStringCreateWithCString(nullptr, KeychainService, kCFStringEncodingUTF8);
	CFStringRef account = CFStringCreateWithCString(nullptr, KeychainAccount, kCFStringEncodingUTF8);
	CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
	CFDictionarySetValue(q, kSecAttrService, service);
	CFDictionarySetValue(q, kSecAttrAccount, account);
	CFRelease(service);
	CFRelease(account);
	return q;
}

QString osStatusText(OSStatus status) {
	CFStringRef s = SecCopyErrorMessageString(status, nullptr);
	QString text = s ? QString::fromCFString(s) : QString();
	if (s) CFRelease(s);
	return QStringLiteral("%1 (%2)").arg(text).arg(status);
}

KeyRead readKey(const QString &, std::vector<uint8_t> &key, QString *error) {
	CFMutableDictionaryRef q = keychainQuery();
	CFDictionarySetValue(q, kSecReturnData, kCFBooleanTrue);
	CFDictionarySetValue(q, kSecMatchLimit, kSecMatchLimitOne);
	CFTypeRef data = nullptr;
	OSStatus status = SecItemCopyMatching(q, &data);
	CFRelease(q);
	if (status == errSecItemNotFound) return KeyRead::Missing;
	if (status != errSecSuccess || !data) {
		*error = QStringLiteral("Keychain: %1").arg(osStatusText(status)); // denied, locked, cancelled
		return KeyRead::Refused;
	}
	auto bytes = (CFDataRef)data;
	key.assign(CFDataGetBytePtr(bytes), CFDataGetBytePtr(bytes) + CFDataGetLength(bytes));
	CFRelease(data);
	return key.size() == KeySize ? KeyRead::Ok : KeyRead::Refused;
}

bool writeKey(const QString &, const std::vector<uint8_t> &key, QString *error) {
	CFMutableDictionaryRef q = keychainQuery();
	CFDataRef data = CFDataCreate(nullptr, key.data(), (CFIndex)key.size());
	CFStringRef label = CFSTR("SecureLink Talk – file encryption key");
	CFDictionarySetValue(q, kSecValueData, data);
	CFDictionarySetValue(q, kSecAttrLabel, label);
	OSStatus status = SecItemAdd(q, nullptr);
	CFRelease(data);
	CFRelease(q);
	if (status != errSecSuccess) *error = QStringLiteral("Keychain: %1").arg(osStatusText(status));
	return status == errSecSuccess;
}

void forgetKey(const QString &) {
	CFMutableDictionaryRef q = keychainQuery();
	SecItemDelete(q);
	CFRelease(q);
}

#else
// Other systems: no key storage here (SecureLink ships Windows and macOS only).
KeyRead readKey(const QString &, std::vector<uint8_t> &, QString *error) {
	*error = QStringLiteral("no key storage on this system");
	return KeyRead::Refused;
}
bool writeKey(const QString &, const std::vector<uint8_t> &, QString *) {
	return false;
}
void forgetKey(const QString &) {
}
#endif

// The key is gone but the data was encrypted with it (Windows profile reset, Keychain item deleted): the files can
// never be read again. Keep them aside instead of deleting them, and start as a new installation (the user links
// this computer again).
void setUnreadableDataAside(const QString &dataDir) {
	QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
	QDir data(dataDir);
	QString aside = QStringLiteral("unreadable-%1").arg(stamp);
	data.mkpath(aside);
	for (const QFileInfo &fi : data.entryInfoList(QDir::Files | QDir::Hidden)) {
		QFile::rename(fi.absoluteFilePath(), data.filePath(aside + "/" + fi.fileName()));
	}
	QString rc = Paths::getConfigFilePath("", false);
	if (!rc.isEmpty() && QFileInfo::exists(rc)) QFile::rename(rc, rc + ".unreadable-" + stamp);
	qWarning() << "[SecureLink VFS] the encryption key is lost: old files moved to" << data.filePath(aside);
}

std::mutex gPlainMutex;
std::map<std::string, std::string> gPlainCopies; // encrypted file -> plain copy
} // namespace

SecureLinkVfs::Result SecureLinkVfs::enable(const QString &dataDir, QString *errorText) {
	QString error;
	std::vector<uint8_t> key;
	switch (readKey(dataDir, key, &error)) {
		case KeyRead::Ok:
			break;
		case KeyRead::Refused:
			if (errorText) *errorText = error;
			qCritical() << "[SecureLink VFS] cannot read the file encryption key:" << error;
			return Result::KeyUnavailable;
		case KeyRead::Missing:
			if (QFileInfo::exists(QDir(dataDir).filePath(EvfsCheckFile))) setUnreadableDataAside(dataDir);
			key.resize(KeySize);
			QRandomGenerator::system()->generate(reinterpret_cast<quint32 *>(key.data()),
			                                     reinterpret_cast<quint32 *>(key.data() + KeySize));
			if (!writeKey(dataDir, key, &error)) {
				if (errorText) *errorText = error;
				qCritical() << "[SecureLink VFS] cannot store a new file encryption key:" << error;
				return Result::KeyUnavailable;
			}
			qInfo() << "[SecureLink VFS] new file encryption key created";
			break;
	}
	// the SDK checks the key against the file EVFScheck.* in its data dir: set it now (CoreModel sets the same later)
	linphone::Factory::get()->setDataDir(Utils::appStringToCoreString(dataDir));
	// plain files left from an older version are encrypted by the SDK the first time they are opened for writing
	bool ok =
	    linphone::Factory::get()->setVfsEncryption(LINPHONE_VFS_ENCRYPTION_AES256GCM128_SHA256, key.data(), key.size());
	std::fill(key.begin(), key.end(), 0);
	if (!ok) { // the continuity check failed: a different key than the files were written with
		forgetKey(dataDir);
		if (errorText) *errorText = QStringLiteral("the stored key does not open the files");
		qCritical() << "[SecureLink VFS] the stored key does not match the encrypted files";
		return Result::KeyUnavailable;
	}
	removePlainCopies();
	qInfo() << "[SecureLink VFS] files on disk are encrypted (AES-256-GCM)";
	return Result::Encrypted;
}

// Plain copy of an encrypted file in the SDK's cache "evfs" folder (removed at the next start and at exit), read
// through the default VFS (it decrypts). Empty when the file cannot be decrypted. Caller holds no lock.
static QString exportPlainCopy(const std::string &path) {
	std::lock_guard<std::mutex> lock(gPlainMutex);
	auto it = gPlainCopies.find(path);
	if (it != gPlainCopies.end() && QFileInfo::exists(Utils::coreStringToAppString(it->second)))
		return Utils::coreStringToAppString(it->second);
	const QString dir = Utils::coreStringToAppString(linphone::Factory::get()->getCacheDir(nullptr)) + "/evfs/";
	QDir().mkpath(dir);
	const QString name = QFileInfo(Utils::coreStringToAppString(path)).fileName();
	QString target = dir + name;
	for (int i = 1; QFileInfo::exists(target); ++i)
		target = dir + QString::number(i) + "_" + name;
	bctbx_vfs_file_t *in = bctbx_file_open(bctbx_vfs_get_default(), path.c_str(), "r");
	if (!in) return QString();
	const std::string to = Utils::appStringToCoreString(target);
	bctbx_vfs_file_t *out = bctbx_file_open(bctbx_vfs_get_standard(), to.c_str(), "w");
	if (!out) {
		bctbx_file_close(in);
		return QString();
	}
	std::vector<char> buffer(256 * 1024);
	off_t offset = 0;
	bool ok = true;
	for (;;) {
		ssize_t n = bctbx_file_read(in, buffer.data(), buffer.size(), offset);
		if (n < 0) {
			ok = false;
			break;
		}
		if (n == 0) break;
		if (bctbx_file_write(out, buffer.data(), size_t(n), offset) != n) {
			ok = false;
			break;
		}
		offset += n;
	}
	bctbx_file_close(in);
	if (bctbx_file_close(out) != 0) ok = false;
	if (!ok) {
		QFile::remove(target);
		return QString();
	}
	gPlainCopies[path] = to;
	return target;
}

QString SecureLinkVfs::plainFilePath(const std::shared_ptr<linphone::Content> &content) {
	if (!content) return QString();
	std::string path = content->getFilePath();
	if (path.empty()) return QString();
	if (!content->isFileEncrypted()) {
		// The SDK says "not encrypted" also when it cannot check (the encrypted VFS not set up yet, or the file
		// cannot be opened through it). Never hand out the encrypted container then: a file starting with the VFS
		// header is not a plain file (Martin 8. 12. 2026 got one, and Loxone Config called it "invalid content").
		QFile raw(Utils::coreStringToAppString(path));
		if (raw.open(QIODevice::ReadOnly) && raw.read(13) == QByteArrayLiteral("bcEncryptedFs")) {
			// e.g. an attachment being composed: a plain Content (not a FileContent) always says "not encrypted",
			// though its file is our encrypted copy (copyIntoStorage). Decrypt it ourselves – never hand out the
			// container itself.
			raw.close();
			return exportPlainCopy(path);
		}
		return Utils::coreStringToAppString(path);
	}
	std::lock_guard<std::mutex> lock(gPlainMutex);
	auto it = gPlainCopies.find(path);
	if (it != gPlainCopies.end() && QFileInfo::exists(Utils::coreStringToAppString(it->second)))
		return Utils::coreStringToAppString(it->second);
	std::string plain = content->exportPlainFile();
	if (plain.empty()) return QString();
	gPlainCopies[path] = plain;
	return Utils::coreStringToAppString(plain);
}

bool SecureLinkVfs::copyIntoStorage(const QString &source, const QString &target) {
	const std::string from = Utils::appStringToCoreString(source), to = Utils::appStringToCoreString(target);
	// The source is the user's own file (plain): read it as it is, never through the encrypted VFS.
	bctbx_vfs_file_t *in = bctbx_file_open(bctbx_vfs_get_standard(), from.c_str(), "r");
	if (!in) return false;
	bctbx_vfs_file_t *out = bctbx_file_open(bctbx_vfs_get_default(), to.c_str(), "w");
	if (!out) {
		bctbx_file_close(in);
		return false;
	}
	std::vector<char> buffer(256 * 1024);
	off_t offset = 0;
	bool ok = true;
	for (;;) {
		ssize_t n = bctbx_file_read(in, buffer.data(), buffer.size(), offset);
		if (n < 0) {
			ok = false;
			break;
		}
		if (n == 0) break;
		if (bctbx_file_write(out, buffer.data(), size_t(n), offset) != n) {
			ok = false;
			break;
		}
		offset += n;
	}
	bctbx_file_close(in);
	if (bctbx_file_close(out) != 0) ok = false;
	if (!ok) QFile::remove(target);
	return ok;
}

void SecureLinkVfs::encryptPlainStorage(const QString &filesDir) {
	QDir dir(filesDir);
	if (!dir.exists()) return;
	int done = 0, failed = 0;
	for (const QFileInfo &fi : dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot)) {
		if (fi.fileName().startsWith('.')) continue; // .DS_Store and the like
		QFile raw(fi.absoluteFilePath());
		if (!raw.open(QIODevice::ReadOnly)) continue;
		const bool encrypted = raw.read(13) == QByteArrayLiteral("bcEncryptedFs");
		raw.close();
		if (encrypted || fi.size() == 0) continue;
		// encrypted copy next to it first; the plain file goes only once the copy is complete
		const QString tmp = fi.absoluteFilePath() + QStringLiteral(".slenc");
		if (!copyIntoStorage(fi.absoluteFilePath(), tmp)) {
			++failed;
			continue;
		}
		if (!QFile::remove(fi.absoluteFilePath()) || !QFile::rename(tmp, fi.absoluteFilePath())) {
			QFile::remove(tmp);
			++failed;
			continue;
		}
		++done;
	}
	if (done || failed)
		qInfo() << "[SecureLinkVfs] plain attachments encrypted:" << done << "failed:" << failed;
}

void SecureLinkVfs::fixAnsiFileNamesOnce(const QString &filesDir, const QString &dataDir) {
#ifdef _WIN32
	QFile marker(QDir(dataDir).filePath("ansi-names-fixed-2026-12"));
	if (marker.exists()) return;
	// The code page the app ran with before the manifest = the system's ANSI code page (the process one is UTF-8 now).
	UINT acp = 0;
	GetLocaleInfoEx(LOCALE_NAME_SYSTEM_DEFAULT, LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
	                reinterpret_cast<LPWSTR>(&acp), sizeof(acp) / sizeof(WCHAR));
	int renamed = 0, failed = 0;
	if (acp != 0 && acp != CP_UTF8 && QFileInfo::exists(filesDir)) {
		QDirIterator it(filesDir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
		while (it.hasNext()) {
			const QFileInfo fi(it.next());
			const QString name = fi.fileName();
			bool ascii = true;
			for (QChar c : name)
				if (c.unicode() > 127) ascii = false;
			if (ascii) continue;
			// Back to the bytes the old version wrote: the name in the ANSI code page. Not representable there
			// = it was never a mojibake name (written by the new version) -> leave it.
			const std::wstring w = name.toStdWString();
			BOOL lossy = FALSE;
			int n = WideCharToMultiByte(acp, WC_NO_BEST_FIT_CHARS, w.c_str(), int(w.size()), nullptr, 0, nullptr, &lossy);
			if (n <= 0 || lossy) continue;
			QByteArray bytes(n, '\0');
			WideCharToMultiByte(acp, WC_NO_BEST_FIT_CHARS, w.c_str(), int(w.size()), bytes.data(), n, nullptr, &lossy);
			const QString real = QString::fromUtf8(bytes);
			// Only a valid UTF-8 sequence that decodes to something else is a mojibake name.
			if (real == name || real.contains(QChar::ReplacementCharacter) || real.toUtf8() != bytes) continue;
			const QString target = QDir(fi.absolutePath()).filePath(real);
			if (QFileInfo::exists(target)) continue;
			if (QFile::rename(fi.absoluteFilePath(), target)) ++renamed;
			else ++failed;
		}
	}
	qInfo() << "[SecureLinkVfs] file names from the ANSI code page fixed:" << renamed << "failed:" << failed
	        << "code page" << acp;
	QDir().mkpath(dataDir);
	if (marker.open(QIODevice::WriteOnly)) marker.close();
#else
	Q_UNUSED(filesDir)
	Q_UNUSED(dataDir)
#endif
}

void SecureLinkVfs::removePlainCopies() {
	std::lock_guard<std::mutex> lock(gPlainMutex);
	gPlainCopies.clear();
	QString dir = Utils::coreStringToAppString(linphone::Factory::get()->getCacheDir(nullptr)) + "/evfs";
	if (QFileInfo::exists(dir)) QDir(dir).removeRecursively();
}

void SecureLinkVfs::forgetKeyNow(const QString &dataDir) {
	forgetKey(dataDir);
	qWarning() << "[SecureLink VFS] the file encryption key is forgotten – the files on disk can never be read again";
}

void SecureLinkVfs::removeOldLogsOnce(const QString &logsDir, const QString &dataDir) {
	QFile marker(QDir(dataDir).filePath("logs-cleaned-2026-12"));
	if (marker.exists()) return;
	QDir logs(logsDir);
	if (logs.exists()) {
		for (const QFileInfo &fi : logs.entryInfoList(QDir::Files | QDir::Hidden))
			QFile::remove(fi.absoluteFilePath());
	}
	QDir().mkpath(dataDir);
	if (marker.open(QIODevice::WriteOnly)) marker.close();
}
