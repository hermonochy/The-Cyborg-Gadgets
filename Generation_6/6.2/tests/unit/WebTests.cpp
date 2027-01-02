#include <chrono>
#include <map>

#include "../../src/media/ImageSize.h"
#include "../../src/media/Inflater.h"
#include "../../src/web/Cookies.h"
#include "../../src/web/HtmlParser.h"
#include "../../src/web/Layout.h"
#include "../../src/web/PageTools.h"
#include "../../src/web/Reader.h"
#include "../../src/web/TextDecoder.h"
#include "../../src/web/Url.h"
#include "Check.h"

using namespace cyborg;
using namespace cyborg::web;

namespace {

// Every letter is ten pixels wide and every line twenty high.
struct SquareLetters : FontMetrics {
  uint8_t faceFor(const ComputedStyle& style) const override { return style.isBold ? 1 : 0; }
  int widthOf(uint8_t, uint32_t) const override { return 10; }
  int ascentOf(uint8_t) const override { return 15; }
  int descentOf(uint8_t) const override { return 5; }
};

struct Page {
  explicit Page(const std::string& html, size_t pieces = 1) {
    HtmlParser parser(document);
    for (size_t at = 0, step = html.size() / pieces + 1; at < html.size(); at += step) parser.feed(std::string_view(html).substr(at, step));
    parser.finish();
    styles = std::make_unique<StyleEngine>(document);
    for (NodeId id = document.root(); id != noNode; id = document.following(id, noNode)) {
      if (document.is(id, Name::style)) styles->addSheet(document[document[id].firstChild].text, document.attributeOr(id, Name::media));
    }
    styles->compute({});
  }
  std::unique_ptr<PageLayout> arrange(int width = 400) const {
    LayoutOptions options;
    options.width = width;
    options.scale = 1;
    return layoutPage(document, *styles, SquareLetters(), options);
  }
  // The tree as nested names, for comparing.
  std::string tree(NodeId id = noNode) const {
    if (id == noNode) id = document.body();
    if (document[id].kind == NodeKind::Text) return "'" + std::string(trimmed(document[id].text)) + "'";
    std::string text(document.names.textOf(document[id].name));
    std::string inner;
    for (NodeId child = document[id].firstChild; child != noNode; child = document[child].next) {
      if (document[child].kind == NodeKind::Text && trimmed(document[child].text).empty()) continue;
      inner += (inner.empty() ? "" : " ") + tree(child);
    }
    return inner.empty() ? text : text + "(" + inner + ")";
  }
  const ComputedStyle& style(const std::string& id) const { return styles->styleOf(document.findById(id)); }
  Document document;
  std::unique_ptr<StyleEngine> styles;
};

// Fragments point into the document, so the two stay together.
struct Arranged {
  explicit Arranged(const std::string& html, int width = 400) : page(html), layout(page.arrange(width)) {}
  const PageLayout* operator->() const { return layout.get(); }
  const PageLayout& operator*() const { return *layout; }
  Page page;
  std::unique_ptr<PageLayout> layout;
};

std::string linesOf(const PageLayout& layout) {
  std::string text;
  int y = -1;
  for (const Fragment& fragment : layout.fragments) {
    if (fragment.kind != Fragment::Kind::Text && fragment.kind != Fragment::Kind::Marker) continue;
    if (y >= 0) text += fragment.y == y ? " " : "|";
    y = fragment.y;
    text += fragment.kind == Fragment::Kind::Marker ? std::string(fragment.text) : visibleText(fragment, layout.styles[fragment.style]);
  }
  return text;
}

std::string resolved(const std::string& base, const std::string& reference) {
  Url url;
  parseUrl(base, url);
  return resolveUrl(url, reference).text();
}

}  // namespace

