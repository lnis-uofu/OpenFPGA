/********************************************************************
 * This file includes the functions that write <pb_port_annotations>
 * to an XML file
 *******************************************************************/
/* Headers from libopenfpgautil */
#include "openfpga_digest.h"

/* Headers from this library */
#include "pb_port_annotation_xml_constants.h"
#include "write_xml_pb_port_annotation.h"
#include "write_xml_utils.h"

/* namespace openfpga begins */
namespace openfpga {

/********************************************************************
 * Write the <pb_port_annotations> section. Nothing is written when there
 * is no line, as the section is optional.
 *******************************************************************/
void write_xml_pb_port_annotations(
  std::fstream& fp, const char* fname,
  const std::vector<PbPortAnnotation>& pb_port_annotations) {
  /* Validate the file stream */
  openfpga::check_file_stream(fname, fp);

  if (pb_port_annotations.empty()) {
    return;
  }

  fp << "\t"
     << "<" << XML_PB_PORT_ANNOTATIONS_NODE_NAME << ">"
     << "\n";

  for (const PbPortAnnotation& pb_port_annotation : pb_port_annotations) {
    fp << "\t\t"
       << "<" << XML_PB_PORT_ANNOTATIONS_PORT_NODE_NAME;
    write_xml_attribute(fp, XML_PB_PORT_ANNOTATIONS_PORT_ATTR_NAME,
                        pb_port_annotation.operating_port().c_str());
    write_xml_attribute(fp,
                        XML_PB_PORT_ANNOTATIONS_PORT_ATTR_PHYSICAL_MODE_PORT,
                        pb_port_annotation.physical_port().c_str());
    fp << "/>"
       << "\n";
  }

  fp << "\t"
     << "</" << XML_PB_PORT_ANNOTATIONS_NODE_NAME << ">"
     << "\n";
}

}  // namespace openfpga
