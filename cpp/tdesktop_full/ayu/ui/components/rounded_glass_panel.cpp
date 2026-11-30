// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/components/rounded_glass_panel.h"

#include "ayu/ui/components/glass_effect.h"

#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QResizeEvent>

namespace {

constexpr auto kPanelHeight = 56;
constexpr auto kPanelRadius = 12;

} // namespace

RoundedGlassPanel::RoundedGlassPanel(QWidget *parent)
: RpWidget(parent) {
	setAttribute(Qt::WA_TranslucentBackground);
	setAccessibleName(QStringLiteral("AyuGram settings panel"));
	setAccessibleDescription(QStringLiteral("A translucent settings surface"));
	setGraphicsEffect(new GlassEffect(this));
}

int RoundedGlassPanel::resizeGetHeight(int newWidth) {
	return kPanelHeight;
}

QAccessible::Role RoundedGlassPanel::accessibilityRole() {
	return QAccessible::Pane;
}

QString RoundedGlassPanel::accessibilityName() {
	return QStringLiteral("AyuGram settings panel");
}

QString RoundedGlassPanel::accessibilityDescription() {
	return QStringLiteral("A translucent rounded settings surface");
}

void RoundedGlassPanel::resizeEvent(QResizeEvent *event) {
	RpWidget::resizeEvent(event);

	QPainterPath path;
	path.addRoundedRect(rect(), kPanelRadius, kPanelRadius);
	setMask(QRegion(path.toFillPolygon().toPolygon()));
}

void RoundedGlassPanel::paintEvent(QPaintEvent *event) {
	Q_UNUSED(event);

	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);

	const auto panelRect = rect().adjusted(1, 1, -1, -1);
	QPainterPath path;
	path.addRoundedRect(panelRect, kPanelRadius, kPanelRadius);

	QLinearGradient gradient(panelRect.topLeft(), panelRect.bottomRight());
	gradient.setColorAt(0.0, QColor(255, 255, 255, 46));
	gradient.setColorAt(1.0, QColor(160, 190, 220, 24));
	painter.fillPath(path, gradient);

	painter.setPen(QPen(QColor(255, 255, 255, 90), 1));
	painter.drawPath(path);
}
