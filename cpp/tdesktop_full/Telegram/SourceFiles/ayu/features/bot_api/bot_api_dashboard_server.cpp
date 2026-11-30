// This is the source code of AyuGram for Desktop.
//
// Copyright @Radolyn, 2026
#include "ayu/features/bot_api/bot_api_dashboard_server.h"

#include "ayu/ayu_settings.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QRandomGenerator>
#include <QtCore/QUrl>
#include <QtGui/QDesktopServices>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QTcpSocket>

#include <openssl/rand.h>

namespace Ayu::BotApi {
namespace {

constexpr auto kMaxRequestBytes = 16384;
constexpr auto kMaxMessages = 500;
constexpr auto kMaxChats = 100;
constexpr auto kMaxMessageLength = 4096;
constexpr auto kPage = R"HTML(<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><meta name="color-scheme" content="dark light"><title>Bot dashboard</title><style>
:root{font:15px/1.5 system-ui,sans-serif;color-scheme:dark;background:#17212b;color:#f5f7fa;--panel:#232e3c;--muted:#9eabb8;--blue:#3390ec;--line:#334252}body{margin:0}main{max-width:920px;margin:auto;padding:32px 20px}header,.bar,.chat,form{display:flex;align-items:center;gap:12px}header{justify-content:space-between;border-bottom:1px solid var(--line);padding-bottom:20px}h1{font-size:22px;margin:0}p{color:var(--muted)}button{border:0;border-radius:8px;padding:10px 15px;background:var(--blue);color:white;font-weight:600;cursor:pointer}button.secondary{background:var(--panel)}button:disabled{opacity:.55}#layout{display:grid;grid-template-columns:260px 1fr;gap:20px;margin-top:20px}section{background:var(--panel);border-radius:10px;padding:18px}#chats{display:grid;gap:8px}.chat{border:0;background:transparent;color:inherit;text-align:left;width:100%;justify-content:flex-start}.chat.selected{background:#3390ec22}#messages{height:48vh;overflow:auto;display:flex;flex-direction:column;gap:10px}.message{background:#182533;padding:10px 13px;border-radius:10px;max-width:80%;overflow-wrap:anywhere}.message.out{align-self:flex-end;background:#2b5278}small,.muted{color:var(--muted)}form{margin-top:14px}input{flex:1;min-width:0;border:1px solid var(--line);border-radius:8px;padding:11px;background:#17212b;color:inherit}@media(prefers-color-scheme:light){:root{color-scheme:light;background:#f4f7fa;color:#17212b;--panel:#fff;--muted:#687583;--line:#dce3ea} .message{background:#edf2f7}.message.out{background:#d9ecff}input{background:white;color:#17212b}}@media(max-width:640px){main{padding:20px 12px}#layout{grid-template-columns:1fr}#messages{height:38vh}}
</style></head><body><main><header><div><h1 id="title">Bot dashboard</h1><small id="username"></small></div><div class="bar"><button class="secondary" id="pause">Pause updates</button><button class="secondary" id="stop">Stop server</button></div></header><p>Only messages received by getUpdates since this server started are shown. Earlier chat history is not available here.</p><div id="layout"><section><h2>Chats</h2><div id="chats"><span class="muted">Waiting for updates…</span></div></section><section><h2 id="chatTitle">Messages</h2><div id="messages" aria-live="polite"></div><form id="reply"><input id="text" maxlength="4096" autocomplete="off" placeholder="Write a reply…" required><button>Send</button></form><p id="status" role="status"></p></section></div></main><script>
(()=>{'use strict';let selected=null,paused=false;const el=id=>document.getElementById(id);const call=async(path,options={})=>{const r=await fetch(path,{credentials:'same-origin',...options});if(!r.ok)throw Error((await r.json()).error||'Request failed');return r.status===204?null:r.json()};const refresh=async()=>{try{const d=await call('/api/state');el('title').textContent=d.identity.first_name||d.identity.username||'Bot dashboard';el('username').textContent=d.identity.username?'@'+d.identity.username:'Bot';const chats=el('chats');chats.replaceChildren();d.chats.forEach(c=>{const b=document.createElement('button');b.className='chat'+(selected===c.id?' selected':'');b.textContent=c.title||String(c.id);b.onclick=()=>{selected=c.id;el('chatTitle').textContent=c.title||String(c.id);refresh()};chats.append(b)});if(selected===null&&d.chats.length)selected=d.chats[0].id;const list=el('messages');list.replaceChildren();(d.messages[String(selected)]||[]).forEach(m=>{const n=document.createElement('div');n.className='message'+(m.outgoing?' out':'');n.textContent=m.text;list.append(n)});list.scrollTop=list.scrollHeight}catch(e){el('status').textContent=e.message}};el('reply').onsubmit=async e=>{e.preventDefault();if(selected===null)return;try{await call('/api/send',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({chat_id:selected,text:el('text').value})});el('text').value='';await refresh()}catch(x){el('status').textContent=x.message}};el('pause').onclick=async()=>{try{paused=!paused;await call('/api/pause',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({paused})});el('pause').textContent=paused?'Resume updates':'Pause updates'}catch(x){el('status').textContent=x.message}};el('stop').onclick=async()=>{try{await call('/api/stop',{method:'POST'});document.body.innerHTML='<main><h1>Server stopped</h1><p>You can close this tab and return to AyuGram.</p></main>'}catch(x){el('status').textContent=x.message}};refresh();setInterval(refresh,2500)})();
</script></body></html>)HTML";

