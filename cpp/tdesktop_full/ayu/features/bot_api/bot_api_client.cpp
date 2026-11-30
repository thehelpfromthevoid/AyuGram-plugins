// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/bot_api/bot_api_client.h"

#include <QtCore/QByteArray>

#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>
#include <QtNetwork/QHttpMultiPart>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <utility>

namespace {

constexpr auto kApiUrl = "https://api.telegram.org/bot";
constexpr auto kRequestTimeout = 15 * 1000;
constexpr auto kMaxMessageLength = 4096;
constexpr auto kMaxUpdatesLimit = 100;
constexpr auto kMaxBotNameLength = 64;
constexpr auto kMaxBotShortDescriptionLength = 120;
constexpr auto kMaxBotDescriptionLength = 512;
constexpr auto kMaxBotCommands = 100;
constexpr auto kMaxBotCommandLength = 32;
constexpr auto kMaxBotCommandDescriptionLength = 256;
constexpr auto kMaxProfilePhotoBytes = 10 * 1024 * 1024;
constexpr qint64 kMaxChatId = (qint64(1) << 52) - 1;

} // namespace

namespace Ayu::BotApi {

Client::Client(QObject *parent)
: QObject(parent)
, _manager(new QNetworkAccessManager(this)) {
}

Client::~Client() {
	cancel();
}

void Client::cancel() {
	if (_reply) {
		const auto reply = std::exchange(_reply, nullptr);
		disconnect(reply, nullptr, this, nullptr);
		reply->abort();
		reply->deleteLater();
	}
	_onSuccess = nullptr;
	_onError = nullptr;
}

bool Client::getMe(
		const QString &token,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	return startRequest(token, QStringLiteral("getMe"), {}, std::move(onSuccess), std::move(onError));
}

bool Client::getUpdates(
		const QString &token,
		qint64 offset,
		int limit,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	if (limit < 1 || limit > kMaxUpdatesLimit) {
		if (onError) onError(QStringLiteral("limit must be between 1 and 100"), 0);
		return false;
	}

	return startRequest(
		token,
		QStringLiteral("getUpdates"),
		QJsonDocument(QJsonObject{
			{ QStringLiteral("offset"), offset },
			{ QStringLiteral("limit"), limit },
		}).toJson(QJsonDocument::Compact),
		std::move(onSuccess),
		std::move(onError));
}

bool Client::deleteWebhook(
		const QString &token,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	return startRequest(
		token,
		QStringLiteral("deleteWebhook"),
		QJsonDocument(QJsonObject{
			{ QStringLiteral("drop_pending_updates"), false },
		}).toJson(QJsonDocument::Compact),
		std::move(onSuccess),
		std::move(onError));
}

bool Client::getWebhookInfo(
		const QString &token,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	return startRequest(
		token,
		QStringLiteral("getWebhookInfo"),
		{},
		std::move(onSuccess),
		std::move(onError));
}

bool Client::sendMessage(
		const QString &token,
		qint64 chatId,
		const QString &message,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	if (chatId < -kMaxChatId || chatId > kMaxChatId) {
		if (onError) onError(QStringLiteral("chat id is out of range"), 0);
		return false;
	}
	if (message.isEmpty() || message.size() > kMaxMessageLength) {
		if (onError) onError(QStringLiteral("message must contain between 1 and 4096 characters"), 0);
		return false;
	}

	return startRequest(
		token,
		QStringLiteral("sendMessage"),
		QJsonDocument(QJsonObject{
			{ QStringLiteral("chat_id"), chatId },
			{ QStringLiteral("text"), message },
		}).toJson(QJsonDocument::Compact),
		std::move(onSuccess),
		std::move(onError));
}

bool Client::setMyName(
		const QString &token,
		const QString &name,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	if (name.size() > kMaxBotNameLength) {
		if (onError) onError(QStringLiteral("name must contain at most 64 characters"), 0);
		return false;
	}
	return startRequest(
		token,
		QStringLiteral("setMyName"),
		QJsonDocument(QJsonObject{
			{ QStringLiteral("name"), name },
		}).toJson(QJsonDocument::Compact),
		std::move(onSuccess),
		std::move(onError));
}

bool Client::setMyShortDescription(
		const QString &token,
		const QString &shortDescription,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	if (shortDescription.size() > kMaxBotShortDescriptionLength) {
		if (onError) onError(QStringLiteral("short description must contain at most 120 characters"), 0);
		return false;
	}
	return startRequest(
		token,
		QStringLiteral("setMyShortDescription"),
		QJsonDocument(QJsonObject{
			{ QStringLiteral("short_description"), shortDescription },
		}).toJson(QJsonDocument::Compact),
		std::move(onSuccess),
		std::move(onError));
}

bool Client::setMyDescription(
		const QString &token,
		const QString &description,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	if (description.size() > kMaxBotDescriptionLength) {
		if (onError) onError(QStringLiteral("description must contain at most 512 characters"), 0);
		return false;
	}
	return startRequest(
		token,
		QStringLiteral("setMyDescription"),
		QJsonDocument(QJsonObject{
			{ QStringLiteral("description"), description },
		}).toJson(QJsonDocument::Compact),
		std::move(onSuccess),
		std::move(onError));
}

bool Client::getMyCommands(
		const QString &token,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	return startRequest(
		token,
		QStringLiteral("getMyCommands"),
		{},
		std::move(onSuccess),
		std::move(onError));
}

bool Client::setMyCommands(
		const QString &token,
		const QJsonArray &commands,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	if (commands.isEmpty() || commands.size() > kMaxBotCommands) {
		if (onError) onError(QStringLiteral("commands must contain between 1 and 100 items"), 0);
		return false;
	}
	const auto commandPattern = QRegularExpression(QStringLiteral("^[a-z0-9_]{1,32}$"));
	for (const auto &value : commands) {
		const auto object = value.toObject();
		const auto command = object.value(QStringLiteral("command")).toString();
		const auto description = object.value(QStringLiteral("description")).toString();
		if (!commandPattern.match(command).hasMatch()
			|| description.isEmpty()
			|| description.size() > kMaxBotCommandDescriptionLength) {
			if (onError) onError(QStringLiteral("each command must use [a-z0-9_]{1,32} and a description of 1-256 characters"), 0);
			return false;
		}
	}
	return startRequest(
		token,
		QStringLiteral("setMyCommands"),
		QJsonDocument(QJsonObject{
			{ QStringLiteral("commands"), commands },
		}).toJson(QJsonDocument::Compact),
		std::move(onSuccess),
		std::move(onError));
}

bool Client::deleteMyCommands(
		const QString &token,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	return startRequest(
		token,
		QStringLiteral("deleteMyCommands"),
		{},
		std::move(onSuccess),
		std::move(onError));
}

bool Client::setMyProfilePhoto(
		const QString &token,
		const QByteArray &imageData,
		const QString &fileName,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	if (imageData.isEmpty() || imageData.size() > kMaxProfilePhotoBytes) {
		if (onError) onError(QStringLiteral("profile photo must be between 1 byte and 10 MB"), 0);
		return false;
	}
	const auto suffix = QFileInfo(fileName).suffix().toLower();
	if (suffix != QStringLiteral("jpg") && suffix != QStringLiteral("jpeg")) {
		if (onError) onError(QStringLiteral("profile photo must be a JPG file"), 0);
		return false;
	}

	auto multipart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
	QHttpPart photo;
	photo.setHeader(
		QNetworkRequest::ContentDispositionHeader,
		QVariant(QStringLiteral("form-data; name=\"photo\"")));
	photo.setBody(QJsonDocument(QJsonObject{
		{ QStringLiteral("type"), QStringLiteral("static") },
		{ QStringLiteral("photo"), QStringLiteral("attach://profile_photo_file") },
	}).toJson(QJsonDocument::Compact));
	multipart->append(photo);

	const auto safeFileName = QFileInfo(fileName).fileName().replace(QLatin1Char('"'), QLatin1Char('_'));
	QHttpPart photoFile;
	photoFile.setHeader(
		QNetworkRequest::ContentDispositionHeader,
		QVariant(QStringLiteral("form-data; name=\"profile_photo_file\"; filename=\"%1\"").arg(safeFileName)));
	photoFile.setHeader(
		QNetworkRequest::ContentTypeHeader,
		QVariant(QStringLiteral("image/jpeg")));
	photoFile.setBody(imageData);
	multipart->append(photoFile);
	return startMultipartRequest(
		token,
		QStringLiteral("setMyProfilePhoto"),
		multipart,
		std::move(onSuccess),
		std::move(onError));
}

bool Client::getUserProfilePhotos(
		const QString &token,
		qint64 userId,
		int offset,
		int limit,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	if (userId < 1 || offset < 0 || limit < 1 || limit > kMaxUpdatesLimit) {
		if (onError) onError(QStringLiteral("profile photo request parameters are out of range"), 0);
		return false;
	}
	return startRequest(
		token,
		QStringLiteral("getUserProfilePhotos"),
		QJsonDocument(QJsonObject{
			{ QStringLiteral("user_id"), userId },
			{ QStringLiteral("offset"), offset },
			{ QStringLiteral("limit"), limit },
		}).toJson(QJsonDocument::Compact),
		std::move(onSuccess),
		std::move(onError));
}

bool Client::removeMyProfilePhoto(
		const QString &token,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	return startRequest(
		token,
		QStringLiteral("removeMyProfilePhoto"),
		{},
		std::move(onSuccess),
		std::move(onError));
}

bool Client::startRequest(
		const QString &token,
		const QString &method,
		const QByteArray &body,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	if (token.trimmed().isEmpty()) {
		if (onError) onError(QStringLiteral("token must not be empty"), 0);
		return false;
	}
	if (_reply) {
		if (onError) onError(QStringLiteral("another request is already in progress"), 0);
		return false;
	}

	_onSuccess = std::move(onSuccess);
	_onError = std::move(onError);

	const auto url = QUrl(QString::fromLatin1(kApiUrl) + token + QLatin1Char('/') + method);
	QNetworkRequest request(url);
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setTransferTimeout(kRequestTimeout);
	request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));

	_reply = body.isEmpty() ? _manager->get(request) : _manager->post(request, body);
	connect(_reply, &QNetworkReply::finished, this, [this, token] {
		if (!_reply) return;
		const auto reply = _reply;
		const auto response = reply->readAll();
		const auto httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const auto networkError = reply->error();
		const auto networkErrorCode = int(networkError);
		finishRequest();

		if (networkError != QNetworkReply::NoError) {
			if (_onError) {
				_onError(QStringLiteral("Network request failed (error %1).").arg(networkErrorCode), httpStatus);
			}
			return;
		}
		handleResponse(token, response, httpStatus);
	});
	return true;
}

