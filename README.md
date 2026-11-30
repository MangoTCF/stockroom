# Stockroom

Stockroom is a TesmioLoader plugin for Workers & Resources: Soviet Republic.
It shows when shops pull supplies through direct factory connections. Storage
panels explain the capacity share controls, and warehouse panels show free
space beside the used percentage.

## Set a shop buffer

Open **Mods → Stockroom → Settings** in The Republic Ledger. Set the pull
thresholds for food, clothes, electronics and meat in kilograms. Edits apply
to all shops right away and persist across launches. The stock value is
250 kg per product. Use 0 to turn off passive pulls for that product.

The same settings can go in `tesmioloader/user_config/stockroom.ini`.

```ini
[passive_pull]
food_kg=3000
clothes_kg=1000
electronics_kg=1000
meat_kg=250
```

Shops consider a pull when stock drops below the threshold. They still use
the game's factory connection, source lookup and batch sizes. A busy shop
still needs a chance for staff to restock, and a batch needs room under the
shop's existing storage capacity and per-product share. The threshold can be
crossed by one batch.

English and Russian labels are included. Threshold settings are shared across
republics on the same local TesmioLoader installation.

## Build and install

Requires Steam game 1.2.0.9, TesmioLoader 0.4.6 and Panel Foundry. The Republic
Ledger is optional and provides the in-game settings.

```sh
PANEL_FOUNDRY_DIR=/path/to/panel-foundry ./build.sh /path/to/SovietRepublic
c++ -std=c++17 -Wall -Wextra -Werror test_storage.cpp -o build/test-storage
./build/test-storage
```

Install `build/stockroom.dll` in the game's `tesmioloader/plugins/` and enable
`stockroom` in TesmioLauncher. Restart the game to load or disable the plugin.
Removing it restores the stock thresholds for subsequent pulls. Stock already
transferred remains in the shop.

`extract_profile.py` checks the executable and generates the exact bytes for
the native hooks. A new executable requires reviewing the shop restock bridge,
storage layout and UI call signatures. `mod_metadata.h` is the public metadata
interface from The Republic Ledger.

Licensed under [GPL-3.0](LICENSE).
