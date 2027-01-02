#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "../unit/Check.h"
#include "Robot.h"

using namespace cyborg;

namespace {

std::string fileFrom(const std::string& name) {
  std::ifstream stream(std::string(MEDIA_FOLDER) + "/" + name, std::ios::binary);
  std::stringstream text;
  text << stream.rdbuf();
  return text.str();
}

constexpr const char* frontPage = R"(<!doctype html><html lang=en><head><meta charset=utf-8><title>Garden News</title><link rel=stylesheet href="/style.css"></head><body>
<header><h1>Garden News</h1><nav><a href="/">Home</a> <a href="/about">About</a> <a href="/form">Contact</a></nav></header>
<article><h2>Bees like blue flowers</h2><p>Researchers watched <b>four hundred bees</b> over a <i>whole summer</i>, and most of them went for <a href="/story">blue flowers</a> first.</p>
<img src="/bee.png" alt="A bee on a flower"><ul><li>Lavender<li>Borage<li>Cornflower</ul>
<table border=1><tr><th>Plant<th>Visits<tr><td>Lavender<td>1200<tr><td>Borage<td>950</table>
<blockquote>Plant something blue.</blockquote><pre>water(plants);</pre></article><p><a href="/files/song.mp3">A song about bees</a> · <a href="/moved">Old address</a> · <a href="/late#end">The end</a></p>
<details><summary>More</summary><p>Hidden words.</p></details></body></html>)";

constexpr const char* formPage = R"(<title>Contact</title><form action="/send" method=post><p><label>Name <input name=who placeholder="Your name"></label></p>
<p><label><input type=checkbox name=news checked> Send me news</label></p><p><input type=radio name=size value=s id=s><label for=s>Small</label> <input type=radio name=size value=l id=l checked><label for=l>Large</label></p>
<p><select name=colour><option value=r>Red<option value=b>Blue</select></p><p><button>Send it</button></p></form>)";

constexpr const char* results = R"(<html><head><title>bees at DuckDuckGo</title><link rel=stylesheet href="//duckduckgo.com/h.css"></head><body><form action="/html/" method=post><input name=q value=bees><input type=submit value=S></form>
<div id=links><div class="result web-result"><h2 class=result__title><a class=result__a href="//duckduckgo.com/l/?uddg=https%3A%2F%2Fgarden.example%2Fstory&amp;rut=1">Bees and flowers</a></h2><a class=result__url href=x>garden.example/story</a><a class=result__snippet href=x>What <b>bees</b> like to visit in the summer.</a></div>
<div class=nav-link><form action="/html/" method=post><input type=submit value=Next><input type=hidden name=q value=bees><input type=hidden name=s value=10></form></div></div></body></html>)";

struct Site {
  int posts = 0;
  std::string lastBody;
  std::map<std::string, std::string> cookies;  // Sent for each address.
  std::vector<std::string> asked;
};
Site site;

