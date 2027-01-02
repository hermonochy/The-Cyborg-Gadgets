#include <algorithm>

#include "../../mail/MailProviders.h"
#include "../../services/MailService.h"
#include "../../web/Url.h"
#include "MailPages.h"

namespace cyborg {

namespace {

constexpr int checkIntervals[] = {0, 15, 30, 60, 120, 240};
const std::vector<std::string> checkNames = {"Only when Mail is opened", "Every 15 minutes", "Every 30 minutes", "Every hour", "Every 2 hours", "Every 4 hours"};

}  // namespace

// ---- Account ----

void MailSetupPage::build() {
  account = system().mail.details();
  if (system().mail.hasAccount()) {
    const mail::Provider* provider = mail::providerFor(account.owner.address);
    service = provider && account.imapHost == provider->imapHost ? provider->name : "Other";
    isOther = service == "Other";
  }
  list = ui::scrollColumn(content());
  rebuild();
}

void MailSetupPage::rebuild() {
  const int position = lv_obj_get_scroll_y(list);
  lv_obj_clean(list);
  if (isChecking) {
    lv_obj_t* column = ui::column(list, 18);
    lv_obj_set_style_pad_top(column, 90, 0);
    lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui::busySpinner(column);
    ui::label(column, "Signing in to both servers", fonts::body, colors::muted);
    return;
  }
  const auto later = [this] { system().loop.post(whileAlive([this] { rebuild(); })); };
  const auto text = [this, later](const char* icon, const char* caption, std::string* target, const char* placeholder, bool isPassword) {
    const std::string shown = target->empty() ? "Not set" : isPassword ? std::string("Set") : *target;
    ui::listRow(list, icon, caption, shown, [this, caption, target, placeholder, isPassword, later] {
      ui::dialogs::TextOptions options;
      if (!isPassword) options.initial = *target;
      options.placeholder = placeholder;
      options.isPassword = isPassword;
      options.longest = 128;
      ui::dialogs::enterText(caption, options, [target, later](const std::string& entered) {
        *target = entered;
        later();
      });
    });
  };
  ui::listRow(list, icons::mail, "Mail service", service.empty() ? "Choose one" : service, [this] { chooseService(); });
  ui::listRow(list, icons::inbox, "Your address", account.owner.address.empty() ? "Not set" : account.owner.address, [this] { enterAddress(); });
  text(icons::key, "Password", &password, "Password", true);
  text(icons::users, "Your name", &account.owner.name, "Shown to others, may be empty", false);
  if (isOther) {
    ui::sectionLabel(list, "Servers");
    text(icons::download, "For reading (IMAP)", &account.imapHost, "imap.example.org", false);
    text(icons::send, "For sending (SMTP)", &account.smtpHost, "smtp.example.org", false);
    text(icons::lock, "Name to sign in with", &account.userName, "Usually the address", false);
    ui::paragraph(list, "The watch uses ports 993 and 465, which are encrypted from the first byte. Servers without them cannot be used.", fonts::caption);
  }
  const mail::Provider* provider = mail::providerFor(account.owner.address);
  if (provider && !isOther && provider->passwordHint[0] != '\0') ui::paragraph(list, provider->passwordHint, fonts::caption);
  lv_obj_set_width(ui::button(list, "Sign in", ui::ButtonLook::Primary, [this] { system().loop.post(whileAlive([this] { check(); })); }, icons::check), LV_PCT(100));
  ui::paragraph(list, "The password is kept in the watch's memory, unencrypted. A password made for this device alone is best, because it can be withdrawn.", fonts::caption);
  if (system().mail.hasAccount()) {
    lv_obj_set_width(ui::button(list, "Remove the account", ui::ButtonLook::Danger, [this] {
                       ui::dialogs::confirm("Remove the account?", "Password, drafts, unsent mail and addresses are erased from the watch. Mail on the server and saved messages stay.", "Remove", true, [this] {
                         system().mail.removeAccount();
                         system().loop.post([&owner = system()] { owner.apps.closeTop(); });
                       });
                     }), LV_PCT(100));
  }
  lv_obj_update_layout(list);
  lv_obj_scroll_to_y(list, position, LV_ANIM_OFF);
}

void MailSetupPage::chooseService() {
  std::vector<std::string> names;
  int selected = -1;
  for (const mail::Provider& provider : mail::providers()) {
    if (service == provider.name) selected = static_cast<int>(names.size());
    names.push_back(std::string(provider.name) + ", " + provider.place);
  }
  if (isOther) selected = static_cast<int>(names.size());
  names.push_back("Another one, or your own server");
  ui::dialogs::pick("Mail service", names, selected, [this](int index) {
    const std::vector<mail::Provider>& known = mail::providers();
    isOther = index >= static_cast<int>(known.size());
    service = isOther ? "Other" : known[static_cast<size_t>(index)].name;
    if (!isOther) {
      account.imapHost = known[static_cast<size_t>(index)].imapHost;
      account.smtpHost = known[static_cast<size_t>(index)].smtpHost;
      account.imapPort = mail::imapPort;
      account.smtpPort = mail::smtpPort;
    }
    system().loop.post(whileAlive([this] { rebuild(); }));
  });
}

void MailSetupPage::enterAddress() {
  ui::dialogs::TextOptions options;
  options.initial = account.owner.address;
  options.placeholder = "name@example.org";
  options.longest = 254;
  ui::dialogs::enterText("Your address", options, [this](const std::string& entered) {
    if (!mail::isMailAddress(entered)) return ui::dialogs::message("Not an address", "It has to look like name@example.org.");
    const std::string objection = mail::objectionTo(entered);
    if (!objection.empty()) return ui::dialogs::message("This does not work", objection);
    account.owner.address = entered;
    if (const mail::Provider* provider = mail::providerFor(entered); provider && !isOther) {
      service = provider->name;
      account.imapHost = provider->imapHost;
      account.smtpHost = provider->smtpHost;
    } else if (service.empty()) {
      service = "Other";
      isOther = true;
    }
    system().loop.post(whileAlive([this] { rebuild(); }));
  });
}

void MailSetupPage::check() {
  if (account.owner.address.empty()) return enterAddress();
  if (account.imapHost.empty() || account.smtpHost.empty()) return ui::dialogs::message("Which servers?", "Choose the mail service, or enter its servers.");
  if (password.empty()) return ui::dialogs::message("Password", "Enter the password first.");
  if (!isOther) {
    const auto& known = mail::providers();
    const auto provider = std::find_if(known.begin(), known.end(), [this](const mail::Provider& item) { return service == item.name; });
    const bool usesOnlyName = provider != known.end() && provider->usesOnlyNameBeforeAt;
    account.userName = usesOnlyName ? account.owner.address.substr(0, account.owner.address.find('@')) : account.owner.address;
  } else if (account.userName.empty()) {
    account.userName = account.owner.address;
  }
  account.imapPort = mail::imapPort;
  account.smtpPort = mail::smtpPort;
  isChecking = true;
  rebuild();
  const auto trouble = std::make_shared<std::string>();
  const auto done = whileAlive([this, trouble] {
    isChecking = false;
    rebuild();
    if (!trouble->empty()) return ui::dialogs::message("That did not work", *trouble);
    System& owner = system();  // This page is about to go.
    owner.shell.toast("The account works");
    owner.apps.closeTop();
    owner.apps.openOnTop("mail");
  });
  system().mail.setUp(account, password, [trouble, done](const std::string& problem) {
    *trouble = problem;
    done();
  });
}

// ---- Settings ----

void MailSettingsPage::rebuild() {
  lv_obj_clean(list);
  const SystemSettings& settings = system().settings.get();
  const MailAccount& account = system().mail.details();
  const auto change = [this](std::function<void(SystemSettings&)> apply) {
    system().settings.change([&apply](SystemSettings& s) { apply(s); });
    system().loop.post(whileAlive([this] { rebuild(); }));
  };
  ui::sectionLabel(list, "New mail");
  int selected = 0;
  for (size_t index = 0; index < checkNames.size(); ++index) {
    if (checkIntervals[index] == settings.mailCheckMinutes) selected = static_cast<int>(index);
  }
  ui::listRow(list, icons::clock, "Look for new mail", checkNames[static_cast<size_t>(selected)], [selected, change] {
    ui::dialogs::pick("Look for new mail", checkNames, selected, [change](int index) { change([index](SystemSettings& s) { s.mailCheckMinutes = static_cast<uint16_t>(checkIntervals[index]); }); });
  });
  ui::toggleRow(list, icons::bell, "Notifications", settings.mailNotifies, [change](bool on) { change([on](SystemSettings& s) { s.mailNotifies = on; }); });
  if (settings.mailNotifies) {
    ui::toggleRow(list, icons::eye, "Show the sender", settings.mailShowsSender, [change](bool on) { change([on](SystemSettings& s) { s.mailShowsSender = on; }); });
  }
  const int64_t checked = system().mail.checkedAtUtc();
  std::string note = settings.mailNotifies && !settings.mailShowsSender ? "Notifications only say that something has come. " : "";
  note += checked == 0 ? "Not looked yet since the watch started." : "Last looked " + shortMoment(system(), checked) + ".";
  if (settings.mailCheckMinutes > 0) note += " Looking switches Wi-Fi on for a moment, also while the screen is off, but not in deep sleep.";
  ui::paragraph(list, note, fonts::caption);

  ui::sectionLabel(list, "Writing");
  ui::listRow(list, icons::users, "Your name", account.owner.name.empty() ? "None" : account.owner.name, [this] {
    ui::dialogs::TextOptions options;
    options.initial = system().mail.details().owner.name;
    ui::dialogs::enterText("Your name", options, [this](const std::string& name) {
      const MailAccount& now = system().mail.details();
      system().mail.changeDetails(name, now.signature, now.keepsSent);
      rebuild();
    });
  });
  ui::listRow(list, icons::edit, "Signature", account.signature.empty() ? "None" : account.signature, [this] {
    ui::dialogs::TextOptions options;
    options.initial = system().mail.details().signature;
    options.longest = 200;
    ui::dialogs::enterText("Signature", options, [this](const std::string& text) {
      const MailAccount& now = system().mail.details();
      system().mail.changeDetails(now.owner.name, text, now.keepsSent);
      rebuild();
    });
  });
  ui::toggleRow(list, icons::send, "Copies in \"Sent\"", account.keepsSent, [this](bool on) {
    const MailAccount& now = system().mail.details();
    system().mail.changeDetails(now.owner.name, now.signature, on);
  });
  ui::paragraph(list, "Switch this off if sent mail appears twice: some services file it by themselves.", fonts::caption);

  ui::sectionLabel(list, "Account");
  ui::listRow(list, icons::mail, account.owner.address, account.imapHost, [this] { app().show<MailSetupPage>(); });
}

// ---- Application ----

namespace {

class WelcomePage : public Page {
 public:
  std::string title() const override { return "Mail"; }

