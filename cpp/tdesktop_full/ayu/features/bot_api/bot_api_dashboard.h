// This is the source code of AyuGram for Desktop.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/features/bot_api/bot_api_client.h"

#include <QtCore/QHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <QtGui/QPixmap>

class QEvent;
class QLabel;
class QListWidget;
class QLineEdit;
class QMainWindow;

namespace Ayu::BotApi {

class Dashboard final : public QObject {
public:
	explicit Dashboard(QObject *parent = nullptr);
	~Dashboard() override;

	Dashboard(const Dashboard &) = delete;
	Dashboard &operator=(const Dashboard &) = delete;

	[[nodiscard]] static Dashboard &instance();
	[[nodiscard]] bool start(const QString &token, const QJsonObject &bot, QString *error);
	void stop();
	[[nodiscard]] bool isRunning() const;
	void showWindow();

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	void createWindow();
	void refreshUi();
	void refreshBotProfile();
	void openProfileEditor();
	void enqueueMessage();
	void switchToPolling();
	void pollUpdates();
	void runNextSend();
	void dispatchUpdate(const QJsonObject &update);
	void storeMessage(
		const QJsonObject &message,
		bool outgoing,
		qint64 updateId,
		const QString &updateType);
	void storeSystemEvent(const QJsonObject &update, qint64 updateId);
	void loadHistory();
	void saveHistory();

	Client _client;
	Client _profileClient;
	QTimer _pollTimer;
	QMainWindow *_window = nullptr;
	QListWidget *_chatList = nullptr;
	QListWidget *_messageView = nullptr;
	QLineEdit *_composer = nullptr;
	QLineEdit *_search = nullptr;
	QLabel *_status = nullptr;
	QLabel *_chatTitle = nullptr;
	QLabel *_botName = nullptr;
	QLabel *_botUsername = nullptr;
	QLabel *_botStatus = nullptr;
	QLabel *_botAvatar = nullptr;
	QLabel *_chatEmpty = nullptr;
	QLabel *_messageEmpty = nullptr;
	QPixmap _botPhoto;
	qint64 _selectedChat = 0;
	QString _botToken;
	QJsonObject _bot;
	QHash<qint64, QJsonObject> _chats;
	QHash<qint64, QJsonArray> _messages;
	QList<QPair<qint64, QString>> _sendQueue;
	qint64 _offset = 0;
	bool _requestInFlight = false;
	bool _profileSaving = false;
	bool _pollPending = false;
	bool _paused = false;
	bool _webhookActive = false;
	bool _switchToPollingPending = false;
	QString _pollStatus;
	uint64 _generation = 0;
};

} // namespace Ayu::BotApi
