#include "thresholds.h"
#include "gui/wrsr_gui.h"
#include "mod_metadata.h"
#include "stockroom_profile.h"

extern "C" {
__declspec(dllimport) int CreateDirectoryA(const char*, void*);
__declspec(dllimport) unsigned GetPrivateProfileIntA(const char*, const char*, int, const char*);
__declspec(dllimport) int WritePrivateProfileStringA(const char*, const char*, const char*, const char*);
__declspec(dllimport) unsigned long GetModuleFileNameA(void*, char*, unsigned long);
__declspec(dllimport) void* CreateFileA(const char*, unsigned long, unsigned long, void*, unsigned long, unsigned long, void*);
__declspec(dllimport) int ReadFile(void*, void*, unsigned long, unsigned long*, void*);
__declspec(dllimport) int WriteFile(void*, const void*, unsigned long, unsigned long*, void*);
__declspec(dllimport) int CloseHandle(void*);
__declspec(dllimport) int DeleteFileA(const char*);
__declspec(dllimport) int MoveFileExA(const char*, const char*, unsigned long);
__declspec(dllimport) void AcquireSRWLockExclusive(void*);
__declspec(dllimport) void ReleaseSRWLockExclusive(void*);
__declspec(dllimport) void AcquireSRWLockShared(void*);
__declspec(dllimport) void ReleaseSRWLockShared(void*);

void* memset(void* buffer, int value, size_t count)
{
    auto* out = static_cast<volatile unsigned char*>(buffer);
    for (size_t i = 0; i < count; ++i) out[i] = static_cast<unsigned char>(value);
    return buffer;
}
}

