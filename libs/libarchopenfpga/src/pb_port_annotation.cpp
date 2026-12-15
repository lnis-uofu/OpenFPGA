/************************************************************************
 * Member functions for class PbPortAnnotation
 ***********************************************************************/
#include "pb_port_annotation.h"

#include "pb_port_annotation_xml_constants.h"

/* namespace openfpga begins */
namespace openfpga {

/************************************************************************
 * Constructors
 ***********************************************************************/
PbPortAnnotation::PbPortAnnotation(const std::string& operating_port,
                                   const PbPortPath& operating_path,
                                   const std::string& physical_port,
                                   const PbPortPath& physical_path)
  : operating_port_(operating_port),
    operating_path_(operating_path),
    physical_port_(physical_port),
    physical_path_(physical_path) {}

/************************************************************************
 * Public Accessors
 ***********************************************************************/
std::string PbPortAnnotation::operating_port() const { return operating_port_; }

std::string PbPortAnnotation::physical_port() const { return physical_port_; }

const PbPortPath& PbPortAnnotation::operating_path() const {
  return operating_path_;
}

const PbPortPath& PbPortAnnotation::physical_path() const {
  return physical_path_;
}

std::string PbPortAnnotation::to_string() const {
  return std::string("<") + XML_PB_PORT_ANNOTATIONS_PORT_NODE_NAME + " " +
         XML_PB_PORT_ANNOTATIONS_PORT_ATTR_NAME + "=\"" + operating_port_ +
         "\" " + XML_PB_PORT_ANNOTATIONS_PORT_ATTR_PHYSICAL_MODE_PORT + "=\"" +
         physical_port_ + "\"/>";
}

}  // namespace openfpga