QString ChatTitle(const QJsonObject &chat) {
	auto title = chat.value(u"title"_q).toString();
	if (title.isEmpty()) title = chat.value(u"username"_q).toString();
	if (title.isEmpty()) title = chat.value(u"first_name"_q).toString();
	return title;
}

} // namespace

QPointer<DashboardServer> DashboardServer::_active;

DashboardServer::DashboardServer(QObject *parent)
: QObject(parent)
, _server(new QTcpServer(this))
, _client(new Client(this))
, _sendClient(new Client(this))
, _poller(new QTimer(this)) {
	_poller->setInterval(1500);
	connect(_server, &QTcpServer::newConnection, this, [this] { acceptConnections(); });
	connect(_poller, &QTimer::timeout, this, [this] { poll(); });
}

DashboardServer::~DashboardServer() {
	stop();
}

DashboardServer *DashboardServer::active() {
	return _active;
}

bool DashboardServer::start(const QString &token, const QJsonObject &identity) {
	if (_active && _active != this) return false;
	if (_server->isListening()) return true;
	_session.resize(32);
	if (RAND_bytes(reinterpret_cast<unsigned char *>(_session.data()), _session.size()) != 1) {
		_session.clear();
		return false;
	}
	if (!_server->listen(QHostAddress::LocalHostIPv4, 0)) {
		_session.clear();
		return false;
	}
	_token = token;
	_identity = identity;
	_offset = 0;
	_paused = false;
	_chats.clear();
	_messages.clear();
	_active = this;
	_poller->start();
	const auto url = this->url();
	if (!QDesktopServices::openUrl(url)) {
		stop();
		return false;
	}
	return true;
}

void DashboardServer::stop() {
	_poller->stop();
	_server->close();
	for (auto socket : _server->findChildren<QTcpSocket*>()) socket->disconnectFromHost();
	_token.clear();
	_session.fill('\0');
	_session.clear();
	_chats.clear();
	_messages.clear();
	_identity = {};
	if (_active == this) _active.clear();
}

QUrl DashboardServer::url() const {
	return QUrl(QStringLiteral("http://127.0.0.1:%1/").arg(_server->serverPort()));
}

void DashboardServer::acceptConnections() {
	while (_server->hasPendingConnections()) {
		auto socket = _server->nextPendingConnection();
		connect(socket, &QTcpSocket::readyRead, this, [this, socket] { handle(socket); });
		connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
	}
}