namespace stockroom {
namespace {

constexpr char pluginId[] = "stockroom";
constexpr char globalSection[] = "stockroom";
constexpr char resourceSection[] = "passive_pull";
constexpr char sidecar[] = "\\stockroom.bin";
constexpr unsigned resourceStride = 896;
constexpr unsigned maxResources = 512;
constexpr unsigned maxOverrides = 4096;
constexpr unsigned maxPath = 1024;
constexpr unsigned long fileNormal = 0x80;
constexpr unsigned long fileShareRead = 1;
constexpr unsigned long openExisting = 3;
constexpr unsigned long createAlways = 2;
constexpr unsigned long genericRead = 0x80000000;
constexpr unsigned long genericWrite = 0x40000000;
void* const invalidHandle = reinterpret_cast<void*>(-1);

struct Entry {
    BuildingId building;
    char resource[32];
    int kilograms;
    unsigned reserved;
};
struct Header {
    unsigned magic, version, entrySize, count;
};
constexpr unsigned magic = 0x4b435453; // STCK
static_assert(sizeof(BuildingId) == 24 && sizeof(Entry) == 64 && sizeof(Header) == 16);

const TsmHost* host;
const WrsrModMetadataApi* ledger;
const TsmResourceApi* tesmioResources;
using TextureLoad = void* (*)(void*, const char*);
using WorldSave = void (*)(void*, const char*);
TextureLoad stockLoad;
bool persistence;
unsigned generation;
char configDir[maxPath], configFile[maxPath], gameDir[maxPath];
Resource resources[maxResources];
unsigned resourceCount;
int defaultKg = kStockThresholdKg;
void* ruleLock;
Entry overrides[maxOverrides];
unsigned ruleCount;

constexpr wchar_t overview[] = L"Set the default for supported buildings. Use each building's toolbar to override it for individual goods.";
constexpr wchar_t overviewRu[] = L"Общий порог действует во всех поддерживаемых зданиях. Пороги отдельных товаров можно изменить в окне здания.";
constexpr wchar_t defaultName[] = L"Default pull threshold (kg)";
constexpr wchar_t defaultNameRu[] = L"Общий порог пополнения (кг)";
constexpr wchar_t defaultHelp[] = L"Used when no override applies. 0 disables passive pulls, and 250 uses the game's threshold.";
constexpr wchar_t defaultHelpRu[] = L"Для товаров без своего порога. 0 — выкл., 250 — порог игры.";
constexpr wchar_t resourceHelp[] = L"Building pull threshold (kg). -1 uses the global default, 0 disables, and 250 uses the game's threshold.";
constexpr wchar_t resourceHelpRu[] = L"Порог пополнения (кг). -1 — общий порог, 0 — выкл., 250 — порог игры.";

template<size_t N>
bool append(char (&out)[N], const char* value)
{
    unsigned i = 0;
    while (i < N && out[i]) ++i;
    if (i == N) return false;
    while (*value && i + 1 < N) out[i++] = *value++;
    out[i] = 0;
    return !*value;
}

template<size_t N>
void wideLabel(wchar_t (&out)[N], const wchar_t* label, const char* name)
{
    unsigned i = 0;
    if (label && *label) {
        while (*label && i + 1 < N) out[i++] = *label++;
    } else {
        while (*name && i + 1 < N) out[i++] = static_cast<unsigned char>(*name++);
    }
    out[i] = 0;
}

bool validResource(const char* name)
{
    if (!name || !*name) return false;
    for (unsigned i = 0; i < sizeof(Resource::name); ++i) {
        const char ch = name[i];
        if (!ch) return true;
        if (ch <= ' ' || ch == '/' || ch == '\\' || ch == ':' || ch == '=' ||
            ch == '[' || ch == ']' || ch == ';') return false;
    }
    return false;
}

void configKey(char (&key)[48], const char* name)
{
    append(key, equal(name, "eletronics") ? "electronics" : name);
    append(key, "_kg");
}

int readSetting(const char* section, const char* key, int fallback)
{
    const unsigned value = GetPrivateProfileIntA(section, key, fallback, configFile);
    return value <= kMaximumThresholdKg ? static_cast<int>(value) : fallback;
}

bool writeSetting(const char* section, const char* key, int kilograms)
{
    char digits[8];
    unsigned i = sizeof(digits) - 1;
    digits[i] = 0;
    if (kilograms >= 0) {
        for (unsigned remaining = kilograms;;) {
            digits[--i] = static_cast<char>('0' + remaining % 10);
            remaining /= 10;
            if (!remaining) break;
        }
    }
    CreateDirectoryA(configDir, nullptr);
    return WritePrivateProfileStringA(section, key, kilograms < 0 ? nullptr : digits + i, configFile) != 0;
}

int getDefault(void*) { return __atomic_load_n(&defaultKg, __ATOMIC_RELAXED); }

int setDefault(void*, int kilograms)
{
    if (kilograms < 0 || kilograms > kMaximumThresholdKg || !writeSetting(globalSection, "default_kg", kilograms))
        return 0;
    __atomic_store_n(&defaultKg, kilograms, __ATOMIC_RELAXED);
    return 1;
}

int getResource(void* user)
{
    return __atomic_load_n(&static_cast<Resource*>(user)->kilograms, __ATOMIC_RELAXED);
}

int setResource(void* user, int kilograms)
{
    auto& entry = *static_cast<Resource*>(user);
    if (kilograms == inherit + stepKg && getResource(&entry) == inherit) kilograms = stepKg;
    if (kilograms < inherit || kilograms > kMaximumThresholdKg) return 0;
    char key[48]{};
    configKey(key, entry.name);
    if (!writeSetting(resourceSection, key, kilograms)) return 0;
    __atomic_store_n(&entry.kilograms, kilograms, __ATOMIC_RELAXED);
    return 1;
}

void translate(const wchar_t* en, const wchar_t* ru)
{
    if (ledger->size >= sizeof(*ledger) && ledger->addRussianText) {
        const WrsrModRussianText strings{pluginId, en, ru};
        ledger->addRussianText(&strings);
    }
}

void addResource(const char* name, const wchar_t* en, const wchar_t* ru)
{
    const unsigned count = __atomic_load_n(&resourceCount, __ATOMIC_RELAXED);
    if (!validResource(name) || resource(name) || count == maxResources) return;
    auto& entry = resources[count];
    append(entry.name, name);
    wideLabel(entry.english, en, name);
    wideLabel(entry.russian, ru, name);
    char key[48]{};
    configKey(key, name);
    entry.kilograms = readSetting(resourceSection, key, inherit);
    __atomic_store_n(&resourceCount, count + 1, __ATOMIC_RELEASE);
    if (!ledger || ledger->size < offsetof(WrsrModMetadataApi, addRussianText) || !ledger->addInteger) return;
    const WrsrModIntegerSetting setting{pluginId, entry.name, entry.english, resourceHelp,
        inherit, kMaximumThresholdKg, stepKg, inherit, 0, getResource, setResource, &entry};
    if (ledger->addInteger(&setting)) translate(entry.english, entry.russian);
}

bool separator(char ch) { return ch == '/' || ch == '\\'; }

bool pathMatch(const char* path, const char* token)
{
    while (*token) {
        char ch = *path++;
        if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
        if (ch != *token++) return false;
    }
    return true;
}

bool sidecarPath(char (&path)[maxPath], const char* folder)
{
    if (!folder || !*folder) return false;
    const bool absolute = folder[1] == ':' || (separator(folder[0]) && separator(folder[1]));
    if (!absolute) {
        if (!append(path, gameDir) || !append(path, "\\")) return false;
        if (!(pathMatch(folder, "media_soviet") && separator(folder[12])) &&
            !append(path, "media_soviet\\")) return false;
    }
    return append(path, folder) && append(path, sidecar);
}

bool exactRead(void* handle, void* data, unsigned long count)
{
    unsigned long got = 0;
    return ReadFile(handle, data, count, &got, nullptr) && got == count;
}

bool exactWrite(void* handle, const void* data, unsigned long count)
{
    unsigned long sent = 0;
    return WriteFile(handle, data, count, &sent, nullptr) && sent == count;
}

void loadRules(const char* folder)
{
    AcquireSRWLockExclusive(&ruleLock);
    ruleCount = 0;
    __atomic_add_fetch(&generation, 1, __ATOMIC_RELEASE);
    char path[maxPath]{};
    if (sidecarPath(path, folder)) {
        auto* file = CreateFileA(path, genericRead, fileShareRead, nullptr, openExisting, fileNormal, nullptr);
        if (file != invalidHandle) {
            Header header{};
            if (exactRead(file, &header, sizeof(header)) && header.magic == magic && header.version == 1 &&
                header.entrySize == sizeof(Entry) && header.count <= maxOverrides &&
                exactRead(file, overrides, header.count * sizeof(Entry))) {
                for (unsigned i = 0; i < header.count; ++i) {
                    if (overrides[i].building.model && validResource(overrides[i].resource) &&
                        overrides[i].kilograms >= 0 && overrides[i].kilograms <= kMaximumThresholdKg) {
                        overrides[ruleCount++] = overrides[i];
                    }
                }
            }
            CloseHandle(file);
            host->log("Stockroom  loaded %u building overrides", ruleCount);
        }
    }
    ReleaseSRWLockExclusive(&ruleLock);
}

void saveRules(const char* folder)
{
    char path[maxPath]{}, pending[maxPath]{};
    if (!sidecarPath(path, folder) || !append(pending, path) || !append(pending, ".tmp")) return;
    AcquireSRWLockExclusive(&ruleLock);
    auto* file = CreateFileA(pending, genericWrite, 0, nullptr, createAlways, fileNormal, nullptr);
    bool ok = false;
    if (file != invalidHandle) {
        const Header header{magic, 1, sizeof(Entry), ruleCount};
        ok = exactWrite(file, &header, sizeof(header)) && exactWrite(file, overrides, ruleCount * sizeof(Entry));
        if (!CloseHandle(file)) ok = false;
        if (ok) ok = MoveFileExA(pending, path, 0x9) != 0;
        if (!ok) DeleteFileA(pending);
    }
    if (!ok) host->log("Stockroom  could not save overrides to %s", path);
    else if (ruleCount) host->log("Stockroom  saved %u building overrides to %s", ruleCount, path);
    ReleaseSRWLockExclusive(&ruleLock);
}

void* loadTexture(void* renderer, const char* filename)
{
    auto* texture = stockLoad(renderer, filename);
    if (persistence && filename) {
        constexpr char leaf[] = "resourcemap.dds";
        const char* last = filename;
        unsigned length = 0;
        while (length < maxPath - 1 && filename[length]) {
            if (separator(filename[length])) last = filename + length + 1;
            ++length;
        }
        if (last != filename && pathMatch(last, leaf) && !last[sizeof(leaf) - 1]) {
            char folder[maxPath];
            const auto count = static_cast<unsigned>(last - filename - 1);
            for (unsigned i = 0; i < count; ++i) folder[i] = filename[i];
            folder[count] = 0;
            loadRules(folder);
        }
    }
    return texture;
}

void saveWorld(void* game, const char* folder)
{
    const auto stockSave = reinterpret_cast<WorldSave>(host->exeBase + profile::save_world_target);
    stockSave(game, folder);
    if (persistence) saveRules(folder);
}

int routeWorldSave(void*, unsigned, WrsrGuiCall* call)
{
    call->target = reinterpret_cast<void*>(&saveWorld);
    return 1;
}

unsigned findRule(const BuildingId& building, const char* name)
{
    for (unsigned i = 0; i < ruleCount; ++i) {
        if (overrides[i].building == building && equal(overrides[i].resource, name)) return i;
    }
    return ruleCount;
}

} // namespace

bool operator==(const BuildingId& lhs, const BuildingId& rhs)
{
    return lhs.model == rhs.model && lhs.x == rhs.x && lhs.y == rhs.y && lhs.z == rhs.z &&
           lhs.ordinal == rhs.ordinal;
}

BuildingType buildingType(const void* building)
{
    if (!building || field<unsigned char>(building, 0xea8)) return BuildingType::other;
    const auto* definition = field<const void*>(building, 0x318);
    if (!definition) return BuildingType::other;
    const auto type = static_cast<BuildingType>(field<int>(definition, 0x368));
    if (type == BuildingType::packing && field<int>(definition, 0xc58) < 0) return BuildingType::other;
    return type;
}

BuildingId buildingId(const void* building)
{
    if (!building) return {};
    const char* model = field<const char*>(building, 0x318);
    if (!model) return {};
    unsigned long long hash = 14695981039346656037ull;
    for (unsigned i = 0; i < 48 && model[i]; ++i) {
        hash ^= static_cast<unsigned char>(model[i]);
        hash *= 1099511628211ull;
    }
    const auto quantize = [](float value) {
        return static_cast<int>(value * 10 + (value < 0 ? -0.5f : 0.5f));
    };
    return {hash, quantize(field<float>(building, 0x350)), quantize(field<float>(building, 0x354)),
            quantize(field<float>(building, 0x358)), field<unsigned>(building, 0x110)};
}

bool isPullStorage(const void* building, const Storage& storage)
{
    if (buildingType(building) != BuildingType::packing) return true;
    const auto* definition = field<const void*>(building, 0x318);
    const int index = field<int>(definition, 0xc58);
    const auto* first = field<const unsigned char*>(building, 0x970);
    return index >= 0 && first &&
           reinterpret_cast<const unsigned char*>(&storage) == first + index * 0xe0;
}

bool isCargo(const Storage& storage, const Cargo& item)
{
    // Utility networks use separate transfers and units. Freight capacity
    // uses the descriptor multiplier for the storage's transport class.
    return storage.transport < 14 && storage.transport != 7 && storage.transport != 9 &&
           storage.transport != 10 && validResource(item.resource) && fullAmount(storage, item) > 0;
}

const Resource* resource(const char* name)
{
    if (!name) return nullptr;
    const unsigned count = __atomic_load_n(&resourceCount, __ATOMIC_ACQUIRE);
    for (unsigned i = 0; i < count; ++i) {
        if (equal(resources[i].name, name)) return &resources[i];
    }
    return nullptr;
}

const wchar_t* resourceLabel(const Resource& entry, bool russian)
{
    return russian ? entry.russian : entry.english;
}

int globalThreshold(const char* name)
{
    const auto* entry = resource(name);
    const int value = entry ? __atomic_load_n(&entry->kilograms, __ATOMIC_RELAXED) : inherit;
    return value != inherit ? value : getDefault(nullptr);
}

int localThreshold(const BuildingId& building, const char* name)
{
    if (!building.model || !name) return inherit;
    AcquireSRWLockShared(&ruleLock);
    const unsigned index = findRule(building, name);
    const int value = index < ruleCount ? overrides[index].kilograms : inherit;
    ReleaseSRWLockShared(&ruleLock);
    return value;
}

int effectiveThreshold(const BuildingId& building, const char* name)
{
    const int local = localThreshold(building, name);
    return local == inherit ? globalThreshold(name) : local;
}

bool setLocalThreshold(const BuildingId& building, const char* name, int kilograms)
{
    if (!building.model || !validResource(name) || kilograms < inherit || kilograms > kMaximumThresholdKg)
        return false;
    AcquireSRWLockExclusive(&ruleLock);
    const unsigned index = findRule(building, name);
    bool ok = true;
    if (kilograms == inherit) {
        if (index < ruleCount) overrides[index] = overrides[--ruleCount];
    } else if (index < ruleCount) {
        overrides[index].kilograms = kilograms;
    } else if (ruleCount < maxOverrides) {
        auto& entry = overrides[ruleCount++];
        entry = {};
        entry.building = building;
        append(entry.resource, name);
        entry.kilograms = kilograms;
    } else {
        ok = false;
    }
    ReleaseSRWLockExclusive(&ruleLock);
    return ok;
}

bool initializeThresholds(const TsmHost* loader)
{
    host = loader;
    if (!append(configDir, host->baseDir) || !append(configDir, "\\user_config") ||
        !append(configFile, configDir) || !append(configFile, "\\stockroom.ini")) return false;
    const unsigned length = GetModuleFileNameA(nullptr, gameDir, sizeof(gameDir));
    if (!length || length >= sizeof(gameDir)) return false;
    unsigned end = length;
    while (end && !separator(gameDir[end - 1])) --end;
    if (!end) return false;
    gameDir[end - 1] = 0;
    defaultKg = readSetting(globalSection, "default_kg", kStockThresholdKg);
    return true;
}

void startThresholds(const WrsrGuiApi* gui)
{
    ledger = static_cast<const WrsrModMetadataApi*>(host->consume(WRSR_MOD_METADATA_SERVICE, WRSR_MOD_METADATA_VERSION));
    tesmioResources = static_cast<const TsmResourceApi*>(host->consume(TSM_SERVICE_RESOURCES, TSM_RESOURCES_VERSION));
    if (ledger && ledger->size >= offsetof(WrsrModMetadataApi, addInteger)) {
        const WrsrModMetadata metadata{pluginId, overview, nullptr, nullptr, 0};
        ledger->describe(&metadata);
        translate(overview, overviewRu);
        translate(defaultName, defaultNameRu);
        translate(defaultHelp, defaultHelpRu);
        translate(resourceHelp, resourceHelpRu);
        if (ledger->size >= offsetof(WrsrModMetadataApi, addRussianText) && ledger->addInteger) {
            const WrsrModIntegerSetting setting{pluginId, "default_kg", defaultName, defaultHelp,
                0, kMaximumThresholdKg, stepKg, kStockThresholdKg, 0, getDefault, setDefault, nullptr};
            ledger->addInteger(&setting);
        }
    }
    // Keep the shop staples at the top of the generated list.
    const char* common[]{"food", "clothes", "eletronics", "meat"};
    for (const char* name : common) {
        for (const auto& entry : profile::stock_resources) {
            if (equal(name, entry.name)) addResource(entry.name, entry.en, entry.ru);
        }
    }
    for (const auto& entry : profile::stock_resources) addResource(entry.name, entry.en, entry.ru);
    if (tesmioResources) {
        const int count = tesmioResources->count();
        for (int i = 0; i < count; ++i) addResource(tesmioResources->name(i), nullptr, nullptr);
    }
    void* original = nullptr;
    if (gui->hookCall(profile::world_save, profile::world_save_bytes, sizeof(profile::world_save_bytes),
                      routeWorldSave, nullptr)) {
        if (host->patchIat(host->exeModule, "C3DDLL64.dll",
                "?CreateManagedTexture@C3D_MIDDLEPOINT@@QEAAPEAVC3DAPI_TEXTURE@@PEBD@Z",
                reinterpret_cast<void*>(&loadTexture), &original, "Stockroom world load")) {
            stockLoad = reinterpret_cast<TextureLoad>(original);
            persistence = true;
        }
    }
    host->log("Stockroom  %u startup resources; per-save building overrides %s", resourceCount,
              persistence ? "enabled" : "unavailable");
}

void refreshResources()
{
    static const char *lastBegin, *lastEnd;
    static unsigned lastGeneration;
    const auto* begin = field<const char*>(host->exeBase, profile::resource_vector);
    const auto* end = field<const char*>(host->exeBase, profile::resource_vector + 8);
    const auto period = worldGeneration();
    if (begin == lastBegin && end == lastEnd && period == lastGeneration) return;
    const auto length = reinterpret_cast<size_t>(end) - reinterpret_cast<size_t>(begin);
    if (!begin || !length || length % resourceStride || length / resourceStride > maxResources ||
        !host->readablePtr(begin, length)) return;
    lastBegin = begin;
    lastEnd = end;
    lastGeneration = period;
    for (auto* item = begin; item != end; item += resourceStride) addResource(item, nullptr, nullptr);
}

bool saveSupported() { return persistence; }
unsigned worldGeneration() { return __atomic_load_n(&generation, __ATOMIC_ACQUIRE); }

} // namespace stockroom
