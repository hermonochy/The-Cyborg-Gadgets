#include "../host/MailServer.h"
#include "../../src/mail/ImapClient.h"
#include "../../src/mail/ImapValue.h"
#include "../../src/mail/MailMessage.h"
#include "../../src/mail/MailProviders.h"
#include "../../src/mail/SmtpClient.h"
#include "Check.h"

using namespace cyborg;
using namespace cyborg::mail;

namespace {

std::string crlf(std::string text) {
  for (size_t at = 0; (at = text.find('\n', at)) != std::string::npos; at += 2) text.replace(at, 1, "\r\n");
  return text;
}

PartFinder partsOf(const std::string& raw, size_t step) {
  PartFinder finder;
  for (size_t at = 0; at < raw.size(); at += step) finder.feed(std::string_view(raw).substr(at, step));
  finder.finish();
  return finder;
}

const std::string mixed = crlf(R"(Return-Path: <x@y.org>
From: =?utf-8?Q?J=C3=B6rg_M=C3=BCller?= <joerg@example.org>
To: "Lovelace, Ada" <ada@posteo.de>,
 bob@example.com
Cc: =?ISO-8859-1?Q?Andr=E9?= Pirard <pirard@example.be>
Subject: =?UTF-8?B?R3LDvMOfZQ==?=
 =?UTF-8?B?IGF1cyBLw7Zsbg==?=
Date: Wed, 30 Dec 2026 10:15:00 +0100
Message-ID: <abc@example.org>
References: <one@example.org> <two@example.org>
MIME-Version: 1.0
Content-Type: multipart/mixed; boundary="outer==_1"

This is a message in several parts.
--outer==_1
Content-Type: multipart/alternative; boundary=inner

--inner
Content-Type: text/plain; charset=iso-8859-1
Content-Transfer-Encoding: quoted-printable

Sch=F6ne Gr=FC=
=DFe
--inner
Content-Type: text/html; charset=utf-8

<html><body><p>Sch&ouml;ne <b>Gr&uuml;&szlig;e</b></p></body></html>
--inner--

--outer==_1
Content-Type: image/png; name="=?utf-8?Q?Bild_=C3=A4.png?="
Content-Transfer-Encoding: base64
Content-Disposition: attachment; filename*0*=utf-8''Bild%20;
 filename*1*=%C3%A4.png

iVBORw0KGgoAAAAN
SUhEUg==
--outer==_1--
epilogue
)");

}  // namespace

TEST(mailBodiesAreUnpacked) {
  EQUAL(encodeBase64("Hello, World!"), "SGVsbG8sIFdvcmxkIQ==");
  EQUAL(encodeBase64(""), "");
  std::string all;
  for (int value = 0; value < 256; ++value) all += static_cast<char>(value);
  EQUAL(decodeBase64(encodeBase64(all)), all);
  EQUAL(decodeBase64("SGVs\r\nbG8*s!"), "Hello,");
  EQUAL(BodyDecoder(Encoding::QuotedPrintable).decode(encodeQuotedPrintable(all.substr(32) + "\nend. \n= \xC3\xA4"), true), all.substr(32) + "\r\nend. \r\n= \xC3\xA4");
  for (size_t start = 0, end; (end = encodeQuotedPrintable(all.substr(32)).find("\r\n", start)) != std::string::npos; start = end + 2) CHECK(end - start <= 76);
  // Cut anywhere, the pieces give the same text.
  const std::string packed = "Sch=C3=B6n=\r\ner Tag =  \r\nheute =3D gut=";
  for (size_t step = 1; step < 9; ++step) {
    BodyDecoder decoder(Encoding::QuotedPrintable);
    std::string text;
    for (size_t at = 0; at < packed.size(); at += step) text += decoder.decode(packed.substr(at, step));
    text += decoder.decode("", true);
    EQUAL(text, "Schöner Tag heute = gut");
  }
}

