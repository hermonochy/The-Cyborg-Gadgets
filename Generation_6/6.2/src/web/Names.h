#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>

#include "Arena.h"

namespace cyborg::web {

// Names of elements and attributes as numbers. Those the browser knows are constants; the rest are added while a page
// is read.
#define CYBORG_WEB_NAMES(X) \
  X(a) X(abbr) X(address) X(article) X(aside) X(audio) X(b) X(base) X(basefont) X(big) X(blockquote) X(body) X(br) X(button) X(caption) X(center) \
  X(cite) X(code) X(col) X(colgroup) X(dd) X(del) X(details) X(dfn) X(dialog) X(dir) X(div) X(dl) X(dt) X(em) X(embed) X(fieldset) X(figcaption) \
  X(figure) X(font) X(footer) X(form) X(frame) X(h1) X(h2) X(h3) X(h4) X(h5) X(h6) X(head) X(header) X(hgroup) X(hr) X(html) X(i) X(iframe) X(img) \
  X(input) X(ins) X(kbd) X(label) X(legend) X(li) X(link) X(listing) X(main) X(mark) X(math) X(menu) X(meta) X(meter) X(nav) X(nobr) X(noembed) \
  X(noframes) X(noscript) X(object) X(ol) X(optgroup) X(option) X(output) X(p) X(param) X(picture) X(plaintext) X(pre) X(progress) X(q) X(rp) X(rt) \
  X(ruby) X(s) X(samp) X(script) X(search) X(section) X(select) X(small) X(source) X(span) X(strike) X(strong) X(style) X(sub) X(summary) X(sup) \
  X(svg) X(table) X(tbody) X(td) X(template_) X(textarea) X(tfoot) X(th) X(thead) X(time) X(title) X(tr) X(track) X(tt) X(u) X(ul) X(var) X(video) \
  X(wbr) X(xmp) X(id) X(class_) X(href) X(src) X(alt) X(type) X(name) X(value) X(checked) X(disabled) X(selected) X(action) X(method) X(enctype) \
  X(width) X(height) X(colspan) X(rowspan) X(align) X(valign) X(bgcolor) X(color) X(size) X(face) X(border) X(cellpadding) X(cellspacing) \
  X(placeholder) X(rel) X(media) X(content) X(charset) X(lang) X(hidden) X(start) X(reversed) X(target) X(srcset) X(sizes) X(for_) X(maxlength) \
  X(rows) X(cols) X(multiple) X(readonly) X(open) X(role) X(text) X(background) X(download) X(max) X(min) X(poster) X(controls) X(nowrap) \
  X(onclick) X(onload) X(onchange) X(oninput) X(onsubmit)

enum class Name : uint16_t {
  none,
#define CYBORG_WEB_NAME(name) name,
  CYBORG_WEB_NAMES(CYBORG_WEB_NAME)
#undef CYBORG_WEB_NAME
  // Names with a hyphen.
  httpEquiv, dataSrc, dataSrcset, dataOriginal, dataLazySrc, ariaHidden, ariaLabel, acceptCharset,
  knownCount
};

class NameTable {
 public:
  Name find(std::string_view lowerCase) const;  // Name::none when no page part has used it.
  Name add(std::string_view lowerCase);
  std::string_view textOf(Name name) const;

 private:
  static constexpr size_t mostAdded = 4000;  // A page that invents more gets them all treated as one.
  TextArena texts;
  std::map<std::string_view, uint16_t> added;
  std::vector<std::string_view> addedTexts;
};

}  // namespace cyborg::web