bool serve(const HttpRequest& request, host::State::WebPage& page) {
  const auto is = [&](const std::string& address) { return request.url == address; };
  site.asked.push_back(request.url);
  site.cookies[request.url].clear();
  for (const auto& [name, value] : request.headers) {
    if (name == "Cookie") site.cookies[request.url] = value;
  }
  page.headers.contentType = "text/html; charset=utf-8";
  if (is("https://garden.example/")) {
    page.body = frontPage;
    page.headers.cookies = {"visit=1; Path=/"};
  } else if (is("https://garden.example/style.css")) {
    page.headers.contentType = "text/css";
    page.body = "body{background:#fffbe8}h1{color:#205030;border-bottom:2px solid #80a080}nav a{margin-right:10px}blockquote{background:#e0f0e0;padding:8px;border-left:4px solid green}";
  } else if (is("https://garden.example/bee.png")) {
    page.headers.contentType = "image/png";
    page.body = fileFrom("rgb.png");
  } else if (is("https://garden.example/story")) {
    page.body = "<title>Blue flowers</title><nav><a href=/>Home</a></nav><div class=sidebar>Buy a shovel</div><article><h1>Blue flowers</h1>";
    for (int index = 0; index < 30; ++index) page.body += "<p>Paragraph " + std::to_string(index) + " about bees, flowers, gardens, and everything that grows there in the long days of summer, when nobody hurries.</p>";
    page.body += "</article>";
  } else if (is("https://garden.example/moved")) {
    page.status = 302;
    page.headers.location = "/story#x";
  } else if (is("https://garden.example/loop")) {
    page.status = 301;
    page.headers.location = "/loop";
  } else if (is("https://garden.example/form")) {
    page.body = formPage;
  } else if (is("https://garden.example/send")) {
    ++site.posts;
    site.lastBody = request.body;
    page.body = "<title>Thanks</title><p>Thank you for writing.</p>";
  } else if (is("https://garden.example/app")) {
    page.body = "<title>App</title><noscript>Please enable JavaScript.</noscript><div id=root></div><script src=/app.js></script>";
  } else if (is("https://garden.example/pictures")) {
    page.body = "<title>Pictures</title><body style='margin:0;background:#000'><img src=p/deep.png width=130><img src=p/interlaced.png width=130><img src=//garden.example/p/ink.jpg width=130><img data-src=/p/lossy.webp src='data:,' width=130>"
                "<img src='/p/logo.svg' width=130><img src=/p/away.gif width=130><img src=/p/missing.png width=130><img alt=''>";
  } else if (request.url.find("https://garden.example/p/") == 0) {
    const std::string name = request.url.substr(25);
    if (name == "away.gif") {
      page.status = 302;
      page.headers.location = "still.gif";
    } else if (name == "logo.svg") {
      page.headers.contentType = "image/svg+xml";
      page.body = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 40 30'><rect width='40' height='30' fill='#f0f'/></svg>";
    } else {
      page.headers.contentType = "image/" + name.substr(name.find('.') + 1);
      page.body = fileFrom(name);
      if (page.body.empty()) page.status = 404;
    }
  } else if (request.url.find("https://garden.example/pressed") == 0 || is("https://garden.example/later")) {
    page.body = "ok";
  } else if (is("https://garden.example/script")) {
    page.body = "<title>Script</title><body style='margin:0'><p style='margin:0 0 20px'>Top</p><button id=b style='width:200px;height:60px'>Press</button><script>let n = 0; b.onclick = () => { ++n; b.textContent = 'Pressed'; fetch('/pressed?n=' + n); };"
                "setTimeout(() => { fetch('/later'); while (true) {} }, 300);</script>";
  } else if (is("https://garden.example/files/song.mp3")) {
    page.headers.contentType = "audio/mpeg";
    page.body = fileFrom("vbr.mp3");
  } else if (request.url.find("https://garden.example/late") == 0) {
    page.body = "<title>Long</title>";
    for (int index = 0; index < 200; ++index) page.body += "<p>Line " + std::to_string(index);
    page.body += "<h2 id=end>The very end</h2><p>of it</p>";
  } else if (request.url.find("https://html.duckduckgo.com/html/") == 0) {
    page.body = results;
  } else if (request.url.find("https://api2.marginalia-search.com/search") == 0) {
    page.headers.contentType = "application/json";
    page.body = R"({"query":"moss","license":"CC-BY-NC-SA 4.0","results":[{"url":"https://garden.example/story","title":"Moss & more","description":"All about <moss>"}]})";
  } else if (request.url.find("http://plain.example/") == 0) {
    page.body = "<title>Plain</title><p>No secrets here.";
  } else if (request.url.find("https://bad.example/") == 0) {
    page.error = WebError::Insecure;
  } else {
    return false;
  }
  return true;
}

void connect() {
  robot::start();
  host::state().networks = {{"Cafe", -52, WifiSecurity::Open, 6}};
  host::state().web.clear();
  host::state().webServer = serve;
  site = {};
  robot::system().wifi.setEnabled(true);
  robot::system().wifi.connect("Cafe", "");
  CHECK(robot::waitFor([] { return robot::system().wifi.isConnected(); }));
}

