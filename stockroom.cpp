#include "bindings/c/wrsr_gui_client.h"
#include "editor.h"
#include "thresholds.h"
#include "stockroom_profile.h"
#include "storage.h"

extern "C" {
#define PULL_BRIDGE(Name) void stockroom##Name##Bridge(); void* stockroom##Name##Resume;
PULL_BRIDGE(Shop)
PULL_BRIDGE(Pub)
PULL_BRIDGE(Orphanage)
PULL_BRIDGE(Prison)
PULL_BRIDGE(Hotel)
PULL_BRIDGE(Packing)
#undef PULL_BRIDGE
void* stockroomOrphanageSkip;
void* stockroomPrisonSkip;
void* stockroomHotelSkip;
int _fltused = 0;
}

namespace {
using namespace stockroom;

const TsmHost* host;
const WrsrGuiLocaleApi* locale;

struct BuildingHooks {
    BuildingType type;
    const char* name;
    unsigned pullRva;
    const unsigned char* pullBytes;
    size_t pullSize;
    void (*bridge)();
    void*& resume;
    unsigned storageRva;
    const unsigned char* storageBytes;
    size_t storageSize;
    bool controls;
};

#define BUILDING_HOOK(kind, Name) {BuildingType::kind, #kind, profile::kind##_pull, \
    profile::kind##_pull_bytes, sizeof(profile::kind##_pull_bytes), stockroom##Name##Bridge, \
    stockroom##Name##Resume, profile::kind##_storage, profile::kind##_storage_bytes, \
    sizeof(profile::kind##_storage_bytes), false}
BuildingHooks buildings[]{
    BUILDING_HOOK(shop, Shop), BUILDING_HOOK(pub, Pub), BUILDING_HOOK(orphanage, Orphanage),
    BUILDING_HOOK(prison, Prison), BUILDING_HOOK(hotel, Hotel), BUILDING_HOOK(packing, Packing),
};
#undef BUILDING_HOOK

const wchar_t* ui(const wchar_t* english, const wchar_t* russian)
{
    return locale && locale->isRussian() ? russian : english;
}

bool validImage()
{
    if (host->exeSize != profile::image_size) return false;
    const unsigned peOffset = field<unsigned>(host->exeBase, 0x3c);
    return peOffset >= 0x40 && peOffset <= 0x1000 &&
        field<unsigned>(host->exeBase, peOffset) == 0x4550 &&
        field<unsigned>(host->exeBase, peOffset + 8) == profile::timestamp;
}

void addText(wchar_t (&line)[128], unsigned& length, const wchar_t* text)
{
    while (*text && length < 127) line[length++] = *text++;
    line[length] = 0;
}

void addTons(wchar_t (&line)[128], unsigned& length, float value)
{
    const unsigned hundredths = static_cast<unsigned>(value * 100 + 0.5f);
    wchar_t digits[6];
    unsigned place = 3;
    digits[4] = static_cast<wchar_t>(L'0' + (hundredths / 10) % 10);
    digits[5] = static_cast<wchar_t>(L'0' + hundredths % 10);
    digits[3] = *ui(L".", L",");
    unsigned whole = hundredths / 100;
    do {
        digits[--place] = static_cast<wchar_t>(L'0' + whole % 10);
        whole /= 10;
    } while (whole && place);
    while (place < sizeof(digits) / sizeof(*digits) && length < 127) line[length++] = digits[place++];
    line[length] = 0;
}

using StockPrint = void (*)(void*, void*, float, float, unsigned, const wchar_t*, ...);
using DrawStorage = void (*)(void*, void*, const Storage*, float*, float*, int, bool, float, int,
                             int, int, float, float, float, bool, bool);

void drawPullStorage(void* game, void* window, const Storage* storage, float* x, float* y,
                     int mode, bool showCargo, float offset, int resourceId, int options, int index,
                     float width, float fill, float limit, bool showControls, bool warehouse)
{
    auto stockDraw = reinterpret_cast<DrawStorage>(host->exeBase + profile::draw_storage);
    stockDraw(game, window, storage, x, y, mode, showCargo, offset, resourceId, options, index,
              width, fill, limit, showControls, warehouse);
    if (!storage || !window) return;
    const void* building = field<const void*>(window, 0x240);
    if (!hasStockroomControls(building) || !isPullStorage(building, *storage)) return;
    if (drawStockroomEditor(window, building, *storage, *x, *y, static_cast<unsigned>(index))) return;
    const BuildingId id = buildingId(building);
    const BuildingType type = buildingType(building);
    const bool showShopStaff = type == BuildingType::shop && storage->transport != 5;

    // Add to the stock section's vertical cursor so the normal scroll range
    // and clipping also apply to this text.
    wchar_t line[128]{};
    unsigned length = 0;
    if (!showShopStaff) addText(line, length, ui(L"Pull below  ", L"Пополнение ниже  "));
    const unsigned titleLength = length;
    unsigned count = 0;
    for (auto* item = storage->cargo.begin; item != storage->cargo.end; ++item) {
        if (!isCargo(*storage, *item)) continue;
        const auto* entry = resource(item->resource);
        if (!entry || ++count > 3) continue;
        if (length > titleLength) addText(line, length, L"  ·  ");
        const auto* name = resourceLabel(*entry, locale && locale->isRussian());
        wchar_t shortName[16]{};
        unsigned n = 0;
        while (n < 13 && name[n]) {
            shortName[n] = name[n];
            ++n;
        }
        if (name[n]) shortName[n] = L'…';
        addText(line, length, shortName);
        addText(line, length, L" ");
        const int kilograms = effectiveThreshold(id, item->resource);
        if (!kilograms) {
            addText(line, length, ui(L"off", L"выкл."));
        } else if (kilograms == kStockThresholdKg && type == BuildingType::packing) {
            addText(line, length, ui(L"game default", L"порог игры"));
        } else {
            const bool extra = type == BuildingType::shop || type == BuildingType::pub;
            const float threshold = kilograms == kStockThresholdKg ? 0.25f + (extra ? item->extra : 0)
                                                                   : kilograms * 0.001f;
            addTons(line, length, threshold > 0 && threshold < 999 ? threshold : 0.25f);
            addText(line, length, ui(L" t", L" т"));
        }
    }
    if (length == titleLength) return;
    if (count > 3) {
        length = 0;
        addText(line, length, ui(L"See restock thresholds on the toolbar.", L"Пороги пополнения — в меню здания."));
    }
    auto print = field<StockPrint>(host->exeBase, profile::print_left_slot);
    void* font = field<void*>(host->exeBase, profile::small_font);
    if (!print || !font) return;
    void* manager = host->exeBase + profile::font_manager;
    const float scale = field<float>(host->exeBase, profile::ui_scale);
    *y += 5 * scale;
    if (showShopStaff) {
        const bool staffed = field<size_t>(building, 0xbc8) != field<size_t>(building, 0xbc0);
        const auto shoppers = (field<size_t>(building, 0xbe0) - field<size_t>(building, 0xbd8)) / sizeof(void*);
        const bool busy = field<float>(building, 0xddc) <= static_cast<float>(shoppers);
        const wchar_t* status = ui(L"Pull below · when sellers are free", L"Пополнение ниже уровня · при свободных продавцах");
        if (!staffed) {
            status = ui(L"Pull below · waiting for staff", L"Пополнение ниже уровня · нет продавцов");
        } else if (busy) {
            status = ui(L"Pull below · no spare staff capacity", L"Пополнение ниже уровня · продавцы заняты");
        }
        print(manager, font, *x + 4 * scale, *y, 0xff343c39, L"%ls", status);
        *y += 23 * scale;
    }
    print(manager, font, *x + 4 * scale, *y, 0xff343c39, L"%ls", line);
    *y += 25 * scale;
}

int showPull(void*, unsigned, WrsrGuiCall* call)
{
    call->target = reinterpret_cast<void*>(&drawPullStorage);
    return 1;
}

int showWarehouseSpace(void*, unsigned, WrsrGuiCall* call)
{
    // The native call passes the same occupancy figure as the stock meter.
    const double used = __builtin_bit_cast(double, call->stackArguments[3]);
    if (!(used >= 0 && used < 100000)) return 1;
    const double free = used <= 100 ? 100 - used : 0;
    call->stackArguments[1] = reinterpret_cast<size_t>(ui(
        L"Used %.1f%%  ·  Free %.1f%%", L"Занято %.1f%%  ·  Свободно %.1f%%"));
    call->stackArguments[2] = __builtin_bit_cast(unsigned long long, used);
    call->stackArguments[3] = __builtin_bit_cast(unsigned long long, free);
    return 1;
}

const wchar_t* label(void*, unsigned site, int, const wchar_t*)
{
    switch (site) {
        case profile::space_share_label: return ui(L"Space share", L"Доля места");
        case profile::alert_empty_label: return ui(L"Alert if empty", L"Сигнал, если пусто");
        case profile::share_popup_label: return ui(L"Share of storage (%)", L"Доля склада (%)");
        case profile::shop_sellers_label: return ui(L"Too few free sellers", L"Не хватает свободных продавцов");
        case profile::shop_out_of_stock_label: return ui(L"Some products are out of stock", L"Некоторых товаров нет в наличии");
        case profile::shop_alert_label: return ui(L"Alert when a product runs out", L"Сообщать, если товар закончился");
    }
    return nullptr;
}

} // namespace

bool hasStockroomControls(const void* building)
{
    const auto type = buildingType(building);
    for (const auto& hooks : buildings) {
        if (hooks.type == type) return hooks.controls;
    }
    return false;
}

extern "C" int stockroomShouldPull(const Storage* storage, const Cargo* cargo, float batch, float stockCutoff,
                                    const void* building)
{
    const int threshold = isCargo(*storage, *cargo) ? effectiveThreshold(buildingId(building), cargo->resource)
                                                   : kStockThresholdKg;
    return pullAllowed(*storage, *cargo, batch, stockCutoff, threshold);
}

extern "C" __declspec(dllexport) const char TsmPluginTargetVersion[] = "0.4.6";
extern "C" __declspec(dllexport) unsigned TsmPluginApiVersion() { return TSM_API_VERSION; }

extern "C" __declspec(dllexport) int TsmPluginInit(const TsmHost* loader, TsmPluginInfo* info)
{
    host = loader;
    info->name = "Stockroom";
    info->version = "0.3.0";
    return validImage() && initializeThresholds(loader) ? 0 : 1;
}

extern "C" __declspec(dllexport) int TsmPluginStart()
{
    const auto* gui = wrsr_gui_connect(host);
    if (!WRSR_GUI_HAS(gui, hookCall)) {
        host->log("Stockroom  requires Panel Foundry");
        return 1;
    }
    locale = wrsr_gui_connect_locale(host);
    stockroomOrphanageSkip = host->exeBase + profile::orphanage_pull_skip;
    stockroomPrisonSkip = host->exeBase + profile::prison_pull_skip;
    stockroomHotelSkip = host->exeBase + profile::hotel_pull_skip;
    unsigned active = 0;
    for (auto& hooks : buildings) {
        auto* site = host->exeBase + hooks.pullRva;
        hooks.resume = site + hooks.pullSize;
        void* unused = nullptr;
        if (!host->installInlineHook(site, reinterpret_cast<void*>(hooks.bridge), &unused,
                                     hooks.pullBytes, hooks.pullSize, hooks.name)) continue;
        ++active;
        hooks.controls = gui->hookCall(hooks.storageRva, hooks.storageBytes, hooks.storageSize, showPull, nullptr);
        if (!hooks.controls) host->log("Stockroom  storage controls unavailable for %s", hooks.name);
    }
    if (!active) return 1;
    startThresholds(gui);
    if (!startStockroomEditor(host, gui, locale)) host->log("Stockroom  building editor unavailable");

    const bool warehouse = gui->hookCall(profile::warehouse_fill, profile::warehouse_fill_bytes,
                                        sizeof(profile::warehouse_fill_bytes), showWarehouseSpace, nullptr);
    if (!warehouse) host->log("Stockroom  warehouse summary unavailable");
    const unsigned labels[]{profile::space_share_label, profile::alert_empty_label, profile::share_popup_label,
                           profile::shop_sellers_label, profile::shop_out_of_stock_label, profile::shop_alert_label};
    for (unsigned siteRva : labels) {
        gui->hookLabel(siteRva, label, nullptr);
    }
    host->log("Stockroom  restock thresholds active for %u building types", active);
    return 0;
}