TEST(webAddresses) {
  // Examples from RFC 3986, section 5.4.
  const std::string base = "http://a/b/c/d;p?q";
  EQUAL(resolved(base, "g"), "http://a/b/c/g");
  EQUAL(resolved(base, "./g/"), "http://a/b/c/g/");
  EQUAL(resolved(base, "/g"), "http://a/g");
  EQUAL(resolved(base, "//g/x"), "http://g/x");
  EQUAL(resolved(base, "?y"), "http://a/b/c/d;p?y");
  EQUAL(resolved(base, "#s"), "http://a/b/c/d;p?q#s");
  EQUAL(resolved(base, "../../../g"), "http://a/g");
  EQUAL(resolved(base, "g/./h/../i"), "http://a/b/c/g/i");
  EQUAL(resolved("https://example.com", "a b.html"), "https://example.com/a%20b.html");

  Url url;
  parseUrl(base, url);
  CHECK(!resolveUrl(url, "javascript:alert(1)").isWeb() && !resolveUrl(url, "mailto:a@b.c").isWeb());
  CHECK(parseTypedAddress("example.com/page", url) && url.text() == "https://example.com/page");
  CHECK(parseTypedAddress("http://10.0.0.5:8080/", url) && url.port == 8080 && !url.isSecure());
  CHECK(!parseTypedAddress("how do watches work", url));
  CHECK(!parseTypedAddress("watch", url));
  CHECK(parseUrl("https://news.bbc.co.uk/1/hi", url) && url.site() == "bbc.co.uk");
  CHECK(parseUrl("https://a.b.example.com/", url) && url.site() == "example.com");
  EQUAL(formEncode("a b&c=ü"), "a+b%26c%3D%C3%BC");
  EQUAL(percentDecode("a+b%26c%zz", true), "a b&c%zz");
  parseUrl("https://example.com/files/My%20Song.mp3?x=1", url);
  EQUAL(fileNameFor(url, "", "audio/mpeg"), "My Song.mp3");
  EQUAL(fileNameFor(url, "attachment; filename=\"../../etc/pass:wd.txt\"", "text/plain").find('/'), std::string::npos);
  parseUrl("https://example.com/", url);
  EQUAL(fileNameFor(url, "", "text/html").ends_with(".html"), true);
}

TEST(webParserBuildsTheUsualTree) {
  EQUAL(Page("<p>One<p>Two").tree(), "body(p('One') p('Two'))");
  EQUAL(Page("<ul><li>A<li>B<ul><li>C</ul><li>D</ul>").tree(), "body(ul(li('A') li('B' ul(li('C'))) li('D')))");
  EQUAL(Page("<b>bold <i>both</b> italic</i>").tree(), "body(b('bold' i('both')) i('italic'))");
  EQUAL(Page("<table><tr><td>1<td>2<tr><td>3</table>").tree(), "body(table(tr(td('1') td('2')) tr(td('3'))))");
  EQUAL(Page("<div>a</span>b</div></div>c").tree(), "body(div('a' 'b') 'c')");
  EQUAL(Page("<select><option>a<option selected>b</select>").tree(), "body(select(option('a') option('b')))");
  EQUAL(Page("&lt;b&gt; &euro; &#x41;&#66; &nosuch; &amp").tree(), "body('<b> € AB &nosuch; &')");
  EQUAL(Page("<title>A &amp; B</title><p>x").document.title(), "A & B");
  EQUAL(Arranged("a<script>if (1 < 2) document.write('<p>no</p>')</script><p>b")->fragments.size(), 2u);
  EQUAL(Page("<!-- <p>hidden</p> --><p>seen").tree(), "body(p('seen'))");
  EQUAL(Page("<a href=x>link<a href=y>next").tree(), "body(a('link') a('next'))");
  // However the text is cut, the same page comes out.
  const std::string html = "<!doctype html><html><head><title>T&uuml;r</title></head><body class='x y'><h1 id=top>Hello &amp; welcome</h1><p>One <b>two</b><br>three<!-- no --></p><script>var a='</p>';</script><img alt=\"a > b\" src=p.png></body></html>";
  const std::string whole = Page(html).tree();
  for (size_t pieces : {2, 3, 7, 20, 60, 200}) EQUAL(Page(html, pieces).tree(), whole);
}

