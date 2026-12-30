#ifndef WRITE_XML_PB_PORT_ANNOTATION_H
#define WRITE_XML_PB_PORT_ANNOTATION_H

/********************************************************************
 * Include header files that are required by function declaration
 *******************************************************************/
#include <fstream>
#include <vector>

#include "pb_port_annotation.h"

/********************************************************************
 * Function declaration
 *******************************************************************/
/* namespace openfpga begins */
namespace openfpga {

void write_xml_pb_port_annotations(
  std::fstream& fp, const char* fname,
  const std::vector<PbPortAnnotation>& pb_port_annotations);

}  // namespace openfpga

#endif
