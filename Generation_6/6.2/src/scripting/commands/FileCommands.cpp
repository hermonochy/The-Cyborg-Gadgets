#include <algorithm>

#include "../../services/DirectoryListing.h"
#include "../../ui/Dialogs.h"
#include "../ScriptSession.h"

namespace cyborg {

namespace {

constexpr size_t largestRead = 1024 * 1024;

void check(FileError error, const std::string& path) {
  if (error != FileError::None) throw ScriptError{ScriptOsError, paths::name(path) + ": " + describe(error)};
}

void changed(ScriptSession& session) { session.system.events.post({EventType::FilesChanged}); }

void perform(CommandCall& call, FileAction action) {
  ScriptSession& session = call.session;
  const std::string from = session.pathOf(call.text(0), action != FileAction::Copy), to = session.pathOf(call.text(1), true);
  FileError error = FileError::None;
  bool exists = false;
  session.onFiles([&] {
    exists = session.system.files.exists(to);
    if (exists) return;
    // The service works with folders as targets, so a new name takes a second step.
    FileProgress progress;
    if (paths::parent(from) != paths::parent(to)) {
      error = session.system.files.perform(action, {from}, paths::parent(to), progress, nullptr);
      const std::string arrived = paths::join(paths::parent(to), paths::name(from));
      if (error == FileError::None && arrived != to) error = session.system.files.rename(arrived, paths::name(to));
    } else if (action == FileAction::Move) {
      error = session.system.files.rename(from, paths::name(to));
    } else {
      LargeVector<char> content;
      error = session.system.files.read(from, content, 8 * 1024 * 1024);
      if (error == FileError::None) error = session.system.files.replaceContent(to, content.data(), content.size());
    }
  });
  if (exists) throw ScriptError{ScriptOsError, paths::name(to) + " exists already"};
  check(error, from);
  changed(session);
}

void write(CommandCall& call, bool appends) {
  ScriptSession& session = call.session;
  const std::string path = session.pathOf(call.text(0), true);
  if (scriptTypeOf(call.value(1)) != ScriptText && scriptTypeOf(call.value(1)) != ScriptBytes) throw ScriptError{ScriptTypeError, "content must be text or bytes"};
  size_t length = 0;
  const char* data = scriptText(call.value(1), &length);
  FileError error = FileError::None;
  session.onFiles([&] {
    LargeVector<char> before;
    if (session.system.files.isLeased(path)) {
      error = FileError::InUse;
      return;
    }
    if (appends && session.system.files.exists(path)) error = session.system.files.read(path, before, 8 * 1024 * 1024);
    if (error != FileError::None) return;
    error = session.system.files.replaceContent(path, [&](OpenFile& file) { return (before.empty() || file.write(before.data(), before.size())) && (length == 0 || file.write(data, length)); });
  });
  check(error, path);
  changed(session);
}

const CommandRegistration files({"files", "Files and folders. Paths without a leading / start at the folder of the script. The Scripts folder is free to use; for others the script has to ask. Python's own open() works too.", true, {
    {"list", "path=\".\"", "The names in a folder. Folders end with /.", [](CommandCall& call) {
       const std::string path = call.session.pathOf(call.text(0, "."), false);
       DirectoryListing listing;
       FileError error = FileError::None;
       std::vector<std::string> names;
       call.session.onFiles([&] {
         error = call.session.system.files.list(path, listing);
         for (size_t index = 0; error == FileError::None && index < listing.size(); ++index) {
           FileInfo info;
           const std::string name = listing.nameOf(index);
           names.push_back(call.session.system.files.info(paths::join(path, name), info) == FileError::None && info.isFolder ? name + "/" : name);
         }
       });
       check(error, path);
       std::sort(names.begin(), names.end());
       const ScriptValue list = CommandCall::checked(scriptNewList());
       for (const std::string& name : names) scriptAppend(list, CommandCall::checked(scriptNewText(name.data(), name.size())));
       call.give(list);
     }},
    {"exists", "path", "Whether there is a file or folder.", [](CommandCall& call) { call.give(call.session.kindOfPath(call.session.pathOf(call.text(0), false)) != 0); }},
    {"info", "path", "A dictionary with name, size, is_folder and modified (Unix time).", [](CommandCall& call) {
       const std::string path = call.session.pathOf(call.text(0), false);
       FileInfo info;
       FileError error = FileError::None;
       call.session.onFiles([&] { error = call.session.system.files.info(path, info); });
       check(error, path);
       const std::string name = paths::name(path);
       const ScriptValue result = CommandCall::checked(scriptNewDictionary());
       scriptPut(result, "name", CommandCall::checked(scriptNewText(name.data(), name.size())));
       scriptPut(result, "size", CommandCall::checked(scriptNewInteger(static_cast<long long>(info.size))));
       scriptPut(result, "is_folder", CommandCall::checked(scriptNewBool(info.isFolder)));
       scriptPut(result, "modified", CommandCall::checked(scriptNewInteger(info.modifiedUtc)));
       call.give(result);
     }},
    {"read", "path, binary=False", "The whole content as text, or as bytes. Up to 1 MB; use open() for more.", [](CommandCall& call) {
       const std::string path = call.session.pathOf(call.text(0), false);
       LargeVector<char> content;
       FileError error = FileError::None;
       call.session.onFiles([&] { error = call.session.system.files.read(path, content, largestRead); });
       check(error, path);
       call.give(call.flag(1) ? scriptNewBytes(content.data(), content.size()) : scriptNewText(content.data(), content.size()));
     }},
    {"write", "path, content", "Replaces a file. The old content stays until the new one is complete.", [](CommandCall& call) { write(call, false); }},
    {"append", "path, content", "Adds to the end of a file.", [](CommandCall& call) { write(call, true); }},
    {"make_folder", "path", "Creates a folder.", [](CommandCall& call) {
       const std::string path = call.session.pathOf(call.text(0), true);
       FileError error = FileError::None;
       call.session.onFiles([&] { error = call.session.system.files.createFolder(paths::parent(path), paths::name(path)); });
       check(error, path);
       changed(call.session);
     }},
    {"rename", "path, name", "Gives a file or folder another name in the same folder.", [](CommandCall& call) {
       const std::string path = call.session.pathOf(call.text(0), true), name = call.text(1);
       FileError error = paths::validateName(name);
       if (error == FileError::None) call.session.onFiles([&] { error = call.session.system.files.rename(path, name); });
       check(error, path);
       changed(call.session);
     }},
    {"move", "source, target", "Moves a file to another path.", [](CommandCall& call) { perform(call, FileAction::Move); }},
    {"copy", "source, target", "Copies a file to another path.", [](CommandCall& call) { perform(call, FileAction::Copy); }},
    {"delete", "path", "Deletes a file. For a folder that is not empty the user is asked first.", [](CommandCall& call) {
       ScriptSession& session = call.session;
       const std::string path = session.pathOf(call.text(0), true);
       FolderTotals totals;
       FileInfo info;
       FileError error = FileError::None;
       session.onFiles([&] {
         error = session.system.files.info(path, info);
         if (error == FileError::None && info.isFolder) session.system.files.totals(path, totals);
       });
       check(error, path);
       if (info.isFolder && totals.files + totals.folders > 0) {
         const auto isSure = session.waitFor<bool>([&](std::shared_ptr<bool> result, std::function<void()> done) {
           session.whileVisible([&](ScriptStage&) {
             session.hasQuestion = true;
             ui::dialogs::ChooseOptions options;
             options.text = "The script wants to delete this folder with " + counted(totals.files, "file", "files") + " in it.";
             ui::dialogs::choose("Delete " + paths::name(path) + "?", {{icons::trash, "Delete everything in it", [result, done] {
                                                                           *result = true;
                                                                           done();
                                                                         }, true},
                                                                         {icons::close, "Keep it", done}},
                                 options);
             ui::dialogs::onDismissal(done);
           });
         });
         session.hasQuestion = false;
         if (!*isSure) throw ScriptError{ScriptOsError, "the user kept the folder"};
       }
       session.onFiles([&] {
         FileProgress progress;
         error = session.system.files.perform(FileAction::Delete, {path}, "", progress, nullptr);
       });
       check(error, path);
       changed(session);
     }},
    {"space", "path=\".\"", "Free and total bytes of the storage a path is on, as (free, total).", [](CommandCall& call) {
       const std::string path = call.session.pathOf(call.text(0, "."), false);
       VolumeSpace space;
       call.session.onFiles([&] { space = call.session.system.files.spaceOf(path); });
       const ScriptValue parts[] = {CommandCall::checked(scriptNewInteger(static_cast<long long>(space.totalBytes - space.usedBytes))), CommandCall::checked(scriptNewInteger(static_cast<long long>(space.totalBytes)))};
       call.give(scriptNewTuple(2, parts));
     }},
    {"folder", "", "The folder of the script.", [](CommandCall& call) { call.give(call.session.folder()); }},
}});

}  // namespace

}  // namespace cyborg
