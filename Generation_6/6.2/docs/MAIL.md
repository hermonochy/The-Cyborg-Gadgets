# Mail

*Mail* reads, writes and sends mail from the watch, with an account at a service that does not live from reading it. It talks to the service itself; there is no server of ours in between.

It was tried on an emulated ESP32-S3 against two established mail servers written by others ([pymap](https://github.com/icgood/pymap) and [aiosmtpd](https://github.com/aio-libs/aiosmtpd)). **It has not yet been tried with a real account or on a real watch.**

## Which services work

Any service that offers **IMAP on port 993 and SMTP on port 465**, both encrypted from the first byte. For these, the watch knows the servers and only needs address and password:

| Service | From | New account |
|---|---|---|
| **Mailo** | France | **Free, open to everybody.** See below |
| **Posteo** | Germany | Paid. If the usual password is refused, make an app password in its settings |
| **mailbox.org** | Germany | Paid. With two-factor sign-in, make an app password |
| **Disroot** | Netherlands | Free, but closed to new accounts on 30 December 2026 |
| **Riseup** | A collective | Free, by invitation |
| **Mailfence** | Belgium | Free accounts probably do not let the watch in |
| **Runbox** | Norway | Paid |
| **StartMail** | Netherlands | Paid. Needs a password made for a device |
| **Infomaniak** | Switzerland | Free, but asks for a phone number. Needs a password made for a device |
| **Another one** | | Enter its two servers; your own server works too |

### A free account: Mailo

Its free plan has 1 GB and allows IMAP and SMTP. Checked on its own pages on 30 December 2026, up to the page where an account is made; no account was made.

- Open mailo.com, *Sign up > Create a Mailo account > Mailo Free*.
- **At first it refuses confirmation mails** from shops, games and similar services, until Mailo has decided that the account is in honest use. Do not use it to register elsewhere.
- Its website shows advertising; the watch does not. It says that it does not read messages or sell data.
- An account not used for 12 months is deleted.
- Its settings can make an *application password* for the watch alone.

Port, server and password rules were taken from what the services and others publish. They can change.

**Proton Mail and Tuta cannot be used.** Both encrypt mail so that only their own programs can open it. Proton has a helper, the Bridge, that has to run on a computer and needs a paid account; Tuta offers nothing of the kind. The watch explains this when you enter such an address. Gmail and Outlook demand a sign-in on their website that the watch cannot do, and are what this application is meant to replace.

## Setting it up

1. *Mail > Set up*, choose the service, enter address and password.
2. *Sign in* tries both servers. Only when both accept the password is anything stored.

Use a password made for this device alone if the service offers that. You can then withdraw it when the watch is lost.

## Using it

| | |
|---|---|
| **Inbox** | The 25 latest messages; *Older messages* at the end loads more. Hold one to mark, star or delete it |
| **⋮ in a folder** | Refresh, search in names and subjects, all folders, settings |
| **Reading** | Arrow: reply. Bin: delete, which moves to the trash. ⋮: reply to all, forward, save, mark as unread, star, move, copy the text |
| **Attachments** | Tap: save to *Downloads*, or save and open. Pictures, PDF files, sound and text open on the watch |
| **Links** | Stand at the end with the place they really lead to. A warning shows when the text claims another one |
| **Writing** | Pencil. Recipients, copies and hidden copies, subject, text, files. In *Files*, hold a file: *Send by mail* |
| **Forward** | Takes the attachments along. They pass through the watch in a temporary file, which is deleted afterwards |
| **Leaving a message unfinished** | Asks whether to keep it as a draft. The home button keeps it without asking |
| **No connection** | Mail waits in the outbox and goes out with the next one. If the connection ends before the server has confirmed a message, the watch asks you instead of risking to send it twice |

**Saving:** *⋮ > Save on the watch* writes the complete message, attachments included, as an `.eml` file into the folder `Mail`, on the card or on internal storage without one. *Folders > Saved mail* opens it without a connection. Any mail program on a computer can open these files too.

## New mail

*⋮ > Mail settings*:

- **Look for new mail:** every 15 minutes to 4 hours, or only when Mail is opened. Looking switches Wi-Fi on for a moment, also while the screen is off and in light sleep. The watch does not leave deep sleep for it. Each look costs some battery; how much has not been measured.
- **Notifications:** on or off.
- **Show the sender:** off means that a notification only says *1 new message*.

There is no immediate delivery. That would need a connection that never ends.

If the server no longer accepts the password, the watch says so once and stops trying, so that the account is not locked.

## Privacy and security

| | |
|---|---|
| **What stays on the watch** | Nothing you read, unless you save it. Lists and the last eight messages are kept in memory and gone after a restart. Drafts, unsent mail and addresses you wrote to are stored; *Erase traces* removes the addresses, *Remove the account* everything |
| **Password** | Stored unencrypted in the memory chip, like Wi-Fi passwords. Never shown, never written to a log or a file |
| **Connection** | Always encrypted, certificate always checked. Servers that only encrypt on request (STARTTLS) are not used, because that request can be suppressed on the way |
| **Pictures from the internet** | Never fetched. The number of them is shown |
| **Formatted mail** | Only its text is shown. Style, scripts and forms are ignored |
| **What your mail tells others** | Your address and name, and the time in UTC. No name of the watch, no time zone, no program, no internet address added by the watch; your service may add things of its own |
| **End-to-end encryption** | None. OpenPGP and S/MIME are not supported, so your service, and that of the other side, could read the mail |

## Limits

| | |
|---|---|
| Accounts | One |
| Text of a message | The first 256 KB |
| Attachments | Any size when saving. Sending more than about 1 MB needs a memory card, because the message is put together there first; 24 MB at most |
| Writing | Plain text |
| Drafts | On the watch only, 20 at most |
| Letters | Those of the fonts: no Chinese, Japanese, Korean, Arabic or Hebrew, and few emoji |
| Not supported | OpenPGP, calendar invitations, rules, creating folders, address books of the service |

## For developers

| | |
|---|---|
| `hardware/SecureConnection` | An encrypted connection for anything but HTTP |
| `mail/MailText` | Encodings, headers, addresses, dates |
| `mail/MailMessage` | Parts, readable text, writing, answers |
| `mail/ImapValue`, `ImapClient`, `SmtpClient` | The two protocols |
| `mail/MailProviders` | The list of services |
| `services/MailService` | Account, order of work, outbox, looking for new mail |
| `apps/mail/` | Pages |

`tests/host/MailServer.h` is a small mail service for tests on a PC.
