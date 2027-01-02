#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "../host/MailServer.h"
#include "../../src/services/PrivacyLevel.h"
#include "../../src/ui/Clipboard.h"
#include "../unit/Check.h"
#include "Robot.h"

using namespace cyborg;

namespace {

std::shared_ptr<host::MailBox> box;

void connect() {
  robot::start();
  host::state().networks = {{"Cafe", -52, WifiSecurity::Open, 6}};
  host::state().wifiPassword = "";
  robot::system().wifi.setEnabled(true);
  robot::system().wifi.connect("Cafe", "");
  CHECK(robot::waitFor([] { return robot::system().wifi.isConnected(); }));
}

void disconnect() {
  robot::system().wifi.setEnabled(false);
  robot::waitFor([] { return !robot::system().wifi.isConnected(); });
}

bool settle() {
  robot::run(100);
  const bool isDone = robot::waitFor([] { return !robot::findText("Loading") && !robot::system().fileJobs.isBusy(); }, 3000);
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  robot::run(400);
  return isDone;
}

std::string textOf(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  std::stringstream content;
  content << stream.rdbuf();
  return content.str();
}

const char* letter = "From: Grace Hopper <grace@navy.example>\nTo: Ada <ada@posteo.de>, Bob <bob@example.com>\nSubject: The nanosecond wire\nDate: Wed, 30 Dec 2026 10:15:00 +0100\nMessage-ID: <wire@navy.example>\n";

void fillMailbox() {
  box = host::startMailService();
  for (int count = 1; count <= 30; ++count) {
    box->add("INBOX", "From: List <list@example.org>\nTo: ada@posteo.de\nSubject: Digest " + std::to_string(count) + "\nDate: Mon, 28 Dec 2026 08:00:00 +0000\n", "News " + std::to_string(count) + "\n", true);
  }
  // One with a picture that wants to be fetched, and a link that lies.
  const std::string html = "<html><body><h2>Your parcel</h2><p>Dear customer, it could not be delivered.</p><p><a href=\"https://evil.example/login?id=3&utm_source=mail\">www.post.example</a></p>"
                           "<img src=\"https://track.example/p.gif?ada\"></body></html>\n";
  host::StoredMail& parcel = box->add("INBOX", "From: \"Post\" <no-reply@evil.example>\nTo: ada@posteo.de\nSubject: Parcel\nDate: Tue, 29 Dec 2026 12:00:00 +0000\nContent-Type: text/html; charset=utf-8\n", html);
  parcel.structure = "(\"TEXT\" \"HTML\" (\"CHARSET\" \"utf-8\") NIL NIL \"8BIT\" " + std::to_string(html.size() + 1) + " 1 NIL NIL NIL NIL)";
  // One with a file.
  const std::string text = "Dear Ada,\r\n\r\nhere is the wire, as long as light travels in a nanosecond.\r\n\r\nGrace\r\n", file = mail::encodeBase64("Length: 11.8 inches\n") + "\r\n";
  host::StoredMail& wire = box->add("INBOX", std::string(letter) + "Content-Type: multipart/mixed; boundary=b\n", "");
  wire.sections = {{"1", text}, {"2", file}};
  wire.structure = "((\"TEXT\" \"PLAIN\" (\"CHARSET\" \"utf-8\") NIL NIL \"7BIT\" " + std::to_string(text.size()) + " 5 NIL NIL NIL NIL)(\"TEXT\" \"PLAIN\" (\"NAME\" \"wire.txt\") NIL NIL \"BASE64\" " + std::to_string(file.size()) +
                   " 1 NIL (\"ATTACHMENT\" (\"FILENAME\" \"wire.txt\")) NIL NIL) \"MIXED\" (\"BOUNDARY\" \"b\") NIL NIL NIL)";
  wire.raw += "--b\r\nContent-Type: text/plain; charset=utf-8\r\n\r\n" + text + "\r\n--b\r\nContent-Type: text/plain; name=wire.txt\r\nContent-Transfer-Encoding: base64\r\nContent-Disposition: attachment; filename=wire.txt\r\n\r\n" + file +
              "\r\n--b--\r\n";
}

// Signs in without the pages, for tests of other things.
void signIn() {
  connect();
  fillMailbox();
  if (robot::system().mail.hasAccount()) return;
  MailAccount account;
  account.owner = {"Ada Lovelace", "ada@posteo.de"};
  account.userName = "ada@posteo.de";
  account.imapHost = account.smtpHost = "posteo.de";
  std::string problem = "none";
  robot::system().mail.setUp(account, "correct horse", [&](const std::string& found) { problem = found; });
  CHECK(robot::waitFor([&] { return problem != "none"; }));
  EQUAL(problem, "");
}

void signOut() {
  robot::home();
  robot::system().mail.removeAccount();
  robot::run(300);
  disconnect();
  host::state().secureServer = nullptr;
}

}  // namespace

