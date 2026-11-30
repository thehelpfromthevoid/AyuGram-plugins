// This is the source code of AyuGram for Desktop.
//
// Copyright @Radolyn, 2026
#pragma once

#include "base/object_ptr.h"

namespace Ui {
class GenericBox;
}

namespace Ui {

[[nodiscard]] object_ptr<GenericBox> MakeBotApiBox();
void ShowBotApiBox();

} // namespace Ui
