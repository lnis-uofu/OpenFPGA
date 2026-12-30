#ifndef OPENFPGA_PB_PORT_PATH_PARSER_H
#define OPENFPGA_PB_PORT_PATH_PARSER_H

/********************************************************************
 * Include header files that are required by data structure declaration
 *******************************************************************/
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "openfpga_port.h"

/************************************************************************
 * This file includes a parser for the path of a port of a pb_type
 * instance, as used by <pb_port_annotations> in the architecture XML
 * language:
 *
 *   <pb_type>[<index>][<mode>]. ... .<pb_type>[<index>].<port>[<lsb>:<msb>]
 *
 * - A numeric bracket is an instance index; any other bracket is a mode
 *   name. When both are given, the index comes first.
 * - The last pb_type carries only an index: its mode is not part of the
 *   path of its own port.
 * - The port may be given as <port>, <port>[<pin>] or <port>[<lsb>:<msb>]
 *   with <lsb> not greater than <msb>.
 *
 * The parser only checks the syntax. Whether the pb_types, modes,
 * instances and pins exist is checked against the VPR architecture by
 * the caller.
 ***********************************************************************/

/* namespace openfpga begins */
namespace openfpga {

/* One pb_type level of a path: <pb_type>[<index>][<mode>] */
struct PbPortPathLevel {
  std::string pb_type_name;
  std::optional<size_t> index;
  std::optional<std::string> mode_name;
};

/* A parsed path */
struct PbPortPath {
  /* From the root pb_type down to the pb_type that owns the port */
  std::vector<PbPortPathLevel> pb_levels;
  BasicPort port;
  /* False when the port was written without brackets, i.e., the whole port.
   * Then only the name of 'port' is set: its width is 0 and is_valid() is
   * false until the caller sets the width from the architecture */
  bool has_pin_range = false;
};

/************************************************************************
 * Class PbPortPathParser
 * Unlike PbParser and PortParser, a bad string does not abort: valid()
 * returns false and error_message() tells why, so that the caller can
 * report the error with its own context (e.g., an XML line).
 ***********************************************************************/
class PbPortPathParser {
 public: /* Constructors */
  PbPortPathParser(const std::string& data);

 public: /* Public Accessors */
  std::string data() const;
  bool valid() const;
  std::string error_message() const;
  /* Only meaningful when valid() is true */
  const PbPortPath& path() const;

 private: /* Private Mutators */
  void parse();
  bool parse_pb_level(const std::string& token, const bool& is_last_pb_level);
  bool parse_port(const std::string& token);
  bool split_brackets(const std::string& token, std::string& name,
                      std::vector<std::string>& brackets);
  bool fail(const std::string& message);

 private: /* Internal data */
  std::string data_;
  PbPortPath path_;
  std::string error_message_;
};

}  // namespace openfpga

#endif