TEST(mailAccountIsSetUp) {
  connect();
  fillMailbox();
  robot::open("mail");
  CHECK(robot::sees("Your private mail"));
  robot::screenshot("mail-welcome");
  robot::tapText("Set up");
  robot::tapText("Mail service");
  robot::screenshot("mail-services");
  CHECK(robot::tapText("Posteo, Germany, paid"));
  robot::tapText("Your address");
  robot::typeText("ada@tuta.com");
  robot::pressKeypad(icons::enter);
  robot::run(300);
  CHECK(robot::sees("This does not work"));
  robot::back();
  robot::tapText("Your address");
  robot::typeText("ada@posteo.de");
  robot::pressKeypad(icons::enter);
  robot::tapText("Password");
  robot::typeText("wrong");
  robot::pressKeypad(icons::enter);
  robot::run(300);
  CHECK(!robot::sees("wrong"));
  robot::screenshot("mail-setup");
  robot::tapText("Sign in");
  CHECK(robot::waitFor([] { return robot::sees("That did not work"); }));
  robot::screenshot("mail-refused");
  CHECK(!robot::system().mail.hasAccount());
  robot::back();
  robot::tapText("Password");
  robot::typeText("correct horse");
  robot::pressKeypad(icons::enter);
  robot::tapText("Sign in");
  CHECK(robot::waitFor([] { return robot::sees("Grace Hopper"); }));
  settle();
  robot::screenshot("mail-inbox");
  CHECK(robot::sees("Inbox (2)") && robot::sees("The nanosecond wire") && robot::sees("Post"));
  // No file on the watch holds any of it, and none the password.
  for (const auto& entry : std::filesystem::recursive_directory_iterator("/flash")) {
    if (!entry.is_regular_file()) continue;
    const std::string content = textOf(entry.path());
    CHECK(content.find("Grace") == std::string::npos && content.find("correct horse") == std::string::npos);
  }
  signOut();
}

