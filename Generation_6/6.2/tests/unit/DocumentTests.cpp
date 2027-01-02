#include <fstream>
#include <sstream>

#include "../../src/media/ByteSource.h"
#include "../../src/pdf/PdfOutline.h"
#include "../../src/pdf/PdfRenderer.h"
#include "Check.h"

using namespace cyborg;

namespace {

std::string contentOf(const std::string& path) {
  std::stringstream text;
  text << std::ifstream(path, std::ios::binary).rdbuf();
  return text.str();
}
std::string example() { return contentOf(std::string(TEST_DATA) + "/../../data/files/Documents/PDF example.pdf"); }

std::unique_ptr<pdf::File> documentFrom(const std::string& content) { return std::make_unique<pdf::File>(std::make_unique<MemorySource>(reinterpret_cast<const uint8_t*>(content.data()), content.size())); }

struct Picture {
  int width = 0, height = 0;
  std::vector<uint16_t> pixels;
  pdf::RenderReport report;
  uint16_t at(float x, float y) const { return pixels[static_cast<size_t>(y * static_cast<float>(height)) * width + static_cast<size_t>(x * static_cast<float>(width))]; }
};

Picture draw(pdf::File& file, int page, float scale) {
  Picture picture;
  pdf::PageInfo info;
  if (!file.page(page, info)) return picture;
  picture.width = std::clamp(static_cast<int>(info.width() * scale), 1, 1500);
  picture.height = std::clamp(static_cast<int>(info.height() * scale), 1, 1500);
  picture.pixels.assign(static_cast<size_t>(picture.width) * picture.height, 0);
  pdf::Renderer renderer(file);
  renderer.draw(page, scale, {picture.pixels.data(), 0, 0, picture.width, picture.height}, picture.report);
  return picture;
}

}  // namespace

TEST(pdfPagesAreDrawn) {
  const std::string content = example();
  const auto file = documentFrom(content);
  CHECK(file->open() == pdf::File::Problem::None);
  EQUAL(file->pageCount(), 4);
  EQUAL(file->title(), "PDF example");
  const auto outline = pdf::outlineOf(*file);
  EQUAL(outline.size(), 4u);
  EQUAL(outline[2].title, "Shapes");
  EQUAL(outline[2].page, 2);
  const Picture first = draw(*file, 0, 0.7f);
  EQUAL(first.at(0.99f, 0.02f) >> 5 & 63, 28);   // The bar at the top.
  EQUAL(first.at(0.5f, 0.97f), 0xFFFF);
  const auto dark = [](const Picture& picture, float left, float top, float right, float bottom) {
    int count = 0;
    for (float y = top; y < bottom; y += 1.0f / static_cast<float>(picture.height)) {
      for (float x = left; x < right; x += 1.0f / static_cast<float>(picture.width)) count += (picture.at(x, y) >> 5 & 63) < 32;
    }
    return count;
  };
  CHECK(dark(first, 0.08f, 0.16f, 0.6f, 0.2f) > 100);  // Letters
  const Picture third = draw(*file, 2, 1);
  CHECK(third.width > third.height);
  CHECK((third.at(0.3f, 0.02f) & 31) > (third.at(0.3f, 0.02f) >> 11) && (third.at(0.05f, 0.5f) >> 11) > (third.at(0.05f, 0.5f) & 31));  // The evening sky
  const Picture fourth = draw(*file, 3, 1);
  CHECK(fourth.at(0.2f, 0.3f) != fourth.at(0.8f, 0.3f));
  CHECK(!first.report.hasDamage && !fourth.report.hasUnknownPictures);
  // A part of a page looks like the same part of the whole one.
  std::vector<uint16_t> part(200 * 100);
  pdf::Renderer renderer(*file);
  pdf::RenderReport report;
  renderer.draw(2, 1, {part.data(), 150, 120, 200, 100}, report);
  int different = 0;
  for (int y = 0; y < 100; ++y) {
    for (int x = 0; x < 200; ++x) different += part[y * 200 + x] != third.pixels[(y + 120) * third.width + x + 150];
  }
  EQUAL(different, 0);
}

TEST(pdfLinksAndText) {
  const std::string content = example();
  const auto file = documentFrom(content);
  CHECK(file->open() == pdf::File::Problem::None);
  pdf::PageInfo info;
  CHECK(file->page(0, info));
  const auto links = pdf::linksOf(*file, info);
  EQUAL(links.size(), 2u);
  EQUAL(links[0].page, 2);
  EQUAL(links[1].address, "https://en.wikipedia.org/wiki/PDF");
}

TEST(pdfScansAreDrawn) {
  const std::string content = contentOf(std::string(MEDIA_FOLDER) + "/scan.pdf");
  const auto file = documentFrom(content);
  CHECK(file->open() == pdf::File::Problem::None);
  EQUAL(file->pageCount(), 3);
  for (int page = 0; page < 3; ++page) {
    const Picture picture = draw(*file, page, 0.5f);
    CHECK(!picture.report.hasDamage && !picture.report.hasUnknownPictures);
    const auto [least, most] = std::minmax_element(picture.pixels.begin(), picture.pixels.end());
    CHECK(*least != *most);
  }
}

// Whatever a file says, it may not read or write outside of its memory, and has to end. The tests run with checks for that.
TEST(damagedPdfsAreHarmless) {
  uint32_t seed = 4711;
  const auto random = [&seed] { return seed = seed * 1103515245 + 12345, seed >> 8; };
  for (const std::string& original : {example(), contentOf(std::string(MEDIA_FOLDER) + "/scan.pdf")}) {
    int opened = 0;
    for (int round = 0; round < 80; ++round) {
      std::string damaged = original;
      for (int change = 0; change < 1 + round % 12; ++change) damaged[random() % damaged.size()] = static_cast<char>(random());
      if (round % 4 == 0) damaged.resize(random() % damaged.size());
      if (round % 4 == 1) {  // Numbers count for sizes, places and references.
        for (int change = 0; change < 30; ++change) {
          const size_t at = damaged.find_first_of("0123456789", random() % damaged.size());
          if (at != std::string::npos) damaged[at] = static_cast<char>('0' + random() % 10);
        }
      }
      const auto file = documentFrom(damaged);
      if (file->open() != pdf::File::Problem::None) continue;
      ++opened;
      pdf::outlineOf(*file);
      for (int page = 0; page < std::min(file->pageCount(), 4); ++page) draw(*file, page, 0.3f);
    }
    CHECK(opened > 20);  // Most of them can still be read.
  }
  CHECK(documentFrom("no document at all")->open() == pdf::File::Problem::NotPdf);
  CHECK(documentFrom("%PDF-1.4\n")->open() == pdf::File::Problem::Damaged);
  CHECK(documentFrom("")->open() == pdf::File::Problem::NotPdf);
}
