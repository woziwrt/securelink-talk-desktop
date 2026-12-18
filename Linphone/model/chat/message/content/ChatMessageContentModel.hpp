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

#ifndef CHAT_MESSAGE_CONTENT_MODEL_H_
#define CHAT_MESSAGE_CONTENT_MODEL_H_

#include "tool/AbstractObject.hpp"
#include <linphone++/linphone.hh>

// =============================================================================
#include <QDateTime>
#include <QObject>
#include <QSharedPointer>
#include <QString>

class ChatMessageModel;
class ConferenceInfoModel;

class ChatMessageContentModel : public QObject, public AbstractObject {
	Q_OBJECT
public:
	ChatMessageContentModel(std::shared_ptr<linphone::Content> content,
	                        std::shared_ptr<ChatMessageModel> chatMessageModel);
	~ChatMessageContentModel();

	void setThumbnail(const QString &data);
	void setWasDownloaded(bool wasDownloaded);

	std::shared_ptr<ChatMessageModel> getChatMessageModel() const;
	void createThumbnail();
	void removeDownloadedFile(QString filePath);

	/**
	 * Returns true if download succeed, false otherwise
	 */
	bool downloadFile(const QString &name, QString *error = nullptr);
	void cancelDownloadFile();
	void openFile(const QString &name, bool wasDownloaded, bool showDirectory = false);
	/**
	 * Returns true if file saved successfully, false otherwise
	 */
	bool saveAs(const QString &path);
	/**
	 * SecureLink: copy the plain file into the system Downloads folder under a free name.
	 * Returns the new path, or an empty string on failure.
	 */
	QString saveToDownloads();
	static bool isArchive(const QString &fileName);
	static void revealInFileManager(const QString &path);

	const std::shared_ptr<linphone::Content> &getContent() const;
	/**
	 * SecureLink: show another content of the same message part. After a download the SDK replaces the
	 * FileTransferContent by the FileContent it downloaded (and renames the file); the view must follow it.
	 */
	void setContent(const std::shared_ptr<linphone::Content> &content);

signals:
	void thumbnailChanged(QString thumbnail);
	void fileOffsetChanged();
	void wasDownloadedChanged(const std::shared_ptr<linphone::Content> &content, bool downloaded);
	void fileSavedChanged(bool success);
	void savedToDownloads(QString path);        // SecureLink: no app could open the file
	void archiveSavedToDownloads(QString path); // SecureLink: an archive is not unpacked in the hidden cache
	void filePathChanged(const std::shared_ptr<linphone::Content> &content, QString filePath);
	void messageStateChanged(linphone::ChatMessage::State state);
	void nameChanged(QString name); // SecureLink: the downloaded content carries the real file name

private:
	DECLARE_ABSTRACT_OBJECT
	std::shared_ptr<linphone::Content> mContent;
	std::shared_ptr<ChatMessageModel> mChatMessageModel;
	QSharedPointer<ConferenceInfoModel> mConferenceInfoModel;
};

#endif
