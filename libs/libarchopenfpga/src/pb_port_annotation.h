#ifndef PB_PORT_ANNOTATION_H
#define PB_PORT_ANNOTATION_H

/********************************************************************
 * Include header files required by the data structure definition
 *******************************************************************/
#include <string>

#include "openfpga_pb_port_path_parser.h"

/* namespace openfpga begins */
namespace openfpga {

/********************************************************************
 * A pin mapping from a port of a pb_type instance in an operating mode
 * to a port of a pb_type instance in the physical mode, as defined by a
 * <port> line under <pb_port_annotations>:
 *
 *   <port name="<operating path>" physical_mode_port="<physical path>"/>
 *
 * Note:
 * - This keeps the raw data of the architecture XML: the paths are
 *   parsed but not checked against the VPR architecture. Binding to
 *   pb_graph pins is done elsewhere.
 *******************************************************************/
class PbPortAnnotation {
 public: /* Constructor */
  PbPortAnnotation(const std::string& operating_port,
                   const PbPortPath& operating_path,
                   const std::string& physical_port,
                   const PbPortPath& physical_path);

 public: /* Public accessors */
  /* Paths as written in the architecture XML */
  std::string operating_port() const;
  std::string physical_port() const;
  /* Parsed paths */
  const PbPortPath& operating_path() const;
  const PbPortPath& physical_path() const;
  /* The XML line, for messages */
  std::string to_string() const;

 private: /* Internal data */
  std::string operating_port_;
  PbPortPath operating_path_;
  std::string physical_port_;
  PbPortPath physical_path_;
};

}  // namespace openfpga

#endif
