#include "../../AppKit.h"
#include "../../media/SoundClip.h"
#include "DictionaryLookup.h"

namespace cyborg {

namespace {

constexpr const char* soundPath = "/flash/system/pronunciation.mp3";
constexpr size_t largestSound = 300 * 1024;
constexpr size_t shownHistory = 12;

std::string joined(const std::vector<std::string>& words) {
  std::string text;
  for (const std::string& word : words) text += (text.empty() ? "" : ", ") + word;
  return text;
}

class WordPage : public Page {
 public:
  WordPage(DictionaryLookup& shared, std::string wanted) : lookup(shared), word{std::move(wanted)} {}
  ~WordPage() override { lookup.cancel(); }
  std::string title() const override { return word; }

  void build() override {
    speaker = addAction(icons::volume, [this] { pronounce(); });
    star = addAction(icons::star, [this] {
      lookup.setFavourite(word, !lookup.isFavourite(word));
      showStar();
    });
    list = ui::scrollColumn(content());
    ui::setEnabled(speaker, false);
    ui::setEnabled(star, false);
    find();
  }

 private:
  void find() {
    lv_obj_clean(list);
    lv_obj_t* busy = ui::box(list);
    lv_obj_set_size(busy, LV_PCT(100), 200);
    lv_obj_center(ui::busySpinner(busy));
    lookup.find(word, [this](const DictionaryLookup::Result& result) { show(result); });
  }

  void showStar() {
    const bool isFavourite = lookup.isFavourite(word);
    lv_obj_set_style_text_color(star, isFavourite ? color(colors::warning) : color(colors::text), 0);
  }

  void show(const DictionaryLookup::Result& result) {
    lv_obj_clean(list);
    if (result.outcome == DictionaryLookup::Outcome::Unknown) {
      ui::emptyState(list, icons::book, "No definition found", "\"" + word + "\" is not in the dictionary. Check the spelling.");
      return;
    }
    if (result.outcome == DictionaryLookup::Outcome::Failed) {
      ui::emptyState(list, icons::warning, "Not available", result.problem);
      lv_obj_set_width(ui::button(list, "Try again", ui::ButtonLook::Primary, [this] { system().loop.post(whileAlive([this] { find(); })); }, icons::refresh), LV_PCT(100));
      return;
    }
    entry = result.entry;
    word = entry.word;
    setTitle(word);
    ui::setEnabled(star, true);
    ui::setEnabled(speaker, !entry.audioUrl.empty());
    showStar();
    if (!entry.phonetics.empty()) ui::paragraph(list, joined(entry.phonetics), fonts::body, colors::muted);
    for (const DictionaryMeaning& meaning : entry.meanings) addMeaning(meaning);
    std::string credit = "From " + (entry.sourceUrl.empty() ? std::string("Wiktionary") : entry.sourceUrl) + " through " + entry.service;
    if (!entry.licence.empty()) credit += ", " + entry.licence;
    ui::paragraph(list, credit + (result.isSaved ? ". Saved on the watch." : "."), fonts::caption, colors::faint);
  }

  void addMeaning(const DictionaryMeaning& meaning) {
    lv_obj_t* card = ui::card(list);
    lv_obj_set_style_pad_row(card, 8, 0);
    if (!meaning.partOfSpeech.empty()) ui::accentLabel(card, meaning.partOfSpeech, fonts::body);
    int number = 0;
    for (const DictionaryDefinition& definition : meaning.definitions) {
      const std::string label = definition.label.empty() ? "" : "(" + definition.label + ") ";
      ui::paragraph(card, std::to_string(++number) + ". " + label + definition.text, fonts::body, colors::text);
      if (!definition.example.empty()) ui::paragraph(card, "“" + definition.example + "”", fonts::caption, colors::muted);
    }
    addRelated(card, "Similar", meaning.synonyms);
    addRelated(card, "Opposite", meaning.antonyms);
  }

