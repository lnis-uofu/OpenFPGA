/********************************************************************
 * This file includes functions that are used to bind the pins given by
 * the <pb_port_annotations> of an OpenFPGA architecture to pb_graph_pins
 *******************************************************************/
#include "annotate_pb_port_annotation.h"

#include <span>
#include <string>

/* Headers from vtrutil library */
#include "vtr_assert.h"
#include "vtr_log.h"

/* Headers from openfpgashell library */
#include "command_exit_codes.h"

/* Headers from openfpgautil library */
#include "openfpga_pb_port_path_parser.h"
#include "pb_type_utils.h"

/* begin namespace openfpga */
namespace openfpga {

/********************************************************************
 * Find the root pb_graph_node of the logical block with a given name.
 * Return nullptr if there is no such logical block
 *******************************************************************/
static t_pb_graph_node* find_root_pb_graph_node(
  const DeviceContext& vpr_device_ctx, const std::string& pb_type_name) {
  for (const t_logical_block_type& lb_type :
       vpr_device_ctx.logical_block_types) {
    /* Bypass nullptr for pb_graph head */
    if (nullptr == lb_type.pb_graph_head) {
      continue;
    }
    if (pb_type_name == std::string(lb_type.pb_graph_head->pb_type->name)) {
      return lb_type.pb_graph_head;
    }
  }
  return nullptr;
}

/********************************************************************
 * Find the instance index given by one level of a path.
 * The index can only be left out when the pb_type has a single instance.
 * Return false and tell why if the index is missing or out of range
 *******************************************************************/
static bool find_pb_level_index(const PbPortPathLevel& pb_level,
                                const int& num_pb, size_t& index,
                                std::string& error_message) {
  if (!pb_level.index.has_value()) {
    if (1 < num_pb) {
      error_message = "pb_type '" + pb_level.pb_type_name + "' has " +
                      std::to_string(num_pb) +
                      " instances and requires an index";
      return false;
    }
    index = 0;
    return true;
  }
  index = pb_level.index.value();
  if (index >= (size_t)num_pb) {
    error_message = "index " + std::to_string(index) + " of pb_type '" +
                    pb_level.pb_type_name +
                    "' is out of range [0:" + std::to_string(num_pb - 1) + "]";
    return false;
  }
  return true;
}

/********************************************************************
 * Find the mode given by one level of a path.
 * The mode can only be left out when the pb_type has a single mode.
 * Return nullptr and tell why if the mode is missing or does not exist
 *******************************************************************/
static t_mode* find_pb_level_mode(const PbPortPathLevel& pb_level,
                                  t_pb_type* pb_type,
                                  std::string& error_message) {
  if (!pb_level.mode_name.has_value()) {
    if (1 != pb_type->num_modes) {
      error_message = "pb_type '" + pb_level.pb_type_name + "' has " +
                      std::to_string(pb_type->num_modes) +
                      " modes and requires a mode name";
      return nullptr;
    }
    return &(pb_type->modes[0]);
  }
  t_mode* mode = find_pb_type_mode(pb_type, pb_level.mode_name.value().c_str());
  if (nullptr == mode) {
    error_message = "pb_type '" + pb_level.pb_type_name + "' has no mode '" +
                    pb_level.mode_name.value() + "'";
  }
  return mode;
}

/********************************************************************
 * Find the pb_graph_node given by a path, and if all the modes on the way
 * are physical modes.
 * Return nullptr and tell why if the path does not lead to a pb_graph_node
 *******************************************************************/
static t_pb_graph_node* find_pb_graph_node_by_path(
  const DeviceContext& vpr_device_ctx,
  const VprDeviceAnnotation& vpr_device_annotation, const PbPortPath& path,
  bool& in_physical_modes, std::string& error_message) {
  VTR_ASSERT(!path.pb_levels.empty());

  const PbPortPathLevel& root_level = path.pb_levels.front();
  t_pb_graph_node* pb_graph_node =
    find_root_pb_graph_node(vpr_device_ctx, root_level.pb_type_name);
  if (nullptr == pb_graph_node) {
    error_message = "'" + root_level.pb_type_name + "' is not a root pb_type";
    return nullptr;
  }
  size_t index = 0;
  if (!find_pb_level_index(root_level, 1, index, error_message)) {
    return nullptr;
  }

  in_physical_modes = true;
  for (size_t ilevel = 1; ilevel < path.pb_levels.size(); ++ilevel) {
    t_pb_type* pb_type = pb_graph_node->pb_type;
    if (is_primitive_pb_type(pb_type)) {
      error_message =
        "pb_type '" + std::string(pb_type->name) + "' is a primitive";
      return nullptr;
    }

    t_mode* mode =
      find_pb_level_mode(path.pb_levels[ilevel - 1], pb_type, error_message);
    if (nullptr == mode) {
      return nullptr;
    }
    /* A pb_type of an operating mode has no physical mode to compare to */
    if (in_physical_modes &&
        (mode != vpr_device_annotation.physical_mode(pb_type))) {
      in_physical_modes = false;
    }

    const PbPortPathLevel& child_level = path.pb_levels[ilevel];
    t_pb_type* child_pb_type =
      find_mode_child_pb_type(mode, child_level.pb_type_name.c_str());
    if (nullptr == child_pb_type) {
      error_message = "mode '" + std::string(mode->name) + "' of pb_type '" +
                      std::string(pb_type->name) + "' has no pb_type '" +
                      child_level.pb_type_name + "'";
      return nullptr;
    }
    if (!find_pb_level_index(child_level, child_pb_type->num_pb, index,
                             error_message)) {
      return nullptr;
    }
    size_t child_id = child_pb_type - mode->pb_type_children;
    pb_graph_node =
      &(pb_graph_node->child_pb_graph_nodes[mode->index][child_id][index]);
  }

  return pb_graph_node;
}

/********************************************************************
 * Find a pin of a port of a pb_graph_node. The pin must exist
 *******************************************************************/
static t_pb_graph_pin* find_pb_graph_node_pin(t_pb_graph_node* pb_graph_node,
                                              const t_port* port,
                                              const size_t& pin_number) {
  for (const auto* pins_by_port :
       {&pb_graph_node->pins_by_input_port, &pb_graph_node->pins_by_output_port,
        &pb_graph_node->pins_by_clock_port}) {
    for (const std::span<t_pb_graph_pin>& pins : *pins_by_port) {
      if ((pin_number < pins.size()) && (port == pins[pin_number].port)) {
        VTR_ASSERT(pin_number == (size_t)pins[pin_number].pin_number);
        return &(pins[pin_number]);
      }
    }
  }
  VTR_ASSERT_MSG(false, "Each pin of a pb_type port is in the pb_graph_node");
  return nullptr;
}

/********************************************************************
 * Find the pins of a port of a pb_graph_node, from the lowest bit up.
 * Return an empty vector and tell why if the port or a pin does not exist
 *******************************************************************/
static std::vector<t_pb_graph_pin*> find_pb_graph_node_port_pins(
  t_pb_graph_node* pb_graph_node, const PbPortPath& path,
  std::string& error_message) {
  std::vector<t_pb_graph_pin*> pins;

  t_port* port =
    find_pb_type_port(pb_graph_node->pb_type, path.port.get_name());
  if (nullptr == port) {
    error_message = "pb_type '" + std::string(pb_graph_node->pb_type->name) +
                    "' has no port '" + path.port.get_name() + "'";
    return pins;
  }

  size_t lsb = 0;
  size_t msb = port->num_pins - 1;
  if (path.has_pin_range) {
    lsb = path.port.get_lsb();
    msb = path.port.get_msb();
  }
  if (msb >= (size_t)port->num_pins) {
    error_message =
      "pin " + std::to_string(msb) + " of port '" + path.port.get_name() +
      "' is out of range [0:" + std::to_string(port->num_pins - 1) + "]";
    return pins;
  }

  for (size_t ipin = lsb; ipin <= msb; ++ipin) {
    pins.push_back(find_pb_graph_node_pin(pb_graph_node, port, ipin));
  }
  return pins;
}

/********************************************************************
 * Bind the pins of one annotation.
 * Return false and tell why if the annotation does not fit the VPR
 * architecture
 *******************************************************************/
static bool annotate_one_pb_port_annotation(
  const DeviceContext& vpr_device_ctx, const PbPortAnnotation& annotation,
  VprDeviceAnnotation& vpr_device_annotation, size_t& num_pins,
  std::string& error_message) {
  /* Find the two pb_graph_nodes */
  bool operating_in_physical_modes = false;
  t_pb_graph_node* operating_node = find_pb_graph_node_by_path(
    vpr_device_ctx, vpr_device_annotation, annotation.operating_path(),
    operating_in_physical_modes, error_message);
  if (nullptr == operating_node) {
    error_message = "operating port: " + error_message;
    return false;
  }
  bool physical_in_physical_modes = false;
  t_pb_graph_node* physical_node = find_pb_graph_node_by_path(
    vpr_device_ctx, vpr_device_annotation, annotation.physical_path(),
    physical_in_physical_modes, error_message);
  if (nullptr == physical_node) {
    error_message = "physical port: " + error_message;
    return false;
  }

  /* Root and primitive pb_types are bound elsewhere */
  for (t_pb_graph_node* node : {operating_node, physical_node}) {
    if (node->is_root() || is_primitive_pb_type(node->pb_type)) {
      error_message = "pb_type '" + std::string(node->pb_type->name) +
                      "' is a " + (node->is_root() ? "root" : "primitive") +
                      " pb_type; only the ports of the pb_types in between "
                      "can be annotated";
      return false;
    }
  }

  if (operating_in_physical_modes) {
    error_message =
      "the operating port is in the physical mode of each pb_type of its path";
    return false;
  }
  if (!physical_in_physical_modes) {
    error_message =
      "the physical port is not in the physical mode of each "
      "pb_type of its path";
    return false;
  }

  /* A block is repacked in its own physical modes */
  if (annotation.operating_path().pb_levels.front().pb_type_name !=
      annotation.physical_path().pb_levels.front().pb_type_name) {
    error_message = "the two ports are not in the same root pb_type";
    return false;
  }

  /* Find the pins and pair them */
  std::vector<t_pb_graph_pin*> operating_pins = find_pb_graph_node_port_pins(
    operating_node, annotation.operating_path(), error_message);
  if (operating_pins.empty()) {
    error_message = "operating port: " + error_message;
    return false;
  }
  std::vector<t_pb_graph_pin*> physical_pins = find_pb_graph_node_port_pins(
    physical_node, annotation.physical_path(), error_message);
  if (physical_pins.empty()) {
    error_message = "physical port: " + error_message;
    return false;
  }
  if (operating_pins.size() != physical_pins.size()) {
    error_message =
      "the operating port has " + std::to_string(operating_pins.size()) +
      " pins but the physical port has " + std::to_string(physical_pins.size());
    return false;
  }
  for (const t_pb_graph_pin* operating_pin : operating_pins) {
    if (nullptr !=
        vpr_device_annotation.annotated_physical_pb_graph_pin(operating_pin)) {
      error_message =
        "pin '" + operating_pin->to_string() + "' is already annotated";
      return false;
    }
  }

  for (size_t ipin = 0; ipin < operating_pins.size(); ++ipin) {
    vpr_device_annotation.add_annotated_physical_pb_graph_pin(
      operating_pins[ipin], physical_pins[ipin]);
  }
  num_pins = operating_pins.size();
  return true;
}

/********************************************************************
 * Bind each operating pin given by <pb_port_annotations> to its physical
 * pin. All the annotations which do not fit the VPR architecture are
 * reported.
 *
 * Note:
 * - This must be called after the physical modes are annotated, see
 *   annotate_pb_types()
 *******************************************************************/
int annotate_pb_port_annotations(
  const DeviceContext& vpr_device_ctx,
  const std::vector<PbPortAnnotation>& pb_port_annotations,
  VprDeviceAnnotation& vpr_device_annotation, const bool& verbose_output) {
  int status = CMD_EXEC_SUCCESS;
  size_t num_annotated_pins = 0;

  for (const PbPortAnnotation& annotation : pb_port_annotations) {
    std::string error_message;
    size_t num_pins = 0;
    if (!annotate_one_pb_port_annotation(vpr_device_ctx, annotation,
                                         vpr_device_annotation, num_pins,
                                         error_message)) {
      VTR_LOG_ERROR("Invalid pb_port annotation %s: %s\n",
                    annotation.to_string().c_str(), error_message.c_str());
      status = CMD_EXEC_FATAL_ERROR;
      continue;
    }
    num_annotated_pins += num_pins;
    VTR_LOGV(verbose_output, "Bind %lu pins of %s\n", num_pins,
             annotation.to_string().c_str());
  }

  VTR_LOGV(!pb_port_annotations.empty() && (CMD_EXEC_SUCCESS == status),
           "Bound %lu operating pins of non-primitive pb_types to physical "
           "pins\n",
           num_annotated_pins);

  return status;
}

} /* end namespace openfpga */
