// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/components/glass_effect.h"

#include <QtGui/QPainter>
#include <QtGui/QPixmap>

GlassEffect::GlassEffect(QObject *parent)
: QGraphicsEffect(parent) {
}

void GlassEffect::draw(QPainter *painter) {
	QPoint offset;
	const auto source = sourcePixmap(Qt::LogicalCoordinates, &offset);
	if (source.isNull()) {
		return;
	}

	painter->save();
	painter->setOpacity(0.22);
	painter->drawPixmap(offset + QPoint(0, 3), source);
	painter->setOpacity(1.0);
	painter->drawPixmap(offset, source);
	painter->setCompositionMode(QPainter::CompositionMode_SourceOver);
	painter->setOpacity(0.18);
	painter->fillRect(source.rect().translated(offset), QColor(255, 255, 255));
	painter->restore();
}
