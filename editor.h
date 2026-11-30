#pragma once

#include "gui/wrsr_gui.h"
#include "gui/ui_locale.h"
#include "vendor/tesmio_api.h"
#include "storage.h"

bool startStockroomEditor(const TsmHost*, const WrsrGuiApi*, const WrsrGuiLocaleApi*);
bool hasStockroomControls(const void* building);
bool drawStockroomEditor(const void* window, const void* building, const Storage&, float x, float& y, unsigned index);
