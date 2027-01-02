#pragma once

#include <string>
#include <vector>

#include "Document.h"
#include "Style.h"

namespace cyborg::web {

// The article of a page without what surrounds it.
struct Article {
  std::string title;
  std::string byline;
  std::vector<NodeId> roots;
  LargeVector<uint8_t> leftOut;  // For each node of the document, whether it is clutter inside the article.
  size_t letters = 0;
  explicit operator bool() const { return !roots.empty(); }
};

// Looks for the part of the page with the most connected prose, by the same signs that Mozilla's Readability uses:
// paragraphs with commas count for their surroundings, links and names such as "sidebar" count against them.
Article findArticle(const Document& document, const StyleEngine* styles);

}  // namespace cyborg::web