  void build() override {
    lv_obj_t* list = ui::scrollColumn(content());
    ui::emptyState(list, icons::mail, "Your private mail", "The watch signs in to a mail service that does not live from reading your mail.");
    lv_obj_set_width(ui::button(list, "Set up", ui::ButtonLook::Primary, [this] { app().show<MailSetupPage>(); }), LV_PCT(100));
    ui::sectionLabel(list, "Services it knows");
    std::string names;
    for (const mail::Provider& provider : mail::providers()) names += (names.empty() ? "" : ", ") + std::string(provider.name);
    ui::paragraph(list, names + ", and any other with IMAP and SMTP over TLS, your own server included.", fonts::caption);
    ui::paragraph(list, "Not possible: Proton and Tuta, whose mail only their own programs can open.", fonts::caption);
    ui::listRow(list, icons::save, "Saved mail", "Files of messages on this watch", [this] { app().show<SavedMailPage>(); });
  }
};

class MailApp : public App {
 public:
  void onOpen(const LaunchArguments& arguments) override {
    if (!system().mail.hasAccount()) {
      show<WelcomePage>();
    } else {
      show<MailListPage>("INBOX", "Inbox");
      if (!system().mail.refusal().empty()) {
        ui::dialogs::confirm("Not signed in", system().mail.refusal(), "Password", false, [this] { show<MailSetupPage>(); });
      }
    }
    if (!arguments.path.empty()) show<MailReadPage>(arguments.path);
    if (!arguments.text.empty()) write(arguments.text);
  }

