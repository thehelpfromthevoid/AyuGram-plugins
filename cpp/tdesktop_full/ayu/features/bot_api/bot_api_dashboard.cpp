// This is the source code of AyuGram for Desktop.
//
// Copyright @Radolyn, 2026
#include "ayu/features/bot_api/bot_api_dashboard.h"

#include "core/application.h"
#include "styles/style_window.h"

#include <QtCore/QBuffer>
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QEvent>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QSet>
#include <QtCore/QPointer>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSplitter>
#include <QtWidgets/QTextEdit>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <array>
#include <limits>
#include <vector>

namespace {

constexpr qint64 kSystemChatId = std::numeric_limits<qint64>::min();
constexpr auto kMaxChats = 200;
constexpr auto kMaxMessagesPerChat = 100;
constexpr auto kPollInterval = 1000;
constexpr auto kMaxArchiveBytes = 4 * 1024 * 1024;

QString MessagePreview(const QJsonObject &message) {
	const auto text = message.value(QStringLiteral("text")).toString();
	if (!text.isEmpty()) return text;
	const auto caption = message.value(QStringLiteral("caption")).toString();
	if (!caption.isEmpty()) return caption;
	const auto reactions = message.value(QStringLiteral("reactions")).toObject().value(QStringLiteral("reactions")).toArray();
	if (!reactions.isEmpty()) {
		QStringList items;
		for (const auto &value : reactions) {
			const auto reaction = value.toObject();
			const auto emoji = reaction.value(QStringLiteral("type")).toObject().value(QStringLiteral("emoji")).toString();
			const auto count = reaction.value(QStringLiteral("total_count")).toInt();
			if (!emoji.isEmpty()) items.push_back(count > 0 ? u"%1 × %2"_q.arg(emoji).arg(count) : emoji);
		}
		if (!items.isEmpty()) return u"Reactions: %1"_q.arg(items.join(u", "_q));
	}
	const auto media = std::array<std::pair<const char *, const char *>, 8>{
		{{"photo", "Photo"}, {"video", "Video"}, {"animation", "Animation"}, {"audio", "Audio"},
		 {"voice", "Voice message"}, {"document", "Document"}, {"sticker", "Sticker"}, {"contact", "Contact"}}};
	for (const auto &[field, label] : media) if (message.contains(QLatin1String(field))) return QLatin1String(label);
	if (message.contains(QStringLiteral("location"))) return u"Location"_q;
	if (message.contains(QStringLiteral("venue"))) return u"Venue"_q;
	if (message.contains(QStringLiteral("new_chat_members"))) return u"New members joined"_q;
	if (message.contains(QStringLiteral("left_chat_member"))) return u"A member left"_q;
	if (message.contains(QStringLiteral("new_chat_title"))) return u"Chat title changed"_q;
	if (message.contains(QStringLiteral("pinned_message"))) return u"Message pinned"_q;
	if (message.contains(QStringLiteral("giveaway")) || message.contains(QStringLiteral("giveaway_winners"))) return u"Giveaway event"_q;
	if (message.contains(QStringLiteral("video_chat_started")) || message.contains(QStringLiteral("video_chat_ended"))) return u"Video chat event"_q;
	return u"Update event received"_q;
}

QPixmap MakeAvatar(const QString &name, const QPixmap &source, int size) {
	auto result = QPixmap(size, size);
	result.fill(Qt::transparent);
	QPainter painter(&result);
	painter.setRenderHint(QPainter::Antialiasing);
	QPainterPath path;
	path.addEllipse(0, 0, size, size);
	painter.setClipPath(path);
	if (!source.isNull()) {
		painter.drawPixmap(0, 0, source.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
	} else {
		painter.fillPath(path, st::windowBgActive->c);
		painter.setPen(st::windowFg->c);
		painter.drawText(QRect(0, 0, size, size), Qt::AlignCenter, name.left(1).toUpper());
	}
	return result;
}

} // namespace

namespace Ayu::BotApi {

Dashboard::Dashboard(QObject *parent)
: QObject(parent)
, _client(nullptr)
, _profileClient(nullptr) {
	_pollTimer.setInterval(kPollInterval);
	connect(&_pollTimer, &QTimer::timeout, this, [this] { pollUpdates(); });
}

Dashboard::~Dashboard() {
	stop();
}

Dashboard &Dashboard::instance() {
	static auto dashboard = new Dashboard(QCoreApplication::instance());
	return *dashboard;
}

bool Dashboard::start(const QString &token, const QJsonObject &bot, QString *error) {
	if (isRunning()) {
		if (token != _botToken || bot.value("id") != _bot.value("id")) {
			if (error) *error = u"Another bot dashboard is already running. Reopen it from Bot API."_q;
			return false;
		}
		showWindow();
		return true;
	}
	if (token.isEmpty() || bot.isEmpty()) {
		if (error) *error = QStringLiteral("A verified bot token and identity are required");
		return false;
	}
	_botToken = token;
	_bot = bot;
	++_generation;
	_offset = 0;
	_requestInFlight = false;
	_profileSaving = false;
	_pollPending = false;
	_paused = false;
	_webhookActive = false;
	_switchToPollingPending = false;
	_chats.clear();
	_messages.clear();
	loadHistory();
	_sendQueue.clear();
	_selectedChat = 0;
	createWindow();
	showWindow();
	_pollStatus = u"Checking webhook status…"_q;
	refreshUi();

	_requestInFlight = true;
	const auto generation = _generation;
	if (!_client.getWebhookInfo(
		_botToken,
		[this, generation](const QJsonValue &result) {
			if (generation != _generation || !isRunning()) return;
			_requestInFlight = false;
			_webhookActive = !result.toObject().value("url").toString().isEmpty();
			_pollStatus = _webhookActive
				? u"Webhook is active; switch to polling to receive updates here"_q
				: u"Polling is ready"_q;
			refreshUi();
			if (_switchToPollingPending) switchToPolling();
			else pollUpdates();
		},
		[this, generation](const QString &message, int httpStatus) {
			if (generation != _generation || !isRunning()) return;
			_requestInFlight = false;
			_pollStatus = httpStatus > 0
				? u"Could not check webhook (%1): %2"_q.arg(httpStatus).arg(message)
				: u"Could not check webhook: %1"_q.arg(message);
			refreshUi();
			if (_switchToPollingPending) switchToPolling();
			else pollUpdates();
		})) {
		_requestInFlight = false;
		_pollStatus = u"Webhook status request could not be started"_q;
	}
	_pollTimer.start();
	refreshUi();
	return true;
}

void Dashboard::stop() {
	++_generation;
	_pollTimer.stop();
	_client.cancel();
	_profileClient.cancel();
	_sendQueue.clear();
	_botToken.clear();
	_bot = {};
	_chats.clear();
	_messages.clear();
	_offset = 0;
	_selectedChat = 0;
	_requestInFlight = false;
	_profileSaving = false;
	_pollPending = false;
	_paused = false;
	_webhookActive = false;
	_switchToPollingPending = false;
	if (_window) {
		_window->hide();
		delete _window;
		_window = nullptr;
	}
	_chatList = nullptr;
	_messageView = nullptr;
	_composer = nullptr;
	_status = nullptr;
	_chatTitle = nullptr;
	_botName = nullptr;
	_botUsername = nullptr;
	_botAvatar = nullptr;
	_botStatus = nullptr;
	_chatEmpty = nullptr;
	_messageEmpty = nullptr;
}

bool Dashboard::isRunning() const {
	return !_botToken.isEmpty();
}

void Dashboard::showWindow() {
	if (!_window) createWindow();
	_window->show();
	_window->raise();
	_window->activateWindow();
	refreshUi();
}

bool Dashboard::eventFilter(QObject *watched, QEvent *event) {
	if (watched == _window && event->type() == QEvent::Close) {
		_window->hide();
		return true;
	}
	return QObject::eventFilter(watched, event);
}

void Dashboard::createWindow() {
	if (_window) return;

	_window = new QMainWindow;
	_window->setWindowFlag(Qt::Window);
	_window->setAttribute(Qt::WA_DeleteOnClose, false);
	_window->installEventFilter(this);
	_window->setMinimumSize(840, 560);
	_window->setStyleSheet(QStringLiteral(
		"QMainWindow, QWidget { background-color: %1; color: %2; }"
		"QListWidget, QLineEdit, QTextEdit { background-color: %3; color: %2; border: 1px solid %4; border-radius: 6px; padding: 5px; }"
		"QListWidget::item { padding: 8px; }"
		"QListWidget::item:selected { background-color: %5; }"
		"QPushButton { background-color: %5; color: %2; border: 1px solid %4; border-radius: 6px; padding: 7px 12px; }"
		"QPushButton:hover { background-color: %4; }"
		"QPushButton:disabled { color: %6; }"
		"QLabel { color: %2; }")
		.arg(st::windowBg->c.name(QColor::HexRgb))
		.arg(st::windowFg->c.name(QColor::HexRgb))
		.arg(st::windowBgOver->c.name(QColor::HexRgb))
		.arg(st::menuSeparatorFg->c.name(QColor::HexRgb))
		.arg(st::windowBgActive->c.name(QColor::HexRgb))
		.arg(st::windowSubTextFg->c.name(QColor::HexRgb)));
	_window->setWindowTitle(u"Bot API"_q);
	_window->resize(1060, 700);

	auto central = new QWidget(_window);
	auto root = new QVBoxLayout(central);
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(0);

	auto profile = new QWidget(central);
	profile->setObjectName(QStringLiteral("botProfile"));
	auto profileLayout = new QHBoxLayout(profile);
	profileLayout->setContentsMargins(18, 14, 18, 14);
	_botAvatar = new QLabel(profile);
	_botAvatar->setObjectName(QStringLiteral("botAvatar"));
	_botAvatar->setFixedSize(64, 64);
	_botAvatar->setAccessibleName(u"Bot avatar"_q);
	profileLayout->addWidget(_botAvatar);
	auto identity = new QVBoxLayout;
	_botName = new QLabel(profile);
	_botName->setObjectName(QStringLiteral("botName"));
	_botName->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 600;"));
	_botUsername = new QLabel(profile);
	_botUsername->setObjectName(QStringLiteral("botUsername"));
	_botUsername->setStyleSheet(QStringLiteral("color: %1;").arg(st::windowSubTextFg->c.name(QColor::HexRgb)));
	identity->addWidget(_botName);
	identity->addWidget(_botUsername);
	_botStatus = new QLabel(profile);
	_botStatus->setObjectName(QStringLiteral("botStatus"));
	_botStatus->setStyleSheet(QStringLiteral("color: %1;").arg(st::windowSubTextFg->c.name(QColor::HexRgb)));
	identity->addWidget(_botStatus);
	profileLayout->addLayout(identity, 1);
	auto editProfile = new QPushButton(u"Configure profile"_q, profile);
	editProfile->setObjectName(QStringLiteral("editProfile"));
	editProfile->setToolTip(u"Edit the bot name, descriptions, commands, and avatar"_q);
	profileLayout->addWidget(editProfile);
	root->addWidget(profile);

	auto toolbar = new QWidget(central);
	auto toolbarLayout = new QHBoxLayout(toolbar);
	toolbarLayout->setContentsMargins(18, 8, 18, 8);
	auto statusTitle = new QLabel(u"Bot API service"_q, toolbar);
	statusTitle->setStyleSheet(QStringLiteral("font-weight: 600;"));
	auto pause = new QPushButton(toolbar);
	pause->setObjectName(QStringLiteral("pauseUpdates"));
	auto polling = new QPushButton(toolbar);
	polling->setObjectName(QStringLiteral("switchPolling"));
	polling->setText(u"Use polling"_q);
	auto refresh = new QPushButton(u"Refresh profile"_q, toolbar);
	refresh->setObjectName(QStringLiteral("refreshProfile"));
	toolbarLayout->addWidget(statusTitle);
	toolbarLayout->addStretch(1);
	toolbarLayout->addWidget(refresh);
	toolbarLayout->addWidget(polling);
	toolbarLayout->addWidget(pause);
	root->addWidget(toolbar);

	auto historyNotice = new QLabel(
		u"Only updates delivered to this Bot API service are shown here; this is not the bot's complete Telegram history."_q,
		central);
	historyNotice->setWordWrap(true);
	historyNotice->setContentsMargins(18, 4, 18, 8);
	historyNotice->setStyleSheet(QStringLiteral("color: %1;").arg(st::windowSubTextFg->c.name(QColor::HexRgb)));
	root->addWidget(historyNotice);

	auto body = new QSplitter(Qt::Horizontal, central);
	auto chats = new QWidget(body);
	auto chatsLayout = new QVBoxLayout(chats);
	chatsLayout->setContentsMargins(12, 0, 8, 12);
	_search = new QLineEdit(chats);
	_search->setObjectName(QStringLiteral("chatSearch"));
	_search->setPlaceholderText(u"Search chats"_q);
	_search->setAccessibleName(u"Search chats"_q);
	chatsLayout->addWidget(_search);
	_chatList = new QListWidget(chats);
	_chatList->setMinimumWidth(260);
	_chatList->setObjectName(QStringLiteral("botChats"));
	_chatList->setAccessibleName(u"Bot API chats"_q);
	chatsLayout->addWidget(_chatList, 1);
	_chatEmpty = new QLabel(u"No Bot API chats received yet\nStart polling to wait for updates."_q, chats);
	_chatEmpty->setAlignment(Qt::AlignCenter);
	_chatEmpty->setWordWrap(true);
	chatsLayout->addWidget(_chatEmpty);
	body->addWidget(chats);

	auto conversation = new QWidget(body);
	auto conversationLayout = new QVBoxLayout(conversation);
	conversationLayout->setContentsMargins(8, 0, 12, 12);
	_chatTitle = new QLabel(conversation);
	_chatTitle->setObjectName(QStringLiteral("chatTitle"));
	_chatTitle->setContentsMargins(12, 10, 12, 10);
	_chatTitle->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 600;"));
	conversationLayout->addWidget(_chatTitle);
	_messageView = new QListWidget(conversation);
	_messageView->setObjectName(QStringLiteral("messageView"));
	_messageView->setFocusPolicy(Qt::NoFocus);
	_messageView->setSpacing(6);
	conversationLayout->addWidget(_messageView, 1);
	_messageEmpty = new QLabel(u"Select a chat to view received and sent messages."_q, conversation);
	_messageEmpty->setAlignment(Qt::AlignCenter);
	_messageEmpty->setWordWrap(true);
	conversationLayout->addWidget(_messageEmpty);
	auto composer = new QWidget(conversation);
	auto composerLayout = new QHBoxLayout(composer);
	composerLayout->setContentsMargins(0, 8, 0, 0);
	_composer = new QLineEdit(composer);
	_composer->setObjectName(QStringLiteral("messageComposer"));
	_composer->setMaxLength(4096);
	_composer->setPlaceholderText(u"Write a message"_q);
	_composer->setAccessibleName(u"Message composer"_q);
	auto send = new QPushButton(u"Send"_q, composer);
	send->setObjectName(QStringLiteral("sendMessage"));
	send->setToolTip(u"Send with Enter"_q);
	composerLayout->addWidget(_composer, 1);
	composerLayout->addWidget(send);
	conversationLayout->addWidget(composer);
	body->addWidget(conversation);
	body->setStretchFactor(1, 1);
	body->setSizes({ 300, 700 });
	root->addWidget(body, 1);

	_status = new QLabel(central);
	_status->setContentsMargins(18, 7, 18, 9);
	_status->setWordWrap(true);
	_status->setObjectName(QStringLiteral("serviceStatus"));
	root->addWidget(_status);
	_window->setCentralWidget(central);

	connect(_chatList, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
		_selectedChat = item ? item->data(Qt::UserRole).toLongLong() : 0;
		if (_selectedChat) {
			auto chat = _chats.value(_selectedChat);
			chat.insert(QStringLiteral("unread_count"), 0);
			chat.insert(QStringLiteral("last_read_message_id"), _messages.value(_selectedChat).isEmpty()
				? 0
				: _messages.value(_selectedChat).last().toObject().value(QStringLiteral("message_id")).toInteger());
			_chats.insert(_selectedChat, chat);
			saveHistory();
		}
		refreshUi();
	});
	connect(_search, &QLineEdit::textChanged, this, [this] { refreshUi(); });
	connect(send, &QPushButton::clicked, this, [this] { enqueueMessage(); });
	connect(_composer, &QLineEdit::returnPressed, this, [this] { enqueueMessage(); });
	connect(editProfile, &QPushButton::clicked, this, [this] { openProfileEditor(); });
	connect(refresh, &QPushButton::clicked, this, [this] { refreshBotProfile(); });
	connect(pause, &QPushButton::clicked, this, [this] {
		_paused = !_paused;
		if (_paused) _pollPending = false;
		_pollStatus = _paused ? u"Polling paused; the service remains available"_q : u"Polling resumed"_q;
		refreshUi();
		if (!_paused) {
			if (_switchToPollingPending) switchToPolling();
			else if (!_webhookActive) pollUpdates();
		} else {
			runNextSend();
		}
	});
	connect(polling, &QPushButton::clicked, this, [this] { switchToPolling(); });
}

void Dashboard::switchToPolling() {
	if (!_webhookActive) return;
	_paused = false;
	if (_requestInFlight) {
		_switchToPollingPending = true;
		_pollStatus = u"Waiting for the current Bot API request before switching to polling"_q;
		refreshUi();
		return;
	}
	if (!_sendQueue.isEmpty()) {
		_switchToPollingPending = true;
		_pollStatus = u"Sending queued replies before switching to polling"_q;
		refreshUi();
		runNextSend();
		return;
	}
	_switchToPollingPending = false;
	_requestInFlight = true;
	const auto generation = _generation;
	if (!_client.deleteWebhook(
		_botToken,
		[this, generation](const QJsonValue &) {
			if (generation != _generation || !isRunning()) return;
			_requestInFlight = false;
			_webhookActive = false;
			_pollStatus = u"Webhook removed; polling enabled"_q;
			refreshUi();
			pollUpdates();
		},
		[this, generation](const QString &message, int httpStatus) {
			if (generation != _generation || !isRunning()) return;
			_requestInFlight = false;
			_pollStatus = httpStatus > 0
				? u"Could not switch to polling (%1): %2"_q.arg(httpStatus).arg(message)
				: u"Could not switch to polling: %1"_q.arg(message);
			refreshUi();
			if (!_sendQueue.isEmpty()) runNextSend();
		})) {
		_requestInFlight = false;
		_pollStatus = u"Could not start the webhook switch request"_q;
		refreshUi();
	}
}

void Dashboard::refreshUi() {
	if (!_window || !_chatList || !_messageView || !_status) return;

	const auto botName = _bot.value("first_name").toString(
		_bot.value("username").toString(u"Bot"_q));
	_window->setWindowTitle(botName + u" · Bot API"_q);
	_botName->setText(botName);
	_botUsername->setText(_bot.value("username").toString().isEmpty()
		? u"Bot API service"_q
		: u"@"_q + _bot.value("username").toString());
	_botStatus->setText(u"Bot API · "_q + (_webhookActive ? u"webhook"_q : _paused ? u"polling paused"_q : u"polling"_q));
	_botAvatar->setPixmap(MakeAvatar(botName, _botPhoto, 64));

	const auto previous = _selectedChat;
	const auto query = _search ? _search->text().trimmed() : QString();
	_chatList->blockSignals(true);
	_chatList->clear();
	int selectedRow = -1;
	int row = 0;
	std::vector<qint64> chatIds;
	chatIds.reserve(_chats.size());
	for (auto i = _chats.cbegin(); i != _chats.cend(); ++i) chatIds.push_back(i.key());
	std::sort(chatIds.begin(), chatIds.end(), [this](qint64 left, qint64 right) {
		const auto leftChat = _chats.value(left);
		const auto rightChat = _chats.value(right);
		const auto leftDate = leftChat.value(QStringLiteral("last_message_date")).toInteger();
		const auto rightDate = rightChat.value(QStringLiteral("last_message_date")).toInteger();
		if (leftDate != rightDate) return leftDate > rightDate;
		const auto leftMessage = leftChat.value(QStringLiteral("last_message_id")).toInteger();
		const auto rightMessage = rightChat.value(QStringLiteral("last_message_id")).toInteger();
		return leftMessage != rightMessage ? leftMessage > rightMessage : left > right;
	});
	for (const auto id : chatIds) {
		const auto chat = _chats.value(id);
		const auto title = chat.value("title").toString();
		const auto username = chat.value("username").toString();
		const auto last = chat.value("preview").toString();
		if (!query.isEmpty() && !title.contains(query, Qt::CaseInsensitive)
			&& !username.contains(query, Qt::CaseInsensitive)
			&& !QString::number(id).contains(query)
			&& !last.contains(query, Qt::CaseInsensitive)) continue;
		auto item = new QListWidgetItem(_chatList);
		item->setData(Qt::UserRole, id);
		const auto unread = chat.value(QStringLiteral("unread_count")).toInt();
		item->setText(title + (unread ? u"  ·  %1"_q.arg(unread) : QString())
			+ (last.isEmpty() ? QString() : u"\n"_q + last.left(70)));
		item->setToolTip(u"Chat ID: %1"_q.arg(id));
		if (id == previous) selectedRow = row;
		++row;
	}
	if (selectedRow < 0 && row > 0) selectedRow = 0;
	_selectedChat = selectedRow >= 0
		? _chatList->item(selectedRow)->data(Qt::UserRole).toLongLong()
		: 0;
	_chatList->setCurrentRow(selectedRow);
	_chatList->blockSignals(false);
	_chatEmpty->setVisible(row == 0);
	_chatList->setVisible(row != 0);

	const auto chat = _chats.value(_selectedChat);
	_chatTitle->setText(chat.isEmpty()
		? u"Select a chat"_q
		: chat.value("title").toString(u"Chat"_q));
	_messageView->clear();
	const auto messages = _messages.value(_selectedChat);
	for (const auto &value : messages) {
		const auto message = value.toObject();
		const auto direction = message.value("out").toBool() ? u"You"_q : message.value("name").toString(u"Chat"_q);
		const auto date = QDateTime::fromSecsSinceEpoch(message.value("date").toInteger()).toString(u"dd MMM, hh:mm"_q);
		const auto kind = message.value("kind").toString();
		const auto text = message.value("text").toString(
			kind == u"reaction"_q ? u"Reaction update"_q
			: kind == u"service"_q ? u"Service update"_q
			: kind == u"unknown"_q ? u"Unsupported Bot API update"_q
			: u"Unsupported message content"_q);
		const auto suffix = message.value("reaction_count").toInt() > 0
			? u"  ×%1"_q.arg(message.value("reaction_count").toInt())
			: QString();
		auto item = new QListWidgetItem(direction + u" · "_q + date + u"\n"_q + text + suffix, _messageView);
		item->setTextAlignment(message.value("out").toBool() ? Qt::AlignRight : Qt::AlignLeft);
	}
	_messageEmpty->setVisible(messages.isEmpty());
	_messageView->setVisible(!messages.isEmpty());
	_status->setText(_pollStatus.isEmpty() ? u"Waiting for updates"_q : _pollStatus);
	if (auto pause = _window->findChild<QPushButton *>(QStringLiteral("pauseUpdates"))) {
		pause->setText(_paused ? u"Resume polling"_q : u"Pause polling"_q);
		pause->setToolTip(u"Pause or resume polling without stopping the Bot API service"_q);
	}
	if (auto polling = _window->findChild<QPushButton *>(QStringLiteral("switchPolling"))) {
		polling->setEnabled(_webhookActive && !_switchToPollingPending);
		polling->setToolTip(_webhookActive
			? u"Delete the webhook and receive updates by polling"_q
			: u"Polling is already active"_q);
	}
	_composer->setEnabled(_selectedChat != 0);
}

void Dashboard::refreshBotProfile() {
	if (!isRunning() || _requestInFlight) return;
	_requestInFlight = true;
	const auto generation = _generation;
	_pollStatus = u"Refreshing bot profile…"_q;
	refreshUi();
	if (!_profileClient.getMe(
		_botToken,
		[this, generation](const QJsonValue &result) {
			if (generation != _generation || !isRunning()) return;
			_requestInFlight = false;
			_bot = result.toObject();
			_pollStatus = u"Bot profile refreshed"_q;
			refreshUi();
		},
		[this, generation](const QString &message, int httpStatus) {
			if (generation != _generation || !isRunning()) return;
			_requestInFlight = false;
			_pollStatus = httpStatus > 0
				? u"Profile refresh failed (%1): %2"_q.arg(httpStatus).arg(message)
				: u"Profile refresh failed: %1"_q.arg(message);
			refreshUi();
		})) {
		_requestInFlight = false;
		_pollStatus = u"Profile refresh request could not be started"_q;
		refreshUi();
	}
}

void Dashboard::openProfileEditor() {
	if (!isRunning() || _requestInFlight) return;
	auto dialog = new QDialog(_window);
	dialog->setWindowTitle(u"Configure bot profile"_q);
	dialog->setModal(true);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	connect(dialog, &QObject::destroyed, this, [this] {
		if (!_profileSaving) return;
		_profileSaving = false;
		_requestInFlight = false;
		_pollPending = false;
		if (isRunning() && !_paused && !_webhookActive) {
			pollUpdates();
		}
	});
	dialog->resize(520, 620);
	auto root = new QVBoxLayout(dialog);
	auto form = new QFormLayout;
	auto name = new QLineEdit(dialog);
	name->setMaxLength(64);
	name->setText(_bot.value("first_name").toString());
	name->setAccessibleName(u"Bot name"_q);
	auto shortDescription = new QLineEdit(dialog);
	shortDescription->setMaxLength(120);
	shortDescription->setText(_bot.value("short_description").toString());
	shortDescription->setAccessibleName(u"Short description"_q);
	auto description = new QTextEdit(dialog);
	description->setAcceptRichText(false);
	description->setMaximumHeight(120);
	description->setPlainText(_bot.value("description").toString());
	description->setAccessibleName(u"Description"_q);
	auto commands = new QTextEdit(dialog);
	commands->setAcceptRichText(false);
	commands->setPlaceholderText(u"start — Start the bot\nhelp — Show help"_q);
	commands->setMaximumHeight(120);
	commands->setAccessibleName(u"Bot commands"_q);
	form->addRow(u"Name"_q, name);
	form->addRow(u"Short description"_q, shortDescription);
	form->addRow(u"Description"_q, description);
	form->addRow(u"Commands"_q, commands);
	root->addLayout(form);

	auto avatarRow = new QHBoxLayout;
	auto avatarPath = new QLineEdit(dialog);
	avatarPath->setReadOnly(true);
	avatarPath->setPlaceholderText(u"No new avatar selected"_q);
	auto chooseAvatar = new QPushButton(u"Choose avatar…"_q, dialog);
	avatarRow->addWidget(avatarPath, 1);
	avatarRow->addWidget(chooseAvatar);
	root->addLayout(avatarRow);
	auto status = new QLabel(dialog);
	status->setWordWrap(true);
	root->addWidget(status);
	auto buttons = new QHBoxLayout;
	buttons->addStretch(1);
	auto cancel = new QPushButton(u"Cancel"_q, dialog);
	auto save = new QPushButton(u"Save profile"_q, dialog);
	buttons->addWidget(cancel);
	buttons->addWidget(save);
	root->addLayout(buttons);

	const auto stateDialog = QPointer<QDialog>(dialog);
	const auto stateName = QPointer<QLineEdit>(name);
	const auto stateShortDescription = QPointer<QLineEdit>(shortDescription);
	const auto stateDescription = QPointer<QTextEdit>(description);
	const auto stateCommands = QPointer<QTextEdit>(commands);
	const auto stateAvatarPath = QPointer<QLineEdit>(avatarPath);
	const auto stateStatus = QPointer<QLabel>(status);
	const auto stateSave = QPointer<QPushButton>(save);
	connect(chooseAvatar, &QPushButton::clicked, dialog, [stateDialog, stateAvatarPath] {
		if (!stateDialog || !stateAvatarPath) return;
		const auto path = QFileDialog::getOpenFileName(stateDialog.data(), u"Choose bot avatar"_q, QString(), u"JPEG images (*.jpg *.jpeg)"_q);
		if (!path.isEmpty() && stateAvatarPath) stateAvatarPath->setText(path);
	});
	connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
	connect(save, &QPushButton::clicked, dialog, [this, stateDialog, stateName, stateShortDescription, stateDescription, stateCommands, stateAvatarPath, stateStatus, stateSave] {
		if (!stateDialog || !stateName || !stateShortDescription || !stateDescription || !stateCommands || !stateAvatarPath || !stateStatus || !stateSave) return;
		if (stateName->text().trimmed().isEmpty()) {
			stateStatus->setText(u"Name must not be empty."_q);
			return;
		}
		QJsonArray commandArray;
		for (const auto &line : stateCommands->toPlainText().split('\n', Qt::SkipEmptyParts)) {
			const auto parts = line.split(u" — "_q);
			if (parts.size() != 2) {
				stateStatus->setText(u"Commands must use: command — description"_q);
				return;
			}
			commandArray.push_back(QJsonObject{
				{ QStringLiteral("command"), parts.at(0).trimmed() },
				{ QStringLiteral("description"), parts.at(1).trimmed() },
			});
		}
		if (commandArray.isEmpty() && !stateCommands->toPlainText().trimmed().isEmpty()) return;
		stateSave->setEnabled(false);
		_profileSaving = true;
		_requestInFlight = true;
		stateStatus->setText(u"Saving profile through Bot API…"_q);
		const auto generation = _generation;
		const auto nameValue = stateName->text().trimmed();
		const auto shortValue = stateShortDescription->text();
		const auto descriptionValue = stateDescription->toPlainText();
		const auto photoPath = stateAvatarPath->text();
		static_cast<void>(_profileClient.setMyName(_botToken, nameValue,
			[this, stateDialog, stateStatus, stateSave, generation, shortValue, descriptionValue, commandArray, photoPath](const QJsonValue &) {
				if (generation != _generation || !stateDialog || !stateStatus || !stateSave) return;
				static_cast<void>(_profileClient.setMyShortDescription(_botToken, shortValue,
					[this, stateDialog, stateStatus, stateSave, generation, descriptionValue, commandArray, photoPath](const QJsonValue &) {
						if (generation != _generation || !stateDialog || !stateStatus || !stateSave) return;
						static_cast<void>(_profileClient.setMyDescription(_botToken, descriptionValue,
							[this, stateDialog, stateStatus, stateSave, generation, commandArray, photoPath](const QJsonValue &) {
								if (generation != _generation || !stateDialog || !stateStatus || !stateSave) return;
								if (!commandArray.isEmpty()) {
									static_cast<void>(_profileClient.setMyCommands(_botToken, commandArray,
										[this, stateDialog, stateStatus, stateSave, generation, photoPath](const QJsonValue &) {
											if (generation != _generation || !stateDialog || !stateStatus || !stateSave) return;
											if (photoPath.isEmpty()) {
												_requestInFlight = false;
												_profileSaving = false;
												stateStatus->setText(u"Profile saved"_q);
												refreshBotProfile();
												stateDialog->accept();
											} else {
												QFile file(photoPath);
												if (!file.open(QIODevice::ReadOnly)) {
													_requestInFlight = false;
													_profileSaving = false;
													stateStatus->setText(u"Profile saved, but avatar file could not be read."_q);
													stateSave->setEnabled(true);
													return;
												}
												static_cast<void>(_profileClient.setMyProfilePhoto(_botToken, file.readAll(), QFileInfo(photoPath).fileName(),
													[this, stateDialog, stateStatus, stateSave, generation, photoPath](const QJsonValue &) {
														if (generation != _generation || !stateDialog || !stateStatus || !stateSave) return;
														_requestInFlight = false;
														_profileSaving = false;
														_botPhoto.load(photoPath);
														stateStatus->setText(u"Profile and avatar saved"_q);
														refreshUi();
														refreshBotProfile();
														stateDialog->accept();
													},
													[this, stateDialog, stateStatus, stateSave](const QString &message, int) {
														if (!stateDialog || !stateStatus || !stateSave) return;
														_requestInFlight = false;
														_profileSaving = false;
														stateStatus->setText(u"Profile saved, avatar failed: %1"_q.arg(message));
														stateSave->setEnabled(true);
													}));
										}
										},
										[this, stateDialog, stateStatus, stateSave](const QString &message, int) {
											if (!stateDialog || !stateStatus || !stateSave) return;
											_requestInFlight = false;
											_profileSaving = false;
											stateStatus->setText(message);
											stateSave->setEnabled(true);
										}));
								} else {
									static_cast<void>(_profileClient.deleteMyCommands(_botToken,
										[this, stateDialog, stateStatus, stateSave, generation](const QJsonValue &) {
											if (generation != _generation || !stateDialog || !stateStatus || !stateSave) return;
											_requestInFlight = false;
											_profileSaving = false;
											stateStatus->setText(u"Profile saved and commands cleared"_q);
											refreshBotProfile();
											stateDialog->accept();
										},
										[this, stateDialog, stateStatus, stateSave](const QString &message, int) {
											if (!stateDialog || !stateStatus || !stateSave) return;
											_requestInFlight = false;
											_profileSaving = false;
											stateStatus->setText(u"Profile saved, commands failed: %1"_q.arg(message));
											stateSave->setEnabled(true);
										}));
								}
							},
							[this, stateDialog, stateStatus, stateSave](const QString &message, int) {
								if (!stateDialog || !stateStatus || !stateSave) return;
								_requestInFlight = false;
								_profileSaving = false;
								stateStatus->setText(message);
								stateSave->setEnabled(true);
							}));
					},
					[this, stateDialog, stateStatus, stateSave](const QString &message, int) {
						if (!stateDialog || !stateStatus || !stateSave) return;
						_requestInFlight = false;
						_profileSaving = false;
						stateStatus->setText(message);
						stateSave->setEnabled(true);
					}));
			},
			[this, stateDialog, stateStatus, stateSave](const QString &message, int) {
				if (!stateDialog || !stateStatus || !stateSave) return;
				_requestInFlight = false;
				_profileSaving = false;
				stateStatus->setText(message);
				stateSave->setEnabled(true);
			}));
	});
	dialog->open();
}

void Dashboard::enqueueMessage() {
	if (!isRunning() || !_selectedChat || !_composer) return;
	const auto text = _composer->text();
	if (text.trimmed().isEmpty()) return;
	_sendQueue.push_back({ _selectedChat, text });
	_composer->clear();
	runNextSend();
}

void Dashboard::pollUpdates() {
	if (!isRunning() || _paused || _webhookActive) return;
	if (!_sendQueue.isEmpty()) {
		runNextSend();
		return;
	}
	if (_requestInFlight) {
		_pollPending = true;
		return;
	}
	_requestInFlight = true;
	const auto generation = _generation;
	_client.getUpdates(_botToken, _offset, 100,
		[this, generation](const QJsonValue &result) {
			if (generation != _generation || !isRunning()) return;
			_requestInFlight = false;
				for (const auto &value : result.toArray()) {
				const auto update = value.toObject();
				const auto updateId = update.value("update_id").toInteger();
				_offset = std::max(_offset, updateId + 1);
				dispatchUpdate(update);
			}
			while (_chats.size() > kMaxChats) _chats.erase(_chats.begin());
			_pollStatus = u"Polling active · last update check succeeded"_q;
			saveHistory();
			refreshUi();
			if (_switchToPollingPending) {
				switchToPolling();
			} else if (!_sendQueue.isEmpty()) {
				runNextSend();
			} else if (!_paused && _pollPending) {
				_pollPending = false;
				pollUpdates();
			}
		},
		[this, generation](const QString &error, int httpStatus) {
			if (generation != _generation || !isRunning()) return;
			_requestInFlight = false;
			_pollStatus = (httpStatus == 409)
				? u"Polling conflict: a webhook or another getUpdates receiver is active. Switch webhook to polling, or stop the other receiver."_q
				: (httpStatus > 0)
				? u"Polling failed (%1): %2"_q.arg(httpStatus).arg(error)
				: u"Polling failed: %1"_q.arg(error);
			refreshUi();
			if (_switchToPollingPending) {
				switchToPolling();
			} else if (!_sendQueue.isEmpty()) {
				runNextSend();
			} else if (!_paused && _pollPending) {
				_pollPending = false;
				pollUpdates();
			}
		});
}

void Dashboard::runNextSend() {
	if (_requestInFlight || _sendQueue.isEmpty() || !isRunning()) return;
	_requestInFlight = true;
	const auto generation = _generation;
	const auto item = _sendQueue.takeFirst();
	_client.sendMessage(_botToken, item.first, item.second,
		[this, item, generation](const QJsonValue &result) {
			if (generation != _generation || !isRunning()) return;
			_requestInFlight = false;
			storeMessage(result.toObject(), true, 0, QStringLiteral("sent_message"));
			saveHistory();
			_pollStatus = u"Message sent"_q;
			refreshUi();
			runNextSend();
			if (_switchToPollingPending) switchToPolling();
			else if (!_paused && _pollPending) { _pollPending = false; pollUpdates(); }
		},
		[this, generation](const QString &error, int httpStatus) {
			if (generation != _generation || !isRunning()) return;
			_requestInFlight = false;
			_pollStatus = httpStatus > 0
				? u"Send failed (%1): %2"_q.arg(httpStatus).arg(error)
				: u"Send failed: %1"_q.arg(error);
			refreshUi();
			runNextSend();
			if (_switchToPollingPending) switchToPolling();
			else if (!_paused && _pollPending) { _pollPending = false; pollUpdates(); }
		});
}

void Dashboard::dispatchUpdate(const QJsonObject &update) {
	const auto updateId = update.value(QStringLiteral("update_id")).toInteger();
	for (const auto &type : { QStringLiteral("message"), QStringLiteral("edited_message"), QStringLiteral("channel_post"), QStringLiteral("edited_channel_post") }) {
		const auto message = update.value(type).toObject();
		if (!message.isEmpty()) {
			storeMessage(message, false, updateId, type);
			return;
		}
	}
	storeSystemEvent(update, updateId);
}

void Dashboard::storeMessage(
		const QJsonObject &message,
		bool outgoing,
		qint64 updateId,
		const QString &updateType) {
	const auto chat = message.value(QStringLiteral("chat")).toObject();
	const auto id = chat.value(QStringLiteral("id")).toInteger();
	if (!id) return;
	const auto messageId = message.value(QStringLiteral("message_id")).toInteger();
	const auto from = message.value(QStringLiteral("from")).toObject();
	const auto name = from.value(QStringLiteral("username")).toString(from.value(QStringLiteral("first_name")).toString());
	const auto preview = MessagePreview(message);
	const auto kind = message.contains(QStringLiteral("reactions")) ? QStringLiteral("reaction")
		: (message.contains(QStringLiteral("text")) || message.contains(QStringLiteral("caption"))) ? QStringLiteral("message")
		: QStringLiteral("service");
	auto chatValue = _chats.value(id);
	chatValue.insert(QStringLiteral("id"), id);
	chatValue.insert(QStringLiteral("title"), chat.value(QStringLiteral("title")).toString(
		chat.value(QStringLiteral("username")).toString(chat.value(QStringLiteral("first_name")).toString(QString::number(id)))));
	chatValue.insert(QStringLiteral("username"), chat.value(QStringLiteral("username")));
	chatValue.insert(QStringLiteral("preview"), preview);
	chatValue.insert(QStringLiteral("last_message_date"), message.value(QStringLiteral("date")).toInteger());
	chatValue.insert(QStringLiteral("last_message_id"), messageId);
	if (!outgoing && id != _selectedChat) chatValue.insert(QStringLiteral("unread_count"), chatValue.value(QStringLiteral("unread_count")).toInt() + 1);
	_chats.insert(id, chatValue);
	auto stored = QJsonObject{
		{ QStringLiteral("text"), preview },
		{ QStringLiteral("date"), message.value(QStringLiteral("date")).toInteger() },
		{ QStringLiteral("message_id"), messageId },
		{ QStringLiteral("update_id"), updateId },
		{ QStringLiteral("name"), name },
		{ QStringLiteral("kind"), kind },
		{ QStringLiteral("update_type"), updateType },
		{ QStringLiteral("out"), outgoing }
	};
	auto list = _messages.value(id);
	list.push_back(stored);
	while (list.size() > kMaxMessagesPerChat) list.removeFirst();
	_messages.insert(id, list);
}

void Dashboard::storeSystemEvent(const QJsonObject &update, qint64 updateId) {
	if (!_chats.contains(kSystemChatId)) {
		_chats.insert(kSystemChatId, QJsonObject{
			{ QStringLiteral("id"), kSystemChatId },
			{ QStringLiteral("title"), QStringLiteral("System events") },
			{ QStringLiteral("username"), QString() },
			{ QStringLiteral("unread_count"), 0 }
		});
	}
	const auto kind = update.keys().join(u", "_q);
	auto chat = _chats.value(kSystemChatId);
	chat.insert(QStringLiteral("preview"), u"Update event received"_q);
	chat.insert(QStringLiteral("last_message_date"), QDateTime::currentSecsSinceEpoch());
	chat.insert(QStringLiteral("last_message_id"), updateId);
	if (_selectedChat != kSystemChatId) chat.insert(QStringLiteral("unread_count"), chat.value(QStringLiteral("unread_count")).toInt() + 1);
	_chats.insert(kSystemChatId, chat);
	auto list = _messages.value(kSystemChatId);
	list.push_back(QJsonObject{
		{ QStringLiteral("text"), u"Update event received"_q },
		{ QStringLiteral("date"), QDateTime::currentSecsSinceEpoch() },
		{ QStringLiteral("message_id"), 0 },
		{ QStringLiteral("update_id"), updateId },
		{ QStringLiteral("kind"), QStringLiteral("unknown") },
		{ QStringLiteral("update_type"), kind },
		{ QStringLiteral("out"), false }
	});
	while (list.size() > kMaxMessagesPerChat) list.removeFirst();
	_messages.insert(kSystemChatId, list);
}

void Dashboard::loadHistory() {
	const auto path = cWorkingDir() + u"tdata/ayu/bot_dashboard_history.json"_q;
	QFile file(path);
	if (!file.exists() || file.size() <= 0 || file.size() > kMaxArchiveBytes
		|| !file.open(QIODevice::ReadOnly)) {
		return;
	}
	QJsonParseError error;
	const auto document = QJsonDocument::fromJson(file.readAll(), &error);
	if (error.error != QJsonParseError::NoError || !document.isObject()) return;
	const auto root = document.object();
	if (root.value("bot_id").toInteger() != _bot.value("id").toInteger()) return;
	_offset = std::max<qint64>(0, root.value("update_offset").toInteger());
	const auto chats = root.value("chats").toArray();
	const auto messages = root.value("messages").toObject();
	for (const auto &value : chats) {
		const auto chat = value.toObject();
		const auto id = chat.value("id").toInteger();
		if (!id || _chats.size() >= kMaxChats) continue;
		_chats.insert(id, chat);
		const auto items = messages.value(QString::number(id)).toArray();
		auto bounded = QJsonArray();
		const auto start = std::max(qsizetype(0), items.size() - qsizetype(kMaxMessagesPerChat));
		for (auto i = start; i < items.size(); ++i) bounded.push_back(items.at(i));
		_messages.insert(id, bounded);
	}
}

void Dashboard::saveHistory() {
	QJsonArray chats;
	for (auto i = _chats.cbegin(); i != _chats.cend(); ++i) chats.push_back(i.value());
	QJsonObject messages;
	for (auto i = _messages.cbegin(); i != _messages.cend(); ++i) messages.insert(QString::number(i.key()), i.value());
	const auto bytes = QJsonDocument(QJsonObject{
		{ "bot_id", _bot.value("id") },
		{ "update_offset", _offset },
		{ "chats", chats },
		{ "messages", messages },
	}).toJson(QJsonDocument::Compact);
	if (bytes.size() > kMaxArchiveBytes) return;
	const auto path = cWorkingDir() + u"tdata/ayu/bot_dashboard_history.json"_q;
	if (!QDir().mkpath(QFileInfo(path).absolutePath())) return;
	auto file = QSaveFile(path);
	if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size()) file.commit();
}

} // namespace Ayu::BotApi
