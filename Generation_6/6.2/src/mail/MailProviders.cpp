#include "MailProviders.h"

#include <algorithm>

#include "MailText.h"

namespace cyborg::mail {

namespace {

std::string domainOf(const std::string& address) { return address.substr(std::min(address.rfind('@') + 1, address.size())); }

bool isAmong(std::string_view domains, const std::string& domain) {
  while (!domains.empty()) {
    const size_t end = std::min(domains.find(' '), domains.size());
    if (isSameText(domains.substr(0, end), domain)) return true;
    domains.remove_prefix(std::min(end + 1, domains.size()));
  }
  return false;
}

}  // namespace

const std::vector<Provider>& providers() {
  static const std::vector<Provider> list = {
      {"Mailo", "France, free", "mailo.com netcourrier.com", "mail.mailo.com", "mail.mailo.com", false, "The usual password works. Better is an application password, made in its settings for the watch alone."},
      {"Posteo", "Germany, paid", "posteo.de posteo.net posteo.org posteo.eu posteo.uk posteo.me posteo.co posteo.us posteo.ch posteo.at posteo.be posteo.nl posteo.es posteo.pl posteo.se posteo.dk", "posteo.de", "posteo.de",
       false, "If the usual password is refused, make an app password in the settings under Password and security."},
      {"mailbox.org", "Germany, paid", "mailbox.org", "imap.mailbox.org", "smtp.mailbox.org", false, "With two-factor sign-in on, make an app password in its settings under Security."},
      {"Disroot", "often closed", "disroot.org", "disroot.org", "disroot.org", false, ""},
      {"Riseup", "by invitation", "riseup.net", "mail.riseup.net", "mail.riseup.net", true, ""},
      {"Mailfence", "Belgium, paid", "mailfence.com", "imap.mailfence.com", "smtp.mailfence.com", false, "Free accounts may not allow other programs. The settings can make a password for this purpose alone."},
      {"Runbox", "Norway, paid", "runbox.com runbox.no runbox.eu runbox.us runbox.ch runbox.uk", "mail.runbox.com", "mail.runbox.com", false, ""},
      {"StartMail", "paid", "startmail.com", "imap.startmail.com", "smtp.startmail.com", false, "Make a password for a device in its settings, under IMAP. The usual one does not work."},
      {"Infomaniak", "needs a phone", "ik.me etik.com ikmail.com", "mail.infomaniak.com", "mail.infomaniak.com", false, "Make a password for a device in its settings."},
  };
  return list;
}

const Provider* providerFor(const std::string& address) {
  const std::string domain = domainOf(address);
  for (const Provider& provider : providers()) {
    if (isAmong(provider.domains, domain)) return &provider;
  }
  return nullptr;
}

std::string objectionTo(const std::string& address) {
  const std::string domain = domainOf(address);
  if (isAmong("proton.me protonmail.com protonmail.ch pm.me", domain)) {
    return "Proton keeps mail encrypted so that only its own programs can open it. Others need its Bridge program running on a computer, so the watch cannot sign in by itself.";
  }
  if (isAmong("tuta.com tutanota.com tutanota.de tutamail.com tuta.io keemail.me tuta.at", domain)) {
    return "Tuta keeps mail encrypted so that only its own programs can open it, and offers no way in for others.";
  }
  if (isAmong("gmail.com googlemail.com outlook.com hotmail.com live.com msn.com hotmail.co.uk live.co.uk", domain)) {
    return "This service lets in only programs that are registered with it and sign in on its web page, which the watch cannot do. It also is one of those that this application was made to avoid.";
  }
  return "";
}

}  // namespace cyborg::mail
