#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "MailText.h"

namespace cyborg::mail {

// What a list of messages shows.
struct Summary {
  uint32_t uid = 0;            // Names the message within its folder. Zero for one that was read from a file.
  Address from;
  std::vector<Address> to;
  std::string subject;
  int64_t dateUtc = 0;
  uint32_t size = 0;
  bool isSeen = false;
  bool isFlagged = false;
  bool isAnswered = false;
  bool hasAttachments = false;  // As far as the headers tell.
};

// A piece of a message that holds text or a file.
struct Part {
  std::string section;         // Its place as IMAP names it, such as "1.2".
  std::string type;            // "text/plain"
  std::string charset;
  std::string name;            // Of a file; may be empty.
  Encoding encoding = Encoding::Plain;
  uint32_t size = 0;           // As it travels.
  bool isAttachment = false;
  uint32_t offset = 0;         // Within the file, for a message that was read from one.

  uint32_t unpackedSize() const { return encoding == Encoding::Base64 ? size / 4 * 3 - size / 78 * 2 : size; }  // Roughly.
  std::string fileName() const;  // Fit for a file system, and never empty.
};

// A link, with the address it really leads to.
struct Link {
  std::string text;
  std::string address;
};

struct Body {
  std::string text;
  std::vector<Link> links;
  bool isCut = false;
  bool wasFormatted = false;   // The message came as a web page; text is what it says.
  int hiddenPictures = 0;      // That would have been fetched from a server.
};

struct Message {
  Summary summary;
  std::vector<Address> replyTo, cc;
  std::string messageId, references;
  std::vector<Part> parts;
  Body body;

  std::vector<const Part*> attachments() const;
  const Part* textPart() const;  // The best one to read; nullptr when there is none.
};

void fillFromHeaders(Message& message, const Headers& headers);
Summary summaryFrom(const Headers& headers);

inline constexpr size_t largestText = 256 * 1024;   // Of a body as it travels. The rest is left out.
Body plainBody(std::string_view text, bool isFlowed);
Body formattedBody(std::string_view html);
Body bodyFrom(const Part& part, std::string_view travelled, bool isCut);

// Finds the parts of a message that arrives in pieces, without keeping them.
class PartFinder {
 public:
  void feed(std::string_view piece);
  void finish();
  const std::string& headerBlock() const { return firstHeaders; }
  const std::vector<Part>& parts() const { return found; }

 private:
  struct Container {
    std::string boundary;
    std::string section;
    int children = 0;
  };

  void takeLine(std::string_view line, uint32_t start);
  void beginPart(const std::string& section);
  void endPart(uint32_t at);
  void readHeaders(uint32_t bodyStart);

  std::string pending;
  uint32_t position = 0;       // Of the start of what is pending.
  std::string headers, firstHeaders, section;
  std::vector<Container> containers;
  std::vector<Part> found;
  bool isInHeaders = true;
  bool isInPart = false;
  bool isFirst = true;
  bool isLongLine = false;     // The rest of a line that was too long to keep.
};

// ---- Writing ----

struct Outgoing {
  struct Attachment {
    std::string path;          // A file, or a saved message that holds the part.
    std::string folder;        // Otherwise the message is still on the server.
    uint32_t uid = 0;
    Part part;                 // Copied as it is. Empty for a whole file.
    uint32_t bytes = 0;        // Unpacked, roughly for a part.
    std::string name;
    bool isWholeFile() const { return part.section.empty(); }
  };

  uint32_t id = 0;
  std::vector<Address> to, cc, bcc;
  std::string subject, text;
  std::string inReplyTo, references;
  std::string answeredFolder;  // Where the message is that this one answers, to mark it as answered.
  uint32_t answeredUid = 0;
  std::vector<Attachment> attachments;

  bool hasRecipients() const { return !to.empty() || !cc.empty() || !bcc.empty(); }
  bool isEmpty() const { return !hasRecipients() && subject.empty() && text.empty() && attachments.empty(); }
  uint64_t travellingBytes() const;  // Roughly.
};

using Sink = std::function<bool(std::string_view piece)>;  // False when it has no place to go.
using PartReader = std::function<bool(const Outgoing::Attachment& attachment, const Sink& sink)>;  // Delivers a file as it is, or a part as it travels.

// Writes the message as it travels. Says nothing about the watch, its clock's zone or its software. unique makes the
// message's own name; it should be random.
bool write(const Outgoing& mail, const Address& sender, int64_t utcSeconds, const std::string& unique, const PartReader& readPart, const Sink& sink);

enum class Answer : uint8_t { Sender, Everyone, Forward };
// What an answer starts with: recipients, subject, and the other message quoted below.
Outgoing answerTo(const Message& message, const std::string& folder, Answer kind, const Address& self, const std::string& whenText, const std::string& signature);

std::string mediaTypeOf(std::string_view fileName);
std::string safeFileName(std::string_view name, const std::string& otherwise);

}  // namespace cyborg::mail
