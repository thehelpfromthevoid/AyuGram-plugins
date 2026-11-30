// This is the source code of AyuGram for Desktop.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/features/bot_api/bot_api_client.h"

#include <QtCore/QHash>
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtNetwork/QTcpServer>

namespace Ayu::BotApi {

class DashboardServer final : public QObject {
public:
	explicit DashboardServer(QObject *parent = nullptr);
	~DashboardServer() override;

	[[nodiscard]] bool start(const QString &token, const QJsonObject &identity);
	void stop();
	[[nodiscard]] QUrl url() const;
	[[nodiscard]] static DashboardServer *active();

private:
	void acceptConnections();
	void handle(QTcpSocket *socket);
	void poll();
	void sendJson(QTcpSocket *socket, int status, const QJsonObject &body);
	void rememberMessage(const QJsonObject &message, bool outgoing);

	QTcpServer *_server = nullptr;
	Client *_client = nullptr;
	Client *_sendClient = nullptr;
	QTimer *_poller = nullptr;
	QString _token;
	QByteArray _session;
	QJsonObject _identity;
	QHash<qint64, QJsonObject> _chats;
	QHash<qint64, QList<QJsonObject>> _messages;
	qint64 _offset = 0;
	bool _pollInFlight = false;
	bool _paused = false;
	crl::time _lastSend = 0;
	static QPointer<DashboardServer> _active;
};

} // namespace Ayu::BotApi