TEST(webParserSurvivesNonsense) {
  uint32_t seed = 7;
  const auto next = [&](uint32_t below) { return (seed = seed * 1103515245 + 12345) / 65536 % below; };
  static constexpr const char* parts[] = {"<", ">", "</", "<div", "<table>", "<tr>", "<td>", "</table>", "<b>", "</p>", "<p>", "<!--", "-->", "&", "&#", "&#x110000;", "\"", "'", "=", " a=b", "<script>", "</script>", "<style>", "</style>", "<svg>", "\0", "\xFF", "é", "<select>", "<option>", "<a href=", "text ", "<li>", "<ul>",
                                          "</ul>", "<input type=checkbox>", "<details>", "<summary>", "{color:red}", "<h1>", "<pre>\n", "<!doctype", "<?", "<textarea>", "</textarea>", "<title>"};
  for (int round = 0; round < 400; ++round) {
    std::string html;
    for (uint32_t count = next(200) + 1; count > 0; --count) html += parts[next(std::size(parts))];
    TextDecoder decoder;
    const Page page(decoder.decode(html, true), next(5) + 1);
    const auto layout = page.arrange();
    CHECK(layout->height >= 0 && page.document.body() != noNode);
    findArticle(page.document, page.styles.get());
  }
  std::string deep;
  for (int level = 0; level < 5000; ++level) deep += "<div><table><tr><td>";
  CHECK(Arranged(deep + "end")->height > 0);
  Document document;
  HtmlParser parser(document, {500, 50, 1 << 20});
  for (int item = 0; item < 5000; ++item) parser.feed("<p>x</p>");
  parser.finish();
  CHECK(parser.isTruncated() && document.nodeCount() < 700);
}

TEST(webEncodings) {
  TextDecoder latin;
  latin.setEncoding(TextDecoder::encodingFrom("ISO-8859-1"));
  EQUAL(latin.decode("caf\xE9 \x93ok\x94", true), "café “ok”");
  TextDecoder stated;
  CHECK(stated.decode("<meta charset=windows-1251>\xCF\xF0\xE8", true).ends_with("При"));
  TextDecoder split;
  const std::string firstHalf = split.decode("a\xE2\x82", false);
  EQUAL(firstHalf + split.decode("\xAC", true), "a€");
  TextDecoder broken;
  CHECK(broken.decode("a\xC3(b", true).find('(') != std::string::npos);
  EQUAL(TextDecoder::encodingFrom("shift_jis") == TextDecoder::Encoding::Unsupported, true);
}

