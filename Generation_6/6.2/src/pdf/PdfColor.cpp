#include "PdfColor.h"

#include <algorithm>
#include <cmath>

namespace cyborg::pdf {

namespace {

float clamped(float value) { return std::clamp(value, 0.0f, 1.0f); }
uint32_t pack(float red, float green, float blue) {
  const auto byte = [](float value) { return static_cast<uint32_t>(std::lround(clamped(value) * 255)); };
  return byte(red) << 16 | byte(green) << 8 | byte(blue);
}

std::vector<float> numbers(File& file, const Value& array) {
  std::vector<float> result;
  for (size_t index = 0; index < std::min<size_t>(array.size(), 4096) && array.isArray(); ++index) result.push_back(file.at(array, index).toFloat());
  return result;
}

// ---- Functions ----

struct Bounded : Function {
  std::vector<float> domain, range;
  float input(const float* in, int index) const {
    const auto at = static_cast<size_t>(index) * 2;
    return at + 1 < domain.size() ? std::clamp(in[index], std::min(domain[at], domain[at + 1]), std::max(domain[at], domain[at + 1])) : in[index];
  }
  void limit(float* out) const {
    for (size_t index = 0; index * 2 + 1 < range.size() && index < static_cast<size_t>(outputs); ++index) out[index] = std::clamp(out[index], std::min(range[index * 2], range[index * 2 + 1]), std::max(range[index * 2], range[index * 2 + 1]));
  }
};

struct Sampled : Bounded {
  std::vector<int> size;
  std::vector<float> encode, decode;
  LargeVector<float> samples;
  void run(const float* in, float* out) const override {
    int low[8];
    float share[8];
    for (int index = 0; index < inputs; ++index) {
      const auto at = static_cast<size_t>(index) * 2;
      const float width = domain[at + 1] - domain[at];
      float value = width != 0 ? encode[at] + (input(in, index) - domain[at]) * (encode[at + 1] - encode[at]) / width : encode[at];
      value = std::clamp(value, 0.0f, static_cast<float>(size[static_cast<size_t>(index)] - 1));
      low[index] = std::min(static_cast<int>(value), std::max(0, size[static_cast<size_t>(index)] - 2));
      share[index] = value - static_cast<float>(low[index]);
    }
    std::fill_n(out, outputs, 0.0f);
    for (int corner = 0; corner < 1 << inputs; ++corner) {
      float weight = 1;
      size_t place = 0, step = 1;
      for (int index = 0; index < inputs; ++index) {
        const bool isHigh = corner >> index & 1;
        weight *= isHigh ? share[index] : 1 - share[index];
        place += static_cast<size_t>(std::min(low[index] + (isHigh ? 1 : 0), size[static_cast<size_t>(index)] - 1)) * step;
        step *= static_cast<size_t>(size[static_cast<size_t>(index)]);
      }
      if (weight == 0) continue;
      for (int index = 0; index < outputs; ++index) out[index] += weight * samples[place * static_cast<size_t>(outputs) + static_cast<size_t>(index)];
    }
    for (int index = 0; index < outputs; ++index) out[index] = decode[static_cast<size_t>(index) * 2] + out[index] * (decode[static_cast<size_t>(index) * 2 + 1] - decode[static_cast<size_t>(index) * 2]);
    limit(out);
  }
};

struct Exponential : Bounded {
  std::vector<float> first, last;
  float exponent = 1;
  void run(const float* in, float* out) const override {
    const float x = input(in, 0), power = exponent == 1 ? x : std::pow(std::max(x, 0.0f), exponent);
    for (int index = 0; index < outputs; ++index) out[index] = first[static_cast<size_t>(index)] + power * (last[static_cast<size_t>(index)] - first[static_cast<size_t>(index)]);
    limit(out);
  }
};

struct Stitched : Bounded {
  std::vector<std::shared_ptr<const Function>> parts;
  std::vector<float> limits, encode;
  void run(const float* in, float* out) const override {
    const float x = input(in, 0);
    size_t part = 0;
    while (part < limits.size() && x >= limits[part] && part + 1 < parts.size()) ++part;
    const float from = part == 0 ? domain[0] : limits[part - 1], to = part < limits.size() ? limits[part] : domain[1];
    const float inner = to != from ? encode[part * 2] + (x - from) * (encode[part * 2 + 1] - encode[part * 2]) / (to - from) : encode[part * 2];
    parts[part]->run(&inner, out);
    limit(out);
  }
};

// The operators of the calculator, in the order of their names.
enum class Op : uint8_t { Number, If, IfElse, Abs, Add, And, Atan, Bitshift, Ceiling, Copy, Cos, Cvi, Cvr, Div, Dup, Eq, Exch, Exp, False, Floor, Ge, Gt, Idiv, Index, Le, Ln, Log, Lt, Mod, Mul, Ne, Neg, Not, Or, Pop, Roll, Round, Sin, Sqrt, Sub, True, Truncate, Xor };
constexpr const char* opNames[] = {"abs", "add", "and", "atan", "bitshift", "ceiling", "copy", "cos", "cvi", "cvr", "div", "dup", "eq", "exch", "exp", "false", "floor", "ge", "gt", "idiv", "index", "le", "ln", "log", "lt", "mod", "mul", "ne", "neg", "not", "or", "pop", "roll", "round", "sin", "sqrt", "sub", "true", "truncate", "xor"};

struct Calculator : Bounded {
  struct Instruction {
    Op op;
    float number = 0;
    uint16_t thenEnd = 0, elseEnd = 0;  // Where the blocks behind an If or IfElse end.
  };
  std::vector<Instruction> program;

