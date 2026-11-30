#include "bindings/c/wrsr_gui_client.h"
#include "mod_metadata.h"
#include "stockroom_profile.h"
#include "storage.h"

extern "C" {
__declspec(dllimport) int CreateDirectoryA(const char*, void*);
__declspec(dllimport) unsigned GetPrivateProfileIntA(const char*, const char*, int, const char*);
__declspec(dllimport) int WritePrivateProfileStringA(const char*, const char*, const char*, const char*);
void stockroomPullBridge();
void* stockroomPullResume;
int _fltused = 0;
}

namespace {
constexpr char kPlugin[] = "stockroom";
constexpr char kSection[] = "passive_pull";
constexpr wchar_t kHelp[] = L"Pull below this level when staff are free. 0 disables passive pulls.";
constexpr wchar_t kHelpRu[] = L"Пополнять ниже порога, если продавцы свободны. 0 отключает.";

struct Setting {
    const char* resource;
    const char* key;
    const wchar_t* name;
    const wchar_t* nameRu;
    const wchar_t* shortName;
    const wchar_t* shortNameRu;
    int kilograms;
};

Setting settings[]{
    {"food", "food_kg", L"Food pull threshold (kg)", L"Пополнение еды (кг)", L"Food", L"Еда", kStockThresholdKg},
    {"clothes", "clothes_kg", L"Clothes pull threshold (kg)", L"Пополнение одежды (кг)", L"Clothes", L"Одежда", kStockThresholdKg},
    {"eletronics", "electronics_kg", L"Electronics pull threshold (kg)", L"Пополнение электроники (кг)", L"Electronics", L"Электроника", kStockThresholdKg},
    {"meat", "meat_kg", L"Meat pull threshold (kg)", L"Пополнение мяса (кг)", L"Meat", L"Мясо", kStockThresholdKg},
};

const TsmHost* host;
const WrsrGuiLocaleApi* locale;
char configDirectory[1024], configFile[1024];
bool active;

int getThreshold(void* user)
{
    auto* setting = static_cast<Setting*>(user);
    return __atomic_load_n(&setting->kilograms, __ATOMIC_RELAXED);
}

Setting* findSetting(const char* resource)
{
    if (resource) {
        for (auto& setting : settings) {
            if (equal(resource, setting.resource)) return &setting;
        }
    }
    return nullptr;
}

bool join(char (&out)[1024], const char* directory, const char* tail)
{
    unsigned length = 0;
    const char* segments[]{directory, tail};
    for (const char* segment : segments) {
        while (*segment && length < sizeof(out) - 1) out[length++] = *segment++;
        if (*segment) return false;
    }
    out[length] = 0;
    return true;
}

int setThreshold(void* user, int kilograms)
{
    auto& setting = *static_cast<Setting*>(user);
    if (!active || kilograms < 0 || kilograms > kMaximumThresholdKg) return 0;
    char digits[8];
    unsigned i = sizeof(digits) - 1;
    digits[i] = '\0';
    for (unsigned remaining = kilograms;;) {
        digits[--i] = static_cast<char>('0' + remaining % 10);
        remaining /= 10;
        if (!remaining) break;
    }
    CreateDirectoryA(configDirectory, nullptr);
    if (!WritePrivateProfileStringA(kSection, setting.key, digits + i, configFile)) return 0;
    __atomic_store_n(&setting.kilograms, kilograms, __ATOMIC_RELAXED);
    return 1;
}

const wchar_t* ui(const wchar_t* english, const wchar_t* russian)
{
    return locale && locale->isRussian() ? russian : english;
}

template<class T>
T field(const void* object, unsigned offset)
{
    return *reinterpret_cast<const T*>(static_cast<const unsigned char*>(object) + offset);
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

void drawShopStorage(void* game, void* window, const Storage* storage, float* x, float* y,
                     int mode, bool showCargo, float offset, int resource, int options, int index,
                     float width, float fill, float limit, bool showControls, bool warehouse)
{
    auto stockDraw = reinterpret_cast<DrawStorage>(host->exeBase + profile::draw_storage);
    stockDraw(game, window, storage, x, y, mode, showCargo, offset, resource, options, index,
              width, fill, limit, showControls, warehouse);
    if (!storage || !window) return;
    const void* building = field<const void*>(window, 0x240);
    if (!building) return;

    // Add to the stock section's vertical cursor so the normal scroll range
    // and clipping also apply to this text.
    wchar_t line[128]{};
    unsigned length = 0;
    if (storage->transport == 5) addText(line, length, ui(L"Pull below  ", L"Пополнение ниже  "));
    const unsigned titleLength = length;
    for (auto* item = storage->cargo.begin; item != storage->cargo.end; ++item) {
        auto* setting = findSetting(item->resource);
        if (!setting) continue;
        if (length > titleLength) addText(line, length, L"  ·  ");
        addText(line, length, ui(setting->shortName, setting->shortNameRu));
        addText(line, length, L" ");
        const int kilograms = getThreshold(setting);
        if (!kilograms) {
            addText(line, length, ui(L"off", L"выкл."));
        } else {
            const float threshold = kilograms == kStockThresholdKg ? 0.25f + item->extra : kilograms * 0.001f;
            addTons(line, length, threshold > 0 && threshold < 999 ? threshold : 0.25f);
            addText(line, length, ui(L" t", L" т"));
        }
    }
    if (length == titleLength) return;
    auto print = field<StockPrint>(host->exeBase, profile::print_left_slot);
    void* font = field<void*>(host->exeBase, profile::small_font);
    if (!print || !font) return;
    void* manager = host->exeBase + profile::font_manager;
    const float scale = field<float>(host->exeBase, profile::ui_scale);
    *y += 5 * scale;
    if (storage->transport != 5) {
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

int showShopPull(void*, unsigned, WrsrGuiCall* call)
{
    call->target = reinterpret_cast<void*>(&drawShopStorage);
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

constexpr wchar_t kDescription[] = L"Set shop pull thresholds and read storage space at a glance.";
constexpr WrsrModMetadata metadata{kPlugin, kDescription, nullptr, nullptr, 0};
WrsrModIntegerSetting controls[sizeof(settings) / sizeof(*settings)];

void registerSettings()
{
    auto* ledger = static_cast<const WrsrModMetadataApi*>(
        host->consume(WRSR_MOD_METADATA_SERVICE, WRSR_MOD_METADATA_VERSION));
    if (!ledger) return;
    if (ledger->size >= offsetof(WrsrModMetadataApi, addInteger) && ledger->describe) ledger->describe(&metadata);
    if (ledger->size >= sizeof(*ledger) && ledger->addRussianText) {
        const WrsrModRussianText strings[]{
            {kPlugin, kDescription, L"Настройка пополнения магазинов и понятные показатели склада."},
            {kPlugin, kHelp, kHelpRu},
        };
        for (const auto& string : strings) ledger->addRussianText(&string);
    }
    if (ledger->size < offsetof(WrsrModMetadataApi, addRussianText) || !ledger->addInteger) return;
    unsigned index = 0;
    for (auto& setting : settings) {
        auto& control = controls[index++];
        control = {kPlugin, setting.key, setting.name, kHelp, 0, kMaximumThresholdKg,
                   250, kStockThresholdKg, 0, getThreshold, setThreshold, &setting};
        ledger->addInteger(&control);
        if (ledger->size >= sizeof(*ledger) && ledger->addRussianText) {
            const WrsrModRussianText translation{kPlugin, setting.name, setting.nameRu};
            ledger->addRussianText(&translation);
        }
    }
}
} // namespace

extern "C" int stockroomShouldPull(const Storage* storage, const Cargo* cargo, float batch, float stock)
{
    auto* setting = findSetting(cargo->resource);
    return pullAllowed(*storage, *cargo, batch, stock, setting ? getThreshold(setting) : kStockThresholdKg);
}

extern "C" __declspec(dllexport) const char TsmPluginTargetVersion[] = "0.4.6";
extern "C" __declspec(dllexport) unsigned TsmPluginApiVersion() { return TSM_API_VERSION; }

extern "C" __declspec(dllexport) int TsmPluginInit(const TsmHost* loader, TsmPluginInfo* info)
{
    host = loader;
    info->name = "Stockroom";
    info->version = "0.1.0";
    if (!validImage() ||
        !join(configDirectory, host->baseDir, "\\user_config") ||
        !join(configFile, configDirectory, "\\stockroom.ini")) return 1;
    for (auto& setting : settings) {
        const unsigned value = GetPrivateProfileIntA(kSection, setting.key, kStockThresholdKg, configFile);
        if (value <= kMaximumThresholdKg) setting.kilograms = static_cast<int>(value);
    }
    return 0;
}

extern "C" __declspec(dllexport) int TsmPluginStart()
{
    const auto* gui = wrsr_gui_connect(host);
    if (!WRSR_GUI_HAS(gui, hookCall)) {
        host->log("Stockroom  requires Panel Foundry");
        return 1;
    }
    locale = wrsr_gui_connect_locale(host);
    auto* site = host->exeBase + profile::pull_check;
    stockroomPullResume = site + sizeof(profile::pull_check_bytes);
    void* unused = nullptr;
    if (!host->installInlineHook(site, reinterpret_cast<void*>(&stockroomPullBridge), &unused,
                                 profile::pull_check_bytes, sizeof(profile::pull_check_bytes), "shop pull threshold")) return 1;
    active = true;
    registerSettings();

    const bool shop = gui->hookCall(profile::shop_storage, profile::shop_storage_bytes,
                                   sizeof(profile::shop_storage_bytes), showShopPull, nullptr);
    const bool warehouse = gui->hookCall(profile::warehouse_fill, profile::warehouse_fill_bytes,
                                        sizeof(profile::warehouse_fill_bytes), showWarehouseSpace, nullptr);
    if (!shop || !warehouse) host->log("Stockroom  native summaries unavailable: shop=%d warehouse=%d", shop, warehouse);
    const unsigned labels[]{profile::space_share_label, profile::alert_empty_label, profile::share_popup_label,
                           profile::shop_sellers_label, profile::shop_out_of_stock_label, profile::shop_alert_label};
    for (unsigned siteRva : labels) {
        gui->hookLabel(siteRva, label, nullptr);
    }
    host->log("Stockroom  shop restock thresholds active");
    return 0;
}