TEST(mailHeadersAreRead) {
  EQUAL(decodeHeader("=?utf-8?Q?J=C3=B6rg_M=C3=BCller?= (privat)"), "Jörg Müller (privat)");
  EQUAL(decodeHeader("=?UTF-8?B?R3LDvMOfZQ==?=\r\n =?UTF-8?B?IGF1cyBLw7Zsbg==?="), "Grüße aus Köln");
  EQUAL(decodeHeader("=?utf-8?B?w?= =?utf-8?B?7Y=?="), decodeHeader("=?utf-8?B?w?= =?utf-8?B?7Y=?="));  // Nonsense, but no crash.
  EQUAL(decodeHeader("=?utf-8?Q?=C3?= =?utf-8?Q?=B6?="), "ö");  // A letter cut in two by the sender.
  EQUAL(decodeHeader("a =?broken b"), "a =?broken b");
  EQUAL(decodeHeader("plain\r\n text"), "plain text");
  const std::string title = "Grüße – und ein sehr langer Betreff, der über mehr als eine Zeile läuft 😀";
  EQUAL(decodeHeader(encodeHeader(title)), title);
  EQUAL(encodeHeader("Hello"), "Hello");
  CHECK(encodeHeader("One\r\nBcc: evil@example.org").find('\n') == std::string::npos);

  const std::vector<Address> people = parseAddresses("\"Lovelace, Ada\" <ada@posteo.de>, bob@example.com (Bob), Team: x@example.org, y@example.org;, <broken, =?utf-8?Q?=C3=84?= <z@example.org>");
  EQUAL(people.size(), 5u);
  EQUAL(people[0].name, "Lovelace, Ada");
  EQUAL(people[1].address, "bob@example.com");
  EQUAL(people[2].address, "x@example.org");
  EQUAL(people[4].name, "Ä");
  EQUAL(formatAddress(people[0]), "\"Lovelace, Ada\" <ada@posteo.de>");
  EQUAL(formatAddress({"", "a@b.org"}), "a@b.org");
  EQUAL(parseAddresses(formatAddress({"Zoë \"Z\"", "z@example.org"}))[0].name, "Zoë \"Z\"");
  CHECK(isMailAddress("a.b+c@example.org") && !isMailAddress("a@b") && !isMailAddress("a b@example.org") && !isMailAddress("@example.org") && !isMailAddress("a@b@example.org") && !isMailAddress("a@example..org"));
  CHECK(!isMailAddress("a\r\nRCPT@example.org"));

  EQUAL(mainValue("Text/HTML; charset=x"), "text/html");
  EQUAL(parameter("text/plain; charset=\"utf-8\"; format=flowed", "format"), "flowed");
  EQUAL(parameter("attachment; filename*0*=utf-8''Bild%20; filename*1*=%C3%A4.png", "filename"), "Bild ä.png");
  EQUAL(parameter("attachment; filename=\"a \\\"b\\\";c.txt\"", "filename"), "a \"b\";c.txt");
  EQUAL(parameter("attachment", "filename"), "");

  EQUAL(parseDate("Wed, 30 Dec 2026 10:15:00 +0100"), 1798622100);
  EQUAL(parseDate("30-Dec-2026 10:15:00 +0100"), 1798622100);
  EQUAL(parseDate(" 1-Jan-2027 00:00:00 -0530"), 1798781400);
  EQUAL(parseDate("30 December 2026 09:15 GMT"), 1798622100);
  EQUAL(parseDate("Wed, 30 Dec 26 09:15:00 +0000 (UTC)"), 1798622100);
  EQUAL(parseDate("yesterday"), 0);
  EQUAL(formatDate(1798622100), "Wed, 30 Dec 2026 09:15:00 +0000");

  EQUAL(decodeFolderName("Entw&APw-rfe"), "Entwürfe");
  EQUAL(encodeFolderName("Entwürfe & 日本 😀"), "Entw&APw-rfe &- &ZeVnLA- &2D3eAA-");
  EQUAL(decodeFolderName(encodeFolderName("Entwürfe & 日本 😀")), "Entwürfe & 日本 😀");
}

