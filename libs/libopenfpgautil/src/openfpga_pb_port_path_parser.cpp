/************************************************************************
 * Member functions for the parser of pb_type port paths
 ***********************************************************************/
#include "openfpga_pb_port_path_parser.h"

#include <algorithm>
#include <cctype>

/* namespace openfpga begins */
namespace openfpga {

/* Longest number accepted as an index or a pin, so that it fits a size_t */
constexpr size_t PB_PORT_PATH_MAX_NUMBER_DIGITS = 9;

static bool is_number(const std::string& str) {
  return !str.empty() && str.size() <= PB_PORT_PATH_MAX_NUMBER_DIGITS &&
         std::all_of(str.begin(), str.end(), [](const char& chr) {
           return std::isdigit(static_cast<unsigned char>(chr));
         });
}

/* Split on a delimiter, keeping empty tokens so that they can be reported */
static std::vector<std::string> split_keep_empty(const std::string& str,
                                                 const char& delim) {
  std::vector<std::string> tokens;
  size_t start = 0;
  while (true) {
    size_t end = str.find(delim, start);
    tokens.push_back(str.substr(start, end - start));
    if (end == std::string::npos) {
      break;
    }
    start = end + 1;
  }
  return tokens;
}

/************************************************************************
 * Constructors
 ***********************************************************************/
PbPortPathParser::PbPortPathParser(const std::string& data) : data_(data) {
  parse();
}

/************************************************************************
 * Public Accessors
 ***********************************************************************/
std::string PbPortPathParser::data() const { return data_; }

bool PbPortPathParser::valid() const { return error_message_.empty(); }

std::string PbPortPathParser::error_message() const { return error_message_; }

const PbPortPath& PbPortPathParser::path() const { return path_; }

/************************************************************************
 * Private Mutators
 ***********************************************************************/
void PbPortPathParser::parse() {
  path_ = PbPortPath();
  error_message_.clear();

  if (data_.empty()) {
    fail("the path is empty");
    return;
  }
  if (std::any_of(data_.begin(), data_.end(), [](const char& chr) {
        return std::isspace(static_cast<unsigned char>(chr));
      })) {
    fail("the path contains white space");
    return;
  }

  std::vector<std::string> tokens = split_keep_empty(data_, '.');
  if (tokens.size() < 2) {
    fail("expected at least one pb_type and a port, as <pb_type>.<port>");
    return;
  }
  if (std::any_of(tokens.begin(), tokens.end(),
                  [](const std::string& token) { return token.empty(); })) {
    fail(
      "empty pb_type or port name: a '.' at the start or the end, or two '.' "
      "in a row");
    return;
  }

  for (size_t itok = 0; itok < tokens.size() - 1; ++itok) {
    if (!parse_pb_level(tokens[itok], itok == tokens.size() - 2)) {
      return;
    }
  }
  parse_port(tokens.back());
}

bool PbPortPathParser::parse_pb_level(const std::string& token,
                                      const bool& is_last_pb_level) {
  PbPortPathLevel level;
  std::vector<std::string> brackets;
  if (!split_brackets(token, level.pb_type_name, brackets)) {
    return false;
  }
  if (brackets.size() > 2) {
    return fail("too many brackets in '" + token +
                "', expected <pb_type>[<index>][<mode>]");
  }

  for (const std::string& bracket : brackets) {
    if (is_number(bracket)) {
      if (level.index) {
        return fail("two instance indices in '" + token + "'");
      }
      if (level.mode_name) {
        return fail("the instance index must come before the mode in '" +
                    token + "'");
      }
      level.index = std::stoul(bracket);
    } else {
      /* Brackets that look numeric but are not a valid index must not be
       * taken as mode names */
      if (bracket.find(':') != std::string::npos) {
        return fail("instance ranges are not supported in '" + token +
                    "', write one <port> line per instance");
      }
      if (std::all_of(bracket.begin(), bracket.end(), [](const char& chr) {
            return std::isdigit(static_cast<unsigned char>(chr));
          })) {
        return fail("the instance index in '" + token + "' is too large");
      }
      /* A signed number is not an index. Other brackets, even starting with a
       * digit, are mode names: VPR allows names such as '8x8' */
      if ((bracket[0] == '-' || bracket[0] == '+') &&
          is_number(bracket.substr(1))) {
        return fail("bad instance index in '" + token + "'");
      }
      if (level.mode_name) {
        return fail("two modes in '" + token + "'");
      }
      level.mode_name = bracket;
    }
  }

  if (is_last_pb_level && level.mode_name) {
    return fail("'" + token +
                "' owns the port and takes only an instance index, not a "
                "mode");
  }

  path_.pb_levels.push_back(level);
  return true;
}

bool PbPortPathParser::parse_port(const std::string& token) {
  std::string port_name;
  std::vector<std::string> brackets;
  if (!split_brackets(token, port_name, brackets)) {
    return false;
  }
  if (brackets.size() > 1) {
    return fail("too many brackets in port '" + token +
                "', expected <port>[<lsb>:<msb>]");
  }

  /* Whole port: the width is not known here */
  if (brackets.empty()) {
    path_.port.set_name(port_name);
    path_.has_pin_range = false;
    return true;
  }

  std::vector<std::string> pins = split_keep_empty(brackets[0], ':');
  if (pins.size() > 2 ||
      !std::all_of(pins.begin(), pins.end(),
                   [](const std::string& pin) { return is_number(pin); })) {
    return fail("bad pin range in port '" + token +
                "', expected <port>[<pin>] or <port>[<lsb>:<msb>]");
  }
  size_t lsb = std::stoul(pins.front());
  size_t msb = std::stoul(pins.back());
  if (lsb > msb) {
    return fail("the pin range of port '" + token +
                "' must be written as [<lsb>:<msb>] with <lsb> <= <msb>");
  }
  path_.port = BasicPort(port_name, lsb, msb);
  path_.has_pin_range = true;
  return true;
}

/* Split <name>[<a>][<b>]... into the name and the bracket contents */
bool PbPortPathParser::split_brackets(const std::string& token,
                                      std::string& name,
                                      std::vector<std::string>& brackets) {
  size_t pos = token.find('[');
  name = token.substr(0, pos);
  if (name.empty()) {
    return fail("missing name in '" + token + "'");
  }
  if (name.find(']') != std::string::npos) {
    return fail("unmatched ']' in '" + token + "'");
  }

  while (pos != std::string::npos && pos < token.size()) {
    if (token[pos] != '[') {
      return fail("unexpected text after ']' in '" + token + "'");
    }
    size_t end = token.find(']', pos);
    if (end == std::string::npos) {
      return fail("unmatched '[' in '" + token + "'");
    }
    std::string content = token.substr(pos + 1, end - pos - 1);
    if (content.empty() || content.find('[') != std::string::npos) {
      return fail("empty or nested brackets in '" + token + "'");
    }
    brackets.push_back(content);
    pos = end + 1;
  }
  return true;
}

/* Record the first error only and return false, so that callers can
 * write 'return fail(...)' */
bool PbPortPathParser::fail(const std::string& message) {
  if (error_message_.empty()) {
    error_message_ = message;
  }
  return false;
}

}  // namespace openfpga
