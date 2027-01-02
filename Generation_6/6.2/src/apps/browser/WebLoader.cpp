#include "WebLoader.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>

#include "../../config/Version.h"
#include "../../web/Document.h"

namespace cyborg {

namespace {

constexpr const char* cacheFolder = "Web cache";
constexpr uint64_t largestCardCache = 64ull * 1024 * 1024;
constexpr size_t largestCachedFile = 768 * 1024;
constexpr int64_t cardCacheDays = 7;

uint64_t hashOf(const std::string& text) {
  uint64_t hash = 0xCBF29CE484222325ull;
  for (const char c : text) hash = (hash ^ static_cast<uint8_t>(c)) * 0x100000001B3ull;
  return hash;
}

constexpr size_t largestKeptPage = 192 * 1024;  // Longer ones live on only as the document made from them.
constexpr size_t largestReserve = 1024 * 1024;

const char* nameOf(WebRequest::Kind kind) { return kind == WebRequest::Kind::Page ? "Page" : kind == WebRequest::Kind::Sheet ? "Style" : kind == WebRequest::Kind::Script ? "Script" : kind == WebRequest::Kind::Data ? "Data" : "Picture"; }

bool isRedirection(int status) { return status == 301 || status == 302 || status == 303 || status == 307 || status == 308; }

}  // namespace

void PageReport::add(std::string line) {
  if (lines.size() >= mostLines) lines.erase(lines.begin() + 1);  // The first line is about the page itself.
  lines.push_back(std::move(line));
}

// ---- Caches ----

std::shared_ptr<const WebResource> ResourceCache::find(const std::string& address) {
  for (auto entry = entries.begin(); entry != entries.end(); ++entry) {
    if (entry->address != address) continue;
    entries.splice(entries.begin(), entries, entry);
    return entries.front().resource;
  }
  return nullptr;
}

void ResourceCache::add(const std::string& address, std::shared_ptr<const WebResource> resource, size_t largestTotal) {
  for (auto entry = entries.begin(); entry != entries.end(); ++entry) {
    if (entry->address != address) continue;
    total -= entry->resource->body.capacity();
    entries.erase(entry);
    break;
  }
  if (resource->body.capacity() > largestTotal) return;
  total += resource->body.capacity();
  entries.push_front({address, std::move(resource)});
  while (total > largestTotal) {
    total -= entries.back().resource->body.capacity();
    entries.pop_back();
  }
}

void ResourceCache::clear() {
  entries.clear();
  total = 0;
}

std::string CardCache::pathOf(const std::string& address) const {
  for (const StorageVolume& volume : system.files.volumes()) {
    if (!volume.isRemovable) continue;
    char name[24];
    std::snprintf(name, sizeof(name), "%016llx.web", static_cast<unsigned long long>(hashOf(address)));
    return address.empty() ? paths::join(volume.root, cacheFolder) : paths::join(paths::join(volume.root, cacheFolder), name);
  }
  return "";
}

// A file holds the address, the status, the type and the final address in one line each, and then the data.
void CardCache::find(const std::string& address, bool mayBeOld, std::function<void(std::shared_ptr<const WebResource>)> whenDone) {
  const std::string path = system.files.isCardAvailable() ? pathOf(address) : "";
  if (path.empty()) return whenDone(nullptr);
  const auto found = std::make_shared<std::shared_ptr<WebResource>>();
  const int64_t now = system.time.nowUtc();
  system.fileJobs.submit(
      [&files = system.files, path, address, mayBeOld, now, found] {
        FileInfo info;
        LargeVector<char> content;
        if (files.info(path, info) != FileError::None || (!mayBeOld && info.modifiedUtc + cardCacheDays * secondsPerDay < now)) return;
        if (files.read(path, content, largestCachedFile + 8192) != FileError::None) return;
        std::string lines[4];
        size_t at = 0;
        for (std::string& line : lines) {
          while (at < content.size() && content[at] != '\n') line += content[at++];
          ++at;
        }
        if (lines[0] != address || at > content.size()) return;
        auto resource = std::make_shared<WebResource>();
        resource->status = std::atoi(lines[1].c_str());
        resource->contentType = lines[2];
        web::parseUrl(lines[3], resource->url);
        resource->body.assign(content.begin() + static_cast<std::ptrdiff_t>(at), content.end());
        *found = std::move(resource);
      },
      [found, whenDone = std::move(whenDone)] { whenDone(*found); });
}

void CardCache::add(const std::string& address, const std::shared_ptr<const WebResource>& resource) {
  const std::string path = system.files.isCardAvailable() ? pathOf(address) : "";
  if (path.empty() || resource->body.size() > largestCachedFile) return;
  system.fileJobs.submit([&files = system.files, path, address, resource] {
    const std::string folder = paths::parent(path);
    if (!files.exists(folder) && files.createFolder(paths::parent(folder), paths::name(folder)) != FileError::None) return;
    const std::string header = address + "\n" + std::to_string(resource->status) + "\n" + resource->contentType + "\n" + resource->url.text() + "\n";
    files.replaceContent(path, [&](OpenFile& file) { return file.write(header.data(), header.size()) && file.write(resource->body.data(), resource->body.size()); });
  });
}

void CardCache::prune() {
  const std::string folder = system.files.isCardAvailable() ? pathOf("") : "";
  if (folder.empty()) return;
  system.fileJobs.submit([&files = system.files, folder] {
    DirectoryListing listing;
    if (files.list(folder, listing) != FileError::None) return;
    std::vector<FileInfo> infos;
    uint64_t total = 0;
    for (size_t index = 0; index < listing.size(); ++index) {
      FileInfo info;
      if (files.info(paths::join(folder, listing.nameOf(index)), info) != FileError::None) continue;
      total += info.size;
      infos.push_back(info);
    }
    std::sort(infos.begin(), infos.end(), [](const FileInfo& a, const FileInfo& b) { return a.modifiedUtc < b.modifiedUtc; });
    std::vector<std::string> old;
    for (const FileInfo& info : infos) {
      if (total <= largestCardCache) break;
      total -= info.size;
      old.push_back(info.path);
    }
    if (old.empty()) return;
    FileProgress progress;
    files.perform(FileAction::Delete, old, "", progress, nullptr);
  });
}

void CardCache::clear() {
  const std::string folder = system.files.isCardAvailable() ? pathOf("") : "";
  if (folder.empty()) return;
  system.fileJobs.submit([&files = system.files, folder] {
    FileProgress progress;
    if (files.exists(folder)) files.perform(FileAction::Delete, {folder}, "", progress, nullptr);
  });
}

// ---- Requests ----

struct WebLoader::Load {
  WebRequest request;
  Stream stream;
  Handler whenDone;
  WebService::Ticket ticket;
  std::shared_ptr<WebResource> arriving = std::make_shared<WebResource>();
  std::string address;      // What was asked for first, which is what the cache knows it by.
  std::shared_ptr<std::atomic<size_t>> received = std::make_shared<std::atomic<size_t>>(0);
  int hops = 0;
  uint32_t startedAtMs = 0;
  bool mayBeCached = true;
};

void WebLoader::applyOptions() {
  const BrowserOptions& options = store.options;
  for (web::CookieJar* jar : {&ordinaryCookies, &privateCookies}) {
    jar->isEnabled = options.cookies != CookieRule::Off;
    jar->allowsThirdParties = options.thirdPartyCookies;
  }
  if (options.cookies == CookieRule::Off) ordinaryCookies.clear();
  system.web.setParallel(options.parallelRequests, options.parallelDownloads);
}

void WebLoader::setPrivate(bool wanted) {
  if (privately == wanted) return;
  privately = wanted;
  privateCookies.clear();
  cache.clear();
}

void WebLoader::clearCaches() {
  cache.clear();
  card.clear();
}

HttpRequest WebLoader::prepare(const WebRequest& request) {
  const BrowserOptions& options = store.options;
  HttpRequest wanted;
  wanted.url = request.url.withoutFragment();
  wanted.isPost = request.isPost;
  wanted.body = request.body;
  wanted.followsRedirections = false;
  wanted.acceptsPacked = true;
  wanted.longestMs = static_cast<uint32_t>(options.longestSeconds) * 1000;
  wanted.attempts = request.isPost ? 1 : request.kind == WebRequest::Kind::Picture ? 3 : 2;
  wanted.cutsLongBody = request.kind == WebRequest::Kind::Page || request.kind == WebRequest::Kind::Sheet;
  wanted.largestBody = static_cast<size_t>(request.kind == WebRequest::Kind::Page ? options.largestPageKb : options.largestFileKb) * 1024;
  // No more about the watch or its owner than a page needs to answer.
  wanted.headers = {{"User-Agent", browserUserAgent}, {"Accept-Language", "en"}, {"Sec-GPC", "1"}};
  wanted.headers.emplace_back("Accept", request.kind == WebRequest::Kind::Page      ? "text/html,application/xhtml+xml,text/plain;q=0.9,*/*;q=0.5"
                                        : request.kind == WebRequest::Kind::Sheet ? "text/css,*/*;q=0.1"
                                        : request.kind != WebRequest::Kind::Picture ? "*/*"
                                                                                  : "image/webp,image/png,image/jpeg,image/gif,image/svg+xml,image/bmp;q=0.9");
  if (request.isPost && !request.bodyType.empty()) wanted.headers.emplace_back("Content-Type", request.bodyType);
  if (request.page.isWeb() && request.page.site() == request.url.site() && (request.url.isSecure() || !request.page.isSecure())) wanted.headers.emplace_back("Referer", request.page.withoutFragment());
  const bool isPage = request.kind == WebRequest::Kind::Page;
  LockGuard guard(cookieLock);
  for (const auto& header : request.headers) wanted.headers.push_back(header);
  if (request.kind == WebRequest::Kind::Data && request.page.origin() != request.url.origin()) wanted.headers.emplace_back("Origin", request.page.origin());
  if (!request.sendsCookies) return wanted;
  const std::string crumbs = cookies().headerFor(request.url, isPage ? request.url : request.page, isPage ? &request.page : nullptr, request.isPost, system.time.nowUtc());
  if (!crumbs.empty()) wanted.headers.emplace_back("Cookie", crumbs);
  return wanted;
}

std::string WebLoader::cookiesFor(const web::Url& page) {
  LockGuard guard(cookieLock);
  return cookies().headerFor(page, page, nullptr, false, system.time.nowUtc(), true);
}

void WebLoader::setCookieFrom(const web::Url& page, const std::string& text) {
  if (web::lowerCase(text).find("httponly") != std::string::npos) return;
  LockGuard guard(cookieLock);
  cookies().store(page, page, {text}, system.time.nowUtc());
}

WebLoader::Ticket WebLoader::fetch(WebRequest request, Stream stream, Handler whenDone) {
  auto load = std::make_shared<Load>();
  load->address = request.url.withoutFragment();
  load->request = std::move(request);
  load->stream = std::move(stream);
  load->whenDone = std::move(whenDone);
  const std::weak_ptr<Load> waiting = load;
  // Never answers before this function has returned.
  system.loop.post([this, waiting] {
    const Ticket self = waiting.lock();
    if (!self) return;
    const WebRequest& wanted = self->request;
    const bool isPage = wanted.kind == WebRequest::Kind::Page;
    self->mayBeCached = !wanted.isPost;
    if (!wanted.isPost && !wanted.ignoresCache) {
      if (const auto known = cache.find(self->address)) return answerFrom(self, known, false);
      if (!isPage && store.options.cachesOnCard && !privately) {
        return card.find(self->address, false, [this, waiting](const std::shared_ptr<const WebResource>& known) {
          const Ticket still = waiting.lock();
          if (!still) return;
          known ? answerFrom(still, known, false) : send(still);
        });
      }
    }
    send(self);
  });
  return load;
}

void WebLoader::answerFrom(const Ticket& load, const std::shared_ptr<const WebResource>& resource, bool isFromCard) {
  WebAnswer answer;
  answer.resource = resource;
  answer.status = resource->status;
  answer.isFromCard = isFromCard;
  if (load->stream.onHeaders) {
    HttpHeaders headers;
    headers.status = resource->status;
    headers.length = static_cast<int64_t>(resource->body.size());
    headers.contentType = resource->contentType;
    if (!load->stream.onHeaders(headers, resource->url)) answer.error = WebError::Cancelled;
  }
  if (answer.error == WebError::None && load->stream.onData) load->stream.onData(reinterpret_cast<const uint8_t*>(resource->body.data()), resource->body.size());
  finish(load, answer);
}

void WebLoader::finish(const Ticket& load, const WebAnswer& answer) {
  const WebRequest& request = load->request;
  if (load->startedAtMs != 0 || answer.error != WebError::None) {
    std::string line = std::string(nameOf(request.kind)) + ": " + (answer.isBlocked ? "left out on purpose" : answer.error != WebError::None ? answer.problem : answer.isCut ? "cut at the largest size" : answer.status == 200 ? "loaded" : "status " + std::to_string(answer.status));
    if (load->startedAtMs != 0) {
      char took[24];
      std::snprintf(took, sizeof(took), " in %.1f s", static_cast<double>(uptimeMs() - load->startedAtMs) / 1000);
      line += ", " + formatBytes(*load->received) + took;
    }
    if (!answer.detail.empty()) line += " (" + answer.detail + ")";
    report.add(line + "\n" + request.url.text().substr(0, 160));
  }
  const Handler handler = std::move(load->whenDone);
  load->whenDone = nullptr;
  if (handler) handler(answer);
}

void WebLoader::send(const Ticket& load) {
  const WebRequest& request = load->request;
  const bool isPage = request.kind == WebRequest::Kind::Page;
  WebAnswer refused;
  refused.error = WebError::Cancelled;
  refused.isBlocked = true;
  if (!isPage && request.page.isSecure() && !request.url.isSecure()) {
    if (request.kind != WebRequest::Kind::Picture) return finish(load, refused);
    load->request.url.scheme = "https";  // Most servers have both by now.
    load->request.url.port = 0;
  }
  if (!isPage && store.options.blocksTrackers && web::isTracker(request.url) && request.url.site() != request.page.site()) return finish(load, refused);

  const std::weak_ptr<Load> waiting = load;
  const std::shared_ptr<WebResource> arriving = load->arriving = std::make_shared<WebResource>();
  arriving->url = request.url;
  const auto keepsBody = std::make_shared<bool>(true);
  if (load->startedAtMs == 0) load->startedAtMs = uptimeMs();
  *load->received = 0;
  WebStream receiver;
  receiver.onHeaders = [arriving, keepsBody, stream = load->stream](const HttpHeaders& headers) {
    arriving->status = headers.status;
    arriving->contentType = headers.contentType;
    arriving->allowedOrigin = headers.allowedOrigin;
    *keepsBody = !isRedirection(headers.status) || headers.location.empty();
    if (!*keepsBody) return true;
    const size_t most = stream.onData ? largestKeptPage : largestReserve;
    if (headers.length > 0 && !headers.isPacked && static_cast<size_t>(headers.length) <= most) arriving->body.reserve(static_cast<size_t>(headers.length));
    return !stream.onHeaders || stream.onHeaders(headers, arriving->url);
  };
  receiver.onData = [received = load->received, arriving, keepsBody, stream = load->stream](const uint8_t* data, size_t length) {
    if (!*keepsBody) return true;
    *received += length;
    // Whoever takes the data as it comes does not need all of it a second time.
    if (stream.onData && arriving->body.size() + length > largestKeptPage) {
      arriving->isWhole = false;
      arriving->body = {};
    }
    if (arriving->isWhole) arriving->body.insert(arriving->body.end(), data, data + length);
    return !stream.onData || stream.onData(data, length);
  };
  load->ticket = system.web.stream(prepare(request), std::move(receiver), [this, waiting](const WebResponse& response) {
    if (const Ticket self = waiting.lock()) receive(self, response);
  });
}

void WebLoader::receive(const Ticket& load, const WebResponse& response) {
  WebRequest& request = load->request;
  const bool isPage = request.kind == WebRequest::Kind::Page;
  if (request.sendsCookies) {
    LockGuard guard(cookieLock);
    cookies().store(request.url, isPage ? request.url : request.page, response.headers.cookies, system.time.nowUtc());
  }

  if (isRedirection(response.status) && !response.headers.location.empty()) {
    const web::Url next = web::resolveUrl(request.url, response.headers.location);
    WebAnswer answer;
    answer.error = WebError::HttpStatus;
    answer.status = response.status;
    if (!next.isWeb()) {
      answer.problem = "The server sent the browser to an address it cannot open.";
      return finish(load, answer);
    }
    if (++load->hops > store.options.mostRedirects) {
      answer.problem = "The server kept sending the browser from one address to the next.";
      return finish(load, answer);
    }
    if (response.status == 303 || (response.status != 307 && response.status != 308)) {
      request.isPost = false;
      request.body.clear();
    }
    const std::string fragment = request.url.fragment;
    if (isPage) request.page = request.url;
    request.url = next;
    if (request.url.fragment.empty()) request.url.fragment = fragment;
    return send(load);
  }

  WebAnswer answer;
  answer.error = response.error;
  answer.status = response.status;
  answer.isCut = response.isCut;
  answer.detail = response.detail;
  if (response.isCut) load->arriving->isWhole = false;
  // Whoever writes an error page wants it to be read.
  if (answer.error == WebError::HttpStatus && isPage && *load->received > 0) answer.error = WebError::None;
  if (answer.error != WebError::None) {
    answer.problem = describe(answer.error);
    if (answer.error == WebError::HttpStatus) answer.problem = response.status == 429 ? "The server gets too many requests from here (429)." : "The server answered with error " + std::to_string(response.status) + ".";
    const bool isUnreachable = answer.error == WebError::Offline || answer.error == WebError::NameNotFound || answer.error == WebError::NoConnection || answer.error == WebError::Timeout;
    if (!isUnreachable || privately || !store.options.cachesOnCard || request.isPost || load->arriving->status != 0) return finish(load, answer);
    const std::weak_ptr<Load> waiting = load;
    return card.find(load->address, true, [this, waiting, answer](const std::shared_ptr<const WebResource>& known) {
      const Ticket self = waiting.lock();
      if (!self) return;
      known ? answerFrom(self, known, true) : finish(self, answer);
    });
  }
  load->arriving->url = request.url;
  answer.resource = load->arriving;
  const std::string rules = web::lowerCase(response.headers.cacheControl);
  if (load->mayBeCached && load->arriving->isWhole && response.status == 200 && rules.find("no-store") == std::string::npos) {
    cache.add(load->address, load->arriving, static_cast<size_t>(store.options.cacheKb) * 1024);
    if (store.options.cachesOnCard && !privately) card.add(load->address, load->arriving);
  }
  finish(load, answer);
}

}  // namespace cyborg