TEST(partsOfAMessageAreFound) {
  for (const size_t step : {1u, 7u, 100u, 5000u}) {
    const PartFinder finder = partsOf(mixed, step);
    const std::vector<Part>& parts = finder.parts();
    EQUAL(parts.size(), 3u);
    if (parts.size() != 3) return;
    EQUAL(parts[0].section, "1.1");
    EQUAL(parts[0].charset, "iso-8859-1");
    EQUAL(parts[1].type, "text/html");
    EQUAL(parts[2].section, "2");
    EQUAL(parts[2].name, "Bild ä.png");
    CHECK(parts[2].isAttachment && !parts[0].isAttachment);
    EQUAL(readableText(BodyDecoder(parts[0].encoding).decode(mixed.substr(parts[0].offset, parts[0].size), true), parts[0].charset), "Schöne Grüße");
    EQUAL(BodyDecoder(parts[2].encoding).decode(mixed.substr(parts[2].offset, parts[2].size), true).substr(1, 3), "PNG");
    Message message;
    fillFromHeaders(message, Headers(finder.headerBlock()));
    EQUAL(message.summary.subject, "Grüße aus Köln");
    EQUAL(message.summary.from.name, "Jörg Müller");
    EQUAL(message.summary.to.size(), 2u);
    EQUAL(message.cc[0].name, "André Pirard");
    EQUAL(message.summary.dateUtc, 1798622100);
    CHECK(message.summary.hasAttachments);
  }
  // Cut short or bent, it still ends.
  for (size_t length = 0; length < mixed.size(); length += 13) partsOf(mixed.substr(0, length), 50);
  std::string bent = mixed;
  uint32_t seed = 99;
  for (int round = 0; round < 300; ++round) {
    seed = seed * 1103515245 + 12345;
    bent[seed % bent.size()] = static_cast<char>(seed >> 16);
    const PartFinder finder = partsOf(bent, 64);
    for (const Part& part : finder.parts()) CHECK(part.offset + part.size <= bent.size());
  }
  // Boxes in boxes in boxes.
  std::string nested;
  for (int level = 0; level < 60; ++level) nested += "Content-Type: multipart/mixed; boundary=b" + std::to_string(level) + "\r\n\r\n--b" + std::to_string(level) + "\r\n";
  partsOf(nested + "Content-Type: text/plain\r\n\r\ndeep", 100);
}

TEST(formattedMailBecomesReadableText) {
  const Body body = formattedBody(R"x(<html><head><title>x</title><style>p{color:red}</style></head><body>
    <div style="display:none">Secret preview &zwnj;&nbsp;</div>
    <h1>Your   order</h1><p>Hello&nbsp;Ada,<br>it has been <a href="https://shop.example/track?id=7&utm_source=mail">sent</a>.</p>
    <table><tr><td>Lamp</td><td>12 €</td></tr><tr><td>Sum</td><td>12 €</td></tr></table>
    <ul><li>One</li><li>Two</li></ul><blockquote><p>You wrote</p>this</blockquote>
    <img src="https://track.example/pixel.gif" width=1 height=1><img src="cid:logo" alt="Shop logo">
    <a href="javascript:alert(1)">no</a><script>evil()</script></body></html>)x");
  EQUAL(body.text, "Your order\n\nHello Ada,\nit has been sent.\n\nLamp 12 €\nSum 12 €\n\n• One\n• Two\n\n> You wrote\n\n> this\n\n[Shop logo] no");
  EQUAL(body.links.size(), 1u);
  EQUAL(body.links[0].text, "sent");
  EQUAL(body.hiddenPictures, 1);
  std::string deep;
  for (int level = 0; level < 5000; ++level) deep += "<div><b>";
  formattedBody(deep + "text");
  formattedBody("");
  formattedBody("<");
}

TEST(plainMailIsMadeToFit) {
  const Body body = plainBody("Dear Ada,\n\nthis is a line that a program has broken after some seventy or so\nletters, as they do.\nShort line.\nhttps://example.org/a?b=c. See <http://example.com/x(1)>!\n\n\n\n> quoted text\n>> older\n", false);
  EQUAL(body.text, "Dear Ada,\n\nthis is a line that a program has broken after some seventy or so letters, as they do.\nShort line.\nhttps://example.org/a?b=c. See <http://example.com/x(1)>!\n\n> quoted text\n>> older");
  EQUAL(body.links.size(), 2u);
  EQUAL(body.links[0].address, "https://example.org/a?b=c");
  EQUAL(body.links[1].address, "http://example.com/x(1)");
  EQUAL(plainBody("One \ntwo\n -- \n", true).text, "One two\n--");
}