void disconnect() {
  robot::home();
  host::state().webServer = nullptr;
  robot::system().wifi.setEnabled(false);
  robot::waitFor([] { return !robot::system().wifi.isConnected(); });
}

bool settle() {
  auto& system = robot::system();
  bool settled = false;
  for (int round = 0; round < 4; ++round) {
    settled = robot::waitFor([&] { return !system.web.isBusy() && !system.deepJobs.isBusy() && !system.workJobs.isBusy() && !system.fileJobs.isBusy(); }, 20000);
    robot::run(200);
  }
  return settled;
}

void go(const std::string& address) {
  robot::home();
  LaunchArguments arguments;
  arguments.text = address;
  robot::system().apps.open("browser", arguments);
  CHECK(settle());
}

// Opens the browser at its start page. It comes back to the page that was open last.
void openStart() {
  robot::home();
  robot::open("browser");
  if (!robot::sees("Search or address")) robot::back();
  CHECK(robot::sees("Search or address"));
}

size_t asked(const std::string& part) {
  return static_cast<size_t>(std::count_if(site.asked.begin(), site.asked.end(), [&](const std::string& url) { return url.find(part) != std::string::npos; }));
}

}  // namespace

TEST(browserShowsAPage) {
  connect();
  robot::open("browser");
  robot::screenshot("browser-start");
  CHECK(robot::sees("Search the web") && robot::sees("DuckDuckGo"));
  robot::tapText("Search or address");
  robot::screenshot("browser-address");
  robot::typeText("garden.example");
  robot::pressKeypad(icons::enter);
  CHECK(settle());
  robot::screenshot("browser-page");
  CHECK(robot::sees("garden.example"));
  EQUAL(asked("garden.example/style.css"), 1u);
  EQUAL(asked("bee.png"), 1u);
  robot::drag(205, 380, 205, 60, 300);
  settle();
  robot::screenshot("browser-page-lower");
  robot::turn(ScreenOrientation::LeftEdgeUp);
  settle();
  robot::screenshot("browser-page-wide");
  robot::turn(ScreenOrientation::Portrait);
  settle();
  // Cookies of this visit come back; the menu knows the page.
  robot::drag(205, 60, 205, 400, 300);
  robot::tapText(icons::more);
  robot::screenshot("browser-menu");
  CHECK(robot::sees("Garden News") && robot::sees("Reader view"));
  robot::tapText("Add bookmark");
  go("https://garden.example/story");
  robot::tapText(icons::more);
  robot::tapText("Reader view");
  settle();
  robot::run(3000);
  robot::screenshot("browser-reader");
  robot::back();
  robot::tapText("Garden News");
  settle();
  EQUAL(site.cookies["https://garden.example/"], "");  // The jar went with the application.
  EQUAL(site.cookies["https://garden.example/bee.png"], "visit=1");
  disconnect();
}

TEST(browserFollowsLinksAndGoesBack) {
  connect();
  go("https://garden.example/moved");
  EQUAL(asked("/story"), 1u);
  CHECK(robot::sees("garden.example"));
  EQUAL(site.cookies["https://garden.example/story"], "");
  go("https://garden.example/loop");
  robot::screenshot("browser-loop");
  CHECK(robot::sees("did not open") && robot::sees("from one address to the next"));
  EQUAL(asked("/loop"), 11u);
  go("https://garden.example/late#end");
  robot::screenshot("browser-anchor");
  robot::tapText(icons::more);
  robot::tapText("Find on page");
  robot::typeText("line 17");
  robot::pressKeypad(icons::enter);
  settle();
  robot::screenshot("browser-find");
  CHECK(robot::sees("1 of 11"));
  robot::tapText(icons::arrowDown);
  CHECK(robot::sees("2 of 11"));
  robot::back();
  robot::back();
  CHECK(robot::sees("Search or address"));
  disconnect();
}