  // Tapping a related word looks it up.
  void addRelated(lv_obj_t* card, const char* caption, const std::vector<std::string>& words) {
    if (words.empty()) return;
    ui::label(card, caption, fonts::caption, colors::muted);
    lv_obj_t* flow = ui::row(card, 8);
    lv_obj_set_flex_flow(flow, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(flow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(flow, 8, 0);
    for (const std::string& related : words) {
      lv_obj_t* chip = ui::button(flow, related, ui::ButtonLook::Secondary, [this, related] { app().show<WordPage>(lookup, related); });
      lv_obj_set_height(chip, 44);
      lv_obj_set_style_pad_hor(chip, 14, 0);
      lv_obj_set_style_text_font(lv_obj_get_child(chip, 0), fonts::caption, 0);
    }
  }

  void pronounce() {
    if (clip) return play();
    if (entry.audioUrl.empty() || sound.isPending()) return;
    system().shell.toast("Fetching the pronunciation");
    HttpRequest wanted;
    wanted.url = entry.audioUrl;
    wanted.largestBody = largestSound;
    sound = system().web.get(wanted, [this](const WebResponse& response) {
      if (response.error != WebError::None || response.body.empty()) {
        system().shell.toast(response.error == WebError::Offline ? "No connection" : "No pronunciation available");
        return;
      }
      decode(std::make_shared<LargeVector<char>>(response.body));
    });
  }

  void decode(std::shared_ptr<LargeVector<char>> data) {
    const auto loaded = std::make_shared<std::shared_ptr<const SoundClip>>();
    FileService& files = system().files;
    inBackground(
        system().fileJobs,
        [&files, data, loaded] {
          if (files.replaceContent(soundPath, data->data(), data->size()) == FileError::None) *loaded = SoundClip::load(files, soundPath);
        },
        [this, loaded] {
          clip = *loaded;
          clip ? play() : system().shell.toast("The recording cannot be played");
        });
  }

  void play() { system().audio.play(AudioChannel::Effect, std::make_shared<ClipSource>(clip)); }

  DictionaryLookup& lookup;
  std::string word;
  DictionaryEntry entry;
  std::shared_ptr<const SoundClip> clip;
  WebService::Ticket sound;
  lv_obj_t *list = nullptr, *speaker = nullptr, *star = nullptr;
};

class DictionaryPage : public Page {
 public:
  explicit DictionaryPage(DictionaryLookup& shared) : lookup(shared) {}
  std::string title() const override { return "Dictionary"; }

  void build() override {
    addAction(icons::more, [this] { showMenu(); });
    list = ui::scrollColumn(content());
  }
  void onShow() override { rebuild(); }

 private:
  void rebuild() {
    lv_obj_clean(list);
    lv_obj_set_width(ui::button(list, "Look up a word", ui::ButtonLook::Primary, [this] { ask(); }, icons::search), LV_PCT(100));
    addWords("Favourites", icons::star, lookup.favourites(), lookup.favourites().size());
    addWords("Recent", icons::history, lookup.history(), shownHistory);
    if (lookup.history().empty() && lookup.favourites().empty()) {
      ui::emptyState(list, icons::book, "English dictionary", "Words come from the internet and stay on the watch once you have looked them up.");
    }
  }

  void addWords(const char* caption, const char* icon, const std::vector<std::string>& words, size_t limit) {
    if (words.empty()) return;
    ui::sectionLabel(list, caption);
    for (size_t index = 0; index < words.size() && index < limit; ++index) {
      ui::listRow(list, icon, words[index], "", [this, word = words[index]] { app().show<WordPage>(lookup, word); });
    }
  }

  void ask() {
    ui::dialogs::TextOptions options;
    options.longest = 40;
    options.placeholder = "English word";
    ui::dialogs::enterText("Look up", options, [this](const std::string& typed) {
      const std::string word = tidyWord(typed);
      if (!word.empty()) app().show<WordPage>(lookup, word);
    });
  }

  void showMenu() {
    ui::dialogs::ChooseOptions options;
    options.text = counted(lookup.savedWords(), "word is", "words are") + " saved on the watch.";
    ui::dialogs::choose("Dictionary", {{icons::history, "Clear recent words", [this] {
                                          lookup.clearHistory();
                                          rebuild();
                                        }},
                                       {icons::trash, "Clear saved words", [this] {
                                          ui::dialogs::confirm("Clear saved words?", "Favourites stay. Other words need a connection again.", "Clear", true, [this] { lookup.clearSaved(); });
                                        }, true}},
                        options);
  }

  DictionaryLookup& lookup;
  lv_obj_t* list = nullptr;
};

class DictionaryApp : public App {
 public:
  void onOpen(const LaunchArguments& arguments) override {
    lookup.begin();
    show<DictionaryPage>(lookup);
    if (!arguments.text.empty()) show<WordPage>(lookup, arguments.text);
  }

 private:
  DictionaryLookup lookup{system()};
};

const AppRegistration registration({"dictionary", "Dictionary", icons::book, 112, [] { return std::make_unique<DictionaryApp>(); }, {}, {},
                                    [](System& system) {
                                      DictionaryLookup lookup(system);
                                      lookup.begin();
                                      lookup.clearHistory();
                                      lookup.clearSaved();
                                    }});

}  // namespace

}  // namespace cyborg
