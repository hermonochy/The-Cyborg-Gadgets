#include <algorithm>
#include <map>
#include <random>

#include "../Bench.h"
#include "../../src/storage/Paths.h"
#include "../../src/storage/SafeReplace.h"

using namespace cyborg;

namespace {

struct Ready : Bench {
  Ready() : gadget(*this) { EQUAL(gadget.pair(), Status::Ok); }
  Gadget gadget;
  ServerClient& server = gadget.server;
};

std::string sorted(std::vector<std::string> names) {
  std::sort(names.begin(), names.end());
  std::string all;
  for (const std::string& name : names) all += name + "|";
  return all;
}

std::string namesIn(ServerClient& server, const std::string& path) {
  std::vector<RemoteEntry> entries;
  EQUAL(server.listDirectory(path, entries), Status::Ok);
  std::vector<std::string> names;
  for (const RemoteEntry& entry : entries) names.push_back(entry.name + (entry.isFolder ? "/" : ""));
  return sorted(std::move(names));
}

}  // namespace

TEST(everyFileOperationDoesWhatItSays) {
  Ready bench;
  ServerClient& server = bench.server;
  EQUAL(server.makeDirectory("/a/b/c"), Status::NotFound);
  EQUAL(server.makeDirectory("/a/b/c", true), Status::Ok);
  EQUAL(server.makeDirectory("/a/b/c", true), Status::Ok);
  EQUAL(server.makeDirectory("/a"), Status::AlreadyExists);
  EQUAL(server.createFile("/a/empty.txt"), Status::Ok);
  EQUAL(server.createFile("/a/empty.txt"), Status::AlreadyExists);
  EQUAL(server.writeFile("/a/note.txt", "one"), Status::Ok);
  EQUAL(server.writeFile("/a/note.txt", "two"), Status::AlreadyExists);
  EQUAL(bench.contents("/a/note.txt"), std::string("one"));
  EQUAL(server.writeFile("/a/note.txt", "two", overwrite), Status::Ok);
  EQUAL(bench.contents("/a/note.txt"), std::string("two"));
  EQUAL(server.appendFile("/a/note.txt", " three"), Status::Ok);
  EQUAL(server.appendFile("/a/new.txt", "begun"), Status::Ok);
  EQUAL(server.appendFile("/missing/new.txt", "x"), Status::NotFound);
  std::string text;
  EQUAL(server.readFile("/a/note.txt", text), Status::Ok);
  EQUAL(text, std::string("two three"));
  char part[8] = {};
  size_t got = 0;
  EQUAL(server.readFile("/a/note.txt", 4, part, 3, got), Status::Ok);
  CHECK(std::string(part, got) == "thr");
  EQUAL(server.readFile("/a/note.txt", 100, part, 3, got), Status::Ok);
  EQUAL(got, 0u);

  RemoteEntry entry;
  EQUAL(server.stat("/a/note.txt", entry), Status::Ok);
  CHECK(!entry.isFolder && entry.size == 9 && entry.name == "note.txt");
  EQUAL(server.stat("/", entry), Status::Ok);
  CHECK(entry.isFolder);
  EQUAL(server.stat("/a/nothing", entry), Status::NotFound);
  CHECK(server.exists("/a/b") && server.exists("/A/NOTE.TXT") && !server.exists("/a/nothing") && !server.exists("/b/c"));

  EQUAL(server.rename("/a/note.txt", "Notes.txt"), Status::Ok);
  EQUAL(server.rename("/a/Notes.txt", "new.txt"), Status::AlreadyExists);
  EQUAL(server.rename("/a/Notes.txt", "x/y"), Status::InvalidPath);
  EQUAL(server.rename("/a/Notes.txt", "NOTES.txt"), Status::Ok);  // Only its case.
  EQUAL(server.move("/a/NOTES.txt", "/a/b/moved.txt"), Status::Ok);
  EQUAL(server.move("/a/new.txt", "/a/b/moved.txt"), Status::AlreadyExists);
  EQUAL(server.move("/a/new.txt", "/a/b/moved.txt", overwrite), Status::Ok);
  EQUAL(bench.contents("/a/b/moved.txt"), std::string("begun"));
  EQUAL(server.move("/a", "/a/b/a"), Status::InvalidPath);
  EQUAL(server.move("/a/b", "/b"), Status::Ok);
  EQUAL(server.move("/nothing", "/c"), Status::NotFound);
  EQUAL(namesIn(server, "/"), std::string("CYBORG.SYS/|a/|b/|"));

  EQUAL(server.copy("/b/moved.txt", "/a/copy.txt"), Status::Ok);
  EQUAL(server.copy("/b/moved.txt", "/a/copy.txt"), Status::AlreadyExists);
  EQUAL(server.copy("/b", "/a/b2"), Status::Ok);
  EQUAL(bench.contents("/a/b2/moved.txt"), std::string("begun"));
  CHECK(server.exists("/a/b2/c"));
  EQUAL(server.copy("/a", "/a/inside"), Status::InvalidPath);

  EQUAL(server.deleteFile("/a"), Status::IsADirectory);
  EQUAL(server.deleteFile("/a/nothing"), Status::NotFound);
  EQUAL(server.deleteFile("/a/empty.txt"), Status::Ok);
  EQUAL(server.removeDirectory("/a"), Status::NotEmpty);
  EQUAL(server.removeDirectory("/a/copy.txt"), Status::NotADirectory);
  EQUAL(server.removeDirectory("/a", true), Status::Ok);
  EQUAL(server.removeDirectory("/", true), Status::PermissionDenied);
  EQUAL(namesIn(server, "/"), std::string("CYBORG.SYS/|b/|"));

  RemoteSpace space;
  EQUAL(server.getSpace(space), Status::Ok);
  CHECK(space.state == link::StorageState::Ready && space.free < space.total);
  EQUAL(server.listDirectory("/b/moved.txt", [](const RemoteEntry&) { return true; }), Status::NotADirectory);
  EQUAL(server.listDirectory("/nothing", [](const RemoteEntry&) { return true; }), Status::NotFound);
  EQUAL(bench.damage(), std::string());
}

