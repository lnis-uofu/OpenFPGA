#ifndef ANNOTATE_PB_PORT_ANNOTATION_H
#define ANNOTATE_PB_PORT_ANNOTATION_H

/********************************************************************
 * Include header files that are required by function declaration
 *******************************************************************/
#include <vector>

#include "pb_port_annotation.h"
#include "vpr_context.h"
#include "vpr_device_annotation.h"

/********************************************************************
 * Function declaration
 *******************************************************************/

/* begin namespace openfpga */
namespace openfpga {

int annotate_pb_port_annotations(
  const DeviceContext& vpr_device_ctx,
  const std::vector<PbPortAnnotation>& pb_port_annotations,
  VprDeviceAnnotation& vpr_device_annotation, const bool& verbose_output);

} /* end namespace openfpga */

#endif
