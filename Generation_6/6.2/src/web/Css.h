#pragma once

#include "Style.h"

// The inner workings of the style engine: style sheets in the form that makes matching quick.
namespace cyborg::web {

enum class Property : uint8_t {
  Unknown, Display, Color, Background, BackgroundColor, FontSize, FontWeight, FontStyle, FontFamily, Font, TextAlign, TextDecoration, TextTransform, WhiteSpace,
  LineHeight, TextIndent, ListStyle, VerticalAlign, Visibility, Opacity, Overflow, Position, Float, Clear, FlexDirection, FlexWrap, FlexFlow, Flex, FlexGrow,
  FlexShrink, FlexBasis, JustifyContent, AlignItems, Gap, Width, Height, MinWidth, MaxWidth, MinHeight, MaxHeight, Margin, MarginTop, MarginRight, MarginBottom,
  MarginLeft, MarginInline, MarginBlock, Padding, PaddingTop, PaddingRight, PaddingBottom, PaddingLeft, PaddingInline, PaddingBlock, Top, Right, Bottom, Left, Border, BorderTop,
  BorderRight, BorderBottom, BorderLeft, BorderWidth, BorderStyle, BorderColor, BorderRadius, Clip, ClipPath, Variable,
};

struct Declaration {
  Property property = Property::Unknown;
  bool isImportant = false;
  uint32_t variable = 0;    // Which custom property this sets.
  std::string_view value;   // Kept as text and read when it is needed, because it can depend on custom properties.
};

struct AttributeTest {
  enum class Kind : uint8_t { Present, Equals, Word, Prefix, Start, End, Contains };
  Name name;
  Kind kind;
  std::string_view value;
};

enum class PseudoClass : uint8_t { Never, FirstChild, LastChild, OnlyChild, NthChild, NthLastChild, FirstOfType, LastOfType, NthOfType, Root, Link, Checked, Disabled, Enabled, Empty, Scope, AnyOf, Has };

struct PseudoTest {
  PseudoClass kind;
  bool isNegated;
  int16_t step = 0, start = 0;             // Of "nth" tests.
  uint32_t firstChoice = 0, choices = 0;   // Selectors in brackets, for AnyOf and Has.
};

enum class Combinator : uint8_t { None, Descendant, Child, Next, Later };

// One element's part of a selector.
struct Compound {
  Combinator toNext = Combinator::None;  // How it relates to the compound on its left.
  Name element = Name::none;             // none matches any.
  uint32_t id = 0;                       // Names of classes and identifiers are compared as hashes.
  uint32_t firstClass = 0, firstAttribute = 0, firstPseudo = 0;
  uint8_t classes = 0, attributes = 0, pseudos = 0, excludedClasses = 0;  // Excluded ones follow the others.
};

struct Rule {
  uint32_t firstCompound;   // The rightmost one.
  uint32_t firstDeclaration;
  uint32_t order;
  uint16_t specificity;
  uint16_t declarations;
  uint16_t media;
  uint8_t compounds;
};

struct MediaQuery {
  std::string_view text;
  uint16_t outer = 0;       // The query around this one.
  bool applies = true;
};

uint32_t hashName(std::string_view text);

struct StyleSheets {
  StyleSheets();

  const Document* document = nullptr;
  StyleLimits limits;
  TextArena texts;
  Arena<Rule, 9> rules;
  Arena<Compound, 9> compounds;
  Arena<uint32_t, 9> classHashes;
  Arena<AttributeTest, 6> attributeTests;
  Arena<PseudoTest, 6> pseudoTests;
  Arena<Rule, 5> choices;   // Of selectors in brackets.
  Arena<Declaration, 9> declarations;
  std::vector<MediaQuery> media;
  bool truncated = false;

  // Rules by what their rightmost part asks for: an identifier, else a class, else an element, else nothing.
  struct Key {
    uint32_t hash;
    uint32_t rule;
  };
  LargeVector<Key> byKey;
  std::vector<uint32_t> forAll;
  bool isSorted = false;

  std::vector<std::string> parse(std::string_view css, std::string_view mediaText);
  bool parseSelector(std::string_view text, Rule& rule);
  void parseDeclarations(std::string_view text, std::vector<Declaration>& found);
  void sortKeys();

 private:
  void parseBlock(std::string_view css, uint16_t mediaNumber, std::vector<std::string>& imports, int depth);
  bool parseCompound(std::string_view& text, Compound& compound, uint32_t& specificity);
  bool parseChoices(std::string_view text, PseudoTest& test, uint32_t& specificity);
  int choiceDepth = 0;
};

bool mediaApplies(std::string_view query, const StyleEnvironment& environment);

}  // namespace cyborg::web
