#include "../../AppKit.h"
#include "GraphPages.h"
#include "MathsPages.h"

namespace cyborg {

namespace {

class MathsMenuPage : public Page {
 public:
  explicit MathsMenuPage(MathsState& shared) : state(shared) {}
  std::string title() const override { return "Maths"; }

  void build() override {
    lv_obj_t* list = ui::scrollColumn(content());
    ui::listRow(list, icons::calculator, "Calculator", "Scientific, with history", [this] { app().show<CalculatorPage>(state); });
    ui::listRow(list, icons::graph, "Graphs", "Plot and trace functions", [this] { app().show<GraphPage>(state); });
    ui::listRow(list, icons::equation, "Equations", "One unknown or two", [this] { app().show<EquationPage>(state); });
    ui::listRow(list, icons::inequality, "Inequalities", "With a number line", [this] { app().show<InequalityPage>(state); });
    ui::listRow(list, icons::binary, "Number bases", "From 2 to 36", [this] { app().show<BaseConverterPage>(state); });
    ui::listRow(list, icons::ruler, "Units", "Length, mass, energy and more", [this] { app().show<UnitConverterPage>(state); });
  }

 private:
  MathsState& state;
};

class MathsApp : public App {
 public:
  void onOpen(const LaunchArguments&) override {
    state.load(system().store);
    show<MathsMenuPage>(state);
  }
  void onSuspend() override { state.save(system().store); }

 private:
  MathsState state;
};

const AppRegistration registration({"maths", "Maths", icons::maths, 20, [] { return std::make_unique<MathsApp>(); }, {}, {},
                                    [](System& system) {
                                      MathsState state;
                                      state.load(system.store);
                                      state.calculatorText.clear();
                                      state.exactAnswer = "0";
                                      state.answer = 0;
                                      state.history.clear();
                                      state.save(system.store);
                                    }});

}  // namespace

}  // namespace cyborg