  bool compile(Parser& parser, int depth) {
    size_t firstBlock = 0, secondBlock = 0;  // Where the blocks before an "if" begin.
    for (;;) {
      if (depth > 20 || program.size() > 5000) return false;
      const Value token = parser.next(false);
      if (token.isNumber()) {
        program.push_back({Op::Number, token.toFloat()});
        continue;
      }
      if (!token.isOperator()) return false;
      const std::string_view word = token.text();
      if (word == "}") return true;
      if (word == "{") {
        firstBlock = secondBlock;
        program.push_back({Op::If});  // Becomes what it is once the word after the block has been read.
        secondBlock = program.size() - 1;
        if (!compile(parser, depth + 1)) return false;
        program[secondBlock].thenEnd = static_cast<uint16_t>(program.size());
        continue;
      }
      if (word == "if") continue;
      if (word == "ifelse") {
        program[firstBlock].op = Op::IfElse;
        program[firstBlock].elseEnd = program[secondBlock].thenEnd;
        program[secondBlock].op = Op::Number;  // Never run: the first block jumps over it.
        continue;
      }
      const auto* const known = std::lower_bound(std::begin(opNames), std::end(opNames), word, [](const char* name, std::string_view wanted) { return std::string_view(name) < wanted; });
      if (known == std::end(opNames) || word != *known) return false;
      program.push_back({static_cast<Op>(static_cast<int>(Op::Abs) + static_cast<int>(known - std::begin(opNames)))});
    }
  }

  void run(const float* in, float* out) const override {
    float stack[100];
    int height = 0;
    const auto push = [&](float value) {
      if (height < 100) stack[height++] = value;
    };
    const auto pop = [&] { return height > 0 ? stack[--height] : 0.0f; };
    for (int index = 0; index < inputs; ++index) push(input(in, index));
    execute(0, program.size(), stack, height, push, pop);
    for (int index = 0; index < outputs; ++index) {
      const int from = height - outputs + index;
      out[index] = from >= 0 && from < height ? stack[from] : 0;
    }
    limit(out);
  }