TEST(mailIsReadAnsweredAndForwarded) {
  signIn();
  robot::open("mail");
  CHECK(robot::waitFor([] { return robot::sees("Grace Hopper"); }));
  robot::tapText("Grace Hopper");
  CHECK(robot::waitFor([] { return robot::sees("as long as light travels"); }));
  settle();
  robot::screenshot("mail-message");
  CHECK(robot::sees("grace@navy.example") && robot::sees("wire.txt"));
  {
    std::lock_guard guard(box->lock);
    CHECK(box->folders["INBOX"].messages.back().flags.count("\\Seen") == 1);
  }
  EQUAL(robot::system().mail.unread(), 1u);

  // The attachment.
  robot::tapText("wire.txt");
  robot::run(300);
  robot::tapText("Save", 1);  // Not "Save and open".
  CHECK(robot::waitFor([] { return std::filesystem::exists("/sdcard/Downloads/wire.txt"); }));
  settle();
  EQUAL(textOf("/sdcard/Downloads/wire.txt"), "Length: 11.8 inches\n");

  // An answer.
  robot::tapText(icons::undo);
  robot::run(300);
  CHECK(robot::sees("Re: The nano") && robot::sees("Grace Hopper"));
  robot::tapText("wrote:");
  robot::run(300);
  robot::typeText("thank you");
  robot::screenshot("mail-text");
  robot::tapText(icons::check);
  robot::run(300);
  robot::screenshot("mail-write");
  robot::tapText("Send");
  CHECK(robot::waitFor([] {
    std::lock_guard guard(box->lock);
    return box->folders["Sent"].messages.size() == 1;
  }));
  settle();
  {
    std::lock_guard guard(box->lock);
    EQUAL(box->sent.size(), 1u);
    EQUAL(box->sent[0].from, "ada@posteo.de");
    CHECK(box->sent[0].to == std::vector<std::string>{"grace@navy.example"});
    CHECK(box->sent[0].data.find("In-Reply-To: <wire@navy.example>") != std::string::npos);
    const std::string body = mail::BodyDecoder(mail::Encoding::QuotedPrintable).decode(box->sent[0].data.substr(box->sent[0].data.find("\r\n\r\n") + 4), true);
    CHECK(body.starts_with("thank you") || body.starts_with("Thank you"));
    CHECK(body.find("> here is the wire") != std::string::npos);
    EQUAL(box->folders["Sent"].messages[0].raw, box->sent[0].data);
    CHECK(box->folders["INBOX"].messages.back().flags.count("\\Answered") == 1);
  }
  CHECK(robot::system().mail.outbox().empty());
  CHECK(!std::filesystem::exists("/flash/system/mail-sending.tmp"));

  // On to somebody else, with the file.
  robot::tapText(icons::more);
  robot::run(300);
  robot::screenshot("mail-menu");
  robot::tapText("Forward");
  robot::run(300);
  CHECK(robot::sees("Fwd: The nano") && robot::sees("wire.txt"));
  robot::tapText("To");
  robot::run(300);
  CHECK(robot::sees("Written to before") || robot::sees("Address"));
  if (robot::sees("Written to before")) robot::tapText("Enter an address");
  robot::typeText("bob@example.com");
  robot::pressKeypad(icons::enter);
  robot::run(300);
  robot::screenshot("mail-people");
  robot::back();
  robot::tapText("Send");
  CHECK(robot::waitFor([] {
    std::lock_guard guard(box->lock);
    return box->sent.size() == 2;
  }));
  settle();
  {
    std::lock_guard guard(box->lock);
    const std::string& data = box->sent[1].data;
    mail::PartFinder finder;
    finder.feed(data);
    finder.finish();
    EQUAL(finder.parts().size(), 2u);
    EQUAL(finder.parts()[1].name, "wire.txt");
    EQUAL(mail::BodyDecoder(finder.parts()[1].encoding).decode(data.substr(finder.parts()[1].offset, finder.parts()[1].size), true), "Length: 11.8 inches\n");
  }
  signOut();
}

TEST(suspiciousMailIsHarmless) {
  signIn();
  host::state().webRequests.clear();
  robot::open("mail");
  CHECK(robot::waitFor([] { return robot::sees("Parcel"); }));
  robot::tapText("Parcel");
  CHECK(robot::waitFor([] { return robot::sees("could not be delivered"); }));
  settle();
  robot::screenshot("mail-formatted");
  CHECK(robot::sees("1 picture was not fetched"));
  CHECK(robot::sees("no-reply@evil.example"));
  robot::tapText("evil.example", 1);
  robot::run(300);
  robot::screenshot("mail-link");
  CHECK(robot::sees("Careful") && robot::sees("https://evil.example/login?id=3") && !robot::sees("utm_source"));
  robot::back();
  robot::run(200);
  EQUAL(host::state().webRequests.size(), 0u);
  signOut();
}

