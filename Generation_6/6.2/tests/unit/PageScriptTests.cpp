#include <map>

#include "../../src/core/CivilTime.h"
#include "../../src/web/HtmlParser.h"
#include "../../src/web/PageTools.h"
#include "../../src/web/Script.h"
#include "Check.h"

using namespace cyborg;
using namespace cyborg::web;

// The scripts of web pages, without a browser around them.
namespace {

struct PretendBrowser : ScriptHost {
  std::vector<Request> requests;
  std::vector<std::string> errors, addresses, told;
  std::string jar;
  std::map<NodeId, std::string> values;
  std::map<NodeId, bool> checks;
  Document* document = nullptr;

  void fetch(Request request) override { requests.push_back(std::move(request)); }
  void loadScript(NodeId, const Url&) override {}
  void loadSheet(NodeId, const Url&) override {}
  void navigate(const Url& url, bool) override { addresses.push_back(url.text()); }
  void goBack(int) override {}
  void rename(const Url&) override {}
  void setTitle(const std::string&) override {}
  void click(NodeId) override {}
  void submit(NodeId, NodeId) override {}
  void resetForm(NodeId) override {}
  void wake(uint32_t) override {}
  void scrollTo(int) override {}
  void log(bool isError, const std::string& text) override {
    if (isError) errors.push_back(text);
  }
  void tell(const std::string& text) override { told.push_back(text); }
  std::string cookies() override { return jar; }
  void setCookie(const std::string& text) override { jar = text; }
  bool boxOf(NodeId, Box& box) override {
    box = {0, 10, 100, 20};
    return true;
  }
  int scrollTop() override { return 0; }
  int pageHeight() override { return 1000; }
  std::string styleOf(NodeId, std::string_view) override { return ""; }
  bool pictureSize(NodeId, ImageSize&) override { return false; }
  std::string valueOf(NodeId control) override { return values.count(control) ? values[control] : std::string(document->attributeOr(control, Name::value)); }
  void setValue(NodeId control, const std::string& value) override { values[control] = value; }
  bool isChecked(NodeId control) override { return checks[control]; }
  void setChecked(NodeId control, bool isOn) override { checks[control] = isOn; }
};

struct ScriptedPage {
  Document document;
  Mutex lock;
  PretendBrowser browser;
  std::atomic<bool> cancelled{false};
  std::unique_ptr<PageScripts> scripts;

  explicit ScriptedPage(std::string_view html, ScriptLimits limits = {}) {
    ParserLimits parts;
    parts.largestScripts = 1024 * 1024;
    HtmlParser parser(document, parts);
    parser.feed(html);
    parser.finish();
    browser.document = &document;
    limits.stack = 200 * 1024;  // The checks for memory errors need much more than the watch.
    limits.userAgent = "Test";
    scripts = std::make_unique<PageScripts>(document, lock, browser, limits, cancelled);
    Url address;
    parseUrl("https://example.org/dir/page.html", address);
    CHECK(scripts->start(address, address, {}));
    std::vector<NodeId> all;
    for (NodeId id = document.root(); id != noNode; id = document.following(id, noNode)) {
      if (document.is(id, Name::script)) all.push_back(id);
    }
    for (const NodeId id : all) {
      bool isModule = false;
      if (PageScripts::isRunnable(document.attributeOr(id, Name::type), isModule)) scripts->run(id, document.textOf(id), "inline", isModule);
    }
    scripts->parsed();
    scripts->loaded();
  }
  std::string text(std::string_view id) const { return document.textOf(document.findById(id)); }
};

}  // namespace

