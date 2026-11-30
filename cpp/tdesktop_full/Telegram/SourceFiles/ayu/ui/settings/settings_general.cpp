// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/settings/settings_general.h"

#include "lang_auto.h"
#include "ayu/ayu_power.h"
#include "ayu/ayu_settings.h"
#include "ayu/ui/boxes/bot_api_box.h"
#include "ayu/ui/components/rounded_glass_panel.h"
#include "ayu/ui/settings/ayu_builder.h"
#include "ayu/ui/settings/settings_ayu_utils.h"
#include "ayu/ui/settings/settings_main.h"
#include "base/platform/base_platform_info.h"
#include "core/application.h"
#include "lang/lang_text_entity.h"
#include "platform/platform_translate_provider.h"
#include "settings/settings_builder.h"
#include "settings/settings_common.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/emoji_config.h"
#include "ui/toast/toast.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include <QtCore/QTimer>
#include <QtGui/QPixmapCache>

#include <algorithm>

#ifdef Q_OS_WIN
#include "platform/win/windows_dlls.h"
#include <windows.h>
#include <psapi.h>
#endif // Q_OS_WIN

namespace Settings {

using namespace Builder;
using namespace AyuBuilder;

namespace {

void BuildDpiBypass(SectionBuilder &builder, AyuSectionBuilder &ayu);
void BuildPowerSavingThreshold(SectionBuilder &builder, AyuSectionBuilder &ayu);
void BuildLocalStorageLimit(SectionBuilder &builder, AyuSectionBuilder &ayu);
void BuildRamWarningLimit(SectionBuilder &builder, AyuSectionBuilder &ayu);

void BuildTranslator(SectionBuilder &builder, AyuSectionBuilder &ayu) {
	builder.addSubsectionTitle(tr::lng_translate_settings_subtitle());

	auto *settings = &AyuSettings::getInstance();

	const auto options = std::vector{
		std::pair(TranslationProvider::Telegram, QString("Telegram")),
		std::pair(TranslationProvider::Google, QString("Google")),
		std::pair(TranslationProvider::Yandex, QString("Yandex")),
	};
	const auto nativeAvailable = Platform::IsTranslateProviderAvailable();
	auto availableOptions = options;
	if (nativeAvailable) {
		availableOptions.push_back(std::pair(
			TranslationProvider::Native,
			[] {
				if constexpr (Platform::IsMac()) {
					return QString("macOS");
				} else if constexpr (Platform::IsWindows()) {
					return QString("Windows");
				} else {
					return QString("Linux");
				}
			}()));
	}
	auto optionLabels = std::vector<QString>();
	optionLabels.reserve(availableOptions.size());
	for (const auto &option : availableOptions) {
		optionLabels.push_back(option.second);
	}

	const auto getIndex = [=](TranslationProvider val) {
		const auto i = ranges::find(
			availableOptions,
			val,
			&std::pair<TranslationProvider, QString>::first);
		return (i != end(availableOptions))
			? int(i - begin(availableOptions))
			: 0;
	};

	auto currentVal = AyuSettings::getInstance().translationProviderValue()
		| rpl::map(getIndex)
		| rpl::map([=](int val) { return availableOptions[val].second; });

	const auto button = builder.addButton({
		.id = u"ayu/translationProvider"_q,
		.title = tr::ayu_TranslationProvider(),
		.st = &st::settingsButtonNoIcon,
		.label = std::move(currentVal),
		.onClick = [=] {
			if (const auto controller = Core::App().activeWindow()->sessionController()) {
				controller->show(Box(
						[=](not_null<Ui::GenericBox*> box) {
							const auto save = [=](int index) {
								const auto option = availableOptions[index].first;
								AyuSettings::getInstance().setTranslationProvider(option);

								if constexpr (Platform::IsMac()) {
									if (option == TranslationProvider::Native) {
										controller->showToast(Ui::Toast::Config{
											.text = tr::lng_translate_settings_use_platform_mac_about(tr::now, tr::rich),
											.duration = 6 * crl::time(1000)
										});
									}
								}
							};
							SingleChoiceBox(box, {
								.title = tr::ayu_TranslationProvider(),
								.options = optionLabels,
								.initialSelection = getIndex(settings->translationProvider()),
								.callback = save,
							});
						}));
			}
		},
	});
	if (button) {
		ayu.addBetaBadge(button);
	}

	builder.addDividerText(tr::ayu_OutgoingTranslateAbout());
	ayu.addSettingToggle({
		.id = u"ayu/outgoingTranslateCommands"_q,
		.title = tr::ayu_OutgoingTranslateCommands(),
		.getter = &AyuSettings::outgoingTranslateCommands,
		.setter = &AyuSettings::setOutgoingTranslateCommands,
	});
}

void BuildShowPeerId(SectionBuilder &builder) {
	auto *settings = &AyuSettings::getInstance();

	const auto options = std::vector{
		QString(tr::ayu_SettingsShowID_Hide(tr::now)),
		QString("Telegram API"),
		QString("Bot API")
	};

	auto currentVal = AyuSettings::getInstance().showPeerIdValue()
		| rpl::map([=](PeerIdDisplay val) {
			return options[static_cast<int>(val)];
		});

	const auto controller = builder.controller();
	builder.addButton({
		.id = u"ayu/showPeerId"_q,
		.altIds = { u"ayu/showIdAndDc"_q },
		.title = tr::ayu_SettingsShowID(),
		.st = &st::settingsButtonNoIcon,
		.label = std::move(currentVal),
		.onClick = [=] {
			controller->show(Box(
				[=](not_null<Ui::GenericBox*> box) {
					const auto save = [=](int index) {
						AyuSettings::getInstance().setShowPeerId(
							static_cast<PeerIdDisplay>(index));
					};
					SingleChoiceBox(box, {
						.title = tr::ayu_SettingsShowID(),
						.options = options,
						.initialSelection = static_cast<int>(settings->showPeerId()),
						.callback = save,
					});
				}));
		},
	});
}

void BuildQoLToggles(SectionBuilder &builder, AyuSectionBuilder &ayu) {
	auto *settings = &AyuSettings::getInstance();

	BuildTranslator(builder, ayu);
	ayu.addSectionDivider();

	builder.addSubsectionTitle(tr::ayu_CategoryGeneral());

	const auto controller = builder.controller();
	ayu.addToggle({
		.id = u"ayu/disableStories"_q,
		.altIds = { u"ayu/hideStories"_q },
		.title = tr::ayu_DisableStories(),
		.getter = [=] { return settings->disableStories(); },
		.setter = [=](bool enabled) {
			AyuSettings::getInstance().setDisableStories(enabled);
			ShowRestartPrompt(controller);
		},
	});

	ayu.addSettingToggle({
		.id = u"ayu/disableOpenLinkWarning"_q,
		.title = tr::ayu_DisableOpenLinkWarning(),
		.getter = &AyuSettings::disableOpenLinkWarning,
		.setter = &AyuSettings::setDisableOpenLinkWarning,
	});

	ayu.addCollapsibleToggle({
		.id = u"ayu/similarChannels"_q,
		.title = tr::ayu_DisableSimilarChannels(),
		.checkboxes = {
			NestedEntry{
				tr::ayu_CollapseSimilarChannels(tr::now),
				[] { return AyuSettings::getInstance().collapseSimilarChannels(); },
				[](bool v) { AyuSettings::getInstance().setCollapseSimilarChannels(v); }
			},
			NestedEntry{
				tr::ayu_HideSimilarChannelsTab(tr::now),
				[] { return AyuSettings::getInstance().hideSimilarChannels(); },
				[](bool v) { AyuSettings::getInstance().setHideSimilarChannels(v); }
			}
		},
		.toggledWhenAll = true,
	});

	ayu.addSettingToggle({
		.id = u"ayu/disableNotificationsDelay"_q,
		.title = tr::ayu_DisableNotificationsDelay(),
		.getter = &AyuSettings::disableNotificationsDelay,
		.setter = &AyuSettings::setDisableNotificationsDelay,
	});

	ayu.addSectionDivider();

	const auto zalgoButton = builder.addButton({
		.id = u"ayu/filterZalgo"_q,
		.title = tr::ayu_FilterZalgo(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings->filterZalgo()),
	});
	if (zalgoButton) {
		zalgoButton->toggledValue(
		) | rpl::filter(
			[=](bool enabled) {
				return (enabled != settings->filterZalgo());
			}
		) | on_next(
			[=](bool enabled) {
				AyuSettings::getInstance().setFilterZalgo(enabled);
				ShowRestartPrompt(controller);
			},
			zalgoButton->lifetime());
		ayu.addBetaBadge(zalgoButton);
	}

	ayu.addSettingToggle({
		.id = u"ayu/improveLinkPreviews"_q,
		.title = tr::ayu_ImproveLinkPreviews(),
		.getter = &AyuSettings::improveLinkPreviews,
		.setter = &AyuSettings::setImproveLinkPreviews,
	});
	ayu.addCollapsibleToggle({
		.id = u"ayu/confirmations"_q,
		.title = tr::ayu_ConfirmationsTitle(),
		.checkboxes = {
			NestedEntry{
				tr::ayu_StickerConfirmation(tr::now),
				[] { return AyuSettings::getInstance().stickerConfirmation(); },
				[](bool v) { AyuSettings::getInstance().setStickerConfirmation(v); }
			},
			NestedEntry{
				tr::ayu_GIFConfirmation(tr::now),
				[] { return AyuSettings::getInstance().gifConfirmation(); },
				[](bool v) { AyuSettings::getInstance().setGifConfirmation(v); }
			},
			NestedEntry{
				tr::ayu_VoiceConfirmation(tr::now),
				[] { return AyuSettings::getInstance().voiceConfirmation(); },
				[](bool v) { AyuSettings::getInstance().setVoiceConfirmation(v); }
			},
			NestedEntry{
				tr::ayu_RoundConfirmation(tr::now),
				[] { return AyuSettings::getInstance().roundConfirmation(); },
				[](bool v) { AyuSettings::getInstance().setRoundConfirmation(v); }
			}
		},
		.toggledWhenAll = false,
	});
	ayu.addSettingToggle({
		.id = u"ayu/showMessageSeconds"_q,
		.altIds = { u"ayu/formatTimeWithSeconds"_q },
		.title = tr::ayu_SettingsShowMessageSeconds(),
		.getter = &AyuSettings::showMessageSeconds,
		.setter = &AyuSettings::setShowMessageSeconds,
	});

	BuildShowPeerId(builder);

	ayu.addSectionDivider();

	builder.addSubsectionTitle(rpl::single(QString("Webview")));

	ayu.addSettingToggle({
		.id = u"ayu/spoofWebviewAsAndroid"_q,
		.title = tr::ayu_SettingsSpoofWebviewAsAndroid(),
		.getter = &AyuSettings::spoofWebviewAsAndroid,
		.setter = &AyuSettings::setSpoofWebviewAsAndroid,
	});

	ayu.addCollapsibleToggle({
		.id = u"ayu/biggerWindow"_q,
		.title = tr::ayu_SettingsBiggerWindow(),
		.checkboxes = {
			NestedEntry{
				tr::ayu_SettingsIncreaseWebviewHeight(tr::now),
				[] { return AyuSettings::getInstance().increaseWebviewHeight(); },
				[](bool v) { AyuSettings::getInstance().setIncreaseWebviewHeight(v); }
			},
			NestedEntry{
				tr::ayu_SettingsIncreaseWebviewWidth(tr::now),
				[] { return AyuSettings::getInstance().increaseWebviewWidth(); },
				[](bool v) { AyuSettings::getInstance().setIncreaseWebviewWidth(v); }
			}
		},
		.toggledWhenAll = false,
	});

	BuildDpiBypass(builder, ayu);

	ayu.addSectionDivider();

	BuildPowerSavingThreshold(builder, ayu);
	BuildLocalStorageLimit(builder, ayu);
	BuildRamWarningLimit(builder, ayu);
	builder.addSubsectionTitle(rpl::single(u"Bot API"_q));
	builder.addButton({
		.id = u"ayu/botApi"_q,
		.title = rpl::single(u"Bot API panel"_q),
		.st = &st::settingsButtonNoIcon,
		.onClick = [] { Ui::ShowBotApiBox(); },
		.keywords = { u"bot"_q, u"api"_q, u"token"_q },
	});
	builder.addDividerText(rpl::single(
		u"Own bot only; token is stored in Ayu settings JSON and is not OS-encrypted."_q));
}

void BuildLocalStorageLimit(SectionBuilder &builder, AyuSectionBuilder &ayu) {
	const auto settings = &AyuSettings::getInstance();
	builder.addSubsectionTitle(tr::lng_local_storage_manage_title());
	builder.addControl({
		.factory = [](not_null<Ui::VerticalLayout*> container) {
			return object_ptr<Ui::RpWidget>(new RoundedGlassPanel(container));
		},
		.id = u"ayu/localStorageGlassPanel"_q,
		.title = tr::lng_local_storage_manage_title(),
		.margin = style::margins(0, 0, 0, 8),
		.keywords = { u"glass"_q, u"translucent"_q },
	});
	ayu.addSlider({
		.id = u"ayu/localStorageLimit"_q,
		.title = rpl::single(u"Disk cache limit"_q),
		.steps = 18,
		.current = settings->localStorageLimit(),
		.indexToValue = [](int index) { return index; },
		.onFinalChanged = [](int index) {
			AyuSettings::getInstance().setLocalStorageLimit(index);
		},
		.formatLabel = [](int index) {
			if (index <= 0) {
				return tr::lng_local_storage_limit_never(tr::now);
			}
			const auto mb = (index < 8)
				? int64(index + 2) * 100
				: int64(index - 7) * 1024;
			return (mb >= 1024)
				? (QString::number(mb / 1024) + " GB")
				: (QString::number(mb) + " MB");
		},
	});
	builder.addSkip();
	builder.addDividerText(tr::lng_local_storage_max_size_about());
}

void BuildRamWarningLimit(SectionBuilder &builder, AyuSectionBuilder &ayu) {
	const auto settings = &AyuSettings::getInstance();
	builder.addSubsectionTitle(rpl::single(u"RAM usage"_q));

	builder.add([=](const WidgetContext &ctx) -> SectionBuilder::WidgetToAdd {
		auto label = object_ptr<Ui::FlatLabel>(
			ctx.container,
			rpl::single(QString()),
			st::settingsScaleLabel);
		const auto raw = label.data();
		auto timer = new QTimer(raw);
		timer->setInterval(5000);
		auto reliefRequested = std::make_shared<bool>(false);
		auto lastReliefAt = std::make_shared<crl::time>(0);
		const auto refresh = [=] {
			const auto limit = settings->ramWarningLimit();
#ifdef Q_OS_WIN
			PROCESS_MEMORY_COUNTERS_EX counters = {};
			if (Platform::Dlls::GetProcessMemoryInfo
				&& Platform::Dlls::GetProcessMemoryInfo(
					GetCurrentProcess(),
					reinterpret_cast<PPROCESS_MEMORY_COUNTERS>(&counters),
					sizeof(counters))) {
				const auto mb = int64(counters.WorkingSetSize / (1024 * 1024));
				if (limit > 0 && mb < limit * 8 / 10) {
					*reliefRequested = false;
				}
				if (limit > 0 && mb >= limit) {
					if (!*reliefRequested
						&& (!*lastReliefAt || *lastReliefAt + 30'000 <= crl::now())) {
						Ui::Emoji::ClearIrrelevantCache();
						QPixmapCache::clear();
						SetProcessWorkingSetSize(
							GetCurrentProcess(),
							SIZE_T(-1),
							SIZE_T(-1));
						*reliefRequested = true;
						*lastReliefAt = crl::now();
					}
				}
				const auto status = (limit <= 0)
					? u"Monitoring only"_q
					: (mb >= limit)
					? (*reliefRequested
						? u"Limit exceeded · relief requested"_q
						: u"Limit exceeded"_q)
					: (mb >= limit * 8 / 10)
					? u"Warning"_q
					: u"Normal"_q;
				raw->setText(u"Process working set: %1 MB · %2"_q.arg(mb).arg(status));
			} else {
				raw->setText(u"Process working set: Unavailable"_q);
			}
#else
			raw->setText(u"Process working set: Unavailable"_q);
#endif // Q_OS_WIN
		};
		QObject::connect(timer, &QTimer::timeout, raw, refresh);
		timer->start();
		refresh();
		return {
			.widget = std::move(label),
			.margin = QMargins(0, 0, 0, 8),
		};
	});

	ayu.addSlider({
		.id = u"ayu/ramWarningLimit"_q,
		.title = rpl::single(u"RAM warning limit"_q),
		.steps = 65,
		.current = std::clamp(settings->ramWarningLimit() / 256, 0, 64),
		.indexToValue = [](int index) { return index * 256; },
		.onFinalChanged = [](int value) {
			AyuSettings::getInstance().setRamWarningLimit(value);
		},
		.formatLabel = [](int value) {
			return (value <= 0)
				? u"Warnings off"_q
				: QString::number(value) + u" MB"_q;
		},
	});
	builder.addSkip();
	builder.addDividerText(rpl::single(
		u"Warning only. This does not limit or cap RAM usage."_q));
}

void BuildDpiBypass(SectionBuilder &builder, AyuSectionBuilder &ayu) {
	builder.addSubsectionTitle(rpl::single(QString("DPI")));

	ayu.addSettingToggle({
		.id = u"ayu/useDpiBypass"_q,
		.title = tr::ayu_DpiBypass(),
		.getter = &AyuSettings::useDpiBypass,
		.setter = &AyuSettings::setUseDpiBypass,
	});

	// Тумблеры стелса, профиль TLS и «Route via WSS» живут только в боксе прокси
	// (boxes/connection_box.cpp). Раньше они дублировались и здесь, из-за чего
	// одна настройка имела два места правки. Канон один: бокс.

	builder.addDividerText(tr::ayu_DpiBypassDescription());
}

// Автопорог батареи из беты (`LiteMode.LowPower`): процент заряда, ниже
// которого Power Saving включается сам. Существующий экран Power Saving в
// C++ не трогаем: там свои чекбоксы флагов, и порог к ним не относится. Живёт
// он здесь, в Ayu-секции, рядом с прочими доработками. Ползунок ступенчатый,
// шкала 0..kMaxLowPowerThreshold, где 0 значит "никогда".
void BuildPowerSavingThreshold(SectionBuilder &builder, AyuSectionBuilder &ayu) {
	auto *settings = &AyuSettings::getInstance();

	builder.addSubsectionTitle(tr::ayu_PowerSavingHeader());

	ayu.addSlider({
		.id = u"ayu/powerSavingLowPowerThreshold"_q,
		.title = tr::ayu_PowerSavingThreshold(),
		.steps = Ayu::Power::kMaxLowPowerThreshold + 1,
		.current = settings->powerSavingLowPowerThreshold(),
		.indexToValue = [](int index) { return index; },
		.onFinalChanged = [](int index) {
			AyuSettings::getInstance().setPowerSavingLowPowerThreshold(index);
		},
		.formatLabel = [](int index) {
			return (index <= 0)
				? tr::ayu_PowerSavingThresholdNever(tr::now)
				: tr::ayu_PowerSavingThresholdPercent(tr::now, lt_count, index);
		},
	});

	builder.addSkip();
	builder.addDividerText(tr::ayu_PowerSavingThresholdAbout());
}

const auto kMeta = BuildHelper({
	.id = AyuGeneral::Id(),
	.parentId = AyuMain::Id(),
	.title = &tr::ayu_CategoryGeneral,
	.icon = &st::menuIconShowAll,
}, [](SectionBuilder &builder) {
	auto ayu = AyuSectionBuilder(builder);

	builder.addSkip();
	BuildQoLToggles(builder, ayu);
	builder.addSkip();
});

} // namespace

rpl::producer<QString> AyuGeneral::title() {
	return tr::ayu_CategoryGeneral();
}

AyuGeneral::AyuGeneral(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

void AyuGeneral::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kMeta.build);
	Ui::ResizeFitChild(this, content);
}

Type AyuGeneralId() {
	return AyuGeneral::Id();
}

} // namespace Settings