 private:
  template <typename Push, typename Pop>
  void execute(size_t from, size_t to, float* stack, int& height, const Push& push, const Pop& pop) const {
    constexpr float degrees = 57.29577951f;
    for (size_t at = from; at < to; ++at) {
      const Instruction& now = program[at];
      switch (now.op) {
        case Op::Number: push(now.number); break;
        case Op::If:
          if (pop() != 0) execute(at + 1, now.thenEnd, stack, height, push, pop);
          at = now.thenEnd - 1u;
          break;
        case Op::IfElse:
          pop() != 0 ? execute(at + 1, now.thenEnd, stack, height, push, pop) : execute(now.thenEnd + 1u, now.elseEnd, stack, height, push, pop);
          at = now.elseEnd - 1u;
          break;
        case Op::Abs: push(std::abs(pop())); break;
        case Op::Add: { const float b = pop(); push(pop() + b); break; }
        case Op::Sub: { const float b = pop(); push(pop() - b); break; }
        case Op::Mul: { const float b = pop(); push(pop() * b); break; }
        case Op::Div: { const float b = pop(), a = pop(); push(b != 0 ? a / b : 0); break; }
        case Op::Idiv: { const int b = static_cast<int>(pop()), a = static_cast<int>(pop()); push(b != 0 ? static_cast<float>(a / b) : 0); break; }
        case Op::Mod: { const int b = static_cast<int>(pop()), a = static_cast<int>(pop()); push(b != 0 ? static_cast<float>(a % b) : 0); break; }
        case Op::Neg: push(-pop()); break;
        case Op::Atan: { const float b = pop(), a = pop(); const float angle = std::atan2(a, b) * degrees; push(angle < 0 ? angle + 360 : angle); break; }
        case Op::Sin: push(std::sin(pop() / degrees)); break;
        case Op::Cos: push(std::cos(pop() / degrees)); break;
        case Op::Exp: { const float b = pop(), a = pop(); const float power = std::pow(a, b); push(std::isfinite(power) ? power : 0); break; }
        case Op::Ln: push(std::log(std::max(pop(), 1e-30f))); break;
        case Op::Log: push(std::log10(std::max(pop(), 1e-30f))); break;
        case Op::Sqrt: push(std::sqrt(std::max(pop(), 0.0f))); break;
        case Op::Ceiling: push(std::ceil(pop())); break;
        case Op::Floor: push(std::floor(pop())); break;
        case Op::Round: push(std::floor(pop() + 0.5f)); break;
        case Op::Truncate: case Op::Cvi: push(std::trunc(pop())); break;
        case Op::Cvr: break;
        case Op::Eq: { const float b = pop(); push(pop() == b); break; }
        case Op::Ne: { const float b = pop(); push(pop() != b); break; }
        case Op::Gt: { const float b = pop(); push(pop() > b); break; }
        case Op::Ge: { const float b = pop(); push(pop() >= b); break; }
        case Op::Lt: { const float b = pop(); push(pop() < b); break; }
        case Op::Le: { const float b = pop(); push(pop() <= b); break; }
        case Op::And: { const int b = static_cast<int>(pop()); push(static_cast<float>(static_cast<int>(pop()) & b)); break; }
        case Op::Or: { const int b = static_cast<int>(pop()); push(static_cast<float>(static_cast<int>(pop()) | b)); break; }
        case Op::Xor: { const int b = static_cast<int>(pop()); push(static_cast<float>(static_cast<int>(pop()) ^ b)); break; }
        case Op::Not: push(pop() == 0); break;
        case Op::Bitshift: { const int b = std::clamp(static_cast<int>(pop()), -31, 31); const auto a = static_cast<uint32_t>(static_cast<int>(pop())); push(static_cast<float>(static_cast<int>(b >= 0 ? a << b : a >> -b))); break; }
        case Op::True: push(1); break;
        case Op::False: push(0); break;
        case Op::Pop: pop(); break;
        case Op::Dup: { const float a = pop(); push(a); push(a); break; }
        case Op::Exch: { const float b = pop(), a = pop(); push(b); push(a); break; }
        case Op::Copy: {
          const int count = static_cast<int>(pop());
          if (count > 0 && count <= height && height + count <= 100) {
            for (int index = 0; index < count; ++index) push(stack[height - count]);
          }
          break;
        }
        case Op::Index: { const int depth = static_cast<int>(pop()); push(depth >= 0 && depth < height ? stack[height - 1 - depth] : 0); break; }
        case Op::Roll: {
          const int turns = static_cast<int>(pop()), count = static_cast<int>(pop());
          if (count > 1 && count <= height) std::rotate(stack + height - count, stack + height - ((turns % count + count) % count), stack + height);
          break;
        }
      }
    }
  }
};

struct Several : Function {
  std::vector<std::shared_ptr<const Function>> parts;
  void run(const float* in, float* out) const override {
    float result[mostValues];
    for (size_t index = 0; index < parts.size(); ++index) {
      parts[index]->run(in, result);
      out[index] = result[0];
    }
  }
};

}  // namespace

std::shared_ptr<const Function> Function::read(File& file, const Value& reference, int depth) {
  const Value value = file.resolve(reference);
  if (depth > 6) return nullptr;
  if (value.isArray()) {
    auto result = std::make_shared<Several>();
    for (size_t index = 0; index < std::min<size_t>(value.size(), mostValues); ++index) {
      const auto part = read(file, value[index], depth + 1);
      if (!part) return nullptr;
      result->parts.push_back(part);
      result->inputs = part->inputs;
    }
    result->outputs = static_cast<int>(result->parts.size());
    return result->parts.empty() ? nullptr : result;
  }
  if (!value.isDictionary()) return nullptr;
  const std::vector<float> domain = numbers(file, file.get(value, "Domain")), range = numbers(file, file.get(value, "Range"));
  const auto prepare = [&](Bounded& function) {
    function.domain = domain;
    function.range = range;
    function.inputs = static_cast<int>(domain.size() / 2);
    if (!range.empty()) function.outputs = static_cast<int>(range.size() / 2);
    return function.inputs >= 1 && function.inputs <= mostValues && function.outputs >= 1 && function.outputs <= mostValues;
  };
  switch (file.get(value, "FunctionType").toInt(-1)) {
    case 0: {
      auto result = std::make_shared<Sampled>();
      if (!prepare(*result) || range.empty() || result->inputs > 4) return nullptr;
      size_t total = static_cast<size_t>(result->outputs);
      for (int index = 0; index < result->inputs; ++index) {
        result->size.push_back(std::clamp(file.at(file.get(value, "Size"), static_cast<size_t>(index)).toInt(), 1, 4096));
        total *= static_cast<size_t>(result->size.back());
      }
      const int bits = file.get(value, "BitsPerSample").toInt(8);
      if (total > 400000 || bits < 1 || bits > 32) return nullptr;
      result->encode = numbers(file, file.get(value, "Encode"));
      if (result->encode.size() < result->size.size() * 2) {
        result->encode.clear();
        for (const int size : result->size) result->encode.push_back(0), result->encode.push_back(static_cast<float>(size - 1));
      }
      result->decode = numbers(file, file.get(value, "Decode"));
      if (result->decode.size() < static_cast<size_t>(result->outputs) * 2) result->decode = range;
      const Bytes data = file.read(value, (total * static_cast<size_t>(bits) + 7) / 8);
      result->samples.resize(total);
      size_t bit = 0;
      for (float& sample : result->samples) {
        uint64_t number = 0;
        for (int left = bits; left > 0;) {
          const int inByte = 8 - static_cast<int>(bit % 8), take = std::min(left, inByte);
          const uint32_t byte = bit / 8 < data.size() ? data[bit / 8] : 0;
          number = number << take | (byte >> (inByte - take) & ((1u << take) - 1));
          bit += static_cast<size_t>(take);
          left -= take;
        }
        sample = static_cast<float>(static_cast<double>(number) / static_cast<double>((uint64_t{1} << bits) - 1));
      }
      return result;
    }
    case 2: {
      auto result = std::make_shared<Exponential>();
      result->first = numbers(file, file.get(value, "C0"));
      result->last = numbers(file, file.get(value, "C1"));
      if (result->first.empty()) result->first = {0};
      if (result->last.empty()) result->last = {1};
      result->exponent = file.get(value, "N").toFloat(1);
      if (!prepare(*result)) return nullptr;
      result->outputs = static_cast<int>(std::min({result->first.size(), result->last.size(), static_cast<size_t>(mostValues)}));
      return result;
    }
    case 3: {
      auto result = std::make_shared<Stitched>();
      const Value parts = file.get(value, "Functions");
      for (size_t index = 0; index < std::min<size_t>(parts.size(), 256); ++index) {
        const auto part = read(file, parts[index], depth + 1);
        if (!part || part->inputs != 1) return nullptr;
        result->parts.push_back(part);
      }
      result->limits = numbers(file, file.get(value, "Bounds"));
      result->encode = numbers(file, file.get(value, "Encode"));
      if (result->parts.empty() || !prepare(*result)) return nullptr;
      while (result->encode.size() < result->parts.size() * 2) result->encode.push_back(static_cast<float>(result->encode.size() % 2));
      result->outputs = result->parts[0]->outputs;
      return result;
    }
    case 4: {
      auto result = std::make_shared<Calculator>();
      if (!prepare(*result) || range.empty()) return nullptr;
      const Bytes code = file.read(value, 64 * 1024);
      Parser parser(std::string_view(reinterpret_cast<const char*>(code.data()), code.size()));
      const Value open = parser.next(false);
      if (!open.isOperator() || open.text() != "{" || !result->compile(parser, 0)) return nullptr;
      return result;
    }
    default:
      return nullptr;
  }
}

// ---- Colours ----

std::shared_ptr<const ColorSpace> ColorSpace::device(Kind kind) {
  static const auto make = [](Kind wanted, int components) {
    auto space = std::make_shared<ColorSpace>();
    space->kind = wanted;
    space->components = components;
    return space;
  };
  static const std::shared_ptr<const ColorSpace> gray = make(Kind::Gray, 1), rgb = make(Kind::Rgb, 3), cmyk = make(Kind::Cmyk, 4), pattern = make(Kind::Pattern, 0);
  return kind == Kind::Rgb ? rgb : kind == Kind::Cmyk ? cmyk : kind == Kind::Pattern ? pattern : gray;
}

std::shared_ptr<const ColorSpace> ColorSpace::read(File& file, const Value& reference, const Value& resources, int depth) {
  const Value value = file.resolve(reference);
  if (depth > 6) return nullptr;
  if (value.isName()) {
    const std::string_view name = value.text();
    if (name == "DeviceGray" || name == "G" || name == "CalGray") return device(Kind::Gray);
    if (name == "DeviceRGB" || name == "RGB" || name == "CalRGB") return device(Kind::Rgb);
    if (name == "DeviceCMYK" || name == "CMYK") return device(Kind::Cmyk);
    if (name == "Pattern") return device(Kind::Pattern);
    const Value named = file.get(file.get(resources, "ColorSpace"), name);
    return named.isNull() || named.isName(name) ? nullptr : read(file, named, resources, depth + 1);
  }
  if (!value.isArray() || value.size() == 0) return nullptr;
  const Value kindName = file.at(value, 0);
  const std::string_view name = kindName.text();
  if (value.size() == 1) return read(file, kindName, resources, depth + 1);
  if (name == "CalGray") return device(Kind::Gray);
  if (name == "CalRGB") {
    const float gamma = file.at(file.get(file.at(value, 1), "Gamma"), 1).toFloat(1);
    if (!(gamma > 0.1f) || gamma > 1.5f) return device(Kind::Rgb);
    auto space = std::make_shared<ColorSpace>();
    space->kind = Kind::Rgb;
    space->components = 3;
    space->exponent = gamma / 2.2f;
    return space;
  }
  if (name == "ICCBased") {
    const Value profile = file.at(value, 1);
    const int count = file.get(profile, "N").toInt();
    const Value alternate = file.get(profile, "Alternate");
    if (count != 1 && count != 3 && count != 4) return alternate.isNull() ? nullptr : read(file, alternate, resources, depth + 1);
    if (alternate.isArray() && file.at(alternate, 0).isName("Lab")) return read(file, alternate, resources, depth + 1);
    return device(count == 1 ? Kind::Gray : count == 3 ? Kind::Rgb : Kind::Cmyk);
  }
  auto space = std::make_shared<ColorSpace>();
  if (name == "Lab") {
    space->kind = Kind::Lab;
    space->components = 3;
    const std::vector<float> white = numbers(file, file.get(file.at(value, 1), "WhitePoint")), range = numbers(file, file.get(file.at(value, 1), "Range"));
    if (white.size() >= 3) std::copy_n(white.begin(), 3, space->white);
    if (range.size() >= 4) std::copy_n(range.begin(), 4, space->range);
    return space;
  }
  if (name == "Indexed" || name == "I") {
    space->kind = Kind::Indexed;
    space->base = read(file, value[1], resources, depth + 1);
    if (!space->base || space->base->components == 0) return nullptr;
    const Value table = file.at(value, 3);
    const int highest = std::clamp(file.at(value, 2).toInt(), 0, 255), parts = space->base->components;
    const size_t bytes = static_cast<size_t>((highest + 1) * parts);
    Bytes data;
    if (table.isStream()) data = file.read(table, bytes);
    else data.assign(table.text().begin(), table.text().end());
    data.resize(bytes);
    for (int index = 0; index <= highest; ++index) {
      float values[Function::mostValues] = {};
      for (int part = 0; part < std::min(parts, static_cast<int>(Function::mostValues)); ++part) {
        float least, most;
        space->base->usualRange(part, 8, least, most);
        values[part] = least + static_cast<float>(data[static_cast<size_t>(index * parts + part)]) / 255 * (most - least);
      }
      space->palette.push_back(space->base->color(values));
    }
    return space;
  }
  if (name == "Separation" || name == "DeviceN") {
    space->kind = Kind::Separation;
    const Value names = file.at(value, 1);
    space->components = names.isArray() ? static_cast<int>(std::clamp<size_t>(names.size(), 1, Function::mostValues)) : 1;
    space->paintsNothing = names.isName("None");
    space->base = read(file, value[2], resources, depth + 1);
    space->tint = Function::read(file, value[3]);
    if (!space->base || space->base->kind == Kind::Pattern) return nullptr;
    if (space->tint && (space->tint->inputs != space->components || space->tint->outputs < space->base->components)) space->tint = nullptr;
    return space;
  }
  if (name == "Pattern") {
    space->kind = Kind::Pattern;
    space->base = read(file, value[1], resources, depth + 1);
    space->components = space->base ? space->base->components : 0;
    return space;
  }
  return nullptr;
}

void ColorSpace::usualRange(int component, int bits, float& least, float& most) const {
  least = 0;
  most = 1;
  if (kind == Kind::Indexed) most = static_cast<float>((1 << bits) - 1);
  if (kind == Kind::Lab) {
    least = component == 0 ? 0 : range[(component - 1) * 2];
    most = component == 0 ? 100 : range[(component - 1) * 2 + 1];
  }
}

void ColorSpace::start(float* values) const {
  std::fill_n(values, Function::mostValues, kind == Kind::Separation ? 1.0f : 0.0f);
  if (kind == Kind::Cmyk) values[3] = 1;
}

uint32_t ColorSpace::color(const float* values) const {
  switch (kind) {
    case Kind::Gray:
      return pack(values[0], values[0], values[0]);
    case Kind::Rgb:
      if (exponent != 1) return pack(std::pow(clamped(values[0]), exponent), std::pow(clamped(values[1]), exponent), std::pow(clamped(values[2]), exponent));
      return pack(values[0], values[1], values[2]);
    case Kind::Cmyk: {
      // Inks are not perfect filters: each one keeps back a little of the other colours too.
      const float c = clamped(values[0]), m = clamped(values[1]), y = clamped(values[2]), light = 1 - clamped(values[3]);
      const float red = (1 - c) * (1 - 0.07f * m) * light, green = (1 - 0.32f * c) * (1 - 0.89f * m) * (1 - 0.05f * y) * light, blue = (1 - 0.07f * c) * (1 - 0.45f * m) * (1 - 0.92f * y) * light;
      return pack(red, green, blue);
    }
    case Kind::Lab: {
      const float m = (values[0] + 16) / 116, l = m + values[1] / 500, n = m - values[2] / 200;
      const auto open = [](float value) { return value >= 6.0f / 29 ? value * value * value : 108.0f / 841 * (value - 4.0f / 29); };
      const float x = white[0] * open(l), y = white[1] * open(m), z = white[2] * open(n);
      const auto gamma = [](float value) { return value <= 0.0031308f ? 12.92f * value : 1.055f * std::pow(value, 1 / 2.4f) - 0.055f; };
      return pack(gamma(3.2406f * x - 1.5372f * y - 0.4986f * z), gamma(-0.9689f * x + 1.8758f * y + 0.0415f * z), gamma(0.0557f * x - 0.2040f * y + 1.0570f * z));
    }
    case Kind::Indexed:
      return palette.empty() ? 0 : palette[static_cast<size_t>(std::clamp(static_cast<int>(values[0] + 0.5f), 0, static_cast<int>(palette.size()) - 1))];
    case Kind::Separation: {
      if (!tint) {
        const float shade = 1 - clamped(values[0]);
        return pack(shade, shade, shade);
      }
      float result[Function::mostValues] = {};
      tint->run(values, result);
      return base->color(result);
    }
    case Kind::Pattern:
      return 0;
  }
  return 0;
}

}  // namespace cyborg::pdf
