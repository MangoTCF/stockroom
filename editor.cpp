#include "editor.h"
#include "gui/world_canvas.h"
#include "stockroom_profile.h"
#include "thresholds.h"

namespace {
using namespace stockroom;

const TsmHost* host;
const WrsrGuiLocaleApi* locale;
const void* selected;
unsigned selectedGeneration;
BuildingId selectedId;
float mouseX, mouseY;
bool failed;
bool rendered;

struct Action {
    float x, y, w, h;
    const Resource* resource;
    int value;
};
Action actions[192];
unsigned actionCount;

const wchar_t* text(const wchar_t* en, const wchar_t* ru)
{
    return locale && locale->isRussian() ? ru : en;
}

bool editOpen(const void* building)
{
    return building == selected && selectedGeneration == worldGeneration() &&
           buildingId(building) == selectedId;
}

WrsrGuiVisibility state(void*, const WrsrGuiBuildingWindow* window)
{
    return hasStockroomControls(window->building) ? WRSR_GUI_ENABLED : WRSR_GUI_HIDDEN;
}

const wchar_t* tooltip(void*, const WrsrGuiBuildingWindow* window)
{
    return editOpen(window->building) ? text(L"Close restock settings", L"Закрыть настройки пополнения")
                                    : text(L"Set this building's restock thresholds", L"Настроить пополнение этого здания");
}

void toggle(void*, const WrsrGuiBuildingWindow* window)
{
    if (editOpen(window->building)) {
        selected = nullptr;
    } else {
        refreshResources();
        selected = window->building;
        selectedId = buildingId(selected);
        selectedGeneration = worldGeneration();
        failed = false;
    }
}

bool over(const Action& action)
{
    return mouseX >= action.x && mouseX < action.x + action.w &&
           mouseY >= action.y && mouseY < action.y + action.h;
}

unsigned update(void*, void*, const WrsrGuiWorldFrame* world)
{
    refreshResources();
    const auto& frame = world->canvas;
    mouseX = frame.pointerX;
    mouseY = frame.pointerY;
    unsigned flags = 0;
    if (selectedGeneration != worldGeneration() || !rendered) {
        selected = nullptr;
    } else if (frame.escapePressed) {
        selected = nullptr;
        flags = WRSR_GUI_WORLD_CONSUME_KEYS;
    } else if (frame.clicked) {
        for (unsigned i = actionCount; i; --i) {
            const auto& action = actions[i - 1];
            if (!over(action)) continue;
            failed = !setLocalThreshold(selectedId, action.resource->name, action.value);
            flags = WRSR_GUI_WORLD_CONSUME_CLICK;
            break;
        }
    }
    actionCount = 0;
    rendered = false;
    return flags;
}

void unusedDraw(void*, void*, const WrsrGuiWorldFrame*) {}

using Print = void (*)(void*, void*, float, float, unsigned, const wchar_t*, ...);
constexpr unsigned ink = 0xff343c39;
constexpr unsigned red = 0xff8e3d30;
constexpr unsigned muted = 0xff726559;

void drawControl(Print print, void* manager, void* font, const Resource* entry,
                 float x, float y, float screenY, float width, float scale, const wchar_t* title,
                 int value, bool enabled, bool visible)
{
    Action action{x - 3 * scale, screenY - 2 * scale, width * scale, 22 * scale, entry, value};
    const bool interactive = enabled && visible && actionCount < sizeof(actions) / sizeof(*actions);
    if (interactive) actions[actionCount++] = action;
    const unsigned color = interactive && over(action) ? 0xffbe381a : enabled ? red : muted;
    print(manager, font, x, y, color, L"%ls", title);
}
} // namespace

