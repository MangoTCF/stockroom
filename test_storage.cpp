#include "storage.h"

#include <cassert>

namespace {
struct Resource {
    char name[0xcc];
    float coveredDensity;
};
} // namespace

int main()
{
    Resource food{"food", 0.5f};
    Resource clothes{"clothes", 0.25f};
    Cargo goods[]{{food.name, 1.0f, 0}, {clothes.name, 0.5f, 0}};
    Cargo shares[]{{food.name, 0.4f, 1}, {clothes.name, 0.6f, 1}};
    Storage storage{{goods, goods + 2, goods + 2}, {shares, shares + 2, shares + 2}, {}, 10, 0};
    auto& stock = goods[0];

    assert(!pullAllowed(storage, stock, 0.1f, 0.25f, 250));
    stock.extra = 1.0f;
    assert(pullAllowed(storage, stock, 0.1f, 1.25f, 250));
    assert(!pullAllowed(storage, stock, 0.1f, 0.25f, 250));
    assert(!pullAllowed(storage, stock, 0.1f, 0.25f, 0));
    assert(!pullAllowed(storage, stock, 0.1f, 0.25f, 1000));
    assert(pullAllowed(storage, stock, 0.1f, 0.25f, 1500));

    stock.amount = 1.9f;
    assert(!pullAllowed(storage, stock, 0.2f, 0.25f, 4000));
    shares[0].extra = 0;
    assert(pullAllowed(storage, stock, 0.2f, 0.25f, 4000));
    goods[1].amount = 1.5f;
    assert(!pullAllowed(storage, stock, 0.2f, 0.25f, 4000));
}