  // Closed by the home button or by sleep, which ask nothing.
  void onClose() override { keepDraft(); }
  void saveState(JsonObject) const override { keepDraft(); }

 private:
  static void keepDraft() {
    if (MailTextPage::current) MailTextPage::current->handOver();
    if (MailWritePage::current) MailWritePage::current->keepDraft();
  }

  // "mailto:name@example.org?subject=Hello", or "attach:" and the path of a file.
  void write(const std::string& wanted) {
    mail::Outgoing mail;
    if (wanted.starts_with("attach:")) {
      mail::Outgoing::Attachment item;
      item.path = wanted.substr(7);
      item.name = paths::name(item.path);
      FileInfo info;
      if (system().files.info(item.path, info) != FileError::None) return system().shell.toast("This file cannot be read");
      item.bytes = static_cast<uint32_t>(info.size);
      mail.attachments.push_back(std::move(item));
    } else if (wanted.starts_with("mailto:")) {
      const size_t mark = std::min(wanted.find('?'), wanted.size());
      mail.to = mail::parseAddresses(web::percentDecode(wanted.substr(7, mark - 7)));
      web::Url fields;
      fields.query = wanted.substr(mark);
      mail.subject = web::queryValue(fields, "subject");
      mail.text = web::queryValue(fields, "body");
      const auto copies = mail::parseAddresses(web::queryValue(fields, "cc"));
      mail.cc.insert(mail.cc.end(), copies.begin(), copies.end());
    }
    if (!system().mail.hasAccount()) return system().shell.toast("Set up a mail account first");
    show<MailWritePage>(std::move(mail));
  }
};

void eraseTraces(System& system) { system.mail.forgetTraces(); }

const AppRegistration registration({"mail", "Mail", icons::mail, 104, [] { return std::make_unique<MailApp>(); }, {{"eml", FileKind::Other}}, {}, eraseTraces});

}  // namespace

}  // namespace cyborg