bool Client::startMultipartRequest(
		const QString &token,
		const QString &method,
		QHttpMultiPart *multipart,
		SuccessCallback onSuccess,
		ErrorCallback onError) {
	if (token.trimmed().isEmpty()) {
		if (onError) onError(QStringLiteral("token must not be empty"), 0);
		delete multipart;
		return false;
	}
	if (!multipart) {
		if (onError) onError(QStringLiteral("multipart request body is missing"), 0);
		return false;
	}
	if (_reply) {
		if (onError) onError(QStringLiteral("another request is already in progress"), 0);
		delete multipart;
		return false;
	}

	_onSuccess = std::move(onSuccess);
	_onError = std::move(onError);

	const auto url = QUrl(QString::fromLatin1(kApiUrl) + token + QLatin1Char('/') + method);
	QNetworkRequest request(url);
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setTransferTimeout(kRequestTimeout);
	_reply = _manager->post(request, multipart);
	multipart->setParent(_reply);
	connect(_reply, &QNetworkReply::finished, this, [this, token] {
		if (!_reply) return;
		const auto reply = _reply;
		const auto response = reply->readAll();
		const auto httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const auto networkError = reply->error();
		const auto networkErrorCode = int(networkError);
		finishRequest();

		if (networkError != QNetworkReply::NoError) {
			if (_onError) {
				_onError(QStringLiteral("Network request failed (error %1).").arg(networkErrorCode), httpStatus);
			}
			return;
		}
		handleResponse(token, response, httpStatus);
	});
	return true;
}

void Client::handleResponse(
		const QString &token,
		const QByteArray &response,
		int httpStatus) {
	QJsonParseError parseError;
	const auto document = QJsonDocument::fromJson(response, &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
		if (_onError) {
			_onError(
				QStringLiteral("Invalid JSON response: ") + parseError.errorString(),
				httpStatus);
		}
		return;
	}

	const auto object = document.object();
	if (!object.value(QStringLiteral("ok")).toBool()) {
		const auto description = object.value(QStringLiteral("description")).toString();
		if (_onError) {
			auto safeDescription = description.isEmpty()
				? QStringLiteral("Telegram Bot API returned an error")
				: description;
			safeDescription.replace(token, QStringLiteral("[redacted token]"));
			_onError(safeDescription, httpStatus);
		}
		return;
	}
	if (_onSuccess) _onSuccess(object.value(QStringLiteral("result")));
}

void Client::finishRequest() {
	const auto reply = std::exchange(_reply, nullptr);
	if (reply) reply->deleteLater();
}

} // namespace Ayu::BotApi
