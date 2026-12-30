#ifndef READ_XML_PB_PORT_ANNOTATION_H
#define READ_XML_PB_PORT_ANNOTATION_H

/********************************************************************
 * Include header files that are required by function declaration
 *******************************************************************/
#include <vector>

#include "pb_port_annotation.h"
#include "pugixml.hpp"
#include "pugixml_util.hpp"

/********************************************************************
 * Function declaration
 *******************************************************************/
std::vector<openfpga::PbPortAnnotation> read_xml_pb_port_annotations(
  pugi::xml_node& Node, const pugiutil::loc_data& loc_data);

#endif