TEST(pathsCannotReachWhatIsNotTheirs) {
  Ready bench;
  ServerClient& server = bench.server;
  EQUAL(server.writeFile("/x.bin", pattern(5000)), Status::Ok);  // The system folder exists from here on.
  EQUAL(namesIn(server, "/"), std::string("CYBORG.SYS/|x.bin|"));  // The owner may look.
  bench.app->gadgets.openWindow(60);
  Gadget other(bench, 2);
  EQUAL(other.pair(), Status::Ok);
  EQUAL(namesIn(other.server, "/"), std::string("x.bin|"));
  for (const char* path : {"/CYBORG.SYS", "/cyborg.sys/PARTIAL", "/Cyborg.Sys/x", "/a/../CYBORG.SYS/x", "//CYBORG.SYS//x", "/./CYBORG.SYS", "/CYBORG.SYS./x", "/CYBORG.SYS /x"}) {
    RemoteEntry entry;
    const Status looked = other.server.stat(path, entry);
    CHECK(looked == Status::PermissionDenied || looked == Status::InvalidPath);
    const Status written = other.server.writeFile(path, "x");
    CHECK(written == Status::PermissionDenied || written == Status::InvalidPath);
    CHECK(server.writeFile(path, "x", overwrite) != Status::Ok);  // Not even the owner changes it.
    CHECK(server.move("/x.bin", path, overwrite) != Status::Ok);
    CHECK(server.copy("/x.bin", path, overwrite) != Status::Ok);
    CHECK(server.removeDirectory(path, true) != Status::Ok);
  }
  for (const char* path : {"", "x", "x/y", "/a/../..", "/..", "/a\\b", "/a:b", "/a*", "/a?", "/a\"b", "/a<b", "/a|b", "/a\nb", "/a\x01", "/a.", "/a ", "/\xFF\xFE", "/\xC3"}) {
    EQUAL(server.writeFile(path, "x"), Status::InvalidPath);
  }
  EQUAL(server.writeFile("/" + std::string(256, 'n'), "x"), Status::TooLarge);
  EQUAL(server.writeFile("/" + std::string(200, 'n'), "x"), Status::Ok);
  EQUAL(server.writeFile("/Größe – 日本語 🙂.txt", "x"), Status::Ok);
  CHECK(server.exists("/Größe – 日本語 🙂.txt"));
  EQUAL(server.writeFile("/a//b.txt", "x"), Status::InvalidPath);
  EQUAL(server.writeFile("/b.txt/c", "x"), Status::NotFound);
  EQUAL(server.writeFile("/x.bin/c", "x"), Status::NotADirectory);
  // The second name that FAT gives to long ones would get around the locks.
  EQUAL(server.makeDirectory("/A long folder name"), Status::Ok);
  EQUAL(server.writeFile("/A long folder name/and a file.txt", "x"), Status::Ok);
  CHECK(bench.isThere("/ALONGF~1/ANDAFI~1.TXT"));
  EQUAL(server.deleteFile("/ALONGF~1/ANDAFI~1.TXT"), Status::InvalidPath);
  EQUAL(server.writeFile("/A long folder name/ANDAFI~1.TXT", "y", overwrite), Status::InvalidPath);
  EQUAL(server.writeFile("/alongf~1/new.txt", "y"), Status::InvalidPath);
  EQUAL(server.writeFile("/mine~1.txt", "x"), Status::Ok);
  EQUAL(server.writeFile("/MINE~1.txt", "y", overwrite), Status::Ok);
}