TEST(browserSearches) {
  connect();
  go("blue bees");
  EQUAL(asked("html.duckduckgo.com/html/?q=blue+bees"), 1u);
  EQUAL(asked("duckduckgo.com/h.css"), 0u);
  robot::screenshot("browser-search");
  // The first result leads straight to the page, without the search engine's detour.
  robot::tap(120, 97);
  settle();
  robot::screenshot("browser-from-search");
  EQUAL(asked("uddg="), 0u);
  EQUAL(asked("garden.example/story"), 1u);
  robot::back();
  settle();
  EQUAL(asked("html.duckduckgo.com"), 1u);  // From memory.
  openStart();
  robot::tapText(icons::more);
  robot::tapText("Settings");
  robot::screenshot("browser-settings");
  robot::tapText("DuckDuckGo");
  robot::tapText("Marginalia", 1);  // After the explanation.
  CHECK(robot::sees("Shared by everyone"));
  robot::back();
  robot::tapText("Search or address");
  robot::typeText("moss");
  robot::pressKeypad(icons::enter);
  settle();
  robot::screenshot("browser-marginalia");
  EQUAL(asked("api2.marginalia-search.com/search?query=moss"), 1u);
  openStart();
  CHECK(!robot::sees("moss"));  // Searches are not kept.
  robot::tapText(icons::more);
  robot::tapText("Settings");
  robot::tapText("Marginalia");
  robot::tapText("DuckDuckGo", 1);
  disconnect();
}

TEST(browserFillsInForms) {
  connect();
  go("https://garden.example/form");
  robot::screenshot("browser-form");
  robot::tap(150, 74);
  robot::typeText("ada");
  robot::pressKeypad(icons::enter);
  settle();
  robot::tap(40, 132);
  robot::screenshot("browser-form-filled");
  // The button is found by looking down the left edge.
  for (int y = 180; y < 420 && site.posts == 0; y += 25) {
    robot::tap(60, y);
    if (robot::sees("Blue")) robot::tapText("Blue");
    settle();
  }
  EQUAL(site.posts, 1);
  CHECK(site.lastBody.find("who=ada") != std::string::npos);
  CHECK(site.lastBody.find("news=") == std::string::npos);
  CHECK(site.lastBody.find("colour=b") != std::string::npos);
  robot::screenshot("browser-form-sent");
  // Going back and forth sends nothing again; loading again asks first.
  robot::back();
  settle();
  robot::tapText(icons::arrowRight);
  settle();
  EQUAL(site.posts, 1);
  robot::tapText(icons::refresh);
  CHECK(robot::sees("Send the form again?"));
  robot::tapText("Send again");
  settle();
  EQUAL(site.posts, 2);
  disconnect();
}

TEST(browserSaysWhatIsWrong) {
  connect();
  go("https://bad.example/");
  robot::screenshot("browser-unsafe");
  CHECK(robot::sees("not safe") && !robot::sees("without encryption"));
  go("https://garden.example/app");
  robot::screenshot("browser-script");
  CHECK(robot::sees("needs JavaScript"));
  robot::tapText("Show what there is");
  robot::run(300);
  CHECK(!robot::sees("Show what there is"));
  go("http://plain.example/");
  robot::screenshot("browser-insecure");
  CHECK(robot::sees("Not secure"));
  go("https://nowhere.example/");
  CHECK(robot::sees("did not open"));
  disconnect();
  go("https://garden.example/");
  robot::screenshot("browser-offline");
  CHECK(robot::sees("No connection"));
  robot::home();
}

TEST(browserShowsPictures) {
  connect();
  go("https://garden.example/pictures");
  robot::run(500);
  settle();
  robot::screenshot("browser-pictures");
  for (const char* name : {"deep.png", "interlaced.png", "ink.jpg", "lossy.webp", "logo.svg", "away.gif", "still.gif", "missing.png"}) EQUAL(asked(std::string("/p/") + name), 1u);
  const auto& screen = host::state().screen;
  CHECK(std::count(screen.begin(), screen.end(), 0xF81F) > 4000);  // The drawing in one colour
  CHECK(std::count_if(screen.begin(), screen.end(), [](uint16_t value) { return value != 0; }) > 30000);
  disconnect();
}

