#include "Script.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <list>

#include <esp_random.h>

#include "../core/Memory.h"
#include "../vendor/quickjs/quickjs.h"
#include "Css.h"
#include "HtmlParser.h"
#include "PageTools.h"

namespace cyborg::web {

namespace {

const char prelude[] =
#include "ScriptPrelude.inc.h"
    ;

// ---- Memory ----

// The interpreter wants to know how large each piece is, so that it can keep to its limit.
struct alignas(8) Piece {
  size_t bytes;
};

void* allocate(void*, size_t bytes) {
  auto* piece = static_cast<Piece*>(heap_caps_malloc(bytes + sizeof(Piece), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!piece) return nullptr;
  piece->bytes = bytes;
  return piece + 1;
}

void release(void*, void* memory) {
  if (memory) heap_caps_free(static_cast<Piece*>(memory) - 1);
}

size_t sizeOf(const void* memory) { return memory ? (static_cast<const Piece*>(memory) - 1)->bytes : 0; }

const JSMallocFunctions memoryFunctions = {
    [](void* opaque, size_t count, size_t bytes) {
      void* memory = allocate(opaque, count * bytes);
      if (memory) std::memset(memory, 0, count * bytes);
      return memory;
    },
    allocate, release,
    [](void* opaque, void* memory, size_t bytes) {
      if (!memory) return allocate(opaque, bytes);
      auto* piece = static_cast<Piece*>(heap_caps_realloc(static_cast<Piece*>(memory) - 1, bytes + sizeof(Piece), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
      if (!piece) return static_cast<void*>(nullptr);
      piece->bytes = bytes;
      return static_cast<void*>(piece + 1);
    },
    sizeOf};

bool isVoidElement(Name name) {
  for (const Name one : {Name::base, Name::br, Name::col, Name::embed, Name::hr, Name::img, Name::input, Name::link, Name::meta, Name::param, Name::source, Name::track, Name::wbr}) {
    if (name == one) return true;
  }
  return false;
}

void appendEscaped(std::string& target, std::string_view text, bool inAttribute) {
  for (const char c : text) {
    if (c == '&') target += "&amp;";
    else if (c == '<' && !inAttribute) target += "&lt;";
    else if (c == '>' && !inAttribute) target += "&gt;";
    else if (c == '"' && inAttribute) target += "&quot;";
    else target += c;
  }
}

constexpr const char* fragmentName = "#fragment";
constexpr int mostNamedElements = 1500;

}  // namespace

// ---- The interpreter ----

struct PageScripts::Engine {
  explicit Engine(PageScripts& owner) : scripts(owner), document(owner.document), host(owner.host), lock(owner.lock), limits(owner.limits) {}
  ~Engine() {
    if (context) {
      JS_FreeValue(context, tools);
      JS_FreeContext(context);
    }
    if (runtime) JS_FreeRuntime(runtime);
  }

  bool start();
  template <typename Action>
  void enter(Action action);  // Runs action with a time limit, and then what it left to be done.
  JSValue callTool(const char* name, std::initializer_list<JSValue> arguments);  // Takes the arguments.
  void reportException();
  void evaluate(std::string_view source, const std::string& name, bool isModule);
  void evaluateIn(NodeId element, std::string_view source, const std::string& name, bool isModule);
  void installTools();
  const Selector& selectorFor(const std::string& text);
  void noteChange(NodeId near) {
    scripts.hasChanged = true;
    if (near != noNode && (document.is(near, Name::style) || document.is(near, Name::link))) scripts.hasNewStyles = true;
  }
  void appendHtml(std::string& target, NodeId node) const;
  bool isInside(NodeId outer, NodeId inner) const;
  bool isBefore(NodeId first, NodeId second) const;
  NodeId copy(NodeId node, bool isDeep, int level);
  void runScript(NodeId element);
  void listenFor(uint32_t events) { scripts.listening |= events; }

  PageScripts& scripts;
  Document& document;
  ScriptHost& host;
  Mutex& lock;
  const ScriptLimits& limits;
  JSRuntime* runtime = nullptr;
  JSContext* context = nullptr;
  JSValue tools = JS_UNDEFINED;
  Url address, base;
  StyleEnvironment environment;
  uint32_t enteredAtMs = 0, spentMs = 0, allowedMs = 0;
  NodeId firstUnnamed = 1;
  int namedElements = 0;
  int level = 0;
  bool wasStopped = false;
  std::list<std::pair<std::string, std::unique_ptr<Selector>>> selectors;  // The latest first.
};

namespace {

// What a function of $ was called with.
struct Call {
  JSContext* context;
  PageScripts::Engine& engine;
  Document& document;
  ScriptHost& host;
  Mutex& lock;
  int count;
  JSValueConst* values;

  bool has(int index) const { return index < count && !JS_IsUndefined(values[index]) && !JS_IsNull(values[index]); }
  std::string text(int index) const {
    size_t length = 0;
    const char* characters = index < count ? JS_ToCStringLen(context, &length, values[index]) : nullptr;
    if (!characters) return "";
    std::string result(characters, length);
    JS_FreeCString(context, characters);
    return result;
  }
  double number(int index) const {
    double value = 0;
    if (index >= count || JS_ToFloat64(context, &value, values[index]) != 0 || !std::isfinite(value)) return 0;
    return value;
  }
  bool flag(int index) const { return index < count && JS_ToBool(context, values[index]) > 0; }
  NodeId node(int index) const {
    const double value = number(index);
    return value >= 0 && value < document.nodeCount() ? static_cast<NodeId>(value) : noNode;
  }

  JSValue make(std::string_view text) const { return JS_NewStringLen(context, text.data(), text.size()); }
  JSValue make(NodeId node) const { return JS_NewUint32(context, node); }
  JSValue make(int number) const { return JS_NewInt32(context, number); }
  JSValue make(bool value) const { return JS_NewBool(context, value); }
  JSValue make(double value) const { return JS_NewFloat64(context, value); }
  template <typename T>
  JSValue makeList(const std::vector<T>& items) const {
    const JSValue list = JS_NewArray(context);
    for (uint32_t index = 0; index < items.size(); ++index) JS_SetPropertyUint32(context, list, index, make(items[index]));
    return list;
  }
};

struct Tool {
  const char* name;
  JSValue (*run)(Call& call);
};

NodeId topOf(const Document& document, NodeId node) {
  while (document[node].parent != noNode) node = document[node].parent;
  return node;
}

std::string rawText(const Document& document, NodeId start) {
  std::string text;
  if (document[start].kind == NodeKind::Text) return std::string(document[start].text);
  for (NodeId id = document.following(start, start); id != noNode; id = document.following(id, start)) {
    if (document[id].kind == NodeKind::Text) text += document[id].text;
  }
  return text;
}

std::string readable(std::string_view text) { return std::string(text.substr(0, 400)); }

const Tool toolList[] = {
    // ---- The tree ----
    {"kind",
     [](Call& call) {
       const Node& node = call.document[call.node(0)];
       return call.make(node.kind == NodeKind::Text ? 2 : node.kind == NodeKind::Document ? 0 : call.document.names.textOf(node.name) == fragmentName ? 3 : 1);
     }},
    {"name", [](Call& call) { return call.make(call.document.names.textOf(call.document[call.node(0)].name)); }},
    {"root", [](Call& call) { return call.make(call.document.root()); }},
    {"head", [](Call& call) { return call.make(call.document.head()); }},
    {"body", [](Call& call) { return call.make(call.document.body()); }},
    {"rel",
     [](Call& call) {
       const Node& node = call.document[call.node(0)];
       const NodeId relations[] = {node.parent, node.firstChild, node.lastChild, node.next, node.previous};
       return call.make(relations[std::clamp(static_cast<int>(call.number(1)), 0, 4)]);
     }},
    {"contains", [](Call& call) { return call.make(call.engine.isInside(call.node(0), call.node(1))); }},
    {"before", [](Call& call) { return call.make(call.engine.isBefore(call.node(0), call.node(1))); }},
    {"textOf", [](Call& call) { return call.make(std::string_view(rawText(call.document, call.node(0)))); }},
    {"setData",
     [](Call& call) {
       const NodeId node = call.node(0);
       const std::string text = call.text(1);
       if (call.document[node].kind != NodeKind::Text || call.document[node].text == text) return JS_UNDEFINED;
       LockGuard guard(call.lock);
       call.document.setText(node, text);
       call.engine.noteChange(call.document[node].parent);
       return JS_UNDEFINED;
     }},
    {"text",
     [](Call& call) {
       const std::string text = call.text(0);
       if (call.document.nodeCount() >= call.engine.limits.mostNodes) return JS_ThrowRangeError(call.context, "The page has too many elements");
       LockGuard guard(call.lock);
       return call.make(call.document.createText(call.document.texts.store(text)));
     }},
    {"create",
     [](Call& call) {
       const std::string name = call.text(0);
       if (name.empty() || name.size() > 60 || name.find_first_of(" <>&/") != std::string::npos) return JS_ThrowSyntaxError(call.context, "Not a name for an element");
       if (call.document.nodeCount() >= call.engine.limits.mostNodes) return JS_ThrowRangeError(call.context, "The page has too many elements");
       LockGuard guard(call.lock);
       return call.make(call.document.createElement(call.document.names.add(name)));
     }},
    {"clear",
     [](Call& call) {
       const NodeId node = call.node(0);
       if (node == noNode || call.document[node].firstChild == noNode) return JS_UNDEFINED;
       LockGuard guard(call.lock);
       call.document.removeChildren(node);
       call.engine.noteChange(node);
       return JS_UNDEFINED;
     }},
    {"insert",
     [](Call& call) {
       const NodeId parent = call.node(0), child = call.node(1), before = call.node(2);
       if (parent == noNode || child == noNode || child == before || call.document[parent].kind == NodeKind::Text || call.engine.isInside(child, parent)) return JS_UNDEFINED;
       if (before != noNode && call.document[before].parent != parent) return JS_ThrowRangeError(call.context, "Not a child of this node");
       LockGuard guard(call.lock);
       call.document.insertBefore(parent, child, before);
       call.engine.noteChange(child);
       call.engine.noteChange(parent);
       return JS_UNDEFINED;
     }},
    {"remove",
     [](Call& call) {
       const NodeId node = call.node(0);
       if (node == noNode || node == call.document.root()) return JS_UNDEFINED;
       LockGuard guard(call.lock);
       call.engine.noteChange(node);
       call.document.remove(node);
       return JS_UNDEFINED;
     }},
    {"clone",
     [](Call& call) {
       LockGuard guard(call.lock);
       return call.make(call.engine.copy(call.node(0), call.flag(1), 0));
     }},
    {"attr",
     [](Call& call) {
       const Name name = call.document.names.find(call.text(1));
       const std::string_view* value = name == Name::none ? nullptr : call.document.attribute(call.node(0), name);
       return value ? call.make(*value) : JS_NULL;
     }},
    {"setAttr",
     [](Call& call) {
       const NodeId node = call.node(0);
       if (!call.document.isElement(node)) return JS_UNDEFINED;
       LockGuard guard(call.lock);
       const Name name = call.document.names.add(call.text(1));
       if (name == Name::none) return JS_UNDEFINED;
       const std::string_view* before = call.document.attribute(node, name);
       if (!call.has(2)) {
         if (!before) return JS_UNDEFINED;
         call.document.removeAttribute(node, name);
       } else {
         const std::string value = call.text(2);
         if (before && *before == value) return JS_UNDEFINED;
         call.document.setAttribute(node, name, value);
       }
       call.engine.noteChange(noNode);
       return JS_UNDEFINED;
     }},
    {"attrs",
     [](Call& call) {
       std::vector<std::string_view> names;
       const NodeId node = call.node(0);
       for (uint32_t index = 0; index < call.document[node].attributeCount; ++index) names.push_back(call.document.names.textOf(call.document.attributeAt(node, index).name));
       return call.makeList(names);
     }},
    {"html",
     [](Call& call) {
       std::string html;
       const NodeId node = call.node(0);
       if (call.flag(1)) {
         call.engine.appendHtml(html, node);
       } else {
         for (NodeId child = call.document[node].firstChild; child != noNode; child = call.document[child].next) call.engine.appendHtml(html, child);
       }
       return call.make(std::string_view(html));
     }},
    {"setHtml",
     [](Call& call) {
       const NodeId node = call.node(0);
       const std::string html = call.text(1);
       if (!call.document.isElement(node)) return JS_UNDEFINED;
       if (call.document.nodeCount() >= call.engine.limits.mostNodes) return JS_ThrowRangeError(call.context, "The page has too many elements");
       LockGuard guard(call.lock);
       call.document.removeChildren(node);
       if (call.document.is(node, Name::script) || call.document.is(node, Name::style) || call.document.is(node, Name::textarea) || call.document.is(node, Name::title)) {
         call.document.append(node, call.document.createText(call.document.texts.store(html)));
       } else {
         HtmlParser::parseInto(call.document, node, html);
       }
       call.engine.noteChange(node);
       return JS_UNDEFINED;
     }},

    // ---- Looking for elements ----
    {"query",
     [](Call& call) {
       const NodeId start = call.node(0);
       const Selector& selector = call.engine.selectorFor(call.text(1));
       if (!selector.isValid()) return JS_ThrowSyntaxError(call.context, "Not a selector this browser knows: %.80s", call.text(1).c_str());
       const size_t most = call.number(2) > 0 ? 1 : 20000;
       std::vector<NodeId> found;
       for (NodeId id = call.document.following(start, start); id != noNode && found.size() < most; id = call.document.following(id, start)) {
         if (call.document.isElement(id) && selector.matches(id, start)) found.push_back(id);
       }
       return call.makeList(found);
     }},
    {"named",
     [](Call& call) {
       const NodeId start = call.node(0);
       const Name name = call.document.names.find(call.text(1));
       std::vector<NodeId> found;
       if (name != Name::none) {
         for (NodeId id = call.document.following(start, start); id != noNode; id = call.document.following(id, start)) {
           if (call.document.is(id, name)) found.push_back(id);
         }
       }
       return call.makeList(found);
     }},
    {"byId", [](Call& call) { return call.make(call.document.findById(call.text(0))); }},
    {"newIds",  // Those of elements that have come since the last call, as far as they can be names in a script.
     [](Call& call) {
       std::vector<std::string> names;
       const NodeId end = call.document.nodeCount();
       for (NodeId node = std::exchange(call.engine.firstUnnamed, end); node < end && call.engine.namedElements < mostNamedElements; ++node) {
         const std::string_view id = call.document.isElement(node) ? call.document.attributeOr(node, Name::id) : std::string_view();
         const auto isPart = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '$'; };
         if (id.empty() || id.size() > 40 || (id[0] >= '0' && id[0] <= '9') || !std::all_of(id.begin(), id.end(), isPart)) continue;
         ++call.engine.namedElements;
         names.emplace_back(id);
       }
       return call.makeList(names);
     }},
    {"matches",
     [](Call& call) {
       const Selector& selector = call.engine.selectorFor(call.text(1));
       if (!selector.isValid()) return JS_ThrowSyntaxError(call.context, "Not a selector this browser knows: %.80s", call.text(1).c_str());
       return call.make(call.document.isElement(call.node(0)) && selector.matches(call.node(0)));
     }},
    {"closest",
     [](Call& call) {
       const Selector& selector = call.engine.selectorFor(call.text(1));
       if (!selector.isValid()) return JS_ThrowSyntaxError(call.context, "Not a selector this browser knows: %.80s", call.text(1).c_str());
       NodeId id = call.node(0);
       while (id != noNode && !(call.document.isElement(id) && selector.matches(id))) id = call.document[id].parent;
       return call.make(id);
     }},

    // ---- What the page looks like ----
    {"box",
     [](Call& call) {
       ScriptHost::Box box;
       if (!call.host.boxOf(call.node(0), box)) return JS_NULL;
       return call.makeList(std::vector<int>{box.x, box.y, box.width, box.height});
     }},
    {"style", [](Call& call) { return call.make(std::string_view(call.host.styleOf(call.node(0), call.text(1)))); }},
    {"width", [](Call& call) { return call.make(static_cast<int>(static_cast<float>(call.engine.environment.width) / call.engine.environment.scale)); }},
    {"height", [](Call& call) { return call.make(static_cast<int>(static_cast<float>(call.engine.environment.height) / call.engine.environment.scale)); }},
    {"scale", [](Call& call) { return call.make(static_cast<double>(call.engine.environment.scale)); }},
    {"pageHeight", [](Call& call) { return call.make(call.host.pageHeight()); }},
    {"scrollY", [](Call& call) { return call.make(call.host.scrollTop()); }},
    {"scrollTo", [](Call& call) { return call.host.scrollTo(static_cast<int>(call.number(0))), JS_UNDEFINED; }},
    {"media", [](Call& call) { return call.make(mediaApplies(call.text(0), call.engine.environment)); }},
    {"picture",
     [](Call& call) {
       ImageSize size;
       return call.host.pictureSize(call.node(0), size) ? call.makeList(std::vector<int>{size.width, size.height}) : JS_NULL;
     }},

    // ---- Forms ----
    {"value", [](Call& call) { return call.make(std::string_view(call.host.valueOf(call.node(0)))); }},
    {"setValue", [](Call& call) { return call.host.setValue(call.node(0), call.text(1)), JS_UNDEFINED; }},
    {"checked", [](Call& call) { return call.make(call.host.isChecked(call.node(0))); }},
    {"setChecked", [](Call& call) { return call.host.setChecked(call.node(0), call.flag(1)), JS_UNDEFINED; }},
    {"form", [](Call& call) { return call.make(formOf(call.document, call.node(0))); }},
    {"fields",
     [](Call& call) {
       std::vector<NodeId> found;
       for (NodeId id = call.document.root(); id != noNode; id = call.document.following(id, noNode)) {
         if (call.document.isElement(id) && controlKindOf(call.document, id) != ControlKind::None && formOf(call.document, id) == call.node(0)) found.push_back(id);
       }
       return call.makeList(found);
     }},
    {"submit", [](Call& call) { return call.host.submit(call.node(0), call.node(1)), JS_UNDEFINED; }},
    {"reset", [](Call& call) { return call.host.resetForm(call.node(0)), JS_UNDEFINED; }},
    {"click", [](Call& call) { return call.host.click(call.node(0)), JS_UNDEFINED; }},

    // ---- The world outside the page ----
    {"now", [](Call& call) { return call.make(static_cast<double>(uptimeUs()) / 1000); }},
    {"random", [](Call& call) { return JS_NewInt64(call.context, static_cast<int64_t>(esp_random())); }},
    {"wake", [](Call& call) { return call.host.wake(static_cast<uint32_t>(std::clamp(call.number(0), 1.0, 3600000.0))), JS_UNDEFINED; }},
    {"listens",
     [](Call& call) {
       const std::string type = call.text(0);
       static constexpr struct {
         const char* prefix;
         uint32_t events;
       } kinds[] = {{"click", PageScripts::click}, {"mouse", PageScripts::click}, {"pointer", PageScripts::click}, {"touch", PageScripts::click}, {"input", PageScripts::input},
                    {"change", PageScripts::change}, {"submit", PageScripts::submit}, {"scroll", PageScripts::scroll}, {"key", PageScripts::key}};
       for (const auto& kind : kinds) {
         if (type.starts_with(kind.prefix)) call.engine.listenFor(kind.events);
       }
       return JS_UNDEFINED;
     }},
    {"log", [](Call& call) { return call.host.log(call.text(0) == "error", readable(call.text(1))), JS_UNDEFINED; }},
    {"tell", [](Call& call) { return call.host.tell(readable(call.text(0))), JS_UNDEFINED; }},
    {"agent", [](Call& call) { return call.make(std::string_view(call.engine.limits.userAgent)); }},
    {"title", [](Call& call) { return call.host.setTitle(readable(call.text(0))), JS_UNDEFINED; }},
    {"address", [](Call& call) { return call.make(std::string_view(call.engine.address.text())); }},
    {"resolve",
     [](Call& call) {
       Url from = call.engine.base;
       const std::string given = call.text(1);
       if (!given.empty()) from = resolveUrl(call.engine.base, given);
       Url whole;
       if (call.flag(2) && given.empty()) {
         if (!parseUrl(call.text(0), whole)) return call.make(std::string_view());
       } else {
         whole = resolveUrl(from, call.text(0));
       }
       return call.make(std::string_view(whole.scheme.empty() ? "" : whole.text()));
     }},
    {"parts",
     [](Call& call) {
       Url url;
       if (!parseUrl(call.text(0), url)) return JS_NULL;
       const JSValue parts = JS_NewObject(call.context);
       const auto add = [&](const char* name, const std::string& value) { JS_SetPropertyStr(call.context, parts, name, call.make(std::string_view(value))); };
       const std::string port = url.port > 0 ? std::to_string(url.port) : "";
       add("protocol", url.scheme + ":");
       add("hostname", url.host);
       add("port", port);
       add("host", port.empty() ? url.host : url.host + ":" + port);
       add("pathname", url.path.empty() ? "/" : url.path);
       add("search", url.query.size() > 1 ? url.query : "");
       add("hash", url.fragment.size() > 1 ? url.fragment : "");
       add("origin", url.origin());
       return parts;
     }},
    {"go",
     [](Call& call) {
       const Url url = resolveUrl(call.engine.base, call.text(0));
       if (url.isWeb()) call.host.navigate(url, call.flag(1));
       return JS_UNDEFINED;
     }},
    {"rename",
     [](Call& call) {
       const Url url = resolveUrl(call.engine.base, call.text(0));
       if (!url.isWeb() || url.origin() != call.engine.address.origin()) return JS_ThrowTypeError(call.context, "An address of another site");
       call.engine.address = url;
       call.host.rename(url);
       return JS_UNDEFINED;
     }},
    {"back", [](Call& call) { return call.host.goBack(static_cast<int>(std::clamp(call.number(0), -50.0, 50.0))), JS_UNDEFINED; }},
    {"cookie", [](Call& call) { return call.make(std::string_view(call.host.cookies())); }},
    {"setCookie", [](Call& call) { return call.host.setCookie(call.text(0)), JS_UNDEFINED; }},
    {"script", [](Call& call) { return call.engine.runScript(call.node(0)), JS_UNDEFINED; }},
    {"sheet",
     [](Call& call) {
       const Url url = resolveUrl(call.engine.base, call.document.attributeOr(call.node(0), Name::href));
       if (url.isWeb()) call.host.loadSheet(call.node(0), url);
       return JS_UNDEFINED;
     }},
    {"fetch",
     [](Call& call) {
       ScriptHost::Request request;
       request.number = static_cast<int>(call.number(0));
       request.url = resolveUrl(call.engine.base, call.text(1));
       request.method = call.text(2);
       request.headers = call.text(3);
       request.hasBody = call.has(4);
       if (request.hasBody) request.body = call.text(4);
       request.sendsCookies = call.flag(5);
       call.host.fetch(std::move(request));
       return JS_UNDEFINED;
     }},
};

// The interpreter is written in C, so no exception may pass through it.
JSValue runTool(JSContext* context, JSValueConst, int count, JSValueConst* values, int number) {
  auto& engine = *static_cast<PageScripts::Engine*>(JS_GetContextOpaque(context));
  Call call{context, engine, engine.document, engine.host, engine.lock, count, values};
  try {
    return toolList[number].run(call);
  } catch (const std::bad_alloc&) {
    return JS_ThrowOutOfMemory(context);
  }
}

}  // namespace

bool PageScripts::Engine::start() {
  runtime = JS_NewRuntime2(&memoryFunctions, nullptr);
  if (!runtime) return false;
  JS_SetMemoryLimit(runtime, limits.memory);
  JS_SetGCThreshold(runtime, 512 * 1024);
  JS_SetMaxStackSize(runtime, limits.stack);
  JS_SetCanBlock(runtime, false);
  JS_SetInterruptHandler(
      runtime,
      [](JSRuntime*, void* opaque) {
        auto& engine = *static_cast<Engine*>(opaque);
        breathe();
        if (!engine.scripts.cancelled && uptimeMs() - engine.enteredAtMs <= engine.allowedMs) return 0;
        engine.wasStopped = true;
        return 1;
      },
      this);
  JS_SetHostPromiseRejectionTracker(
      runtime,
      [](JSContext* context, JSValueConst, JSValueConst reason, bool isHandled, void* opaque) {
        if (isHandled) return;
        if (const char* text = JS_ToCString(context, reason)) {
          static_cast<Engine*>(opaque)->host.log(true, readable(text));
          JS_FreeCString(context, text);
        }
      },
      this);
  context = JS_NewContext(runtime);
  if (!context) return false;
  JS_SetContextOpaque(context, this);
  installTools();
  return !JS_IsUndefined(tools);
}

void PageScripts::Engine::installTools() {
  enter([&] {
    const JSValue function = JS_Eval(context, prelude, sizeof(prelude) - 1, "browser", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(function)) return reportException();
    JSValue kit = JS_NewObject(context);
    for (int number = 0; number < static_cast<int>(std::size(toolList)); ++number) {
      JS_SetPropertyStr(context, kit, toolList[number].name, JS_NewCFunctionMagic(context, runTool, toolList[number].name, 0, JS_CFUNC_generic_magic, number));
    }
    tools = JS_Call(context, function, JS_UNDEFINED, 1, const_cast<JSValueConst*>(&kit));
    JS_FreeValue(context, kit);
    JS_FreeValue(context, function);
    if (!JS_IsException(tools)) return;
    tools = JS_UNDEFINED;
    reportException();
  });
}

template <typename Action>
void PageScripts::Engine::enter(Action action) {
  if (level++ > 0) {  // Called by a script that is running already.
    action();
    --level;
    return;
  }
  JS_UpdateStackTop(runtime);
  enteredAtMs = uptimeMs();
  allowedMs = limits.longestRunMs;
  wasStopped = false;
  action();
  JSContext* waiting = nullptr;
  for (int jobs = 0; jobs < 5000 && !wasStopped && JS_ExecutePendingJob(runtime, &waiting) > 0; ++jobs) {
  }
  if (JS_HasException(context)) reportException();
  spentMs += uptimeMs() - enteredAtMs;
  if (wasStopped && !scripts.cancelled) host.log(true, "A script was stopped because it took too long");
  --level;
}

void PageScripts::Engine::reportException() {
  const JSValue exception = JS_GetException(context);
  const char* text = wasStopped ? nullptr : JS_ToCString(context, exception);
  if (text) {
    std::string whole = text;
    JS_FreeCString(context, text);
    const JSValue stack = JS_IsObject(exception) ? JS_GetPropertyStr(context, exception, "stack") : JS_UNDEFINED;
    if (const char* trace = JS_IsString(stack) ? JS_ToCString(context, stack) : nullptr) {
      whole += "\n" + std::string(trace).substr(0, 200);
      JS_FreeCString(context, trace);
    }
    JS_FreeValue(context, stack);
    host.log(true, readable(whole));
  }
  JS_FreeValue(context, exception);
  JS_ResetUncatchableError(context);
}

JSValue PageScripts::Engine::callTool(const char* name, std::initializer_list<JSValue> arguments) {
  const JSValue function = JS_GetPropertyStr(context, tools, name);
  std::vector<JSValueConst> values(arguments.begin(), arguments.end());
  const JSValue result = JS_Call(context, function, JS_UNDEFINED, static_cast<int>(values.size()), values.data());
  JS_FreeValue(context, function);
  for (const JSValue& value : arguments) JS_FreeValue(context, value);
  if (!JS_IsException(result)) return result;
  reportException();
  return JS_UNDEFINED;
}

void PageScripts::Engine::evaluate(std::string_view source, const std::string& name, bool isModule) {
  // It has to end with a zero, which a piece of the document does not.
  const HeapArray<char> copy = allocateLarge<char>(source.size() + 1);
  if (!copy) return host.log(true, "Not enough memory for a script");
  std::memcpy(copy.get(), source.data(), source.size());
  copy[source.size()] = 0;
  const JSValue result = JS_Eval(context, copy.get(), source.size(), name.c_str(), isModule ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL);
  if (JS_IsException(result)) reportException();
  JS_FreeValue(context, result);
}

void PageScripts::Engine::evaluateIn(NodeId element, std::string_view source, const std::string& name, bool isModule) {
  enter([&] {
    JS_FreeValue(context, callTool("enter", {JS_NewUint32(context, isModule ? noNode : element)}));
    evaluate(source, name, isModule);
    JS_FreeValue(context, callTool("enter", {JS_NewUint32(context, noNode)}));
  });
}

// One that another script has put into the page.
void PageScripts::Engine::runScript(NodeId element) {
  bool isModule = false;
  if (!document.is(element, Name::script) || !isRunnable(document.attributeOr(element, Name::type), isModule)) return;
  if (document.has(element, Name::src)) {
    const Url url = resolveUrl(base, document.attributeOr(element, Name::src));
    if (url.isWeb()) host.loadScript(element, url);
    return;
  }
  evaluateIn(element, rawText(document, element), "inline", isModule);
}

const Selector& PageScripts::Engine::selectorFor(const std::string& text) {
  constexpr size_t mostSelectors = 12;
  for (auto known = selectors.begin(); known != selectors.end(); ++known) {
    if (known->first != text) continue;
    selectors.splice(selectors.begin(), selectors, known);
    return *selectors.front().second;
  }
  LockGuard guard(lock);  // A new name goes into the document's table.
  selectors.emplace_front(text, std::make_unique<Selector>(document, text));
  if (selectors.size() > mostSelectors) selectors.pop_back();
  return *selectors.front().second;
}

void PageScripts::Engine::appendHtml(std::string& target, NodeId node) const {
  // Without recursion, because pages nest deeply.
  NodeId id = node;
  const auto close = [&](NodeId element) {
    if (document.isElement(element) && !isVoidElement(document[element].name)) (target += "</").append(document.names.textOf(document[element].name)) += '>';
  };
  for (;;) {
    const Node& item = document[id];
    if (item.kind == NodeKind::Text) {
      const bool isRaw = document.is(item.parent, Name::script) || document.is(item.parent, Name::style);
      isRaw ? void(target.append(item.text)) : appendEscaped(target, item.text, false);
    } else {
      (target += '<').append(document.names.textOf(item.name));
      for (uint32_t index = 0; index < item.attributeCount; ++index) {
        const Attribute& attribute = document.attributeAt(id, index);
        (target += ' ').append(document.names.textOf(attribute.name)) += "=\"";
        appendEscaped(target, attribute.value, true);
        target += '"';
      }
      target += '>';
      if (item.firstChild != noNode) {
        id = item.firstChild;
        continue;
      }
      close(id);
    }
    while (id != node && document[id].next == noNode) {
      id = document[id].parent;
      close(id);
    }
    if (id == node) return;
    id = document[id].next;
  }
}

bool PageScripts::Engine::isInside(NodeId outer, NodeId inner) const {
  while (inner != noNode && inner != outer) inner = document[inner].parent;
  return inner != noNode && inner == outer;
}

bool PageScripts::Engine::isBefore(NodeId first, NodeId second) const {
  if (topOf(document, first) != topOf(document, second)) return first < second;
  std::vector<NodeId> firstPath, secondPath;
  for (NodeId id = first; id != noNode; id = document[id].parent) firstPath.push_back(id);
  for (NodeId id = second; id != noNode; id = document[id].parent) secondPath.push_back(id);
  while (!firstPath.empty() && !secondPath.empty() && firstPath.back() == secondPath.back()) firstPath.pop_back(), secondPath.pop_back();
  if (firstPath.empty() || secondPath.empty()) return firstPath.empty();
  for (NodeId id = document[firstPath.back()].next; id != noNode; id = document[id].next) {
    if (id == secondPath.back()) return true;
  }
  return false;
}

NodeId PageScripts::Engine::copy(NodeId node, bool isDeep, int copiedLevel) {
  if (node == noNode || document.nodeCount() >= limits.mostNodes || copiedLevel > 90) return noNode;
  const Node original = document[node];
  if (original.kind == NodeKind::Text) return document.createText(original.text);
  std::vector<Attribute> attributes;
  for (uint32_t index = 0; index < original.attributeCount; ++index) attributes.push_back(document.attributeAt(node, index));
  const NodeId result = document.createElement(original.name, attributes);
  for (NodeId child = isDeep ? original.firstChild : noNode; child != noNode; child = document[child].next) {
    if (const NodeId made = copy(child, true, copiedLevel + 1)) document.append(result, made);
  }
  return result;
}

// ---- What the browser calls ----

PageScripts::PageScripts(Document& page, Mutex& guard, ScriptHost& browser, const ScriptLimits& scriptLimits, const std::atomic<bool>& isCancelled)
    : document(page), lock(guard), host(browser), limits(scriptLimits), cancelled(isCancelled) {}
PageScripts::~PageScripts() = default;

bool PageScripts::isRunnable(std::string_view type, bool& isModule) {
  type = trimmed(type);
  isModule = equalsIgnoringCase(type, "module");
  return type.empty() || isModule || equalsIgnoringCase(type, "text/javascript") || equalsIgnoringCase(type, "application/javascript") || equalsIgnoringCase(type, "application/x-javascript") || equalsIgnoringCase(type, "text/ecmascript");
}

bool PageScripts::start(const Url& address, const Url& base, const StyleEnvironment& environment) {
  engine = std::make_unique<Engine>(*this);
  engine->address = address;
  engine->base = base;
  engine->environment = environment;
  if (engine->start()) {
    engine->spentMs = 0;
    return true;
  }
  engine.reset();
  return false;
}

void PageScripts::run(NodeId element, std::string_view source, const std::string& name, bool isModule) {
  if (engine && !cancelled && engine->spentMs < limits.budgetMs) engine->evaluateIn(element, source, name, isModule);
}

void PageScripts::scriptDone(NodeId element, bool isFine) {
  if (!engine || cancelled) return;
  engine->enter([&] { JS_FreeValue(engine->context, engine->callTool("scriptDone", {JS_NewUint32(engine->context, element), JS_NewBool(engine->context, isFine)})); });
}

void PageScripts::parsed() {
  if (engine && !cancelled) engine->enter([&] { JS_FreeValue(engine->context, engine->callTool("parsed", {})); });
}

void PageScripts::loaded() {
  if (engine && !cancelled) engine->enter([&] { JS_FreeValue(engine->context, engine->callTool("loaded", {})); });
}

bool PageScripts::dispatch(NodeId target, const char* type, const std::string& pressed) {
  if (!engine || cancelled) return false;
  bool isPrevented = false;
  engine->enter([&] {
    JSContext* context = engine->context;
    const JSValue details = JS_NewObject(context);
    if (!pressed.empty()) JS_SetPropertyStr(context, details, "key", JS_NewString(context, pressed.c_str()));
    const JSValue result = engine->callTool("dispatch", {JS_NewUint32(context, target), JS_NewString(context, type), details});
    isPrevented = JS_ToBool(context, result) > 0;
    JS_FreeValue(context, result);
  });
  return isPrevented;
}

void PageScripts::runTimers() {
  if (!engine || cancelled || engine->spentMs >= limits.budgetMs) return;
  engine->enter([&] {
    const JSValue result = engine->callTool("runTimers", {});
    double next = -1;
    JS_ToFloat64(engine->context, &next, result);
    JS_FreeValue(engine->context, result);
    if (next >= 0) host.wake(static_cast<uint32_t>(std::clamp(next, 1.0, 3600000.0)));
  });
}

void PageScripts::answer(int number, const std::string& problem, int status, const std::string& address, const std::string& type, std::string_view text) {
  if (!engine || cancelled) return;
  engine->enter([&] {
    JSContext* context = engine->context;
    JS_FreeValue(context, engine->callTool("answer", {JS_NewInt32(context, number), JS_NewString(context, problem.c_str()), JS_NewInt32(context, status), JS_NewString(context, address.c_str()),
                                                      JS_NewString(context, type.c_str()), JS_NewStringLen(context, text.data(), text.size())}));
  });
}

void PageScripts::renew() {
  if (engine) engine->spentMs = std::min(engine->spentMs, limits.budgetMs > 5000 ? limits.budgetMs - 5000 : 0);
}

size_t PageScripts::bytes() const {
  if (!engine) return 0;
  JSMemoryUsage usage;
  JS_ComputeMemoryUsage(engine->runtime, &usage);
  return static_cast<size_t>(usage.malloc_size);
}

}  // namespace cyborg::web