TEST(webStyles) {
  const Page page(R"~(<style>
    p { color: red; margin: 10px 0 } .note { color: #0f0 } #one.note { color: rgb(0, 0, 255) }
    div > p.child { font-weight: bold } div p + p { text-align: center } a:not(.plain) { text-decoration: none }
    li:nth-child(2n) { color: #123456 } [data-x="7"] { display: none } p.late { color: black !important } .late { color: white }
    @media (max-width: 100px) { p { color: yellow } } @media (min-width: 200px) { .wide { display: flex; gap: 8px } }
    :root { --main: #abcdef } .var { color: var(--main); background: var(--none, #010203) }
    .size { font-size: 2em; width: 50%; padding: 1px 2px 3px 4px; border: 2px solid teal }
  </style><p id=one class=note>1<p id=two class="late note">2<div><p id=three class=child>3<p id=four>4</div>
  <ul><li id=li1>a<li id=li2>b</ul><span id=gone data-x=7>x</span><div id=wide class=wide></div><b id=var class=var>v</b><div id=size class=size style="margin-left:auto;color:HSL(120, 100%, 25%)">s</div><a id=a href=x>a</a>)~");
  EQUAL(page.style("one").color, 0x0000FFu);
  EQUAL(page.style("two").color, 0x000000u);
  CHECK(page.style("three").isBold && page.style("three").color == 0xFF0000u);
  CHECK(page.style("four").textAlign == TextAlign::Center && !page.style("four").isBold);
  EQUAL(page.style("li2").color, 0x123456u);
  CHECK(page.style("li1").color != 0x123456u);
  CHECK(page.style("gone").display == Display::None);
  CHECK(page.style("wide").display == Display::Flex);
  EQUAL(page.style("var").color, 0xABCDEFu);
  EQUAL(page.style("var").background, 0x010203u);
  EQUAL(page.style("size").color, 0x008000u);
  CHECK(page.style("size").margin[Left].isAuto() && page.style("size").width.unit == Extent::Unit::Percent && page.style("size").border[Top] >= 1);
  EQUAL(page.style("a").decoration, 0);
  CHECK(Selector(page.document, "div > p.child:first-child").matches(page.document.findById("three")) && !Selector(page.document, "ul p").matches(page.document.findById("four")));
}

TEST(webLayout) {
  // Forty letters fit on a line, less the margins of the page.
  const Arranged plain("<body style='margin:0'><p style='margin:0'>aaaa bbbb cccc dddd eeee ffff gggg hhhh iiii</p><p style='margin:0'>next", 200);
  EQUAL(linesOf(*plain), "aaaa bbbb cccc dddd|eeee ffff gggg hhhh|iiii|next");
  const Arranged centred("<body style='margin:0'><p style='margin:0;text-align:center'>abcd</p>", 200);
  EQUAL(centred->fragments[0].x, 80);
  const Arranged inlined("<body style='margin:0'>one <b>two</b>, <i>three</i>", 400);
  EQUAL(linesOf(*inlined), "one two , three");
  EQUAL(inlined->fragments[1].x, 40);
  EQUAL(inlined->fragments[2].x, 70);
  const Arranged list("<ol start=3><li>a<li value=9>b<li>c</ol>");
  EQUAL(linesOf(*list), "3. a|9. b|10. c");
  const Arranged table("<body style='margin:0'><table cellpadding=0 cellspacing=0><tr><td>a<td>bbb<tr><td colspan=2>cc</table>");
  EQUAL(linesOf(*table), "a bbb|cc");
  const Arranged long_("<body style='margin:0'>" + std::string(100, 'x'), 200);
  EQUAL(long_->width, 200);
  CHECK(long_->fragments.size() >= 5);
  const Arranged code("<pre>int a;\n  b();\n</pre>");
  EQUAL(linesOf(*code), "int a;|  b();");
  const Arranged wide("<pre>" + std::string(100, 'x') + "</pre>", 200);
  CHECK(wide->width > 1000);
  const Arranged flex("<body style='margin:0'><div style='display:flex;justify-content:space-between'><span>ab</span><span>cd</span></div>", 200);
  EQUAL(flex->fragments.back().x, 180);
  const Arranged hidden("<p hidden>no</p><p>yes</p><details><summary>S</summary>inside</details>");
  CHECK(linesOf(*hidden).find("no") == std::string::npos && linesOf(*hidden).find("inside") == std::string::npos && linesOf(*hidden).find("S") != std::string::npos);
  // What is drawn is found by position.
  std::string many;
  for (int line = 0; line < 500; ++line) many += "<p>line " + std::to_string(line);
  const Arranged tall(many);
  const size_t from = tall->firstVisible(5000), to = tall->endVisible(5500);
  CHECK(from > 0 && to < tall->fragments.size() && to - from < 40);
  CHECK(tall->fragments[from].y + tall->fragments[from].height >= 5000 && tall->fragments[to].y > 5500);
}

TEST(webCookies) {
  CookieJar jar;
  Url site, other, page, plain;
  parseUrl("https://www.example.com/shop/item", site);
  parseUrl("https://tracker.net/x", other);
  parseUrl("https://shop.example.com/", page);
  parseUrl("http://www.example.com/shop/", plain);
  const int64_t now = 1800000000;
  jar.store(site, site, {"id=1; Path=/; Secure; HttpOnly", "wide=2; Domain=example.com; Path=/", "short=3; Max-Age=60", "old=4; Expires=Wed, 21 Oct 2015 07:28:00 GMT", "evil=5; Domain=com", "strict=6; SameSite=Strict; Path=/"}, now);
  EQUAL(jar.headerFor(site, site, nullptr, false, now), "short=3; id=1; wide=2; strict=6");
  EQUAL(jar.headerFor(site, site, nullptr, false, now + 61), "id=1; wide=2; strict=6");
  EQUAL(jar.headerFor(page, page, nullptr, false, now), "wide=2");
  EQUAL(jar.headerFor(plain, plain, nullptr, false, now), "short=3; wide=2; strict=6");
  EQUAL(jar.headerFor(site, site, &other, false, now), "short=3; id=1; wide=2");
  jar.store(other, site, {"spy=1"}, now);
  EQUAL(jar.headerFor(other, site, nullptr, false, now), "");
  EQUAL(jar.headerFor(other, other, nullptr, false, now), "");
  jar.store(site, site, {"wide=; Domain=example.com; Path=/; Max-Age=0"}, now);
  EQUAL(jar.headerFor(page, page, nullptr, false, now), "");
  for (int count = 0; count < 1000; ++count) jar.store(site, site, {"c" + std::to_string(count) + "=1"}, now);
  CHECK(jar.all().size() <= 45);
  jar.clearSite("example.com");
  CHECK(jar.all().empty());
  EQUAL(parseHttpDate("Sun, 06 Nov 1994 08:49:37 GMT"), 784111777);
  EQUAL(parseHttpDate("Sunday, 06-Nov-94 08:49:37 GMT"), 784111777);
  EQUAL(parseHttpDate("Sun Nov  6 08:49:37 1994"), 784111777);
  EQUAL(parseHttpDate("whenever"), 0);
  Url beacon;
  parseUrl("https://www.google-analytics.com/collect", beacon);
  CHECK(isTracker(beacon) && !isTracker(site));
}

TEST(webForms) {
  const Page page(R"(<form id=f action="/find?x=1" method=post><input name=q value=start><input type=hidden name=h value=7><input type=checkbox name=c checked><input type=checkbox name=d value=yes>
    <input type=radio name=r value=1><input type=radio name=r value=2 checked><select name=s><option value=a>A<option value=b selected>B</select><textarea name=t>text</textarea>
    <input type=submit name=go value=Go><input type=submit name=stop value=Stop id=stop><input name=off value=1 disabled></form><input name=out form=f value=o>)");
  const Document& document = page.document;
  const NodeId form = document.findById("f");
  const auto value = [&](NodeId id) { return document.is(id, Name::select) ? std::string("b") : document.is(id, Name::textarea) ? "text" : std::string(document.attributeOr(id, Name::value)); };
  const FormData data = collectForm(document, form, document.findById("stop"), value, [&](NodeId id) { return document.has(id, Name::checked); });
  CHECK(data.isPost && !data.isMultipart);
  EQUAL(data.address, "/find?x=1");
  EQUAL(encodeForm(data.fields), "q=start&h=7&c=on&r=2&s=b&t=text&stop=Stop&out=o");
}

TEST(webPictureChoice) {
  const Page page(R"(<img id=a src=small.jpg srcset="s320.jpg 320w, s640.jpg 640w, s1280.jpg 1280w"><img id=b src="data:image/gif;base64,R0lGOD" data-src=real.jpg>
    <picture><source type="image/avif" srcset="x.avif"><source type="image/webp" srcset="x.webp 1x, x2.webp 2x"><img id=c src=x.jpg></picture><img id=d src=plain.png>
    <img id=e data-lazy-src=lazy.jpg src=blank.gif><img id=f data-bgset="n320.jpg 320w, n900.jpg 900w" data-srcset="m320.jpg 320w, m900.jpg 900w"><img id=g data-hi-res-file="big.jpeg?w=9" src="data:,"><img id=h data-title="A.jpg and more" src=real.png><img id=i alt="">)");
  const auto address = [&](const char* id, int width) { return imageAddress(page.document, page.document.findById(id), width, 1.44f); };
  EQUAL(address("a", 410), "s640.jpg");
  EQUAL(address("a", 300), "s320.jpg");
  EQUAL(address("b", 300), "real.jpg");
  EQUAL(address("c", 300), "x2.webp");
  EQUAL(address("d", 300), "plain.png");
  // Pages that load their pictures late keep the addresses in other places.
  EQUAL(address("e", 300), "lazy.jpg");
  EQUAL(address("f", 200), "m320.jpg");
  EQUAL(address("g", 300), "big.jpeg?w=9");
  EQUAL(address("h", 300), "real.png");
  EQUAL(address("i", 300), "");
}

TEST(webFindingWords) {
  const Page page("<body style='margin:0'><p>The quick <b>bro</b>wn fox jumps over the lazy dog</p><p>A Brown bear, ÉTÉ été");
  const auto layout = page.arrange(200);
  const auto brown = findText(*layout, "BROWN");
  CHECK(!brown.empty());
  EQUAL(brown.back().number, 1u);
  EQUAL(brown.size(), 3u);  // The first one is in two parts.
  EQUAL(findText(*layout, "fox jumps over the lazy").empty(), false);  // Across lines.
  EQUAL(findText(*layout, "été").size(), 2u);
  EQUAL(findText(*layout, " ").size(), 0u);
}

TEST(webReaderFindsTheArticle) {
  std::string article;
  for (int paragraph = 0; paragraph < 8; ++paragraph) article += "<p>This is paragraph " + std::to_string(paragraph) + " of the story, which goes on for a while, with commas, and with enough words to look like prose to anyone who counts them.</p>";
  const Page page("<title>A long story - The Paper</title><nav><ul><li><a href=1>Home</a><li><a href=2>World</a></ul></nav><div class=sidebar><p>Buy this, buy that, buy more, and then buy some more of it now.</p></div><div id=main class=article><h1>A long story</h1><p class=byline>By Ann Author</p>" +
                  article + "<div class=share><a href=x>Tweet</a></div></div><footer>Copyright, terms, and so on</footer>");
  const Article found = findArticle(page.document, page.styles.get());
  CHECK(static_cast<bool>(found));
  EQUAL(found.title, "A long story");
  EQUAL(found.byline, "By Ann Author");
  LayoutOptions options;
  options.roots = found.roots;
  options.leftOut = &found.leftOut;
  const std::string text = linesOf(*layoutPage(page.document, *page.styles, SquareLetters(), options));
  CHECK(text.find("paragraph 0") != std::string::npos && text.find("paragraph 7") != std::string::npos);
  CHECK(text.find("buy") == std::string::npos && text.find("Tweet") == std::string::npos && text.find("Copyright") == std::string::npos && text.find("World") == std::string::npos);
  CHECK(!findArticle(Page("<p>Short").document, nullptr));
}

TEST(webDarkColours) {
  EQUAL(darkened(0xFFFFFF, true), 0x000000u);
  CHECK(isLight(darkened(0x000000, false)) && isLight(darkened(0x800000, false)) && isLight(darkened(0x205030, false)));
  EQUAL(darkened(0x0000EE, false) & 0xFF, 0xFFu);  // Links stay blue.
  CHECK(!isLight(darkened(0xFFFFCC, true)) && !isLight(darkened(0xEEEEEE, true)));
}

TEST(webScriptsAreNoticed) {
  CHECK(scriptDependence(Page("<noscript>You need to enable JavaScript to run this app.</noscript><div id=root></div><script src=app.js></script>").document).looksEmpty());
  CHECK(!scriptDependence(Page("<p>" + std::string(300, 'x') + "</p><script></script>").document).looksEmpty());
  int seconds = 9;
  EQUAL(refreshAddress(Page("<head><meta http-equiv=Refresh content=\"0; URL='/next'\"></head>").document, seconds), "/next");
  EQUAL(seconds, 0);
}

TEST(packedAnswersAreUnpacked) {
  // "hello hello hello hello\n" with a file name in the header, made by gzip.
  static constexpr uint8_t packed[] = {0x1f, 0x8b, 0x08, 0x08, 0x00, 0x00, 0x00, 0x00, 0x02, 0xff, 0x61, 0x2e, 0x74, 0x78, 0x74, 0x00, 0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0x57, 0xc8, 0x40, 0x27, 0xb9, 0x00, 0x00, 0x88, 0x59, 0x0b, 0x18, 0x00, 0x00, 0x00};
  for (size_t step : {1, 3, 100}) {
    Inflater inflater;
    std::string text;
    bool isFine = true;
    for (size_t at = 0; at < sizeof(packed) && isFine; at += step) {
      isFine = inflater.write(packed + at, std::min(step, sizeof(packed) - at), [&](const uint8_t* data, size_t length) {
        text.append(reinterpret_cast<const char*>(data), length);
        return true;
      });
    }
    EQUAL(text, "hello hello hello hello\n");
  }
  Inflater damaged;
  static constexpr uint8_t nonsense[] = {0x1f, 0x8b, 0x08, 0x00, 0, 0, 0, 0, 0, 3, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  CHECK(!damaged.write(nonsense, sizeof(nonsense), [](const uint8_t*, size_t) { return true; }));
}