TEST(largeFilesArriveWhole) {
  Ready bench;
  ServerClient& server = bench.server;
  for (const size_t length : {size_t{0}, size_t{1}, size_t{1851}, size_t{1852}, size_t{1853}, size_t{2048}, size_t{4096}, size_t{100'001}, size_t{1'500'000}}) {
    const std::string text = pattern(length, static_cast<uint32_t>(length));
    EQUAL(server.writeFile("/big.bin", text, overwrite), Status::Ok);
    CHECK(bench.contents("/big.bin") == text);
    std::string got;
    EQUAL(server.download("/big.bin", [&](const uint8_t* data, size_t size) { return got.append(reinterpret_cast<const char*>(data), size), true; }), Status::Ok);
    CHECK(got == text);
  }
  std::array<uint8_t, 32> digest;
  EQUAL(server.sha256("/big.bin", digest), Status::Ok);
  uint32_t crc = 0, size = 0;
  EQUAL(server.checksum("/big.bin", crc, &size), Status::Ok);
  const std::string text = pattern(1'500'000, 1'500'000);
  EQUAL(crc, link::crc32(text.data(), text.size()));
  EQUAL(size, 1'500'000u);

  // Anywhere in the middle, without loading the rest.
  RemoteFile file;
  EQUAL(server.open("/big.bin", link::OpenMode::Read, file), Status::Ok);
  std::mt19937 random(3);
  for (int turn = 0; turn < 60; ++turn) {
    const uint32_t offset = random() % 1'500'000;
    std::string part(random() % 5000, '\0');
    CHECK(file.seek(offset));
    part.resize(file.read(part.data(), part.size()));
    CHECK(part == text.substr(offset, part.size()));
  }
  CHECK(!file.seek(1'500'001));
  EQUAL(file.close(), Status::Ok);
  EQUAL(server.appendFile("/big.bin", text.substr(0, 10'000)), Status::Ok);
  CHECK(bench.contents("/big.bin") == text + text.substr(0, 10'000));
  EQUAL(bench.damage(), std::string());
}

TEST(everyFrameSizeWorks) {
  for (const size_t mtu : {23, 48, 185, 247, 255, 256, 257, 517}) {
    Bench bench;
    Gadget gadget(bench);
    gadget.link.mtu = mtu;
    EQUAL(gadget.pair(), Status::Ok);
    const std::string text = pattern(9'000, static_cast<uint32_t>(mtu));
    EQUAL(gadget.server.writeFile("/f", text), Status::Ok);
    std::string got;
    EQUAL(gadget.server.readFile("/f", got), Status::Ok);
    CHECK(got == text);
  }
}

TEST(anUploadGoesOnWhereItStopped) {
  Ready bench;
  const std::string text = pattern(300'000);
  uint64_t taken = 0;
  const auto source = [&](uint32_t offset, uint8_t* buffer, size_t room) {
    const size_t part = std::min(room, text.size() - offset);
    std::copy_n(text.data() + offset, part, buffer);
    taken += part;
    return part;
  };
  // The gadget itself is gone, and later there is a new one with the same keys.
  bench.gadget.link.framesUntilLoss = 500;
  ConnectOptions noReconnect;
  noReconnect.reconnects = false;
  noReconnect.gadgetName = "Tester";
  EQUAL(bench.server.connect(noReconnect), Status::Ok);
  EQUAL(bench.server.upload("/up.bin", 300'000, source, {}, nullptr, 42), Status::LinkLost);
  CHECK(!bench.isThere("/up.bin"));
  bench.run(1000);
  bench.gadget.link.framesUntilLoss = -1;
  bench.gadget.link.frames = 0;
  EQUAL(bench.gadget.connect(), Status::Ok);
  EQUAL(bench.server.upload("/up.bin", 300'000, source, {}, nullptr, 42), Status::Ok);
  CHECK(bench.contents("/up.bin") == text);
  CHECK(bench.gadget.link.frames < 420);  // Not everything again: 300,000 bytes are about 600 frames.
  // With another mark it is another file.
  bench.gadget.link.framesUntilLoss = 300;
  EQUAL(bench.server.connect(noReconnect), Status::Ok);
  EQUAL(bench.server.upload("/up2.bin", 300'000, source, {}, nullptr, 1), Status::LinkLost);
  bench.run(1000);
  bench.gadget.link.framesUntilLoss = -1;
  EQUAL(bench.gadget.connect(), Status::Ok);
  bench.gadget.link.frames = 0;
  EQUAL(bench.server.upload("/up2.bin", 300'000, source, {}, nullptr, 2), Status::Ok);
  CHECK(bench.gadget.link.frames > 600);
  // What is left over goes after a week. The clock has to be right for that.
  EQUAL(bench.server.setTime(host::trueUtcUs()), Status::Ok);
  EQUAL(bench.damage(), std::string());
}

TEST(aDownloadNoticesThatTheFileHasChanged) {
  Ready bench;
  EQUAL(bench.server.writeFile("/f", pattern(100'000)), Status::Ok);
  size_t received = 0;
  const Status status = bench.server.download("/f", [&](const uint8_t*, size_t length) {
    received += length;
    if (received == 50'176) {
      bench.gadget.link.disconnect();
      bench.run(500);
      bench.put("/f", pattern(90'000, 9));
    }
    return true;
  });
  EQUAL(status, Status::TransferInterrupted);
}

TEST(filesInUseAreLeftAlone) {
  Ready bench;
  bench.app->gadgets.openWindow(60);
  Gadget other(bench, 2);
  EQUAL(other.pair(), Status::Ok);
  EQUAL(bench.server.makeDirectory("/d"), Status::Ok);
  EQUAL(bench.server.writeFile("/d/f", pattern(10'000)), Status::Ok);
  RemoteFile file, second;
  EQUAL(bench.server.open("/d/f", link::OpenMode::Read, file), Status::Ok);
  EQUAL(other.server.open("/D/F", link::OpenMode::Read, second), Status::Ok);  // Two may read.
  EQUAL(second.close(), Status::Ok);
  EQUAL(other.server.deleteFile("/d/f"), Status::InUse);
  EQUAL(other.server.writeFile("/D/F", "x", overwrite), Status::InUse);
  EQUAL(other.server.appendFile("/d/F", "x"), Status::InUse);
  EQUAL(other.server.rename("/d", "e"), Status::InUse);
  EQUAL(other.server.removeDirectory("/d", true), Status::InUse);
  EQUAL(other.server.open("/d/f", link::OpenMode::Write, second, overwrite), Status::InUse);
  EQUAL(file.close(), Status::Ok);
  EQUAL(bench.server.open("/d/g", link::OpenMode::Write, file), Status::Ok);
  EQUAL(other.server.writeFile("/d/g", "x"), Status::InUse);
  file.write("abc", 3);
  EQUAL(other.server.removeDirectory("/d", true), Status::InUse);
  CHECK(!other.server.exists("/d/g"));  // Not before it is complete.
  EQUAL(file.close(), Status::Ok);
  EQUAL(other.server.removeDirectory("/d", true), Status::Ok);
  // A gadget that leaves lets go of its files.
  EQUAL(bench.server.writeFile("/f", pattern(10'000)), Status::Ok);
  EQUAL(bench.server.open("/f", link::OpenMode::Read, file), Status::Ok);
  EQUAL(other.server.deleteFile("/f"), Status::InUse);
  bench.gadget.link.disconnect();
  bench.run(500);
  EQUAL(other.server.deleteFile("/f"), Status::Ok);
  char byte;
  EQUAL(file.read(&byte, 1), 0u);
  EQUAL(file.close(), Status::LinkLost);
}

TEST(tooManyOpenFilesAreRefused) {
  Ready bench;
  std::array<RemoteFile, 12> files;
  int opened = 0;
  Status status = Status::Ok;
  for (RemoteFile& file : files) {
    status = bench.server.open("/n" + std::to_string(opened), link::OpenMode::Write, file);
    if (status != Status::Ok) break;
    ++opened;
  }
  EQUAL(status, Status::Busy);
  CHECK(opened >= 3);
  files[0].abandon();
  EQUAL(bench.server.open("/again", link::OpenMode::Write, files[0]), Status::Ok);
}

TEST(aFullCardSaysSo) {
  Ready bench;
  RemoteSpace space;
  EQUAL(bench.server.getSpace(space), Status::Ok);
  RemoteFile file;
  EQUAL(bench.server.open("/huge", link::OpenMode::Write, file, {}, static_cast<uint32_t>(space.free)), Status::StorageFull);
  CHECK(!bench.server.lastError().empty());
  CHECK(!bench.isThere("/huge"));
}

TEST(aMissingOrBrokenCardStopsNobody) {
  Ready bench;
  EQUAL(bench.server.writeFile("/f", "x"), Status::Ok);
  host::card.isPresent = false;
  bench.run(6'000);
  std::string text;
  ServerReport report;
  EQUAL(bench.server.readFile("/f", text), Status::StorageUnavailable);
  EQUAL(bench.server.getReport(report), Status::Ok);
  CHECK(report.storage == link::StorageState::Missing);
  host::card.isPresent = true;
  bench.run(31'000);  // It keeps looking.
  EQUAL(bench.server.readFile("/f", text), Status::Ok);

  host::card.failsWriting = true;
  CHECK(bench.server.writeFile("/g", pattern(20'000)) != Status::Ok);
  host::card.failsWriting = false;
  bench.run(31'000);
  EQUAL(bench.server.writeFile("/g", pattern(20'000), overwrite), Status::Ok);
  host::card.failsReading = true;
  const Status failed = bench.server.readFile("/g", text, 100'000);
  CHECK(failed == Status::StorageError || failed == Status::StorageUnavailable);
  host::card.failsReading = false;
  bench.run(31'000);
  EQUAL(bench.server.readFile("/g", text, 100'000), Status::Ok);

  // A card without a file system is never formatted.
  for (uint32_t sector = 0; sector < 100; ++sector) host::card.sectors.erase(sector);
  const uint64_t writes = host::card.writes;
  bench.cutPower();
  EQUAL(bench.gadget.connect(), Status::Ok);
  EQUAL(bench.server.readFile("/g", text, 100'000), Status::StorageUnavailable);
  bench.run(60'000);
  EQUAL(host::card.writes, writes);
}

TEST(longFoldersComeInPages) {
  Ready bench;
  std::vector<std::string> expected;
  EQUAL(bench.server.makeDirectory("/many"), Status::Ok);
  for (int number = 0; number < 150; ++number) {
    expected.push_back("A file with quite a long name, number " + std::to_string(number) + ".txt");
    EQUAL(bench.server.createFile("/many/" + expected.back()), Status::Ok);
  }
  EQUAL(namesIn(bench.server, "/many"), sorted(expected));
  // Also when somebody else looks around at the same time.
  bench.app->gadgets.openWindow(60);
  Gadget other(bench, 2);
  EQUAL(other.pair(), Status::Ok);
  std::vector<std::string> seen;
  EQUAL(bench.server.listDirectory("/many", [&](const RemoteEntry& entry) {
    seen.push_back(entry.name);
    if (seen.size() % 20 == 0) EQUAL(namesIn(other.server, "/many"), sorted(expected));
    return true;
  }), Status::Ok);
  EQUAL(sorted(seen), sorted(expected));
}

TEST(longWorkReportsAndCanBeStopped) {
  Ready bench;
  EQUAL(bench.server.writeFile("/f", pattern(3'000'000)), Status::Ok);
  int reports = 0;
  uint64_t last = 0;
  EQUAL(bench.server.copy("/f", "/g", {}, [&](uint64_t done, uint64_t total) {
    ++reports;
    CHECK(done >= last && total == 3'000'000);
    last = done;
  }), Status::Ok);
  CHECK(reports >= 1);
  EQUAL(bench.server.copy("/f", "/h", {}, [&](uint64_t, uint64_t) { bench.server.cancelTransfer(); }), Status::Cancelled);
  bench.run(500);
  CHECK(!bench.isThere("/h"));
  // Others are served in between.
  bench.app->gadgets.openWindow(60);
  Gadget other(bench, 2);
  EQUAL(other.pair(), Status::Ok);
  uint64_t longest = 0;
  EQUAL(bench.server.copy("/f", "/i", {}, [&](uint64_t, uint64_t) {
    const uint64_t before = host::nowUs();
    CHECK(other.server.exists("/f"));
    longest = std::max(longest, host::nowUs() - before);
  }), Status::Ok);
  CHECK(longest < 100'000);
  CHECK(bench.contents("/i") == pattern(3'000'000));
  EQUAL(bench.damage(), std::string());
}

// ---- Power cuts ----

namespace {

// Cuts the power at the first write, then at the second, and so on until the whole thing gets through.
void atEveryWrite(const std::function<void(Bench&)>& prepare, const std::function<void(Bench&)>& change, const std::function<void(Bench&, bool)>& examine) {
  Bench bench;
  prepare(bench);
  bench.app->volume.unmount();
  const host::Card start = host::card;
  bool isThrough = false;
  int cuts = 0;
  for (int64_t writes = 0; !isThrough; ++writes) {
    host::card = start;
    bench.cutPower();
    host::card.writesUntilPowerCut = writes;
    bench.app->volume.prepare();
    change(bench);
    isThrough = !host::card.hasNoPower;
    cuts += !isThrough;
    bench.cutPower();
    EQUAL(bench.app->volume.prepare(), Status::Ok);
    EQUAL(bench.damage(), std::string());
    examine(bench, isThrough);
    if (checksFailed > 20) return;
  }
  CHECK(cuts > 3);
}

}  // namespace

TEST(aPowerCutNeverCostsBothFiles) {
  const std::string old = pattern(9'000, 1), fresh = pattern(13'000, 2);
  int oldSeen = 0, newSeen = 0;
  atEveryWrite(
      [&](Bench& bench) {
        bench.put("/dir/target.bin", old);
        bench.put("/other/source.bin", fresh);
        bench.put("/dir/neighbour.bin", old);
      },
      [&](Bench& bench) { SafeReplace(bench.app->volume).move("/other/source.bin", "/dir/target.bin"); },
      [&](Bench& bench, bool isThrough) {
        const std::string target = bench.contents("/dir/target.bin"), source = bench.contents("/other/source.bin");
        const bool isOld = target == old && source == fresh, isNew = target == fresh && source == "(missing)";
        CHECK(isOld || isNew);
        CHECK(!isThrough || isNew);
        oldSeen += isOld;
        newSeen += isNew;
        CHECK(bench.contents("/dir/neighbour.bin") == old);
      });
  CHECK(oldSeen > 0 && newSeen > 1);
}

TEST(aPowerCutNeverLosesAMovedFile) {
  const std::string text = pattern(20'000);
  atEveryWrite([&](Bench& bench) { bench.put("/a/f.bin", text), bench.put("/b/x", "x"); },
               [&](Bench& bench) { SafeReplace(bench.app->volume).move("/a/f.bin", "/b/f.bin"); },
               [&](Bench& bench, bool isThrough) {
                 const bool isAtOld = bench.contents("/a/f.bin") == text, isAtNew = bench.contents("/b/f.bin") == text;
                 CHECK(isAtOld != isAtNew);
                 CHECK(!isThrough || isAtNew);
               });
}

TEST(aPowerCutDuringRecoveryChangesNothing) {
  const std::string old = pattern(9'000, 1), fresh = pattern(13'000, 2);
  Bench bench;
  bench.put("/t.bin", old);
  bench.put("/s.bin", fresh);
  bench.app->volume.unmount();
  const host::Card start = host::card;
  for (int64_t first = 0; first < 40; ++first) {
    for (int64_t second = 0; second < 12; ++second) {
      host::card = start;
      bench.cutPower();
      host::card.writesUntilPowerCut = first;
      bench.app->volume.prepare();
      SafeReplace(bench.app->volume).move("/s.bin", "/t.bin");
      if (!host::card.hasNoPower) return;
      bench.cutPower();
      bench.app->volume.unmount();
      host::card.writesUntilPowerCut = second;
      bench.app->volume.mount();
      bench.cutPower();
      EQUAL(bench.app->volume.prepare(), Status::Ok);
      const std::string target = bench.contents("/t.bin"), source = bench.contents("/s.bin");
      CHECK((target == old && source == fresh) || (target == fresh && source == "(missing)"));
      EQUAL(bench.damage(), std::string());
      if (checksFailed > 20) return;
    }
  }
}

TEST(aPowerCutDuringAnUploadKeepsTheOldFile) {
  const std::string old = pattern(30'000, 1), fresh = pattern(50'000, 2);
  Bench bench;
  Gadget gadget(bench);
  EQUAL(gadget.pair(), Status::Ok);
  EQUAL(gadget.server.writeFile("/f", old), Status::Ok);
  for (int64_t writes = 0;; writes += writes < 100 ? 7 : 3) {
    const int boots = bench.boots;
    EQUAL(gadget.server.writeFile("/f", old, overwrite), Status::Ok);
    host::card.writesUntilPowerCut = writes;
    const Status status = gadget.server.writeFile("/f", fresh, overwrite);
    const bool wasCut = bench.boots > boots;
    if (!wasCut) host::card.writesUntilPowerCut = -1;
    // The library connects again by itself and goes on after the server is back.
    EQUAL(status, Status::Ok);
    CHECK(bench.contents("/f") == fresh);
    EQUAL(bench.damage(), std::string());
    if (!wasCut || checksFailed > 20) break;
  }
  host::card.writesUntilPowerCut = -1;
}

// ---- Anything, in any order ----

TEST(randomWorkMatchesAModel) {
  Ready bench;
  ServerClient& server = bench.server;
  std::map<std::string, std::string> model;  // Folders end with a slash.
  std::mt19937 random(11);
  const auto pick = [&](int count) { return static_cast<int>(random() % static_cast<unsigned>(count)); };
  const auto name = [&] {
    std::string path;
    for (int depth = pick(3); depth >= 0; --depth) path += "/" + std::string(1, static_cast<char>('a' + pick(3))) + (pick(4) == 0 ? " long name" : "");
    return path;
  };
  const auto isFolder = [&](const std::string& path) { return path.empty() || model.count(path + "/"); };
  const auto isFile = [&](const std::string& path) { return model.count(path) != 0; };
  const auto parent = [](const std::string& path) { return path.substr(0, path.rfind('/')); };
  for (int turn = 0; turn < 2'500; ++turn) {
    const std::string path = name(), to = name();
    const std::string text = pattern(static_cast<size_t>(pick(3) == 0 ? pick(9'000) : pick(300)), random());
    Status status = Status::Ok;
    switch (pick(9)) {
      case 0:
      case 1:
        status = server.writeFile(path, text, overwrite);
        EQUAL(status == Status::Ok, isFolder(parent(path)) && !isFolder(path));
        if (status == Status::Ok) model[path] = text;
        break;
      case 2:
        status = server.makeDirectory(path);
        EQUAL(status == Status::Ok, isFolder(parent(path)) && !isFolder(path) && !isFile(path));
        if (status == Status::Ok) model[path + "/"] = "";
        break;
      case 3:
        status = server.deleteFile(path);
        EQUAL(status == Status::Ok, isFile(path));
        model.erase(path);
        break;
      case 4: {
        status = server.move(path, to, overwrite);
        const bool isInside = (to + "/").rfind(path + "/", 0) == 0;
        const bool canFile = isFile(path) && isFolder(parent(to)) && !isFolder(to), canFolder = !isFile(path) && isFolder(path) && !isInside && isFolder(parent(to)) && !isFolder(to) && !isFile(to);
        if (path != to) EQUAL(status == Status::Ok, canFile || canFolder);
        if (path == to || status != Status::Ok) break;
        if (canFile) {
          model[to] = model[path];
          model.erase(path);
        } else {
          std::map<std::string, std::string> moved;
          for (auto item = model.begin(); item != model.end();) {
            if (item->first.rfind(path + "/", 0) == 0) {
              moved[to + item->first.substr(path.size())] = item->second;
              item = model.erase(item);
            } else {
              ++item;
            }
          }
          model.merge(moved);
        }
        break;
      }
      case 5:
        status = server.appendFile(path, text);
        EQUAL(status == Status::Ok, isFolder(parent(path)) && !isFolder(path));
        if (status == Status::Ok) model[path] += text;
        break;
      case 6: {
        if (pick(4) != 0) break;
        status = server.removeDirectory(path, true);
        EQUAL(status == Status::Ok, isFolder(path));
        std::erase_if(model, [&](const auto& item) { return item.first.rfind(path + "/", 0) == 0; });
        break;
      }
      case 7: {
        const bool isInside = (to + "/").rfind(path + "/", 0) == 0;
        status = server.copy(path, to);
        EQUAL(status == Status::Ok, (isFile(path) || isFolder(path)) && !isInside && isFolder(parent(to)) && !isFolder(to) && !isFile(to));
        if (status != Status::Ok) break;
        std::map<std::string, std::string> copied;
        if (isFile(path)) copied[to] = model[path];
        for (const auto& [from, contents] : model) {
          if (from.rfind(path + "/", 0) == 0) copied[to + from.substr(path.size())] = contents;
        }
        model.merge(copied);
        break;
      }
      default: {
        std::string got;
        status = server.readFile(path, got, 1'000'000);
        EQUAL(status == Status::Ok, isFile(path));
        if (status == Status::Ok) CHECK(got == model[path]);
      }
    }
    if (checksFailed > 20) return;
    if (turn % 500 == 499) {
      EQUAL(bench.damage(), std::string());
      for (const auto& [item, contents] : model) {
        if (item.back() != '/') CHECK(bench.contents(item) == contents);
      }
    }
  }
  CHECK(!model.empty());
}