void DashboardServer::sendJson(QTcpSocket *socket, int status, const QJsonObject &body) {
	const auto payload = QJsonDocument(body).toJson(QJsonDocument::Compact);
	const auto reason = status == 200 ? "OK" : status == 204 ? "No Content" : status == 400 ? "Bad Request" : status == 403 ? "Forbidden" : status == 404 ? "Not Found" : status == 413 ? "Payload Too Large" : status == 429 ? "Too Many Requests" : "Conflict";
	socket->write(QByteArray("HTTP/1.1 ") + QByteArray::number(status) + ' ' + reason + "\r\nContent-Type: application/json; charset=utf-8\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nContent-Length: " + QByteArray::number(payload.size()) + "\r\nConnection: close\r\n\r\n" + payload);
	socket->disconnectFromHost();
}

void DashboardServer::handle(QTcpSocket *socket) {
	const auto data = socket->readAll();
	if (data.size() > kMaxRequestBytes) { sendJson(socket, 413, {{u"error"_q, u"Request too large"_q}}); return; }
	const auto split = data.indexOf("\r\n\r\n");
	if (split < 0) return;
	const auto head = data.left(split);
	const auto lines = head.split('\n');
	const auto request = lines.value(0).trimmed().split(' ');
	if (request.size() != 3) { sendJson(socket, 400, {{u"error"_q, u"Malformed request"_q}}); return; }
	QHash<QByteArray, QByteArray> headers;
	for (int i = 1; i < lines.size(); ++i) {
		const auto colon = lines[i].indexOf(':');
		if (colon > 0) headers.insert(lines[i].left(colon).trimmed().toLower(), lines[i].mid(colon + 1).trimmed());
	}
	const auto host = headers.value("host").toLower();
	const auto expectedHost = QByteArray("127.0.0.1:") + QByteArray::number(_server->serverPort());
	if (host != expectedHost || (headers.contains("origin") && headers.value("origin") != QByteArray("http://") + expectedHost)) {
		sendJson(socket, 403, {{u"error"_q, u"Host or Origin rejected"_q}}); return;
	}
	const auto path = request[1];
	if (request[0] == "GET" && path == "/") {
		const auto html = QByteArray(kPage);
		socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nSet-Cookie: ayu_session=" + _session.toHex() + "; Path=/api; HttpOnly; SameSite=Strict\r\nContent-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self'; base-uri 'none'; form-action 'none'\r\nX-Content-Type-Options: nosniff\r\nContent-Length: " + QByteArray::number(html.size()) + "\r\nConnection: close\r\n\r\n" + html);
		socket->disconnectFromHost(); return;
	}
	const auto cookies = headers.value("cookie").split(';');
	auto sessionCookie = QByteArray();
	for (const auto &cookie : cookies) {
		const auto pair = cookie.trimmed().split('=');
		if (pair.size() == 2 && pair[0] == "ayu_session") sessionCookie = pair[1];
	}
	if (!path.startsWith("/api/") || sessionCookie != _session.toHex()) {
		sendJson(socket, 403, {{u"error"_q, u"Unauthorized"_q}}); return;
	}
	if (request[0] == "GET" && path == "/api/state") {
		QJsonArray chats;
		for (auto it = _chats.cbegin(); it != _chats.cend(); ++it) chats.append(it.value());
		QJsonObject messages;
		for (auto it = _messages.cbegin(); it != _messages.cend(); ++it) {
			QJsonArray items;
			for (const auto &item : it.value()) items.append(item);
			messages.insert(QString::number(it.key()), items);
		}
		sendJson(socket, 200, {{u"identity"_q, _identity}, {u"chats"_q, chats}, {u"messages"_q, messages}, {u"paused"_q, _paused}}); return;
	}
	const auto body = data.mid(split + 4);
	const auto length = headers.value("content-length").toInt();
	if (length < 0 || length > kMaxRequestBytes || body.size() != length) { sendJson(socket, 400, {{u"error"_q, u"Invalid content length"_q}}); return; }
	QJsonParseError parseError;
	const auto document = body.isEmpty() ? QJsonDocument(QJsonObject()) : QJsonDocument::fromJson(body, &parseError);
	if ((!body.isEmpty() && parseError.error != QJsonParseError::NoError) || !document.isObject()) { sendJson(socket, 400, {{u"error"_q, u"Invalid JSON body"_q}}); return; }
	const auto object = document.object();
	if (request[0] == "POST" && path == "/api/stop") { sendJson(socket, 200, {{u"ok"_q, true}}); QTimer::singleShot(0, this, [this] { stop(); }); return; }
	if (request[0] == "POST" && path == "/api/pause") {
		if (!object.value(u"paused"_q).isBool()) { sendJson(socket, 400, {{u"error"_q, u"paused must be boolean"_q}}); return; }
		_paused = object.value(u"paused"_q).toBool();
		if (!_paused) poll();
		sendJson(socket, 200, {{u"paused"_q, _paused}}); return;
	}
	if (request[0] == "POST" && path == "/api/send") {
		const auto chatId = object.value(u"chat_id"_q).toInteger(-1);
		const auto text = object.value(u"text"_q).toString();
		if (!_chats.contains(chatId) || text.trimmed().isEmpty() || text.size() > kMaxMessageLength) { sendJson(socket, 400, {{u"error"_q, u"Unknown chat or invalid message"_q}}); return; }
		if (_lastSend && _lastSend + 1000 > crl::now()) { sendJson(socket, 429, {{u"error"_q, u"Please wait before sending again"_q}}); return; }
		_lastSend = crl::now();
		const auto ok = _sendClient->sendMessage(_token, chatId, text,
			[this, socket](const QJsonValue &result) { rememberMessage(result.toObject(), true); sendJson(socket, 200, {{u"ok"_q, true}}); },
			[this, socket](const QString &error, int) { sendJson(socket, 409, {{u"error"_q, error}}); });
		if (!ok) sendJson(socket, 409, {{u"error"_q, u"Bot API request could not start"_q}});
		return;
	}
	sendJson(socket, 404, {{u"error"_q, u"Unknown route"_q}});
}

