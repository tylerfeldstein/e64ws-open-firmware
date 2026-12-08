// The discs' stored distance, as the stock keeps it in /db/lockedDdStore.json [firmware] (burr-distance-2.md 3.4,
// the hardware map, "The adjustment's position"): {"ddValue": tenths of a µm, "locked": bool}. The hall counter
// starts at 0 at every boot, so the distance survives a reset only in this file: the stock locks it when a drive
// starts and saves the distance, unlocked, when the drive ends; a store found locked at the start means a drive was
// cut short and where the discs are is not known.
#pragma once

#include <optional>
#include <string>

namespace coffee {

struct DdStore {
    int ddd = 0;  // tenths of a µm
    bool locked = false;
};

// The store at `path`; nullopt when there is none. `error` says why one there does not read.
std::optional<DdStore> read_dd_store(const std::string& path, std::string& error);
// The store written so that a power cut leaves either the old one or the new one: a file beside it, synced, renamed
// over it, and the folder synced. False when any of that failed.
bool write_dd_store(const std::string& path, const DdStore& store);

}  // namespace coffee
