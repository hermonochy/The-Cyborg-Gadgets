#include "BaseConverter.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <vector>

namespace cyborg {

namespace {

constexpr size_t longestNumber = 256;
constexpr char symbols[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";

int valueOf(char symbol) {
  if (std::isdigit(static_cast<unsigned char>(symbol))) return symbol - '0';
  if (std::isalpha(static_cast<unsigned char>(symbol))) return std::toupper(static_cast<unsigned char>(symbol)) - 'A' + 10;
  return -1;
}

// Digits are most significant first. Long division by the target base yields its digits from the right.
std::string convertWhole(std::vector<uint8_t> digits, int fromBase, int toBase) {
  std::string text;
  while (!digits.empty()) {
    int remainder = 0;
    std::vector<uint8_t> quotient;
    for (const uint8_t digit : digits) {
      const int value = remainder * fromBase + digit;
      remainder = value % toBase;
      if (!quotient.empty() || value / toBase != 0) quotient.push_back(static_cast<uint8_t>(value / toBase));
    }
    text += symbols[remainder];
    digits = std::move(quotient);
  }
  if (text.empty()) text = "0";
  std::reverse(text.begin(), text.end());
  return text;
}

// Multiplying the fraction by the target base pushes its digits out on the left one at a time.
std::string convertFraction(std::vector<uint8_t> digits, int fromBase, int toBase, int limit, bool& isRounded) {
  std::string text;
  const auto isZero = [&digits] { return std::all_of(digits.begin(), digits.end(), [](uint8_t digit) { return digit == 0; }); };
  while (static_cast<int>(text.size()) < limit && !isZero()) {
    int carry = 0;
    for (size_t index = digits.size(); index-- > 0;) {
      const int value = digits[index] * toBase + carry;
      digits[index] = static_cast<uint8_t>(value % fromBase);
      carry = value / fromBase;
    }
    text += symbols[carry];
  }
  isRounded = !isZero();
  return text;
}

}  // namespace

BaseConversion convertBase(const std::string& number, int fromBase, int toBase, int maximumFractionDigits) {
  BaseConversion result;
  if (fromBase < smallestBase || fromBase > largestBase || toBase < smallestBase || toBase > largestBase) {
    result.text = "Bases run from 2 to 36";
    return result;
  }
  std::vector<uint8_t> whole, fraction;
  bool isNegative = false, afterPoint = false;
  for (size_t index = 0; index < number.size(); ++index) {
    const char symbol = number[index];
    if (index == 0 && symbol == '-') {
      isNegative = true;
      continue;
    }
    if (symbol == '.' && !afterPoint) {
      afterPoint = true;
      continue;
    }
    const int value = valueOf(symbol);
    if (value < 0 || value >= fromBase) {
      result.text = std::string("'") + symbol + "' is not a digit in base " + std::to_string(fromBase);
      return result;
    }
    (afterPoint ? fraction : whole).push_back(static_cast<uint8_t>(value));
  }
  if (whole.empty() && fraction.empty()) {
    result.text = "Enter a number";
    return result;
  }
  if (whole.size() + fraction.size() > longestNumber) {
    result.text = "That number is too long";
    return result;
  }
  result.isValid = true;
  result.text = convertWhole(whole, fromBase, toBase);
  const std::string fractionText = convertFraction(fraction, fromBase, toBase, maximumFractionDigits, result.isRounded);
  if (!fractionText.empty()) result.text += "." + fractionText;
  if (isNegative && result.text != "0") result.text = "-" + result.text;
  return result;
}

}  // namespace cyborg