TEST(mailIsSavedAndReadWithoutANetwork) {
  signIn();
  std::filesystem::remove_all("/sdcard/Mail");
  robot::open("mail");
  CHECK(robot::waitFor([] { return robot::sees("Grace Hopper"); }));
  robot::tapText("Grace Hopper");
  CHECK(robot::waitFor([] { return robot::sees("as long as light travels"); }));
  settle();
  robot::tapText(icons::more);
  robot::run(300);
  robot::tapText("Save on the watch");
  const std::string path = "/sdcard/Mail/2026-12-30 The nanosecond wire.eml";
  CHECK(robot::waitFor([&] { return std::filesystem::exists(path); }));
  settle();
  {
    std::lock_guard guard(box->lock);
    EQUAL(textOf(path), box->folders["INBOX"].messages.back().raw);
  }
  // Deleting moves it to the trash.
  robot::tapText(icons::trash);
  CHECK(robot::waitFor([] {
    std::lock_guard guard(box->lock);
    return box->folders["Trash"].messages.size() == 1 && box->folders["INBOX"].messages.size() == 31;
  }));
  settle();
  CHECK(!robot::sees("Grace Hopper"));
  signOut();

  robot::open("mail");
  robot::tapText("Saved mail");
  settle();
  robot::screenshot("mail-saved");
  robot::tapText("The nanosecond wire");
  robot::run(300);
  robot::tapText("Open");
  CHECK(robot::waitFor([] { return robot::sees("as long as light travels"); }));
  settle();
  std::filesystem::remove("/sdcard/Downloads/wire.txt");
  robot::tapText("wire.txt");
  robot::run(300);
  robot::tapText("Save and open");
  CHECK(robot::waitFor([] { return std::filesystem::exists("/sdcard/Downloads/wire.txt"); }));
  settle();
  EQUAL(textOf("/sdcard/Downloads/wire.txt"), "Length: 11.8 inches\n");
  EQUAL(std::string(robot::system().apps.currentId()), "notepad");
  robot::home();
}

TEST(newMailIsAnnounced) {
  signIn();
  System& system = robot::system();
  system.notifications.clear();
  std::string problem = "none";
  const auto look = [&] {
    problem = "none";
    system.mail.check([&](const std::string& found) { problem = found; });
    CHECK(robot::waitFor([&] { return problem != "none"; }));
    EQUAL(problem, "");
    robot::run(100);
  };
  look();
  EQUAL(system.notifications.all().size(), 0u);  // What was there before is no news.
  EQUAL(system.mail.unread(), 2u);
  box->add("INBOX", "From: Bob <bob@example.com>\nTo: ada@posteo.de\nSubject: Lunch?\nDate: Wed, 30 Dec 2026 11:00:00 +0000\n", "At one?\n");
  look();
  EQUAL(system.notifications.all().size(), 1u);
  EQUAL(system.notifications.all().front().title, "Bob");
  EQUAL(system.notifications.all().front().message, "Lunch?");
  look();
  EQUAL(system.notifications.all().size(), 1u);

  system.settings.change([](SystemSettings& s) { s.mailShowsSender = false; });
  box->add("INBOX", "From: Bob <bob@example.com>\nSubject: Secret\nDate: Wed, 30 Dec 2026 11:01:00 +0000\n", "x\n");
  look();
  EQUAL(system.notifications.all().size(), 2u);
  EQUAL(system.notifications.all().front().title, "1 new message");
  EQUAL(system.notifications.all().front().message, "");

  system.settings.change([](SystemSettings& s) { s.mailNotifies = false; });
  box->add("INBOX", "From: Bob <bob@example.com>\nSubject: Quiet\nDate: Wed, 30 Dec 2026 11:02:00 +0000\n", "x\n");
  look();
  EQUAL(system.notifications.all().size(), 2u);
  EQUAL(system.mail.unread(), 5u);

  // By itself, with the screen off and Wi-Fi resting.
  system.settings.change([](SystemSettings& s) { s.mailNotifies = s.mailShowsSender = true, s.mailCheckMinutes = 15; });
  box->add("INBOX", "From: Eve <eve@example.org>\nSubject: Late\nDate: Wed, 30 Dec 2026 11:03:00 +0000\n", "x\n");
  system.power.turnScreenOff();
  robot::run(31000);
  CHECK(robot::waitFor([&] { return system.wifi.isResting(); }, 60000));
  CHECK(robot::waitFor([&] { return system.notifications.all().front().title == "Eve"; }, 1200000));
  CHECK(robot::waitFor([&] { return system.wifi.isResting(); }, 60000));
  CHECK(!system.power.isScreenOn());
  system.power.turnScreenOn();
  robot::run(600);
  system.settings.change([](SystemSettings& s) { s.mailCheckMinutes = 60; });
  system.notifications.clear();

  // A password that no longer works is reported once and not tried again and again.
  {
    std::lock_guard guard(box->lock);
    box->password = "changed";
  }
  for (int round = 0; round < 20 && system.mail.refusal().empty(); ++round) {  // One may be under way already.
    box->leaveAll();
    system.mail.check([](const std::string&) {});
    robot::run(500);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
  }
  CHECK(!system.mail.refusal().empty());
  EQUAL(system.notifications.all().size(), 1u);
  const int tried = box->connections;
  robot::run(5000);  // Until the notification is off the screen: the pretend watch now sleeps for weeks, too long for LVGL's clock.
  system.power.turnScreenOff();
  robot::run(300000);
  EQUAL(box->connections, tried);
  system.power.turnScreenOn();
  signOut();
}