TEST(pageScriptsChangeThePage) {
  ScriptedPage page(R"(<p id=a>before</p><button id=more>More</button><ul id=list></ul><p id=old-name>x</p><input id=field value=1>
    <script>document.getElementById('a').textContent = 'after'; let presses = 0;
    more.addEventListener('click', event => { ++presses; more.textContent = `Pressed ${presses}`; event.preventDefault(); });
    list.innerHTML = [1, 2, 3].map(n => `<li class="n${n}">${n * n}</li>`).join('');
    document.querySelector('.n2').remove(); field.addEventListener('input', () => { a.textContent = field.value; });
    var list2 = document.querySelectorAll('li').length; list.setAttribute('data-count', list2);</script>)");
  CHECK(page.browser.errors.empty());
  EQUAL(page.text("a"), "after");
  EQUAL(page.document.attributeOr(page.document.findById("list"), page.document.names.find("data-count")), "2");
  const NodeId button = page.document.findById("more"), field = page.document.findById("field");
  CHECK(page.scripts->isListening(PageScripts::click));
  CHECK(page.scripts->dispatch(button, "click"));
  CHECK(page.scripts->dispatch(button, "click"));
  EQUAL(page.text("more"), "Pressed 2");
  page.browser.values[field] = "typed";
  page.scripts->dispatch(field, "input");
  EQUAL(page.text("a"), "typed");
}

TEST(pageScriptsFetch) {
  ScriptedPage page(R"(<p id=a>-</p><script>fetch('../data.json?x=1', { method: 'POST', body: 'hello' }).then(r => r.json()).then(j => { a.textContent = j.name; }).catch(e => { a.textContent = 'failed'; });
    fetch('gone').then(() => {}, () => { document.title = 'gone'; });</script>)");
  EQUAL(page.browser.requests.size(), 2u);
  EQUAL(page.browser.requests[0].url.text(), "https://example.org/data.json?x=1");
  EQUAL(page.browser.requests[0].method, "POST");
  EQUAL(page.browser.requests[0].body, "hello");
  page.scripts->answer(page.browser.requests[0].number, "", 200, "https://example.org/data.json", "application/json", R"({"name":"\u00e9t\u00e9"})");
  EQUAL(page.text("a"), "été");
  page.scripts->answer(page.browser.requests[1].number, "no connection", 0, "", "", "");
  CHECK(page.browser.errors.empty());
}

// Nothing a page does may hold the watch up, take all its memory or end the program.
TEST(pageScriptsAreLimited) {
  ScriptLimits limits;
  limits.longestRunMs = 150;
  limits.budgetMs = 700;
  limits.memory = 1536 * 1024;
  const uint32_t startedAt = uptimeMs();
  ScriptedPage page(R"(<p id=a>-</p>
    <script>while (true) {}</script>
    <script>try { while (true) {} } catch (e) { a.textContent = 'caught'; } finally { a.textContent = 'caught'; }</script>
    <script>function deep() { return deep() + 1; } try { deep(); } catch (e) { a.textContent = 'too deep'; }</script>
    <script>const all = []; try { for (;;) all.push(new Array(1000).fill('text')); } catch (e) { all.length = 0; a.textContent += ', too much'; }</script>
    <script>/(a+)+$/.test('a'.repeat(40) + 'b');</script>
    <script>setInterval(() => { while (true) {} }, 1);</script>)",
                    limits);
  for (int turn = 0; turn < 20; ++turn) {
    sleepMs(5);
    page.scripts->runTimers();
  }
  CHECK(uptimeMs() - startedAt < 8000);
  CHECK(page.text("a").find("caught") == std::string::npos);
  CHECK(page.text("a").starts_with("too deep"));
  CHECK(page.browser.errors.size() >= 2);
}

TEST(pageScriptsSeeOnlyThePage) {
  ScriptedPage page(R"(<p id=a>-</p><script>const names = ['require', 'process', 'std', 'os', 'bjson', 'Deno', 'cyborg', 'watch', 'loadScript', 'scriptArgs', 'print'];
    a.textContent = names.filter(name => typeof globalThis[name] !== 'undefined' && name !== 'print').join(' ') || 'nothing';
    document.cookie = 'k=v'; location.href = 'file:///flash/system/wifi.json';</script>)");
  EQUAL(page.text("a"), "nothing");
  EQUAL(page.browser.jar, "k=v");
  CHECK(page.browser.addresses.empty());
}
