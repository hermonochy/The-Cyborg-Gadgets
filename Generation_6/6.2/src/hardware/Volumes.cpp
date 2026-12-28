#include "Volumes.h"

#include <LittleFS.h>
#include <SD_MMC.h>

#include "../config/Board.h"
#include "../core/Log.h"
#include "../core/Memory.h"

namespace cyborg {

namespace {

constexpr uint8_t maximumOpenFiles = 10;
constexpr const char* partitionLabel = "storage";
constexpr size_t sectorBytes = 512;

}  // namespace

bool SdCard::mount() {
  if (mounted) return true;
  SD_MMC.setPins(board::sdClock, board::sdCommand, board::sdData);
  mounted = SD_MMC.begin(mountPoint, true, false, SDMMC_FREQ_DEFAULT, maximumOpenFiles) && SD_MMC.cardType() != CARD_NONE;
  if (mounted) logInfo("sd", "%s card, %llu MB", typeName(), SD_MMC.cardSize() / (1024 * 1024));
  return mounted;
}

void SdCard::unmount() {
  if (!mounted) return;
  SD_MMC.end();
  mounted = false;
}

bool SdCard::probe() {
  if (!mounted) return false;
  const auto sector = allocateFast<uint8_t>(sectorBytes);
  return sector && SD_MMC.readRAW(sector.get(), 0);
}

VolumeSpace SdCard::space() const {
  if (!mounted) return {};
  return {SD_MMC.totalBytes(), SD_MMC.usedBytes()};
}

const char* SdCard::typeName() const {
  switch (SD_MMC.cardType()) {
    case CARD_MMC:
      return "MMC";
    case CARD_SD:
      return "SDSC";
    case CARD_SDHC:
      return "SDHC/SDXC";
    default:
      return "unknown";
  }
}

bool InternalFlash::mount() {
  mounted = LittleFS.begin(true, mountPoint, maximumOpenFiles, partitionLabel);
  if (!mounted) logError("flash", "storage partition did not mount; is partitions.csv in use?");
  return mounted;
}

bool InternalFlash::format() { return LittleFS.format(); }

VolumeSpace InternalFlash::space() const {
  if (!mounted) return {};
  return {LittleFS.totalBytes(), LittleFS.usedBytes()};
}

}  // namespace cyborg