TEST(writtenMailCanBeReadAgain) {
  Outgoing mail;
  mail.to = {{"Jörg", "joerg@example.org"}, {"", "bob@example.com"}};
  mail.bcc = {{"", "secret@example.org"}};
  mail.subject = "Grüße & more";
  mail.text = "Hällo,\n.a line that starts with a dot\n" + std::string(200, 'x') + "\nbye";
  mail.inReplyTo = "<abc@example.org>";
  mail.references = "<one@example.org> <abc@example.org>";
  Outgoing::Attachment file;
  file.path = "/sdcard/Bild ä.png";
  file.name = "Bild ä.png";
  mail.attachments.push_back(file);
  Outgoing::Attachment forwarded;
  forwarded.folder = "INBOX";
  forwarded.uid = 3;
  forwarded.part.section = "2";
  forwarded.part.type = "application/pdf";
  forwarded.part.encoding = Encoding::Base64;
  forwarded.name = "report.pdf";
  mail.attachments.push_back(forwarded);
  std::string content;
  for (int value = 0; value < 1000; ++value) content += static_cast<char>(value * 7);
  std::string raw;
  const bool isDone = write(mail, {"Ada Lovelace", "ada@posteo.de"}, 1798622100, "0123456789abcdef",
                            [&](const Outgoing::Attachment& item, const Sink& sink) { return item.isWholeFile() ? sink(content.substr(0, 333)) && sink(content.substr(333)) : sink("UERG"); },
                            [&](std::string_view piece) { return raw += piece, true; });
  CHECK(isDone);
  for (size_t start = 0, end; (end = raw.find('\n', start)) != std::string::npos; start = end + 1) CHECK(end - start < 100 && end > 0 && raw[end - 1] == '\r');
  CHECK(raw.find("secret@") == std::string::npos);         // Hidden copies stay hidden.
  CHECK(raw.find("yborg") == std::string::npos && raw.find("atch") == std::string::npos && raw.find("X-Mailer") == std::string::npos && raw.find("User-Agent") == std::string::npos);
  CHECK(raw.find("Date: Wed, 30 Dec 2026 09:15:00 +0000") != std::string::npos);
  const PartFinder finder = partsOf(raw, 77);
  EQUAL(finder.parts().size(), 3u);
  Message message;
  fillFromHeaders(message, Headers(finder.headerBlock()));
  EQUAL(message.summary.subject, "Grüße & more");
  EQUAL(message.summary.from.name, "Ada Lovelace");
  EQUAL(message.messageId, "<0123456789abcdef@posteo.de>");
  EQUAL(message.references, "<one@example.org> <abc@example.org>");
  const auto unpacked = [&](size_t index) { return BodyDecoder(finder.parts()[index].encoding).decode(raw.substr(finder.parts()[index].offset, finder.parts()[index].size), true); };
  EQUAL(readableText(unpacked(0), "utf-8"), mail.text);
  EQUAL(finder.parts()[1].name, "Bild ä.png");
  EQUAL(unpacked(1), content);
  EQUAL(unpacked(2), "PDF");
}

TEST(answersStartWithWhatTheyAnswer) {
  Message message;
  message.summary.from = {"Jörg", "joerg@example.org"};
  message.summary.to = {{"Ada", "ada@posteo.de"}, {"Bob", "bob@example.com"}};
  message.cc = {{"", "eve@example.org"}, {"", "bob@example.com"}};
  message.summary.subject = "RE: AW: Plan";
  message.summary.uid = 5;
  message.messageId = "<m@example.org>";
  message.references = "<a@example.org>";
  message.body.text = "Line one\n> older\n\nLine two";
  Part part;
  part.section = "2";
  part.name = "plan.pdf";
  part.isAttachment = true;
  message.parts.push_back(part);
  const Address self{"Ada", "ADA@posteo.de"};

  const Outgoing reply = answerTo(message, "INBOX", Answer::Sender, self, "Monday", "Ada");
  EQUAL(reply.to.size(), 1u);
  EQUAL(reply.to[0].address, "joerg@example.org");
  CHECK(reply.cc.empty() && reply.attachments.empty());
  EQUAL(reply.subject, "Re: Plan");
  EQUAL(reply.references, "<a@example.org> <m@example.org>");
  CHECK(reply.text.find("-- \nAda") != std::string::npos);
  CHECK(reply.text.find("On Monday, Jörg wrote:\n> Line one\n>> older\n>\n> Line two\n") != std::string::npos);

  const Outgoing all = answerTo(message, "INBOX", Answer::Everyone, self, "Monday", "");
  EQUAL(all.cc.size(), 2u);  // Without oneself, and nobody twice.
  message.replyTo = {{"", "list@example.org"}};
  EQUAL(answerTo(message, "INBOX", Answer::Sender, self, "Monday", "").to[0].address, "list@example.org");

  const Outgoing forward = answerTo(message, "INBOX", Answer::Forward, self, "Monday", "");
  EQUAL(forward.subject, "Fwd: RE: AW: Plan");
  CHECK(!forward.hasRecipients());
  EQUAL(forward.attachments.size(), 1u);
  EQUAL(forward.attachments[0].uid, 5u);
  // An answer to one's own message goes on to those it was for.
  message.replyTo.clear();
  message.summary.from = self;
  EQUAL(answerTo(message, "Sent", Answer::Sender, self, "Monday", "").to.size(), 2u);
}

