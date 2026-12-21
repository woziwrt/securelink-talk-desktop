/*
 * SecureLink: the app's files on disk encrypted, as on the phones.
 *
 * The SDK has an encrypted file system (bctoolbox EVFS, AES-256-GCM): once it is turned on, the configuration
 * (linphonerc), the message database, the LIME and ZRTP keys, the contacts and the received attachments are written
 * encrypted, and files still in plain text are encrypted the first time they are opened for writing. Belledonne
 * left it switched off in the desktop app 6.2.5 (their key storage, QtKeychain, is commented out).
 *
 * The 32-byte master key is random and kept by the operating system for this user account: Windows DPAPI
 * (CryptProtectData, file vfs.key next to the data), macOS the login Keychain. Somebody with the disk only (stolen
 * computer, another Windows account, a copied profile) reads nothing.
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any
 * later version.
 */

#ifndef SECURELINK_VFS_H_
#define SECURELINK_VFS_H_

#include <QString>
#include <memory>

namespace linphone {
class Content;
}

namespace SecureLinkVfs {
enum class Result {
	Encrypted,     // the SDK writes encrypted files from now on
	KeyUnavailable // the key exists but the system did not give it (Keychain refused): the data must not be touched
};

// Call once, before anything opens a configuration or database (App::initCore, before the core thread starts).
Result enable(const QString &dataDir, QString *errorText);

// A received attachment is stored encrypted: the path of a plain copy the viewer can open (in the SDK's cache
// "evfs" folder, one copy per file, removed at the next start and at exit). Other contents: their own path.
// Model thread only (it calls the SDK).
QString plainFilePath(const std::shared_ptr<linphone::Content> &content);

// An attachment we send is kept in the app's files folder (the SDK uploads it from there and shows it in the
// conversation later). Copy it there through the SDK's default file system: encrypted once the encrypted VFS is on,
// the same way received attachments are stored. A plain copy left every sent file readable on disk (10 Dec 2026).
// Returns false when the source cannot be read or the copy cannot be written (nothing is left behind then).
bool copyIntoStorage(const QString &source, const QString &target);

// Attachments sent by versions before 1.5 were copied into the files folder in plain. At every start (after enable),
// rewrite any file there that is not an encrypted container through the encrypted VFS – the SDK reads both the same
// way, so the conversations keep working. Cheap: only the first bytes of each file are read when nothing is to do.
void encryptPlainStorage(const QString &filesDir);

// Logs written by versions before 1 Dec 2026 hold the account password (belle-sip traffic dump): delete them once,
// before the logger opens its file. A marker file in dataDir remembers it was done.
void removeOldLogsOnce(const QString &logsDir, const QString &dataDir);

// Remove the plain copies of attachments (start and exit).
void removePlainCopies();

// The path another program must be given for a file of ours. Windows, Microsoft Store (MSIX) package: the
// package's writes to AppData are redirected to %LOCALAPPDATA%\Packages\<family>\LocalCache\..., so the AppData
// path we see does not exist for Paint, Explorer & co. (Standa 21 Dec 2026: "contains an incorrect path").
// Returns the real (final) path; elsewhere, or when it cannot be resolved, the path unchanged.
QString physicalPath(const QString &path);

// "Block and wipe" of the last circle (SecureLinkWipe): forget the file encryption key at once – every file the app
// wrote becomes unreadable for good. The running core keeps its copy in memory until the app quits.
void forgetKeyNow(const QString &dataDir);
} // namespace SecureLinkVfs

#endif