TEST(mailWaitsForANetwork) {
  signIn();
  System& system = robot::system();
  disconnect();
  robot::open("mail");
  robot::tapText(icons::edit);
  robot::run(300);
  robot::tapText("To");
  robot::run(300);
  if (robot::sees("Enter an address") && !robot::sees("name@example.org")) robot::tapText("Enter an address");
  robot::typeText("bob@example.com");
  robot::pressKeypad(icons::enter);
  robot::run(300);
  robot::back();
  robot::tapText("Subject");
  robot::typeText("later");
  robot::pressKeypad(icons::enter);
  robot::run(300);
  robot::tapText("Send");
  robot::run(1000);
  EQUAL(system.mail.outbox().size(), 1u);
  CHECK(system.mail.outbox().front().state == SendState::Waiting);
  CHECK(textOf("/flash/system/mail-writing.json").find("later") != std::string::npos);  // Survives a restart.
  system.wifi.setEnabled(true);
  CHECK(robot::waitFor([&] { return system.mail.outbox().empty(); }, 10000));
  {
    std::lock_guard guard(box->lock);
    EQUAL(box->sent.size(), 1u);
  }

  // Leaving a message unfinished.
  robot::home();
  robot::open("mail");
  settle();
  robot::tapText(icons::edit);
  robot::run(300);
  robot::tapText("Subject");
  robot::typeText("half");
  robot::pressKeypad(icons::enter);
  robot::run(300);
  robot::back();
  CHECK(robot::sees("This message was not sent"));
  robot::screenshot("mail-unfinished");
  robot::tapText("Keep it as a draft");
  robot::run(300);
  EQUAL(system.mail.drafts().size(), 1u);
  // The home button asks nothing and loses nothing.
  robot::tapText(icons::edit);
  robot::run(300);
  robot::tapText("Tap to write");
  robot::run(300);
  robot::typeText("unsaved");
  robot::home();
  robot::run(300);
  EQUAL(system.mail.drafts().size(), 2u);
  CHECK(mail::isSameText(mail::trimmed(system.mail.drafts().front().text), "unsaved"));
  robot::open("mail");
  settle();
  robot::tapText(icons::more);
  robot::run(300);
  robot::tapText("Folders");
  settle();
  robot::screenshot("mail-folders");
  robot::tapText("Drafts");
  robot::run(300);
  robot::screenshot("mail-drafts");
  robot::back();
  robot::back();
  robot::tapText(icons::more);
  robot::run(300);
  robot::tapText("Mail settings");
  robot::run(300);
  robot::screenshot("mail-settings");
  signOut();
  CHECK(system.mail.drafts().empty());
}