TEST(imapAnswersAreTakenApart) {
  const std::string wire = "* 12 FETCH (UID 77 FLAGS (\\Seen \\Flagged) BODY[HEADER.FIELDS (FROM TO)] {17}\r\nFrom: a@b.org\r\n\r\n X \"q\\\"uote\" NIL)\r\n* OK done {not a length}\r\n* LIST (\\HasNoChildren) \"/\" {3}\r\na\"b\r\nc1 OK [READ-WRITE] fine\r\n";
  for (size_t step = 1; step < 40; step += 3) {
    ImapAssembler assembler;
    std::string input;
    std::vector<ImapValue> answers;
    for (size_t at = 0; at < wire.size(); at += step) {
      input += wire.substr(at, step);
      while (assembler.take(input) == ImapAssembler::State::Complete) answers.push_back(assembler.response());
    }
    EQUAL(answers.size(), 4u);
    if (answers.size() != 4) return;
    const ImapValue& items = answers[0].at(3);
    EQUAL(items.after("UID")->number(), 77u);
    EQUAL(items.after("BODY[HEADER.FIELDS (FROM TO)]")->text, "From: a@b.org\r\n\r\n");
    EQUAL(items.after("X")->text, "q\"uote");
    CHECK(items.at(8).kind == ImapValue::Kind::Nil);
    EQUAL(answers[2].at(4).text, "a\"b");
    EQUAL(answers[3].at(2).text, "[READ-WRITE]");
  }
  ImapAssembler assembler;
  std::string huge = "* 1 FETCH (BODY[] {99999999}\r\n";
  CHECK(assembler.take(huge) == ImapAssembler::State::Damaged);
  ImapAssembler other;
  std::string deep = std::string(5000, '(') + "\r\n";
  CHECK(other.take(deep) == ImapAssembler::State::Complete);
  other.response();
  EQUAL(inQuotes("a\"b\\c\r\nd"), "\"a\\\"b\\\\cd\"");

  std::string text = "((\"TEXT\" \"PLAIN\" (\"CHARSET\" \"iso-8859-1\") NIL NIL \"QUOTED-PRINTABLE\" 120 4 NIL NIL NIL NIL)(\"TEXT\" \"HTML\" (\"CHARSET\" \"utf-8\") NIL NIL \"8BIT\" 900 20 NIL NIL NIL NIL) "
                     "\"ALTERNATIVE\" (\"BOUNDARY\" \"inner\") NIL NIL NIL)(\"IMAGE\" \"PNG\" (\"NAME\" \"=?utf-8?Q?=C3=A4.png?=\") NIL NIL \"BASE64\" 4000 NIL (\"ATTACHMENT\" (\"FILENAME\" \"=?utf-8?Q?=C3=A4.png?=\")) NIL NIL)"
                     "(\"MESSAGE\" \"RFC822\" NIL NIL NIL \"7BIT\" 500 (NIL NIL NIL NIL NIL NIL NIL NIL NIL NIL) (\"TEXT\" \"PLAIN\" NIL NIL NIL \"7BIT\" 10 1 NIL NIL NIL NIL) 12 NIL (\"attachment\" NIL) NIL NIL) \"MIXED\" (\"BOUNDARY\" \"outer\") NIL NIL NIL\r\n";
  ImapAssembler third;
  CHECK(third.take(text) == ImapAssembler::State::Complete);
  const std::vector<Part> parts = partsFrom(third.response());
  EQUAL(parts.size(), 4u);
  EQUAL(parts[0].section, "1.1");
  CHECK(parts[0].encoding == Encoding::QuotedPrintable);
  EQUAL(parts[1].section, "1.2");
  EQUAL(parts[2].name, "ä.png");
  EQUAL(parts[2].size, 4000u);
  CHECK(parts[2].isAttachment && parts[3].isAttachment);
  EQUAL(parts[3].type, "message/rfc822");
}

