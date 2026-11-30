// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonValue>
#include <QtCore/QString>
#include <QtCore/QObject>

#include <functional>

class QHttpMultiPart;
class QNetworkAccessManager;
class QNetworkReply;

namespace Ayu::BotApi {

using SuccessCallback = std::function<void(const QJsonValue &result)>;
using ErrorCallback = std::function<void(const QString &message, int httpStatus)>;

class Client final : public QObject
{
public:
	explicit Client(QObject *parent = nullptr);
	~Client() override;

	Client(const Client &) = delete;
	Client &operator=(const Client &) = delete;

	[[nodiscard]] bool getMe(
		const QString &token,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool getUpdates(
		const QString &token,
		qint64 offset,
		int limit,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool deleteWebhook(
		const QString &token,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool getWebhookInfo(
		const QString &token,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool sendMessage(
		const QString &token,
		qint64 chatId,
		const QString &message,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool setMyName(
		const QString &token,
		const QString &name,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool setMyShortDescription(
		const QString &token,
		const QString &shortDescription,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool setMyDescription(
		const QString &token,
		const QString &description,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool getMyCommands(
		const QString &token,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool setMyCommands(
		const QString &token,
		const QJsonArray &commands,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool deleteMyCommands(
		const QString &token,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool setMyProfilePhoto(
		const QString &token,
		const QByteArray &imageData,
		const QString &fileName,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool getUserProfilePhotos(
		const QString &token,
		qint64 userId,
		int offset,
		int limit,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool removeMyProfilePhoto(
		const QString &token,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	void cancel();

private:
	[[nodiscard]] bool startRequest(
		const QString &token,
		const QString &method,
		const QByteArray &body,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	[[nodiscard]] bool startMultipartRequest(
		const QString &token,
		const QString &method,
		QHttpMultiPart *multipart,
		SuccessCallback onSuccess,
		ErrorCallback onError);
	void finishRequest();
	void handleResponse(
		const QString &token,
		const QByteArray &response,
		int httpStatus);

	QNetworkAccessManager *_manager = nullptr;
	QNetworkReply *_reply = nullptr;
	SuccessCallback _onSuccess;
	ErrorCallback _onError;
};

} // namespace Ayu::BotApi