TEST(refusedMailIsKept) {
  signIn();
  System& system = robot::system();
  box->refusedRecipient = "nobody@example.com";
  mail::Outgoing mail;
  mail.to = {{"", "nobody@example.com"}};
  mail.subject = "Hello";
  system.notifications.clear();
  system.mail.send(mail);
  CHECK(robot::waitFor([&] { return !system.mail.outbox().empty() && system.mail.outbox().front().state == SendState::Refused; }));
  EQUAL(system.notifications.all().size(), 1u);
  CHECK(system.mail.outbox().front().problem.find("No such person") != std::string::npos);
  robot::run(3000);
  CHECK(box->sent.empty());
  mail::Outgoing back;
  CHECK(system.mail.takeBack(system.mail.outbox().front().mail.id, back) && back.subject == "Hello");
  // More than fits without a card.
  std::filesystem::resize_file((std::ofstream("/flash/files/big.bin"), "/flash/files/big.bin"), 2 * 1024 * 1024);
  host::state().cardInserted = false;
  robot::waitFor([&] { return !system.files.isCardAvailable(); }, 60000);
  mail.to = {{"", "bob@example.com"}};
  mail::Outgoing::Attachment file;
  file.path = "/flash/files/big.bin";
  file.name = "big.bin";
  file.bytes = 2 * 1024 * 1024;
  mail.attachments.push_back(file);
  system.mail.send(mail);
  CHECK(robot::waitFor([&] { return system.mail.outbox().front().state == SendState::Refused; }));
  CHECK(system.mail.outbox().front().problem.find("memory card") != std::string::npos);
  host::state().cardInserted = true;
  robot::waitFor([&] { return system.files.isCardAvailable(); }, 60000);
  std::filesystem::remove("/flash/files/big.bin");
  signOut();
}

TEST(olderMailAndSearch) {
  signIn();
  robot::open("mail");
  CHECK(robot::waitFor([] { return robot::sees("Grace Hopper"); }));
  settle();
  const MailList* list = robot::system().mail.list("INBOX");
  EQUAL(list->messages.size(), 25u);
  EQUAL(list->total, 32u);
  bool isDone = false;
  robot::system().mail.loadOlder("INBOX", [&](const std::string&) { isDone = true; });
  CHECK(robot::waitFor([&] { return isDone; }));
  EQUAL(robot::system().mail.list("INBOX")->messages.size(), 32u);
  robot::tapText(icons::more);
  robot::run(300);
  robot::tapText("Search");
  robot::run(300);
  robot::typeText("Digest 7");
  robot::pressKeypad(icons::enter);
  settle();
  CHECK(robot::waitFor([] { return robot::sees("Digest 7"); }));
  robot::screenshot("mail-search");
  robot::holdText("Digest 7");
  signOut();
}

// ---- Privacy and lock ----

