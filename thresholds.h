#pragma once

#include "storage.h"
#include "vendor/tesmio_api.h"

struct WrsrGuiApi;

namespace stockroom {

constexpr int inherit = -1;
constexpr int stepKg = 250;

enum class BuildingType {
    other, shop = 3, pub = 0x17, packing = 0x2c, hotel = 0x32, orphanage = 0x4a, prison = 0x4c,
};

struct BuildingId {
    unsigned long long model;
    int x, y, z;
    unsigned ordinal;
};

struct Resource {
    char name[32];
    wchar_t english[80], russian[80];
    int kilograms;
};

template<class T>
T field(const void* object, unsigned offset)
{
    return *reinterpret_cast<const T*>(static_cast<const unsigned char*>(object) + offset);
}

bool operator==(const BuildingId&, const BuildingId&);
BuildingId buildingId(const void* building);
BuildingType buildingType(const void* building);
bool isPullStorage(const void* building, const Storage&);
bool isCargo(const Storage&, const Cargo&);
const Resource* resource(const char* name);
const wchar_t* resourceLabel(const Resource&, bool russian);
int globalThreshold(const char* name);
int localThreshold(const BuildingId&, const char* name);
int effectiveThreshold(const BuildingId&, const char* name);
bool setLocalThreshold(const BuildingId&, const char* name, int kilograms);
bool initializeThresholds(const TsmHost*);
void startThresholds(const WrsrGuiApi*);
void refreshResources();
bool saveSupported();
unsigned worldGeneration();

} // namespace stockroom
