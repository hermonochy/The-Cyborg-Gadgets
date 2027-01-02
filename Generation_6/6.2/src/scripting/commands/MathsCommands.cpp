#include <algorithm>
#include <cmath>

#include "../../maths/EquationSolver.h"
#include "../../maths/Expression.h"
#include "../../media/Fourier.h"
#include "../../media/PitchDetector.h"
#include "../ScriptSession.h"

namespace cyborg {

namespace {

ScriptValue listOf(const std::vector<double>& numbers) {
  const ScriptValue list = CommandCall::checked(scriptNewList());
  for (const double value : numbers) scriptAppend(list, CommandCall::checked(scriptNewNumber(value)));
  return list;
}

std::vector<double> samplesIn(const CommandCall& call, size_t least) {
  std::vector<double> samples = call.numbers(0);
  if (samples.size() < least) throw ScriptError{ScriptValueError, "at least " + std::to_string(least) + " samples are needed"};
  return samples;
}

const CommandRegistration dsp({"dsp", "Fast signal processing. Samples are a list of numbers, or the bytes from audio.listen().", true, {
    {"level", "samples", "Loudness in decibels; 0 is the loudest possible sound.", [](CommandCall& call) {
       const std::vector<double> samples = samplesIn(call, 1);
       double energy = 0;
       for (const double sample : samples) energy += sample * sample;
       call.give(10 * std::log10(std::max(1e-12, energy / static_cast<double>(samples.size()))));
     }},
    {"pitch", "samples, lowest=40, highest=4000", "The frequency of a single note in hertz, or None. Needs 2048 samples at 22050 a second.", [](CommandCall& call) {
       const std::vector<double> samples = samplesIn(call, PitchDetector::window);
       PitchDetector detector;
       if (!detector) throw ScriptError{ScriptMemoryError, "not enough memory"};
       detector.setRange(static_cast<float>(std::clamp(call.number(1, 40), 30.0, 5000.0)), static_cast<float>(std::clamp(call.number(2, 4000), 60.0, 7000.0)));
       const auto window = allocateLarge<float>(PitchDetector::window);
       if (!window) throw ScriptError{ScriptMemoryError, "not enough memory"};
       for (size_t index = 0; index < PitchDetector::window; ++index) window[index] = static_cast<float>(samples[samples.size() - PitchDetector::window + index]);
       const Pitch pitch = detector.analyse(window.get());
       if (pitch.frequency > 0 && pitch.confidence > 0.85f) call.give(static_cast<double>(pitch.frequency));
     }},
    {"spectrum", "samples", "Strength of the frequencies in a sound, as a list. Uses the largest power of two of samples, up to 2048; entry n stands for n * rate / count hertz.", [](CommandCall& call) {
       const std::vector<double> samples = samplesIn(call, 16);
       size_t count = 16;
       while (count * 2 <= samples.size() && count < 2048) count *= 2;
       const auto numbers = allocateLarge<float>(count * 2);
       if (!numbers) throw ScriptError{ScriptMemoryError, "not enough memory"};
       for (size_t index = 0; index < count; ++index) {
         const double window = 0.5 - 0.5 * std::cos(2 * M_PI * static_cast<double>(index) / static_cast<double>(count));
         numbers[index * 2] = static_cast<float>(samples[index] * window);
         numbers[index * 2 + 1] = 0;
       }
       fourierTransform(numbers.get(), count);
       std::vector<double> strengths(count / 2);
       for (size_t index = 0; index < count / 2; ++index) strengths[index] = std::hypot(numbers[index * 2], numbers[index * 2 + 1]) * 4 / static_cast<double>(count);
       call.give(listOf(strengths));
     }},
    {"smooth", "samples, width=5", "Averages every number with its neighbours.", [](CommandCall& call) {
       const std::vector<double> samples = samplesIn(call, 1);
       const auto reach = static_cast<std::ptrdiff_t>(call.has(1) ? call.integer(1, 1, 10000) : 5) / 2;
       std::vector<double> sums(samples.size() + 1, 0), result(samples.size());
       for (size_t index = 0; index < samples.size(); ++index) sums[index + 1] = sums[index] + samples[index];
       const auto total = static_cast<std::ptrdiff_t>(samples.size());
       for (std::ptrdiff_t index = 0; index < total; ++index) {
         const auto from = std::max<std::ptrdiff_t>(0, index - reach), to = std::min(total, index + reach + 1);
         result[static_cast<size_t>(index)] = (sums[static_cast<size_t>(to)] - sums[static_cast<size_t>(from)]) / static_cast<double>(to - from);
       }
       call.give(listOf(result));
     }},
    {"statistics", "samples", "Mean, deviation, smallest and largest of a list, as a tuple.", [](CommandCall& call) {
       const std::vector<double> samples = samplesIn(call, 1);
       double mean = 0, square = 0;
       for (const double sample : samples) mean += sample / static_cast<double>(samples.size());
       for (const double sample : samples) square += (sample - mean) * (sample - mean) / static_cast<double>(samples.size());
       const auto [least, most] = std::minmax_element(samples.begin(), samples.end());
       const ScriptValue parts[] = {CommandCall::checked(scriptNewNumber(mean)), CommandCall::checked(scriptNewNumber(std::sqrt(square))), CommandCall::checked(scriptNewNumber(*least)), CommandCall::checked(scriptNewNumber(*most))};
       call.give(scriptNewTuple(4, parts));
     }},
}});

const CommandRegistration maths({"maths", "The engine of the Maths application.", true, {
    {"evaluate", "expression, x=0, y=0, degrees=True", "Works out a text such as \"2sin(30) + x^2\".", [](CommandCall& call) {
       const Expression expression = Expression::parse(call.text(0));
       if (!expression.isValid()) throw ScriptError{ScriptValueError, describe(expression.error())};
       Variables variables;
       variables.x = call.number(1, 0);
       variables.y = call.number(2, 0);
       const Evaluation result = expression.evaluate(variables, call.flag(3, true) ? AngleMode::Degrees : AngleMode::Radians);
       if (result.error != MathError::None) throw ScriptError{ScriptValueError, describe(result.error)};
       call.give(result.value);
     }},
    {"solve", "equation, lowest=-10, highest=10", "Solves an equation in x such as \"x^2 = 2\". Returns the solutions as a list.", [](CommandCall& call) {
       const EquationResult result = solveEquation(call.text(0), AngleMode::Radians, call.number(1, -10), call.number(2, 10));
       if (result.kind == SolutionKind::Error) throw ScriptError{ScriptValueError, result.note};
       std::vector<double> values;
       for (const RealValue& solution : result.solutions) values.push_back(solution.value);
       call.give(listOf(values));
     }},
    {"linear", "matrix, values", "Solves a system of linear equations given as a list of rows.", [](CommandCall& call) {
       std::vector<double> right = call.numbers(1);
       const size_t count = right.size();
       if (scriptTypeOf(call.value(0)) != ScriptList || scriptCount(call.value(0)) != count || count == 0 || count > 60) throw ScriptError{ScriptValueError, "matrix must have as many rows as there are values, up to 60"};
       std::vector<std::vector<double>> rows(count);
       for (size_t row = 0; row < count; ++row) {
         const ScriptValue line = scriptItem(call.value(0), row);
         if (!line || scriptTypeOf(line) != ScriptList || scriptCount(line) != count) throw ScriptError{ScriptValueError, "matrix must be square"};
         for (size_t column = 0; column < count; ++column) rows[row].push_back(scriptNumber(scriptItem(line, column)));
         rows[row].push_back(right[row]);
       }
       for (size_t pivot = 0; pivot < count; ++pivot) {
         size_t best = pivot;
         for (size_t row = pivot; row < count; ++row) best = std::fabs(rows[row][pivot]) > std::fabs(rows[best][pivot]) ? row : best;
         if (std::fabs(rows[best][pivot]) < 1e-12) throw ScriptError{ScriptValueError, "the equations have no single solution"};
         std::swap(rows[pivot], rows[best]);
         for (size_t row = 0; row < count; ++row) {
           if (row == pivot) continue;
           const double factor = rows[row][pivot] / rows[pivot][pivot];
           for (size_t column = pivot; column <= count; ++column) rows[row][column] -= factor * rows[pivot][column];
         }
       }
       for (size_t row = 0; row < count; ++row) right[row] = rows[row][count] / rows[row][row];
       call.give(listOf(right));
     }},
}});

}  // namespace

}  // namespace cyborg