TEST(lockedWatchShowsNothing) {
  robot::start();
  System& system = robot::system();
  bool isSet = false;
  robot::open("settings");
  robot::tapText("Screen lock");
  robot::run(300);
  robot::screenshot("lock-page");
  robot::tapText("Set a PIN");
  robot::run(300);
  for (int round = 0; round < 2; ++round) {
    for (const char* digit : {"2", "5", "8", "0"}) robot::pressKeypad(digit);
    if (round == 0) robot::screenshot("lock-new-pin");
    robot::pressKeypad(icons::check);
    robot::run(200);
  }
  isSet = robot::waitFor([&] { return system.lock.hasPin(); });
  CHECK(isSet);
  robot::home();
  robot::open("maths");
  system.power.turnScreenOff();
  system.notifications.clear();
  system.notifications.post(icons::mail, "Doctor", "Your results", "mail");
  robot::run(500);
  system.power.turnScreenOn();
  robot::run(500);
  CHECK(system.lock.isLocked());
  robot::screenshot("lock-face");
  // Buttons lead nowhere.
  for (const ButtonId id : {ButtonId::Boot, ButtonId::Power}) {
    for (const ButtonGesture gesture : {ButtonGesture::ShortPress, ButtonGesture::DoublePress, ButtonGesture::LongPress}) {
      if (id == ButtonId::Power && gesture == ButtonGesture::ShortPress) continue;
      system.pressButton(id, gesture);
      robot::run(300);
      EQUAL(std::string(system.apps.currentId()), "maths");
    }
  }
  robot::drag(205, 5, 205, 300, 200);  // Nor does pulling down the panel.
  robot::run(300);
  CHECK(!robot::sees("Brightness"));
  robot::tap(205, 250);
  robot::run(300);
  robot::screenshot("lock-pin");
  for (const char* digit : {"1", "1", "1", "1"}) robot::pressKeypad(digit);
  robot::pressKeypad(icons::check);
  CHECK(robot::waitFor([] { return robot::sees("Wrong PIN"); }));

  // An alarm can still be stopped.
  system.timer.start(2);
  CHECK(robot::waitFor([&] { return system.notifications.currentAlert() != nullptr; }, 8000));
  robot::run(300);
  robot::tapText("Dismiss");
  CHECK(!system.notifications.currentAlert() && system.lock.isLocked());
  robot::screenshot("lock-after-alarm");

  for (int round = 0; round < 4; ++round) {
    for (const char* digit : {"1", "1", "1", "1"}) robot::pressKeypad(digit);
    robot::pressKeypad(icons::check);
    robot::waitFor([&] { return !system.lock.isChecking(); });
    robot::run(200);
  }
  CHECK(robot::sees("Too many wrong PINs"));
  robot::screenshot("lock-wait");
  robot::tapText("Forgot it?");
  robot::run(300);
  robot::screenshot("lock-forgot");
  robot::tapText("Back");
  for (int step = 0; step < 11; ++step) {
    system.power.noteActivity();
    robot::run(3000);
  }
  for (const char* digit : {"2", "5", "8", "0"}) robot::pressKeypad(digit);
  robot::pressKeypad(icons::check);
  CHECK(robot::waitFor([&] { return !system.lock.isLocked(); }));
  robot::run(300);
  CHECK(robot::sees("Calculator"));
  system.lock.removePin();
  system.notifications.clear();
  robot::home();
}

TEST(mailAndLockInLandscape) {
  signIn();
  System& system = robot::system();
  robot::turn(ScreenOrientation::LeftEdgeUp);
  CHECK(layout::isLandscape());
  robot::open("mail");
  CHECK(robot::waitFor([] { return robot::sees("Grace Hopper"); }));
  settle();
  robot::screenshot("wide-inbox");
  robot::tapText("Grace Hopper");
  CHECK(robot::waitFor([] { return robot::sees("as long as light travels"); }));
  settle();
  robot::screenshot("wide-message");
  robot::tapText(icons::undo);
  robot::run(300);
  robot::screenshot("wide-write");
  robot::tapText("wrote:");
  robot::run(300);
  robot::screenshot("wide-text");
  robot::home();
  bool isSet = false;
  system.lock.setPin("2580", [&] { isSet = true; });
  CHECK(robot::waitFor([&] { return isSet; }));
  system.lock.lock();
  robot::run(400);
  robot::screenshot("wide-lock");
  robot::tap(250, 250);
  robot::run(300);
  robot::pressKeypad("2");
  robot::pressKeypad("5");
  robot::screenshot("wide-pin");
  robot::pressKeypad("8");
  robot::pressKeypad("0");
  robot::pressKeypad(icons::check);
  CHECK(robot::waitFor([&] { return !system.lock.isLocked(); }));
  system.lock.removePin();
  robot::turn(ScreenOrientation::Portrait);
  signOut();
}