TEST(browserRunsScripts) {
  connect();
  go("https://garden.example/script");
  robot::screenshot("browser-script-page");
  robot::tap(45, 100);
  settle();
  EQUAL(asked("/pressed?n=1"), 1u);
  // The endless loop is stopped, and meanwhile the watch goes on working.
  CHECK(robot::waitFor([] { return asked("/later") == 1; }));
  robot::tapText(icons::more);
  CHECK(robot::sees("Reader view"));
  robot::back();
  CHECK(settle());
  robot::tap(45, 100);
  settle();
  CHECK(robot::waitFor([] { return asked("/pressed?n=2") == 1; }));
  robot::screenshot("browser-script-running");
  disconnect();
}

TEST(browserDownloads) {
  connect();
  const std::filesystem::path folder = "/sdcard/Downloads";
  std::filesystem::remove_all(folder);
  go("https://garden.example/files/song.mp3");
  robot::screenshot("browser-download");
  CHECK(robot::sees("song.mp3") && robot::sees("Save to Downloads"));
  robot::tapText("Save to Downloads");
  settle();
  settle();
  EQUAL(std::filesystem::file_size(folder / "song.mp3"), fileFrom("vbr.mp3").size());
  CHECK(!std::filesystem::exists(folder / "song.mp3.part"));
  openStart();
  robot::tapText(icons::more);
  robot::tapText("Downloads");
  robot::run(800);
  robot::screenshot("browser-downloads");
  CHECK(robot::sees("song.mp3"));
  robot::tapText("song.mp3");
  CHECK(robot::sees("Open") && robot::sees("Show in File Explorer"));
  robot::home();
  std::filesystem::remove_all(folder);
  disconnect();
}

TEST(browserKeepsNothingUnasked) {
  connect();
  go("https://garden.example/");
  robot::home();
  robot::system().workJobs.submit([] {});
  settle();
  std::ifstream stream("/flash/system/browser.json");
  std::stringstream text;
  text << stream.rdbuf();
  CHECK(text.str().find("\"history\"") == std::string::npos);
  CHECK(!std::filesystem::exists("/flash/system/browser-cookies.json"));
  openStart();
  robot::tapText(icons::more);
  robot::tapText("Settings");
  robot::tapText("Keep history");
  robot::back();
  robot::home();
  go("https://garden.example/story");
  robot::back();
  robot::screenshot("browser-history");
  CHECK(robot::sees("Recent pages") && robot::sees("Blue flowers"));
  robot::tapText(icons::more);
  robot::tapText("Private browsing");
  robot::screenshot("browser-private");
  CHECK(!robot::sees("Recent pages") && robot::sees("Private browsing"));
  openStart();
  robot::tapText(icons::more);
  robot::tapText("Settings");
  robot::tapText("Keep history");
  robot::back();
  CHECK(!robot::sees("Blue flowers"));
  disconnect();
}

TEST(browserLeavesNothingBehind) {
  connect();
  const auto visit = [] {
    go("https://garden.example/");
    for (const char* page : {"https://garden.example/story", "https://garden.example/form", "https://garden.example/late", "https://garden.example/app", "https://bad.example/"}) {
      robot::system().apps.open("browser", {"", page});
      settle();
    }
    go("https://garden.example/story");
    robot::tapText(icons::more);
    robot::tapText("Reader view");
    settle();
    robot::back();
    settle();
    robot::home();
    settle();
    site.asked.clear();
    host::state().webDetails.clear();
  };
  for (int round = 0; round < 3; ++round) visit();
  const size_t before = robot::interfaceMemory(), heapBefore = robot::otherMemory();
  for (int round = 0; round < 8; ++round) visit();
  const size_t after = robot::interfaceMemory(), heapAfter = robot::otherMemory();
  printf("  after eight more rounds: interface memory %zu bytes, was %zu; other memory %zu KB, was %zu\n", after, before, heapAfter / 1024, heapBefore / 1024);
  CHECK(after <= before + 512);
  CHECK(heapAfter <= heapBefore + 32 * 1024);
  disconnect();
}
