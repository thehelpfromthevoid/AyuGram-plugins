// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include <QtWidgets/QGraphicsEffect>

class GlassEffect final : public QGraphicsEffect
{
public:
	explicit GlassEffect(QObject *parent = nullptr);

protected:
	void draw(QPainter *painter) override;
};