void DashboardServer::rememberMessage(const QJsonObject &message, bool outgoing) {
	const auto chat = message.value(u"chat"_q).toObject();
	if (chat.isEmpty()) return;
	const auto id = chat.value(u"id"_q).toInteger();
	if (!_chats.contains(id) && _chats.size() >= kMaxChats) return;
	_chats.insert(id, {{u"id"_q, id}, {u"title"_q, ChatTitle(chat)}});
	auto item = QJsonObject{{u"text"_q, message.value(u"text"_q).toString()}, {u"outgoing"_q, outgoing}};
	auto list = _messages.value(id);
	if (list.size() < kMaxMessages) list.append(item);
	else list.removeFirst(), list.append(item);
	_messages.insert(id, list);
}

void DashboardServer::poll() {
	if (_paused || _pollInFlight || _token.isEmpty()) return;
	_pollInFlight = true;
	const auto started = _client->getUpdates(_token, _offset, 100,
		[this](const QJsonValue &result) {
			_pollInFlight = false;
			for (const auto &value : result.toArray()) {
				const auto update = value.toObject();
				_offset = std::max(_offset, qint64(update.value(u"update_id"_q).toInteger() + 1));
				const auto message = update.value(u"message"_q).toObject();
				rememberMessage(message, false);
			}
			std::vector<qint64> ids;
			ids.reserve(_chats.size());
			for (auto it = _chats.cbegin(); it != _chats.cend(); ++it) ids.push_back(it.key());
			AyuSettings::getInstance().setBotApiAllowedChatIds(std::move(ids));
		},
		[this](const QString &, int) { _pollInFlight = false; });
	if (!started) _pollInFlight = false;
}

} // namespace Ayu::BotApi