TEST(imapClientDoesItsWork) {
  const auto box = host::startMailService();
  for (int count = 1; count <= 40; ++count) {
    box->add("INBOX", "From: Sender " + std::to_string(count) + " <s@example.org>\nTo: ada@posteo.de\nSubject: Number " + std::to_string(count) + "\nDate: Wed, 30 Dec 2026 10:15:00 +0100\n", "Text " + std::to_string(count) + "\n", count % 2 == 0);
  }
  const std::atomic<bool> cancelled{false};
  ImapClient client(cancelled);
  CHECK(!client.open({"posteo.de", 993, "ada@posteo.de", "wrong"}));
  CHECK(client.wasRefused());
  CHECK(client.problem().find("not accepted") != std::string::npos);
  CHECK(client.open({"posteo.de", 993, "ada@posteo.de", "correct horse"}));
  std::vector<Folder> folders;
  CHECK(client.folders(folders));
  EQUAL(folders.size(), 6u);
  CHECK(folders[0].role == FolderRole::Inbox && folders[1].role == FolderRole::Sent && folders[2].role == FolderRole::Drafts);
  EQUAL(folders[2].shown, "Entwürfe");
  EQUAL(folders.back().shown, "Archive");
  FolderState state;
  CHECK(!client.select("Nowhere", state) && client.isOpen());
  CHECK(client.select("INBOX", state));
  EQUAL(state.messages, 40u);
  EQUAL(state.nextUid, 41u);
  std::vector<Summary> list;
  CHECK(client.summaries(31, 40, list));
  EQUAL(list.size(), 10u);
  EQUAL(list[0].subject, "Number 40");
  EQUAL(list[0].from.name, "Sender 40");
  EQUAL(list[0].dateUtc, 1798622100);
  CHECK(list[0].isSeen && !list[1].isSeen);
  uint32_t unread = 0;
  CHECK(client.unreadCount(unread));
  EQUAL(unread, 20u);
  std::vector<uint32_t> uids;
  CHECK(client.newUids(38, uids));
  EQUAL(uids.size(), 1u);
  CHECK(client.newUids(41, uids) && uids.empty());
  CHECK(client.search("Number 7", uids));
  EQUAL(uids.size(), 1u);
  CHECK(client.search("Grüße", uids) && uids.empty());

  Message message;
  CHECK(client.describe(39, message));
  EQUAL(message.parts.size(), 1u);
  std::string piece;
  CHECK(client.fetch(39, "1", 0, 1000, piece));
  EQUAL(piece, "Text 39\r\n");
  CHECK(client.fetch(39, "1", 5, 2, piece) && piece == "39");
  CHECK(client.setFlag(39, "\\Seen", true));
  CHECK(box->folders["INBOX"].messages[38].flags.count("\\Seen") == 1);
  CHECK(client.moveTo(39, "Trash"));
  EQUAL(box->folders["Trash"].messages.size(), 1u);
  CHECK(client.erase(40));
  EQUAL(box->folders["INBOX"].messages.size(), 38u);
  CHECK(!client.describe(39, message) && client.isOpen());
  CHECK(client.append("Sent", 12, [](const Sink& sink) { return sink("Subject: ") && sink("x\r\n"); }));
  EQUAL(box->folders["Sent"].messages.back().raw, "Subject: x\r\n");
  // Fewer bytes than announced would leave both sides waiting for each other.
  CHECK(!client.append("Sent", 100, [](const Sink& sink) { return sink("short"); }) && !client.isOpen());

  // An old server: no quick sign-in, no moving.
  box->abilities = "IMAP4rev1";
  CHECK(client.open({"posteo.de", 993, "ada@posteo.de", "correct horse"}));
  CHECK(client.select("INBOX", state) && client.moveTo(1, "Trash"));
  EQUAL(box->folders["Trash"].messages.size(), 2u);
  box->leaveAll();
  CHECK(!client.unreadCount(unread) && !client.isOpen());
  host::state().secureServer = nullptr;
}

