#pragma once

#include <stddef.h>

struct Cargo {
    const char* resource;
    float amount, extra;
};

struct CargoList {
    const Cargo* begin;
    const Cargo* end;
    const Cargo* capacity;
};

struct Storage {
    CargoList cargo, shares;
    unsigned char reserved[0x8c - 2 * sizeof(CargoList)];
    float capacity;
    unsigned transport;
};

static_assert(sizeof(Cargo) == 16 && offsetof(Storage, capacity) == 0x8c);

constexpr int kStockThresholdKg = 250;
constexpr int kMaximumThresholdKg = 25000;

inline bool equal(const char* lhs, const char* rhs)
{
    while (*lhs && *lhs == *rhs) {
        ++lhs;
        ++rhs;
    }
    return *lhs == *rhs;
}

inline float fullAmount(const Storage& storage, const Cargo& cargo)
{
    // The resource descriptor holds one density multiplier per transport class.
    if (!cargo.resource || storage.transport > 20) return 0;
    const float density = *reinterpret_cast<const float*>(cargo.resource + 0xcc + 32 * storage.transport);
    return storage.capacity * density;
}

inline float resourceLimit(const Storage& storage, const Cargo& cargo)
{
    const float full = fullAmount(storage, cargo);
    for (auto* share = storage.shares.begin; share != storage.shares.end; ++share) {
        if (share->resource == cargo.resource && share->extra > 0) return full * share->amount;
    }
    return full;
}

inline bool pullAllowed(const Storage& storage, const Cargo& cargo, float batch, float stock, int thresholdKg)
{
    if (thresholdKg == kStockThresholdKg) return cargo.amount < stock + cargo.extra;
    if (thresholdKg == 0 || !(cargo.amount < thresholdKg * 0.001f) ||
        !(batch > 0 && cargo.amount + batch <= resourceLimit(storage, cargo))) return false;

    // Cargo shares physical space even when each product has its own limit.
    float space = batch / fullAmount(storage, cargo);
    for (auto* item = storage.cargo.begin; item != storage.cargo.end; ++item) {
        if (item->amount == 0) continue;
        const float full = fullAmount(storage, *item);
        if (!(full > 0 && item->amount >= 0)) return false;
        space += item->amount / full;
    }
    return space <= 1;
}
