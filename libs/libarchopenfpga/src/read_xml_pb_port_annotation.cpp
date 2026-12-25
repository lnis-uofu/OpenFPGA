/********************************************************************
 * This file includes the functions that read <pb_port_annotations>
 * from an XML file into the OpenFPGA architecture data structures
 *******************************************************************/
#include <map>
#include <string>

/* Headers from pugi XML library */
#include "pugixml.hpp"
#include "pugixml_util.hpp"

/* Headers from libarchfpga */
#include "arch_error.h"
#include "read_xml_util.h"

/* Headers from libopenfpgautil */
#include "openfpga_pb_port_path_parser.h"

/* Headers from this library */
#include "pb_port_annotation_xml_constants.h"
#include "read_xml_pb_port_annotation.h"

/********************************************************************
 * Read the value of a path attribute of a <port> node and parse it.
 * A path with a syntax error is reported with its XML line.
 *******************************************************************/
static openfpga::PbPortPath read_xml_pb_port_path(
  pugi::xml_node& xml_port, const char* attr_name,
  const pugiutil::loc_data& loc_data, std::string& path_str) {
  path_str = get_attribute(xml_port, attr_name, loc_data).as_string();

  openfpga::PbPortPathParser parser(path_str);
  if (!parser.valid()) {
    archfpga_throw(loc_data.filename_c_str(), loc_data.line(xml_port),
                   "Invalid %s=\"%s\" in <%s>: %s.\n", attr_name,
                   path_str.c_str(), XML_PB_PORT_ANNOTATIONS_PORT_NODE_NAME,
                   parser.error_message().c_str());
  }
  return parser.path();
}

/********************************************************************
 * Top function to parse the <pb_port_annotations> section.
 * The section is optional; an architecture without it gets no lines.
 *******************************************************************/
std::vector<openfpga::PbPortAnnotation> read_xml_pb_port_annotations(
  pugi::xml_node& Node, const pugiutil::loc_data& loc_data) {
  std::vector<openfpga::PbPortAnnotation> pb_port_annotations;

  pugi::xml_node xml_annotations =
    get_single_child(Node, XML_PB_PORT_ANNOTATIONS_NODE_NAME, loc_data,
                     pugiutil::ReqOpt::OPTIONAL);
  if (!xml_annotations) {
    return pb_port_annotations;
  }

  /* Line of the first <port> of each operating path, to report duplicates */
  std::map<std::string, size_t> operating_port_lines;

  for (pugi::xml_node xml_port : xml_annotations.children()) {
    if (xml_port.name() !=
        std::string(XML_PB_PORT_ANNOTATIONS_PORT_NODE_NAME)) {
      bad_tag(xml_port, loc_data, xml_annotations,
              {XML_PB_PORT_ANNOTATIONS_PORT_NODE_NAME});
    }

    std::string operating_port;
    openfpga::PbPortPath operating_path =
      read_xml_pb_port_path(xml_port, XML_PB_PORT_ANNOTATIONS_PORT_ATTR_NAME,
                            loc_data, operating_port);
    std::string physical_port;
    openfpga::PbPortPath physical_path = read_xml_pb_port_path(
      xml_port, XML_PB_PORT_ANNOTATIONS_PORT_ATTR_PHYSICAL_MODE_PORT, loc_data,
      physical_port);

    /* Only the same string twice is caught here. Overlapping pins written
     * differently are found when the lines are bound to the pb_graph */
    auto result =
      operating_port_lines.emplace(operating_port, loc_data.line(xml_port));
    if (!result.second) {
      archfpga_throw(loc_data.filename_c_str(), loc_data.line(xml_port),
                     "Port '%s' is already mapped at line %zu.\n",
                     operating_port.c_str(), result.first->second);
    }

    pb_port_annotations.emplace_back(operating_port, operating_path,
                                     physical_port, physical_path);
  }

  return pb_port_annotations;
}
