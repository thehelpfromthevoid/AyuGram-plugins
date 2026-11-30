// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ui/rp_widget.h"

class RoundedGlassPanel final : public Ui::RpWidget
{
public:
	explicit RoundedGlassPanel(QWidget *parent = nullptr);

	[[nodiscard]] int resizeGetHeight(int newWidth) override;
	[[nodiscard]] QAccessible::Role accessibilityRole() override;
	[[nodiscard]] QString accessibilityName() override;
	[[nodiscard]] QString accessibilityDescription() override;

protected:
	void paintEvent(QPaintEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
};
