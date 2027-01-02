#pragma once

#include <string>
#include <vector>

#include "PdfFile.h"

namespace cyborg::pdf {

struct OutlineEntry {
  std::string title;
  int level = 0;
  int page = -1;        // -1 when it leads nowhere inside this file.
};

// The table of contents that many files bring along.
std::vector<OutlineEntry> outlineOf(File& file);

struct PageLink {
  Rectangle area;       // In points from the top left corner of the page as it is shown: top is the smaller number.
  int page = -1;
  std::string address;  // On the internet, when it does not lead to a page.
};
std::vector<PageLink> linksOf(File& file, const PageInfo& info);

}  // namespace cyborg::pdf
