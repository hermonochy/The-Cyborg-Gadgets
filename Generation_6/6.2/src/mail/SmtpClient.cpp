#include "SmtpClient.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace cyborg::mail {

namespace {

constexpr uint32_t answerTimeoutMs = 60000;   // Some servers look at a message for a while before they accept it.
constexpr size_t longestAnswer = 16 * 1024;

std::string safe(const std::string& address) {  // Nothing that could end the command.
  std::string clean;
  for (const char letter : address) {
    if (static_cast<uint8_t>(letter) > 32 && letter != 127 && letter != '<' && letter != '>') clean += letter;
  }
  return clean;
}

}  // namespace

std::string DotStuffer::stuff(std::string_view piece) {
  std::string result;
  result.reserve(piece.size() + 16);
  for (const char letter : piece) {
    if (letter == '\n' && !wasReturn) result += '\r';
    if (isAtStart && letter == '.') result += '.';
    result += letter;
    isAtStart = letter == '\n';
    wasReturn = letter == '\r';
  }
  return result;
}

bool SmtpClient::fail(const std::string& reason, bool isFinalFailure) {
  explanation = reason;
  final = isFinalFailure;
  return false;
}

bool SmtpClient::refuse(const std::string& what) {
  if (!connection.isOpen()) return false;
  std::string words = readableText(said, "utf-8");
  std::replace(words.begin(), words.end(), '\n', ' ');
  const bool isPermanent = said.starts_with("5");
  close();
  return fail(what + " The server says: " + words.substr(0, 200), isPermanent);
}

void SmtpClient::close() {
  connection.close();
  input.clear();
}

int SmtpClient::answer() {
  said.clear();
  for (;;) {
    const size_t end = input.find('\n');
    if (end != std::string::npos) {
      std::string line = input.substr(0, end);
      input.erase(0, end + 1);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      said += (said.empty() ? "" : "\n") + line;
      if (line.size() < 3 || !std::isdigit(static_cast<uint8_t>(line[0]))) {
        close();
        return fail("This is not a mail server."), 0;
      }
      if (line.size() == 3 || line[3] != '-') return std::atoi(line.substr(0, 3).c_str());
      continue;
    }
    char buffer[1024];
    const size_t count = input.size() + said.size() > longestAnswer ? 0 : connection.read(buffer, sizeof(buffer), answerTimeoutMs, &cancelled);
    if (count == 0) {
      const WebError reason = connection.error();
      close();
      return fail(reason == WebError::NoConnection || reason == WebError::None ? "The server ended the connection." : describe(reason)), 0;
    }
    input.append(buffer, count);
  }
}

int SmtpClient::command(const std::string& line) {
  const std::string text = line + "\r\n";
  if (connection.write(text.data(), text.size())) return answer();
  close();
  return fail("The connection to the server was lost."), 0;
}

bool SmtpClient::open(const Login& login) {
  close();
  final = false;
  explanation.clear();
  SecureConnection::Target target;
  target.host = login.host;
  target.port = login.port;
  if (!connection.open(target)) return fail(std::string(describe(connection.error())) + (connection.detail().empty() ? "" : " " + connection.detail()));
  if (answer() != 220) return refuse("The server does not want to talk now.");
  // The place for a computer's own name. This one is the same for everybody.
  if (command("EHLO [127.0.0.1]") != 250) return refuse("The server does not want to talk now.");
  std::string ways;
  for (size_t at = 0; at < said.size();) {
    const size_t end = std::min(said.find('\n', at), said.size());
    const std::string_view line = std::string_view(said).substr(at, end - at);
    if (line.size() > 8 && isSameText(line.substr(4, 4), "AUTH")) ways = " " + std::string(line.substr(8)) + " ";
    at = end + 1;
  }
  takesSize = said.find("SIZE") != std::string::npos;
  std::transform(ways.begin(), ways.end(), ways.begin(), [](unsigned char letter) { return static_cast<char>(std::toupper(letter)); });
  int code = 0;
  if (ways.find("PLAIN") != std::string::npos) {
    code = command("AUTH PLAIN " + encodeBase64(std::string(1, '\0') + login.userName + std::string(1, '\0') + login.password));
  } else if (ways.find("LOGIN") != std::string::npos) {
    code = command("AUTH LOGIN");
    if (code == 334) code = command(encodeBase64(login.userName));
    if (code == 334) code = command(encodeBase64(login.password));
  } else {
    close();
    return fail("The server accepts none of the ways to sign in that the watch knows.", true);
  }
  if (code != 235) return refuse("The name or the password was not accepted.");
  return true;
}

bool SmtpClient::send(const std::string& sender, const std::vector<Address>& recipients, uint32_t size, const std::function<bool(const Sink&)>& source) {
  final = false;
  if (command("MAIL FROM:<" + safe(sender) + ">" + (takesSize ? " SIZE=" + std::to_string(size) : "")) != 250) return refuse("The message was refused.");
  for (const Address& address : recipients) {
    const int code = command("RCPT TO:<" + safe(address.address) + ">");
    if (code != 250 && code != 251) return refuse("Nothing was sent, because " + address.address + " was refused.");
  }
  if (command("DATA") != 354) return refuse("The message was refused.");
  DotStuffer stuffer;
  const bool isComplete = source([&](std::string_view piece) {
    const std::string text = stuffer.stuff(piece);
    return !cancelled && connection.write(text.data(), text.size());
  });
  if (!isComplete) {
    close();  // Without its end, the server throws the message away.
    return fail("The message could not be sent completely.");
  }
  const std::string end = stuffer.end();
  const int code = connection.write(end.data(), end.size()) ? answer() : 0;
  if (code == 0) {
    // Trying again by itself might deliver it twice. The user can find out, or decide.
    close();
    return fail("The connection ended before the server confirmed the message. It may have arrived all the same.", true);
  }
  if (code != 250) return refuse("The message was refused.");
  command("QUIT");
  close();
  final = false;
  return true;
}

}  // namespace cyborg::mail
