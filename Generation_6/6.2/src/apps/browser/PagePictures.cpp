#include "PagePictures.h"

#include <algorithm>
#include <cstring>

#include "../../core/Log.h"
#include "../../media/ImageSize.h"
#include "../../media/SvgDecoder.h"

namespace cyborg {

using web::Fragment;
using web::NodeId;
using State = PageContent::PictureState;

namespace {

constexpr int lookAhead = 700, keepWithin = 2500;

// Averages all pixels that fall on one, and turns the picture upright on the way.
HeapArray<uint16_t> resized(const DecodedImage& image, int width, int height) {
  HeapArray<uint16_t> result = allocateLarge<uint16_t>(static_cast<size_t>(width) * height);
  if (!result) return result;
  const int degrees = image.clockwiseDegrees;
  const bool isSideways = degrees == 90 || degrees == 270;
  const int uprightWidth = isSideways ? image.height : image.width, uprightHeight = isSideways ? image.width : image.height;
  const auto pixelAt = [&](int x, int y) {
    switch (degrees) {
      case 90:
        return image.pixels[static_cast<size_t>(image.height - 1 - x) * image.width + y];
      case 180:
        return image.pixels[static_cast<size_t>(image.height - 1 - y) * image.width + (image.width - 1 - x)];
      case 270:
        return image.pixels[static_cast<size_t>(x) * image.width + (image.width - 1 - y)];
      default:
        return image.pixels[static_cast<size_t>(y) * image.width + x];
    }
  };
  for (int y = 0; y < height; ++y) {
    const int fromY = static_cast<int>(static_cast<int64_t>(y) * uprightHeight / height), toY = std::max(fromY + 1, static_cast<int>(static_cast<int64_t>(y + 1) * uprightHeight / height));
    for (int x = 0; x < width; ++x) {
      const int fromX = static_cast<int>(static_cast<int64_t>(x) * uprightWidth / width), toX = std::max(fromX + 1, static_cast<int>(static_cast<int64_t>(x + 1) * uprightWidth / width));
      uint32_t red = 0, green = 0, blue = 0, count = 0;
      for (int sourceY = fromY; sourceY < toY; ++sourceY) {
        for (int sourceX = fromX; sourceX < toX; ++sourceX) {
          const uint16_t pixel = pixelAt(sourceX, sourceY);
          red += pixel >> 11;
          green += (pixel >> 5) & 63;
          blue += pixel & 31;
          ++count;
        }
      }
      result[static_cast<size_t>(y) * width + x] = static_cast<uint16_t>((red + count / 2) / count << 11 | (green + count / 2) / count << 5 | (blue + count / 2) / count);
    }
    if (y % 32 == 0) breathe();
  }
  return result;
}

uint16_t toFiveSixFive(uint32_t color) { return static_cast<uint16_t>(((color >> 8) & 0xF800) | ((color >> 5) & 0x07E0) | ((color >> 3) & 0x1F)); }

}  // namespace

PagePictures::~PagePictures() { open(nullptr); }

void PagePictures::open(std::shared_ptr<LoadedPage> loadedPage) {
  *cancelled = true;
  cancelled = std::make_shared<std::atomic<bool>>(false);
  for (auto& [node, entry] : entries) release(entry);
  entries.clear();
  layout.reset();
  page = std::move(loadedPage);
  active = 0;
  total = 0;
}

void PagePictures::release(Entry& entry) {
  if (!entry.pixels) return;
  lv_image_cache_drop(&entry.image);
  total -= static_cast<size_t>(entry.image.data_size);
  entry.pixels.reset();
}

void PagePictures::show(std::shared_ptr<const web::PageLayout> newLayout, float pixelScale) {
  layout = std::move(newLayout);
  scale = pixelScale;
  // Pictures that are shown at another size now are made anew from the cached file.
  for (const Fragment& fragment : layout->fragments) {
    if (fragment.kind != Fragment::Kind::Image) continue;
    const auto known = entries.find(fragment.node);
    if (known == entries.end()) continue;
    known->second.width = fragment.width;
    known->second.height = fragment.height;
    if (known->second.isInLayout) known->second.needsLayout = false;
    if (!known->second.pixels) continue;
    if (known->second.image.header.w == static_cast<uint32_t>(fragment.width) && known->second.image.header.h == static_cast<uint32_t>(fragment.height)) continue;
    release(known->second);
    known->second.state = State::Waiting;
  }
  advance();
}

void PagePictures::look(int top, int height) {
  if (top == visibleTop && height == visibleHeight) return;
  visibleTop = top;
  visibleHeight = height;
  advance();
}

std::string PagePictures::addressOf(NodeId node) const {
  if (!page) return "";
  LockGuard guard(page->lock);
  const web::Url url = web::resolveUrl(page->base, web::imageAddress(page->document, node, 410, scale));
  return url.isWeb() ? url.text() : "";
}

std::map<NodeId, web::ImageSize> PagePictures::sizes() {
  std::map<NodeId, web::ImageSize> result;
  for (auto& [node, entry] : entries) {
    if (entry.natural.width <= 0) continue;
    result[node] = entry.natural;
    entry.isInLayout = true;
  }
  return result;
}

PageContent::Picture PagePictures::pictureOf(NodeId node) const {
  const auto known = entries.find(node);
  if (known == entries.end()) return {options.showsImages ? State::Waiting : State::Off, nullptr};
  return {known->second.state, known->second.pixels ? &known->second.image : nullptr};
}

void PagePictures::fetchAnyway(NodeId node) {
  Entry& entry = entries[node];
  entry.isForced = true;
  entry.failures = 0;
  if (entry.state == State::Failed || entry.state == State::Off) entry.state = State::Waiting;
  advance();
}

void PagePictures::releaseFarther(int distance) {
  if (!layout) return;
  for (const Fragment& fragment : layout->fragments) {
    if (fragment.kind != Fragment::Kind::Image || (fragment.y < visibleTop + visibleHeight + distance && fragment.y + fragment.height > visibleTop - distance)) continue;
    const auto known = entries.find(fragment.node);
    if (known == entries.end() || !known->second.pixels) continue;
    release(known->second);
    known->second.state = State::Waiting;
  }
}

void PagePictures::freeMemory() { releaseFarther(0); }

void PagePictures::advance() {
  if (!page || !layout) return;
  LockGuard guard(page->lock);  // The rest of the page may still be arriving.
  const int nearTop = visibleTop - lookAhead / 2, nearBottom = visibleTop + visibleHeight + lookAhead;
  // Memory first: whatever is far away goes.
  if (total > largestTotal / 2) releaseFarther(keepWithin);
  // What can be seen comes before what may be seen soon.
  for (const bool onlyVisible : {true, false}) {
    for (size_t index = layout->firstVisible(nearTop), end = layout->endVisible(nearBottom); index < end && active < mostAtOnce; ++index) {
      const Fragment& fragment = layout->fragments[index];
      if (fragment.kind != Fragment::Kind::Image || fragment.y > nearBottom || fragment.y + fragment.height < nearTop) continue;
      const bool isVisible = fragment.y < visibleTop + visibleHeight && fragment.y + fragment.height > visibleTop;
      if (onlyVisible && !isVisible) continue;
      Entry& entry = entries[fragment.node];
      if (entry.state != State::Waiting || entry.needsLayout || (!options.showsImages && !entry.isForced) || total > largestTotal) continue;
      entry.width = fragment.width;
      entry.height = fragment.height;
      request(fragment.node, entry);
    }
  }
}

void PagePictures::request(NodeId node, Entry& entry) {
  if (const auto held = std::move(entry.held)) {
    entry.held = nullptr;
    entry.state = State::Loading;
    ++active;
    return decode(node, held);
  }
  const std::string address = web::imageAddress(page->document, node, entry.width, scale);
  if (address.empty()) {
    entry.state = State::Failed;
    return;
  }
  if (web::startsWithIgnoringCase(address, "data:")) {
    entry.state = State::Loading;
    ++active;
    const auto resource = std::make_shared<WebResource>();
    const size_t comma = address.find(',');
    if (comma == std::string::npos) return fail(node, "bad address");
    if (address.substr(0, comma).find("base64") != std::string::npos) {
      uint32_t bits = 0;
      int count = 0;
      for (const char c : web::percentDecode(std::string_view(address).substr(comma + 1))) {
        const int value = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
        if (value < 0) continue;
        bits = bits << 6 | static_cast<uint32_t>(value);
        if (++count % 4 != 1) resource->body.push_back(static_cast<char>(bits >> (6 - 2 * ((count - 1) % 4))));
      }
    } else {
      const std::string text = web::percentDecode(std::string_view(address).substr(comma + 1));
      resource->body.assign(text.begin(), text.end());
    }
    return decode(node, resource);
  }
  entry.url = web::resolveUrl(page->base, address);
  entry.state = State::Loading;
  ++active;
  if (!entry.url.isWeb()) return fail(node, ("not an address: " + address.substr(0, 100)).c_str());
  WebRequest wanted;
  wanted.kind = WebRequest::Kind::Picture;
  wanted.url = entry.url;
  wanted.page = page->base;
  entry.ticket = loader.fetch(std::move(wanted), {}, [this, node](const WebAnswer& answer) {
    if (answer.error != WebError::None || !answer.resource) return fail(node, answer.isBlocked ? "blocked" : answer.problem.c_str(), true);
    decode(node, answer.resource);
  });
}

void PagePictures::fail(NodeId node, const char* reason, bool wasReported) {
  --active;
  Entry& entry = entries[node];
  logWarning("browser", "picture: %s: %s", reason, entry.url.text().c_str());
  if (!wasReported) loader.report.add("Picture: " + std::string(reason) + "\n" + entry.url.text().substr(0, 160));
  entry.ticket.reset();
  entry.state = State::Failed;
  drawn();
  advance();
}

void PagePictures::decode(NodeId node, const std::shared_ptr<const WebResource>& resource) {
  Entry& entry = entries[node];
  const int width = entry.width, height = entry.height;
  entry.ticket.reset();
  const auto* data = reinterpret_cast<const uint8_t*>(resource->body.data());
  web::ImageSize natural;
  if (!readImageSize(data, resource->body.size(), natural.width, natural.height)) return fail(node, ("not a kind of picture the watch can show, " + resource->contentType).c_str());
  if (natural.width > options.widestPicture || natural.height > options.widestPicture * 2) return fail(node, ("too large, " + std::to_string(natural.width) + " x " + std::to_string(natural.height) + " pixels").c_str());
  const bool isNews = entry.natural.width == 0;
  entry.natural = natural;
  // A layout made without knowing the picture's shape has to be made again. The file waits in the cache.
  const bool isRightShape = std::abs(static_cast<int64_t>(width) * natural.height - static_cast<int64_t>(height) * natural.width) <= std::max<int64_t>(natural.height, natural.width) * 3;
  LockGuard guard(page->lock);
  const bool isStated = page->document.has(node, web::Name::width) && page->document.has(node, web::Name::height);
  if (isNews && (!isRightShape || !isStated)) {
    entry.held = resource;
    entry.needsLayout = true;
    entry.state = State::Waiting;
    --active;
    sized();
    return;
  }
  struct Outcome {
    HeapArray<uint16_t> pixels;
    const char* problem = "not enough memory for it";
  };
  const auto outcome = std::make_shared<Outcome>();
  ImageOptions wanted;
  // An eighth is the smallest size at which a photo can be read.
  const size_t least = static_cast<size_t>(natural.width / 8 + 1) * (natural.height / 8 + 1);
  wanted.maximumPixels = std::clamp<size_t>(std::max(static_cast<size_t>(width) * height * 4, least), 10000, 900000);
  wanted.background = toFiveSixFive(layout->background);
  const bool isDrawing = resource->body.size() > 0 && looksLikeSvg({resource->body.data(), resource->body.size()});
  if (isDrawing) {
    wanted.maximumPixels = 900000;
    wanted.drawingWidth = width;
    wanted.drawingHeight = height;
    wanted.foreground = layout->textColor;
  }
  (isDrawing ? system.deepJobs : system.workJobs).submit(
      [resource, outcome, wanted, width, height, stop = cancelled] {
        if (*stop) return;
        MemorySource source(resource->body.data(), resource->body.size());
        DecodedImage image;
        const ImageError error = decodeImage(source, image, *stop, wanted);
        if (error != ImageError::None) {
          outcome->problem = describe(error);
          return;
        }
        if (image.width == width && image.height == height && image.clockwiseDegrees == 0) {
          outcome->pixels = std::move(image.pixels);
        } else {
          outcome->pixels = resized(image, width, height);
        }
      },
      [this, node, resource, outcome, width, height, stop = cancelled] {
        if (*stop) return;
        Entry& done = entries[node];
        if (done.width != width || done.height != height) {  // A new layout came in the meantime.
          --active;
          done.held = resource;
          done.state = State::Waiting;
          return advance();
        }
        if (!outcome->pixels) {
          const web::ImageSize& natural = done.natural;
          return fail(node, (std::string(outcome->problem) + " " + std::to_string(natural.width) + " x " + std::to_string(natural.height) + ", to be shown as " + std::to_string(width) + " x " + std::to_string(height)).c_str());
        }
        --active;
        done.pixels = std::move(outcome->pixels);
        done.image = {};
        done.image.header.magic = LV_IMAGE_HEADER_MAGIC;
        done.image.header.cf = LV_COLOR_FORMAT_RGB565;
        done.image.header.w = static_cast<uint32_t>(width);
        done.image.header.h = static_cast<uint32_t>(height);
        done.image.header.stride = static_cast<uint32_t>(width) * 2;
        done.image.data = reinterpret_cast<const uint8_t*>(done.pixels.get());
        done.image.data_size = static_cast<uint32_t>(width) * height * 2;
        done.state = State::Ready;
        total += done.image.data_size;
        drawn();
        advance();
      });
}

}  // namespace cyborg