bool startStockroomEditor(const TsmHost* loader, const WrsrGuiApi* gui, const WrsrGuiLocaleApi* language)
{
    host = loader;
    locale = language;
    const auto* world = static_cast<const WrsrGuiWorldCanvasApi*>(
        host->consume(WRSR_GUI_WORLD_CANVAS_SERVICE, WRSR_GUI_WORLD_CANVAS_VERSION));
    static constexpr WrsrGuiButton button{
        "stockroom.shop-settings", "editor/maintab_storage.png", 30, nullptr, state, tooltip, toggle
    };
    return world && world->size >= sizeof(*world) && world->add(nullptr, update, unusedDraw) &&
           gui->addButton(WRSR_GUI_BUILDING_TOOLBAR_END, &button);
}

bool drawStockroomEditor(const void* window, const void* building, const Storage& storage,
                         float x, float& y, unsigned index)
{
    if (!editOpen(building)) return false;
    rendered = true;
    auto print = field<Print>(host->exeBase, profile::print_left_slot);
    void* font = field<void*>(host->exeBase, profile::small_font);
    if (!print || !font) return false;
    void* manager = host->exeBase + profile::font_manager;
    const float scale = field<float>(host->exeBase, profile::ui_scale);
    const float top = field<float>(window, 8) + field<float>(window, 0x2c);
    const float bottom = top + field<float>(window, 0x61c);
    // The engine adds half the native clipping offset to the printed y.
    const float scroll = field<unsigned char>(window, 0x5f8) ? field<float>(window, 0x604) * 0.5f : 0;
    const bool packing = buildingType(building) == BuildingType::packing;

    bool hasGoods = false;
    for (auto* item = storage.cargo.begin; item != storage.cargo.end; ++item) {
        if (!isCargo(storage, *item)) continue;
        const auto* entry = resource(item->resource);
        if (!entry) continue;
        if (!hasGoods) {
            hasGoods = true;
            y += 6 * scale;
            const wchar_t* label = text(L"Restock thresholds (kg)", L"Пороги пополнения (кг)");
            if (!saveSupported()) label = text(L"Restock thresholds (kg) · session only", L"Пороги (кг) · на текущий сеанс");
            print(manager, font, x + 4 * scale, y, red, L"%ls", label);
            y += 24 * scale;
        }
        const int local = localThreshold(selectedId, entry->name);
        const int value = local == inherit ? globalThreshold(entry->name) : local;
        const auto* name = resourceLabel(*entry, locale && locale->isRussian());
        const float screenY = y + scroll;
        const bool visible = screenY >= top && screenY + 20 * scale <= bottom;
        wchar_t shortName[25]{};
        unsigned n = 0;
        while (n < 23 && name[n]) {
            shortName[n] = name[n];
            ++n;
        }
        if (name[n]) shortName[n] = L'…';
        print(manager, font, x + 8 * scale, y, ink, L"%ls", shortName);
        if (value == 0) print(manager, font, x + 266 * scale, y, ink, L"%ls", text(L"Off", L"Выкл."));
        else if (value == kStockThresholdKg && packing)
            print(manager, font, x + 266 * scale, y, ink, L"%ls", text(L"Game", L"Игра"));
        else print(manager, font, x + 266 * scale, y, ink, L"%d", value);
        const int less = value >= stepKg ? value - stepKg : 0;
        const int more = value + stepKg <= kMaximumThresholdKg ? value + stepKg : kMaximumThresholdKg;
        drawControl(print, manager, font, entry, x + 226 * scale, y, screenY, 34, scale, L"[-]",
                    less != value ? less : value, less != value, visible);
        drawControl(print, manager, font, entry, x + 328 * scale, y, screenY, 35, scale, L"[+]",
                    more, more != value, visible);
        drawControl(print, manager, font, entry, x + 382 * scale, y, screenY, 147, scale,
                    local == inherit ? text(L"Default", L"Общий") : text(L"Use default", L"Сбросить"),
                    inherit, local != inherit, visible);
        y += 27 * scale;
    }
    if (hasGoods) y += 4 * scale;
    if (index == 0 && failed) {
        print(manager, font, x + 4 * scale, y, red, L"%ls",
              text(L"Could not change the threshold.", L"Не удалось изменить порог."));
        y += 25 * scale;
    }
    return hasGoods;
}