TEST(smtpClientSendsWhatItShould) {
  const auto box = host::startMailService();
  const std::atomic<bool> cancelled{false};
  SmtpClient client(cancelled);
  CHECK(!client.open({"posteo.de", 465, "ada@posteo.de", "wrong"}));
  CHECK(client.problem().find("535") != std::string::npos);
  CHECK(client.open({"posteo.de", 465, "ada@posteo.de", "correct horse"}));
  const std::string text = "Subject: x\r\n\r\n.dot\r\n..two\r\nend\n.";
  CHECK(client.send("ada@posteo.de", {{"", "bob@example.com"}, {"", "eve@example.org"}}, static_cast<uint32_t>(text.size()), [&](const Sink& sink) {
    for (const char letter : text) {
      if (!sink({&letter, 1})) return false;
    }
    return true;
  }));
  EQUAL(box->sent.size(), 1u);
  EQUAL(box->sent[0].to.size(), 2u);
  EQUAL(box->sent[0].data, "Subject: x\r\n\r\n.dot\r\n..two\r\nend\r\n.\r\n");
  for (const std::string& line : box->commands) CHECK(!line.starts_with("EHLO") || line == "EHLO [127.0.0.1]");

  box->refusedRecipient = "nobody@example.com";
  CHECK(client.open({"posteo.de", 465, "ada@posteo.de", "correct horse"}));
  CHECK(!client.send("ada@posteo.de", {{"", "bob@example.com"}, {"", "nobody@example.com"}}, 5, [](const Sink& sink) { return sink("hello"); }));
  CHECK(client.isFinal() && client.problem().find("nobody@example.com") != std::string::npos);
  EQUAL(box->sent.size(), 1u);
  CHECK(client.open({"posteo.de", 465, "ada@posteo.de", "correct horse"}));
  CHECK(!client.send("ada@posteo.de", {{"", "bob@example.com"}}, 5, [](const Sink& sink) { return sink("hel"), false; }));
  EQUAL(box->sent.size(), 1u);  // Half a message is no message.
  // Without a confirmation nobody knows, so it must not go out again by itself.
  box->leavesUnconfirmed = true;
  CHECK(client.open({"posteo.de", 465, "ada@posteo.de", "correct horse"}));
  CHECK(!client.send("ada@posteo.de", {{"", "bob@example.com"}}, 5, [](const Sink& sink) { return sink("hello"); }));
  CHECK(client.isFinal() && client.problem().find("may have arrived") != std::string::npos);
  box->leavesUnconfirmed = false;
  // Addresses cannot smuggle in commands.
  CHECK(client.open({"posteo.de", 465, "ada@posteo.de", "correct horse"}));
  client.send("ada@posteo.de", {{"", "a@b.org>\r\nRCPT TO:<c@d.org"}}, 5, [](const Sink& sink) { return sink("hello"); });
  for (const std::string& line : box->commands) CHECK(!line.starts_with("RCPT TO:<c@d.org"));
  host::state().secureServer = nullptr;
}

TEST(mailServicesAreKnown) {
  EQUAL(std::string(providerFor("ada@Posteo.de")->imapHost), "posteo.de");
  EQUAL(std::string(providerFor("x@disroot.org")->smtpHost), "disroot.org");
  EQUAL(std::string(providerFor("x@mailo.com")->imapHost), "mail.mailo.com");
  EQUAL(std::string(providerFor("x@mailo.com")->smtpHost), "mail.mailo.com");
  CHECK(providerFor("x@example.org") == nullptr);
  CHECK(objectionTo("x@proton.me").find("Proton") != std::string::npos);
  CHECK(objectionTo("x@tuta.com").find("Tuta") != std::string::npos);
  CHECK(!objectionTo("x@gmail.com").empty() && objectionTo("x@posteo.de").empty());
}