TEST(privacyPageChangesLevels) {
  robot::start();
  System& system = robot::system();
  robot::open("settings");
  robot::tapText("Privacy");
  robot::run(300);
  robot::screenshot("privacy");
  CHECK(robot::sees("Balanced") && robot::sees("New every day"));
  robot::tapText("Level");
  robot::run(300);
  robot::tapText("Strict");
  robot::run(400);
  CHECK(privacyOf(system.settings.get()) == PrivacyLevel::Strict);
  CHECK(robot::sees("New for every connection"));
  robot::tapText("Address (MAC)");
  robot::run(300);
  robot::tapText("One for each network");
  robot::run(400);
  CHECK(robot::sees("Your own choice"));
  robot::tapText("What stays visible");
  robot::run(300);
  robot::screenshot("privacy-limits");
  robot::back();
  robot::tapText("Level");
  robot::run(300);
  robot::tapText("Balanced");
  robot::run(400);
  CHECK(privacyOf(system.settings.get()) == PrivacyLevel::Balanced);
  // Bluetooth speaks only while the page for it is open.
  system.bluetooth.setEnabled(true);
  CHECK(robot::waitFor([&] { return system.bluetooth.isReady(); }));
  robot::run(200);
  EQUAL(host::state().bleName, "");
  robot::back();
  robot::tapText("Connections");
  robot::tapText("Gadgets");
  CHECK(robot::waitFor([] { return host::state().bleName == "Cyborg Watch"; }));
  CHECK(!host::state().bleAddress.isFactory());
  robot::back();
  CHECK(robot::waitFor([] { return host::state().bleName.empty(); }));
  system.bluetooth.setEnabled(false);
  robot::home();
}

TEST(tracesAreErased) {
  signIn();
  System& system = robot::system();
  mail::Outgoing mail;
  mail.to = {{"", "bob@example.com"}};
  mail.subject = "x";
  system.mail.send(mail);
  CHECK(robot::waitFor([&] { return system.mail.outbox().empty(); }));
  EQUAL(system.mail.people().size(), 1u);
  robot::open("maths");
  robot::tapText("Calculator");
  for (const char* key : {"7", "×", "6", "="}) robot::pressKeypad(key);
  robot::home();
  robot::run(300);
  ui::clipboard() = "secret";
  system.notifications.post(icons::info, "x", "y");
  CHECK(textOf("/flash/system/maths.json").find("42") != std::string::npos);
  system.eraseTraces();
  robot::run(600);
  CHECK(textOf("/flash/system/maths.json").find("42") == std::string::npos);
  CHECK(system.mail.people().empty() && system.notifications.all().empty() && ui::clipboard().empty() && system.apps.recent().empty());
  CHECK(system.mail.hasAccount());
  signOut();
  robot::run(5000);  // Until the notification has left the screen.
}

TEST(smallExtras) {
  robot::start();
  System& system = robot::system();
  robot::open("random");
  robot::tapText(icons::key);
  robot::run(300);
  robot::screenshot("password");
  CHECK(robot::sees("bits"));
  robot::tapText("Copy");
  EQUAL(ui::clipboard().size(), 16u);
  ui::clipboard().clear();
  robot::open("torch");
  robot::run(300);
  EQUAL(host::state().brightness, 100);
  robot::screenshot("torch");
  robot::tap(205, 250);
  CHECK(robot::sees("Red"));
  robot::home();
  robot::run(200);
  EQUAL(host::state().brightness, static_cast<int>(system.settings.get().brightness));
  // The clock in the status bar goes on while an application stays open.
  robot::open("settings");
  const std::string before = system.time.formatTime(system.time.now());
  CHECK(robot::sees(before));
  robot::run(1000);
  for (int step = 0; step < 14; ++step) {
    system.power.noteActivity();
    robot::run(5000);
  }
  CHECK(robot::sees(system.time.formatTime(system.time.now())));
  robot::home();
}
