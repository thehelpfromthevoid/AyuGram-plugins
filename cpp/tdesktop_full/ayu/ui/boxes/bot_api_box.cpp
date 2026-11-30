// This is the source code of AyuGram for Desktop.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/boxes/bot_api_box.h"

#include "ayu/ayu_settings.h"
#include "ayu/features/bot_api/bot_api_client.h"
#include "ayu/features/bot_api/bot_api_dashboard.h"
#include "boxes/abstract_box.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/password_input.h"
#include "ui/widgets/labels.h"
#include "styles/style_layers.h"
#include "styles/style_widgets.h"


namespace Ui {
namespace {

void BotApiSetup(not_null<GenericBox*> box) {
	box->setTitle(u"Bot API"_q);
	box->setWidth(st::boxWideWidth);
	const auto content = box->verticalLayout();
	auto client = new Ayu::BotApi::Client(box);
	auto fieldWrap = object_ptr<Ui::RpWidget>(content);
	const auto fieldWidget = QPointer<Ui::RpWidget>(fieldWrap.data());
	const auto tokenField = Ui::CreateChild<PasswordInput>(
		fieldWrap.data(), st::defaultInputField, rpl::single(u"Bot token"_q),
		AyuSettings::getInstance().botApiToken());
	tokenField->setMaxLength(256);
	tokenField->heightValue() | rpl::on_next([fieldWidget](int height) {
		if (fieldWidget) fieldWidget->resize(fieldWidget->width(), height);
	}, tokenField->lifetime());
	fieldWidget->widthValue() | rpl::on_next([tokenField](int width) {
		tokenField->resize(width, tokenField->height());
	}, tokenField->lifetime());
	content->add(std::move(fieldWrap), st::boxRowPadding);
	const auto status = content->add(object_ptr<FlatLabel>(content,
		u"Enter your own bot token to continue."_q, st::defaultFlatLabel), st::boxRowPadding);
	status->setSelectable(true);
	const auto security = content->add(object_ptr<FlatLabel>(content,
		u"The token is stored as plain text in Ayu settings JSON; it is not encrypted by the operating system."_q,
		st::defaultFlatLabel), st::boxRowPadding);
	security->setSelectable(true);

	const auto back = box->addButton(rpl::single(u"Back"_q));
	back->setClickedCallback([=] { box->closeBox(); });
	const auto start = box->addButton(rpl::single(u"Start managed bot"_q));
	start->setClickedCallback([=] {
		const auto token = tokenField->getLastText().trimmed();
		if (token.isEmpty()) {
			status->setText(u"Bot token is required."_q);
			return;
		}
		status->setText(u"Verifying bot token…"_q);
		start->setDisabled(true);
		client->getMe(token,
			[stateBox = QPointer<GenericBox>(box.get()), status = QPointer<FlatLabel>(status), start = QPointer<RoundButton>(start), token](const QJsonValue &result) {
				if (!stateBox || !status || !start) return;
				const auto bot = result.toObject();
				AyuSettings::getInstance().setBotApiToken(token);
				QString error;
				auto &dashboard = Ayu::BotApi::Dashboard::instance();
				if (!dashboard.start(token, bot, &error)) {
					status->setText(error);
					start->setDisabled(false);
					return;
				}
				dashboard.showWindow();
				stateBox->closeBox();
			},
			[status = QPointer<FlatLabel>(status), start = QPointer<RoundButton>(start)](const QString &error, int httpStatus) {
				if (status) status->setText(httpStatus > 0
					? u"Bot API error %1: %2"_q.arg(httpStatus).arg(error)
					: u"Bot API error: %1"_q.arg(error));
				if (start) start->setDisabled(false);
			});
	});
	box->setFocusCallback([=] { tokenField->setFocusFast(); });
}

} // namespace

object_ptr<GenericBox> MakeBotApiBox() {
	return Box(BotApiSetup);
}

void ShowBotApiBox() {
	show(MakeBotApiBox());
}

} // namespace Ui
