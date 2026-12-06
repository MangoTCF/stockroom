# Stockroom

[Читать по-русски](README.ru.md)

Stockroom is a TesmioLoader plugin for Workers & Resources: Soviet Republic.
Set how much cargo shops, pubs, hotels, orphanages, prisons and container
packing facilities keep in local storage through factory connections.
Storage panels explain the capacity share controls, and warehouse panels
show free space beside the used percentage.

## Set a restock threshold

Open **Mods → Stockroom → Settings** in The Republic Ledger. Set the default
in kilograms, then set any resource that needs a different threshold.
`-1` follows the default, `0` disables the pull, and `250` uses the game's
threshold for that building and resource. These preferences apply across
republics.

Open a supported building and click **restock settings** on its toolbar (or open the **Stockroom** tab directly in [Republic UI](https://steamcommunity.com/sharedfiles/filedetails/?id=3851990205)).
Use **…** to reach it when the toolbar spans multiple pages. The editor
lists the goods eligible for restocking, with each row
marked as inherited or local. **Use default** clears an override for an
individual good. Changes apply immediately. Save the game to persist them.
Keep `stockroom.bin` beside the game files if you move a save to a new folder.

The order is **building override → resource default → global default**. An
override follows the saved building's model, location and ordinal, so buildings
can share a display name. Existing shop overrides load from the same
`stockroom.bin`. Moving or rebuilding a building can change its identity.

The same settings can go in `tesmioloader/user_config/stockroom.ini`.

```ini
[passive_pull]
food_kg=3000
clothes_kg=1000
electronics_kg=1000
meat_kg=250

[stockroom]
default_kg=500
```

Stockroom extracts the stock resource catalogue from the executable and
adds resources announced by TesmioLoader before the first map opens. It
adds further entries from the game's live catalogue as they become available.
Thresholds apply to batches pulled into local cargo storage. Factory recipes
that consume inputs directly from a connected warehouse, container unpacking,
vehicle deliveries and utility networks follow their native rules.

Buildings consider a pull when stock drops below the threshold. The game
still decides when staff can restock, which connections supply the cargo and
how big each batch is. A custom threshold allows a pull only when a batch
fits within the storage capacity and per-product share. A batch can take
stock above the threshold.

English and Russian labels are included for the stock goods. Modded goods
use their resource identifier when a translated label is unavailable.

## Build and install

Requires the 64-bit Steam game 1.2.0.9, TesmioLoader 0.4.6 and Panel Foundry 0.4.4. The
Republic Ledger 0.4.2 provides the global settings UI. The building editor
and INI also work with Panel Foundry alone.

Subscribe to Stockroom and its dependencies, then enable them in TesmioLauncher. [Stockroom](https://steamcommunity.com/sharedfiles/filedetails/?id=3848820615) · [Panel Foundry](https://steamcommunity.com/sharedfiles/filedetails/?id=3848398706) · [TesmioLoader](https://steamcommunity.com/sharedfiles/filedetails/?id=3773169177) · [The Republic Ledger](https://steamcommunity.com/sharedfiles/filedetails/?id=3848399620)

Put a Panel Foundry checkout next to Stockroom or set `PANEL_FOUNDRY_DIR`.
The build requires Python 3, Capstone, pefile, Clang and LLVM.

```sh
./build.sh /path/to/SovietRepublic
c++ -std=c++17 -Wall -Wextra -Werror test_storage.cpp -o build/test-storage
./build/test-storage
```

Install `build/stockroom.dll` in the game's `tesmioloader/plugins/` and enable
`stockroom` in TesmioLauncher. Restart the game to load or disable the plugin.
Removing it restores the stock thresholds for subsequent pulls. Stock already
transferred remains in the building.

`extract_profile.py` checks the executable and generates the exact bytes for
the native hooks. A new executable requires reviewing the restock bridges,
storage layout and UI call signatures. `mod_metadata.h` is the public metadata
interface from The Republic Ledger.

Licensed under [GPL-3.0](LICENSE).
