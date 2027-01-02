# Privacy

*Settings > Privacy* decides how much the watch gives away about itself. It makes the watch harder to recognise and to follow. **It does not make anybody anonymous**; [what stays visible](#what-stays-visible) says why.

Nothing here has been measured with a radio receiver yet. How to do that is in [TESTING.md](TESTING.md#first-checks-for-version-32).

## Three levels

| | Open | **Balanced** (default) | Strict |
|---|---|---|---|
| Wi-Fi address (MAC) | From the factory, for life | Random, a new one every day for each network | Random, a new one for every connection |
| Name told to networks | The watch's name | Nothing | Nothing |
| Looking for networks | Calls out to all | Only listens | Only listens |
| Saved networks without a password | Joined by themselves | Joined by themselves | Only when you tap them |
| Wi-Fi | Always on | Always on | On only while something needs it, off a minute later |
| Bluetooth | Can always be found | Can be found while the *Gadgets* page is open | The same |
| Looking up the names of servers | By the network, readable for all on the way | Encrypted; by the network if that fails | Encrypted or not at all |
| Weather | For the exact place | For a point within about a kilometre | The same |

Every line can be changed by itself. The level then says *Your own choice*.

## Random addresses

Every Wi-Fi device signs what it sends with an address, usually one from the factory that never changes. Shops, stations and networks can recognise a visitor by it.

- **Before joining,** the watch has a random address, a new one each time the radio starts. A silent search does not even use it, because it sends nothing.
- **While joined,** the address follows the rule you chose:

| Rule | Meaning | Good for |
|---|---|---|
| One for each network | Always the same for this network, and useless to all others | Networks that only let in known addresses, or remember you for some days |
| New every day | As above, but only until midnight UTC | Everyday use. The router's list does not fill up |
| New for every connection | Never the same twice | Networks you do not trust. A small router may run out of addresses to hand out |
| Factory address | No protection | Networks that insist on it |

- The addresses are computed from a random secret that never leaves the watch. *In use now* shows the present one; tapping it makes a new secret, so that nothing connects old addresses with new ones.
- They are marked as made up, as the standard demands. Anyone can see *that* the address is random.
- **If the radio does not accept a random address, the watch does not connect at all** instead of using the real one, and says so.
- Bluetooth gets a random address at every start, whenever the *Gadgets* page opens, and every 15 minutes.

If your router only admits known devices, choose *One for each network* and enter the address that *In use now* shows.

## Encrypted name lookup

Before a connection, a device asks a server for the address that belongs to a name such as `example.org`. Ordinarily that question can be read by the network, the provider and everyone in between. The watch sends it through an encrypted connection instead (DNS over TLS, port 853) and fills it up to always the same length.

| Provider | |
|---|---|
| [Quad9](https://docs.quad9.net/services/) (default) | A foundation in Switzerland. Also refuses names known for malware |
| [Digitale Gesellschaft](https://www.digitale-gesellschaft.ch/dns/) | A digital rights society in Switzerland. Refuses nothing |

Both say that they do not record who asks. You trust them instead of your network. Mullvad's service is not offered, because its makers ended it in November 2026.

Names inside your own network, such as `printer` or `nas.local`, are still asked for there. So are the time servers, which come from the volunteers of [pool.ntp.org](https://www.ntppool.org/).

## Everywhere else

- **Browser:** marks that follow you from site to site (`utm_…`, `fbclid`, `gclid` and about 30 more) are taken out of addresses. The rest is in [BROWSER.md](BROWSER.md#privacy-and-security).
- **Mail:** pictures in messages are never fetched, so no sender learns when and where you read. The rest is in [MAIL.md](MAIL.md).
- **Impostors:** a network that has the name of yours but asks for no password is not joined.

## Screen lock

*Settings > Screen lock* sets a PIN of 4 to 10 digits. The locked watch shows its face, the time, and how many notifications there are, but not what they say. Alarms ring and can be stopped. The buttons switch the screen, volume and music, nothing else.

After five wrong PINs each further try has to wait, from 30 seconds up to 15 minutes. Restarting does not help. **A forgotten PIN can only be removed by erasing the watch**; the lock screen offers that.

The PIN is stored as a slow, salted digest. It protects the screen, not the memory: someone who opens the watch and reads the chip gets the files, the Wi-Fi passwords and the mail password. Flash encryption would prevent that, but cannot be undone and is not set up here.

## Erase traces

*Settings > Privacy > Erase traces* forgets, at once and in all applications:

- browser history, searches, cookies, saved pages
- words looked up, reading places in PDF files, calculations
- recent applications and notes, addresses you wrote mail to, mail held in memory
- notifications, the clipboard, finished downloads in the list

Your files, bookmarks, favourites, notes, places for the weather, drafts and settings stay.

## What stays visible

| | |
|---|---|
| **The radio itself** | A receiver nearby notices that something is sending. How it sends, and when, can single out a device whatever its address. Researchers have done this with phones that change theirs |
| **The internet address** | Websites and mail servers see that of the network. It leads to its owner and roughly to a town |
| **Where connections go** | Network and provider see the addresses of the servers, and mostly their names, because the name is sent openly at the start of an encrypted connection |
| **Accounts** | Whoever you sign in to knows who you are |
| **An open network's owner** | Sees everything a network sees |
| **The memory chip** | See above |

The strongest protection is still the simplest: Wi-Fi and Bluetooth off when they are not needed. *Strict* comes close to that by itself.

## For developers

| | |
|---|---|
| `services/RadioIdentity` | Which address is shown to whom |
| `hardware/WifiRadio` | `takeAddress()`: stops the interface, sets the address, starts it, checks the result |
| `services/WifiService` | `use()`: whoever needs the network holds one of these; without any, the radio may rest |
| `hardware/NameResolver`, `services/NameLookupService`, `web/DnsMessage` | Lookup. The network stack leaves a hook for this, so every connection uses it |
| `services/PrivacyLevel` | The three levels |
| `services/LockService`, `ui/LockScreen` | PIN |
| `AppDescriptor::eraseTraces` | What an application has to forget |
