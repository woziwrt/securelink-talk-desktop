/*
 * Copyright (c) 2021 Belledonne Communications SARL.
 *
 * This file is part of linphone-desktop
 * (see https://www.linphone.org).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "ChatMessageContentModel.hpp"

#include "model/tool/SecureLinkVfs.hpp"
#include <QDesktopServices>
#include <QDir>
#include <QMessageBox>
#include <QPainter>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QStandardPaths>

#include "core/App.hpp"
#include "tool/providers/ExternalImageProvider.hpp"
#include "tool/providers/ThumbnailProvider.hpp"

#include "model/chat/message/ChatMessageModel.hpp"
#include "model/conference/ConferenceInfoModel.hpp"
#include "model/core/CoreModel.hpp"
#include "model/setting/SettingsModel.hpp"

#include "tool/Utils.hpp"

// =============================================================================

DEFINE_ABSTRACT_OBJECT(ChatMessageContentModel)

ChatMessageContentModel::ChatMessageContentModel(std::shared_ptr<linphone::Content> content,
                                                 std::shared_ptr<ChatMessageModel> chatMessageModel) {
	mChatMessageModel = chatMessageModel;
	mContent = content;
	assert(content);
	if (content->isFile() || content->isFileEncrypted() || content->isFileTransfer()) {
		createThumbnail();
	}
	if (mChatMessageModel)
		connect(mChatMessageModel.get(), &ChatMessageModel::msgStateChanged, this,
		        [this] { emit messageStateChanged(mChatMessageModel->getState()); });
}

ChatMessageContentModel::~ChatMessageContentModel() {
	mustBeInLinphoneThread("~" + getClassName());
}

std::shared_ptr<ChatMessageModel> ChatMessageContentModel::getChatMessageModel() const {
	return mChatMessageModel;
}

// Create a thumbnail from the first content that have a file
void ChatMessageContentModel::createThumbnail() {
	auto path = SecureLinkVfs::plainFilePath(mContent); // SecureLink: plain copy of an encrypted file
	if (!path.isEmpty()) {
		auto isVideo = Utils::isVideo(path);
		emit wasDownloadedChanged(mContent, QFileInfo(path).isFile());
		emit thumbnailChanged(QStringLiteral("image://%1/%2").arg(ThumbnailProvider::ProviderId).arg(path));
		emit filePathChanged(mContent, path);
	}
}

void ChatMessageContentModel::removeDownloadedFile(QString filePath) {
	if (!filePath.isEmpty()) {
		QFile(filePath).remove();
	}
}

bool ChatMessageContentModel::downloadFile(const QString &name, QString *error) {
	const QString filepath = Utils::getSafeFilePath(
	    QStringLiteral("%1%2").arg(App::getInstance()->getSettings()->getDownloadFolder()).arg(name), nullptr);
	lInfo() << "try to download" << filepath;
	if (!mChatMessageModel) {
		//: Internal error : message object associated to this content does not exist anymore !
		if (error) *error = tr("download_error_object_doesnt_exist");
		return false;
	}
	switch (mChatMessageModel->getState()) {
		case linphone::ChatMessage::State::Delivered:
		case linphone::ChatMessage::State::DeliveredToUser:
		case linphone::ChatMessage::State::Displayed:
		case linphone::ChatMessage::State::FileTransferDone:
		case linphone::ChatMessage::State::FileTransferError:
		case linphone::ChatMessage::State::FileTransferCancelling:
			break;
		case linphone::ChatMessage::State::FileTransferInProgress:
			return true;
		default:
			auto state = LinphoneEnums::fromLinphone(mChatMessageModel->getState());
			lWarning() << QStringLiteral("Wrong message state when requesting downloading, state=") << state;
			//: Error while trying to download content : %1
			if (error) *error = tr("download_file_server_error").arg(LinphoneEnums::toString(state));
			return false;
	}
	bool soFarSoGood;
	const QString safeFilePath = Utils::getSafeFilePath(
	    QStringLiteral("%1%2").arg(App::getInstance()->getSettings()->getDownloadFolder()).arg(name), &soFarSoGood);

	if (!soFarSoGood) {
		lWarning() << QStringLiteral("Unable to create safe file path for: %1.").arg(name);
		//: Unable to create safe file path for: %1
		if (error) *error = tr("download_file_error_no_safe_file_path").arg(name);
		return false;
	}
	mContent->setFilePath(Utils::appStringToCoreString(safeFilePath));

	if (!mContent->isFileTransfer()) {
		lWarning() << QStringLiteral("file transfer is not available");
		//: This file was already downloaded and is no more on the server. Your peer have to resend it if you want
		//: to get it
		if (error) *error = tr("download_file_error_file_transfer_unavailable");
		return false;
	} else if (mContent->getName().empty()) {
		lWarning() << QStringLiteral("content name is null, can't download it !");
		//: Content name is null, can't download it !
		if (error) *error = tr("download_file_error_null_name");
		return false;
	} else {
		lInfo() << log().arg("Download file : %1").arg(name);
		auto downloaded = mChatMessageModel->getMonitor()->downloadContent(mContent);
		if (!downloaded) {
			lWarning() << QStringLiteral("Unable to download file of entry %1.").arg(name);
			//: Unable to download file of entry %1
			if (error) *error = tr("download_file_error_unable_to_download").arg(name);
		} else {
			lInfo() << log().arg("Download succeed : %1").arg(name);
		}
		return downloaded;
	}
}

void ChatMessageContentModel::cancelDownloadFile() {
	if (mChatMessageModel && mChatMessageModel->getMonitor()) {
		mChatMessageModel->getMonitor()->cancelFileTransfer();
	}
}

void ChatMessageContentModel::openFile(const QString &name, bool wasDownloaded, bool showDirectory) {
	if (mChatMessageModel &&
	    ((!wasDownloaded && !mChatMessageModel->getMonitor()->isOutgoing()) || mContent->getFilePath() == "")) {
		downloadFile(name);
	} else {
		QFileInfo info(SecureLinkVfs::plainFilePath(mContent)); // SecureLink: plain copy of an encrypted file
		// SecureLink: an archive opened in place is unpacked next to the plain copy, in the app's hidden cache,
		// which is wiped at exit: the user never finds what was unpacked (Petr's Mac 17 Dec 2026, a received
		// zip). Put a copy into Downloads and show it selected there instead; the user unpacks it from there.
		if (!showDirectory && info.exists() && isArchive(info.fileName())) {
			QString saved = saveToDownloads();
			if (!saved.isEmpty()) {
				revealInFileManager(saved);
				emit archiveSavedToDownloads(saved);
				return;
			}
		}
		showDirectory = showDirectory || !info.exists();
		// SecureLink: hand out the REAL path – in the Microsoft Store package AppData is redirected (physicalPath)
		const QString target =
		    SecureLinkVfs::physicalPath(showDirectory ? info.absolutePath() : info.absoluteFilePath());
		if (!QDesktopServices::openUrl(QUrl::fromLocalFile(target)) && !showDirectory) {
			// SecureLink: no app opens this file type. The folder of the plain copy is the app's hidden cache,
			// useless to a user: put a copy into Downloads and show it there instead.
			QString saved = saveToDownloads();
			if (!saved.isEmpty()) {
				QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(saved).absolutePath()));
				emit savedToDownloads(saved);
			} else QDesktopServices::openUrl(QUrl::fromLocalFile(SecureLinkVfs::physicalPath(info.absolutePath())));
		}
	}
}

// SecureLink: file types the system would unpack when opened (see openFile).
bool ChatMessageContentModel::isArchive(const QString &fileName) {
	static const QStringList suffixes = {".zip",  ".7z", ".rar", ".tar", ".gz",   ".tgz", ".bz2",  ".tbz",
	                                     ".tbz2", ".xz", ".txz", ".zst", ".cpio", ".lz",  ".lzma", ".z"};
	for (const QString &suffix : suffixes)
		if (fileName.endsWith(suffix, Qt::CaseInsensitive)) return true;
	return false;
}

// SecureLink: open the folder of a file with the file selected (Finder, Explorer); only the folder elsewhere.
void ChatMessageContentModel::revealInFileManager(const QString &path) {
#if defined(Q_OS_MACOS)
	if (QProcess::startDetached("open", {"-R", path})) return;
#elif defined(Q_OS_WIN)
	if (QProcess::startDetached("explorer.exe", {"/select," + QDir::toNativeSeparators(SecureLinkVfs::physicalPath(path))}))
		return;
#endif
	QDesktopServices::openUrl(QUrl::fromLocalFile(SecureLinkVfs::physicalPath(QFileInfo(path).absolutePath())));
}

// SecureLink: the stored file is encrypted (VFS); always copy the plain copy, and keep that copy, because
// the chat view and the thumbnails use it. The path comes from QML as a system path, not percent-encoded.
bool ChatMessageContentModel::saveAs(const QString &path) {
	QString source = SecureLinkVfs::plainFilePath(mContent);
	bool result = false;
	if (!source.isEmpty() && QFileInfo::exists(source) && !path.isEmpty()) {
		if (QFileInfo(path).absoluteFilePath() == QFileInfo(source).absoluteFilePath()) {
			result = true;
		} else {
			if (QFile::exists(path)) QFile::remove(path); // the save dialog already asked to replace it
			result = QFile::copy(source, path);
		}
	}
	if (!result) lWarning() << log().arg("Saving the file to [%1] failed").arg(path);
	emit fileSavedChanged(result);
	return result;
}

// SecureLink: same size and same bytes.
static bool sameFile(const QString &a, const QString &b) {
	QFile fa(a), fb(b);
	if (fa.size() != fb.size() || !fa.open(QIODevice::ReadOnly) || !fb.open(QIODevice::ReadOnly)) return false;
	while (!fa.atEnd())
		if (fa.read(1 << 20) != fb.read(1 << 20)) return false;
	return true;
}

QString ChatMessageContentModel::saveToDownloads() {
	QString source = SecureLinkVfs::plainFilePath(mContent);
	if (source.isEmpty() || !QFileInfo::exists(source)) return QString();
	QString folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
	if (folder.isEmpty()) folder = QDir::homePath();
	QDir().mkpath(folder);
	QFileInfo info(Utils::coreStringToAppString(mContent->getName()).isEmpty()
	                   ? source
					   : Utils::coreStringToAppString(mContent->getName()));
	QString base = info.completeBaseName(), suffix = info.suffix().isEmpty() ? QString() : "." + info.suffix();
	QString target = QDir(folder).filePath(base + suffix);
	for (int i = 2; QFileInfo::exists(target); ++i) { // never overwrite: "name (2).ext", "name (3).ext"…
		if (sameFile(source, target)) return target;  // opened again: no new copy each click
		target = QDir(folder).filePath(QStringLiteral("%1 (%2)%3").arg(base).arg(i).arg(suffix));
	}
	return QFile::copy(source, target) ? target : QString();
}

const std::shared_ptr<linphone::Content> &ChatMessageContentModel::getContent() const {
	return mContent;
}

// SecureLink: the view kept the FileTransferContent the SDK removed after the download; that content still points
// at the temporary file name (files/<number>), renamed away, so the attachment could be neither opened nor saved,
// and a click tried to download it again under an empty name (Martin 10. 12. 2026: the second, larger attachment
// of a message; Petr's Mac: photos sent from his own iPhone).
void ChatMessageContentModel::setContent(const std::shared_ptr<linphone::Content> &content) {
	mustBeInLinphoneThread(getClassName() + "::setContent");
	if (!content || content == mContent) return;
	mContent = content;
	QString name = Utils::coreStringToAppString(content->getName());
	if (name.isEmpty()) name = QFileInfo(Utils::coreStringToAppString(content->getFilePath())).fileName();
	if (!name.isEmpty()) emit nameChanged(name);
	createThumbnail(); // plain copy, wasDownloaded and filePath of the new content
}
