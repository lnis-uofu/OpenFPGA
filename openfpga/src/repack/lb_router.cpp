/******************************************************************************
 * Memember functions for data structure LbRouter
 ******************************************************************************/
#include "lb_router.h"

#include <algorithm>

#include "lb_rr_graph_utils.h"
#include "pb_type_graph.h"
#include "pb_type_utils.h"
#include "physical_types.h"
#include "vpr_error.h"
#include "vpr_utils.h"
#include "vtr_assert.h"
#include "vtr_log.h"

/* begin namespace openfpga */
namespace openfpga {

/* Cost of routing a bit of a bus-based mux through another input set than the
 * one the mux should use. It is much larger than the intrinsic cost of a detour
 * inside the block. A bit that cannot use the set still finds a route, which
 * shows the conflict */
constexpr float BUS_MUX_OTHER_SET_COST = 500.;

/* Maximum number of iterations for a block where the bits of a bus-based mux
 * used different input sets. More are needed than for congestion alone, because
 * input sets are tried one after another */
constexpr int BUS_MUX_MAX_ITERATIONS = 200;

/* The present congestion factor grows in each iteration. Keep it in the range
 * of a float */
constexpr float MAX_PRES_CON_FAC = 1e15;

bool LbRouter::t_bus_mux::has_conflict() const {
  return 1 < std::count_if(set_occ.begin(), set_occ.end(),
                           [](const int& occ) { return 0 < occ; });
}

/**************************************************
 * Public Constructors
 *************************************************/
LbRouter::LbRouter(const LbRRGraph& lb_rr_graph,
                   t_logical_block_type_ptr lb_type) {
  routing_status_.resize(lb_rr_graph.nodes().size());
  explored_node_tb_.resize(lb_rr_graph.nodes().size());
  explore_id_index_ = 1;

  lb_type_ = lb_type;

  /* Default routing parameters */
  params_.max_iterations = 50;
  params_.pres_fac = 1;
  params_.pres_fac_mult = 2;
  params_.hist_fac = 0.3;

  is_routed_ = false;

  pres_con_fac_ = 1;

  build_bus_mux_lookup(lb_rr_graph);
}

/**************************************************
 * Public Accessors
 *************************************************/
LbRouter::net_range LbRouter::nets() const {
  return vtr::make_range(lb_net_ids_.begin(), lb_net_ids_.end());
}

AtomNetId LbRouter::net_atom_net_id(const NetId& net) const {
  VTR_ASSERT(true == valid_net_id(net));
  return lb_net_atom_net_ids_[net];
}

std::vector<LbRRNodeId> LbRouter::find_congested_rr_nodes(
  const LbRRGraph& lb_rr_graph) const {
  /* Validate if the rr_graph is the one we used to initialize the router */
  VTR_ASSERT(true == matched_lb_rr_graph(lb_rr_graph));

  std::vector<LbRRNodeId> congested_rr_nodes;

  for (const LbRRNodeId& inode : lb_rr_graph.nodes()) {
    if (routing_status_[inode].occ > lb_rr_graph.node_capacity(inode)) {
      congested_rr_nodes.push_back(inode);
    }
  }

  return congested_rr_nodes;
}

bool LbRouter::is_routed() const { return is_routed_; }

std::vector<LbRRNodeId> LbRouter::net_routed_nodes(const NetId& net) const {
  VTR_ASSERT(true == is_routed());
  VTR_ASSERT(true == valid_net_id(net));

  std::vector<LbRRNodeId> routed_nodes;

  for (size_t isrc = 0; isrc < lb_net_sources_[net].size(); ++isrc) {
    t_trace* rt_tree = lb_net_rt_trees_[net][isrc];
    if (nullptr == rt_tree) {
      return routed_nodes;
    }
    /* Walk through the routing tree of the net */
    rec_collect_trace_nodes(rt_tree, routed_nodes);
  }

  return routed_nodes;
}

std::vector<std::pair<LbRRNodeId, LbRRNodeId>> LbRouter::net_routed_edges(
  const NetId& net) const {
  VTR_ASSERT(true == is_routed());
  VTR_ASSERT(true == valid_net_id(net));

  std::vector<std::pair<LbRRNodeId, LbRRNodeId>> edges;

  /* Walk through the routing tree of each source of the net */
  for (const t_trace* rt_tree : lb_net_rt_trees_[net]) {
    if (nullptr == rt_tree) {
      continue;
    }
    rec_collect_trace_edges(rt_tree, edges);
  }

  return edges;
}

/**************************************************
 * Private accessors
 *************************************************/
bool LbRouter::is_route_success(const LbRRGraph& lb_rr_graph) const {
  /* Validate if the rr_graph is the one we used to initialize the router */
  VTR_ASSERT(true == matched_lb_rr_graph(lb_rr_graph));

  bool success = true;
  for (const LbRRNodeId& inode : lb_rr_graph.nodes()) {
    if (routing_status_[inode].occ > lb_rr_graph.node_capacity(inode)) {
      VTR_LOGV(lb_rr_graph.node_pb_graph_pin(inode),
               "Route failed due to overuse pin '%s': occupancy '%ld' > "
               "capacity '%ld'!\n",
               lb_rr_graph.node_pb_graph_pin(inode)->to_string().c_str(),
               routing_status_[inode].occ, lb_rr_graph.node_capacity(inode));
      success = false;
    }
  }
  for (const t_bus_mux& bus_mux : bus_muxes_) {
    if (bus_mux.has_conflict()) {
      success = false;
    }
  }

  return success;
}

float LbRouter::bus_mux_edge_cost(const LbRREdgeId& edge) const {
  if (0 > edge_bus_muxes_[edge]) {
    return 0.;
  }
  const t_bus_mux& bus_mux = bus_muxes_[edge_bus_muxes_[edge]];
  const int& set = edge_bus_mux_sets_[edge];
  if (0 <= bus_mux.preferred_set) {
    return (set == bus_mux.preferred_set) ? 0. : BUS_MUX_OTHER_SET_COST;
  }
  /* No conflict yet: follow the bits that are already routed */
  for (size_t iset = 0; iset < bus_mux.set_occ.size(); ++iset) {
    if (((int)iset != set) && (0 < bus_mux.set_occ[iset])) {
      return BUS_MUX_OTHER_SET_COST;
    }
  }
  return 0.;
}

void LbRouter::rec_find_bus_mux_set_nets(
  const t_trace* trace, const int& imux, const AtomNetId& atom_net,
  std::map<int, std::set<AtomNetId>>& set_nets) const {
  for (const t_trace& next : trace->next_nodes) {
    if (imux == edge_bus_muxes_[next.prev_edge]) {
      set_nets[edge_bus_mux_sets_[next.prev_edge]].insert(atom_net);
    }
    rec_find_bus_mux_set_nets(&next, imux, atom_net, set_nets);
  }
}

void LbRouter::report_bus_mux_conflicts(const LbRRGraph& lb_rr_graph,
                                        const AtomNetlist& atom_nlist) const {
  /* Validate if the rr_graph is the one we used to initialize the router */
  VTR_ASSERT(true == matched_lb_rr_graph(lb_rr_graph));

  for (size_t imux = 0; imux < bus_muxes_.size(); ++imux) {
    const t_bus_mux& bus_mux = bus_muxes_[imux];
    if (!bus_mux.has_conflict()) {
      continue;
    }
    VTR_LOG_ERROR(
      "All the bits of bus-based mux '%s' in '%s' share one select, but no "
      "routing with a single input set was found:\n",
      bus_mux.interconnect->name.c_str(),
      bus_mux.pb_graph_node->hierarchical_type_name().c_str());
    std::map<int, std::set<AtomNetId>> set_nets;
    for (const NetId& net : lb_net_ids_) {
      for (const t_trace* rt_tree : lb_net_rt_trees_[net]) {
        if (nullptr != rt_tree) {
          rec_find_bus_mux_set_nets(rt_tree, (int)imux,
                                    lb_net_atom_net_ids_[net], set_nets);
        }
      }
    }
    for (const auto& [set, nets] : set_nets) {
      VTR_LOG("\tInput set %d is used by the nets:\n", set);
      for (const AtomNetId& atom_net : nets) {
        VTR_LOG("\t\t%s\n", atom_nlist.net_name(atom_net).c_str());
      }
    }
  }
}

LbRouter::t_trace* LbRouter::find_node_in_rt(t_trace* rt,
                                             const LbRRNodeId& rt_index) {
  t_trace* cur;
  if (rt->current_node == rt_index) {
    return rt;
  } else {
    for (unsigned int i = 0; i < rt->next_nodes.size(); i++) {
      cur = find_node_in_rt(&rt->next_nodes[i], rt_index);
      if (cur != nullptr) {
        return cur;
      }
    }
  }
  return nullptr;
}

bool LbRouter::route_has_conflict(const LbRRGraph& lb_rr_graph,
                                  t_trace* rt) const {
  t_mode* cur_mode = nullptr;
  for (unsigned int i = 0; i < rt->next_nodes.size(); i++) {
    t_mode* new_mode = lb_rr_graph.edge_mode(rt->next_nodes[i].prev_edge);
    if (cur_mode != nullptr && cur_mode != new_mode) {
      return true;
    }
    if (route_has_conflict(lb_rr_graph, &rt->next_nodes[i]) == true) {
      return true;
    }
    cur_mode = new_mode;
  }

  return false;
}

bool LbRouter::rec_find_trace_path(const t_trace* trace, const LbRRNodeId& node,
                                   std::vector<LbRRNodeId>& path) const {
  path.push_back(trace->current_node);
  if (trace->current_node == node) {
    return true;
  }
  for (const t_trace& next : trace->next_nodes) {
    if (rec_find_trace_path(&next, node, path)) {
      return true;
    }
  }
  path.pop_back();
  return false;
}

bool LbRouter::check_sink_waypoints(const LbRRGraph& lb_rr_graph,
                                    const AtomNetlist& atom_nlist) const {
  bool valid = true;
  for (const NetId& net : lb_net_ids_) {
    for (size_t isink = 0; isink < lb_net_sinks_[net].size(); ++isink) {
      const std::vector<LbRRNodeId>& waypoints =
        lb_net_sink_waypoints_[net][isink];
      if (waypoints.empty()) {
        continue;
      }
      std::vector<LbRRNodeId> path;
      for (const t_trace* rt_tree : lb_net_rt_trees_[net]) {
        if ((nullptr != rt_tree) &&
            rec_find_trace_path(rt_tree, lb_net_sinks_[net][isink], path)) {
          break;
        }
      }
      /* The waypoints must be on the path in the given order */
      auto path_it = path.begin();
      for (const LbRRNodeId& waypoint : waypoints) {
        path_it = std::find(path_it, path.end(), waypoint);
        if (path_it == path.end()) {
          VTR_LOG_ERROR(
            "The route of net '%s' to pin '%s' does not go through pin "
            "'%s'\n",
            atom_nlist.net_name(lb_net_atom_net_ids_[net]).c_str(),
            lb_rr_graph.node_pb_graph_pin(lb_net_sinks_[net][isink])
              ->to_string()
              .c_str(),
            lb_rr_graph.node_pb_graph_pin(waypoint)->to_string().c_str());
          valid = false;
          break;
        }
      }
    }
  }
  return valid;
}

void LbRouter::rec_collect_trace_nodes(
  const t_trace* trace, std::vector<LbRRNodeId>& routed_nodes) const {
  if (routed_nodes.end() == std::find(routed_nodes.begin(), routed_nodes.end(),
                                      trace->current_node)) {
    routed_nodes.push_back(trace->current_node);
  }

  for (const t_trace& next : trace->next_nodes) {
    rec_collect_trace_nodes(&next, routed_nodes);
  }
}

void LbRouter::rec_collect_trace_edges(
  const t_trace* trace,
  std::vector<std::pair<LbRRNodeId, LbRRNodeId>>& edges) const {
  for (const t_trace& next : trace->next_nodes) {
    edges.push_back({trace->current_node, next.current_node});
    rec_collect_trace_edges(&next, edges);
  }
}

/**************************************************
 * Public mutators
 *************************************************/
LbRouter::NetId LbRouter::create_net_to_route(
  const std::vector<LbRRNodeId>& sources,
  const std::vector<LbRRNodeId>& terminals) {
  /* Create an new id */
  NetId net = NetId(lb_net_ids_.size());
  lb_net_ids_.push_back(net);

  /* Allocate other attributes */
  lb_net_atom_net_ids_.push_back(AtomNetId::INVALID());
  lb_net_atom_source_pins_.emplace_back();
  lb_net_atom_sink_pins_.emplace_back();

  lb_net_sources_.push_back(sources);
  lb_net_sinks_.push_back(terminals);
  lb_net_sink_waypoints_.emplace_back(terminals.size());
  lb_net_rt_trees_.push_back(std::vector<t_trace*>(sources.size(), nullptr));

  return net;
}

void LbRouter::add_net_atom_net_id(const NetId& net,
                                   const AtomNetId& atom_net) {
  VTR_ASSERT(true == valid_net_id(net));
  lb_net_atom_net_ids_[net] = atom_net;
}

void LbRouter::add_net_atom_pins(const NetId& net, const AtomPinId& src_pin,
                                 const std::vector<AtomPinId>& terminal_pins) {
  VTR_ASSERT(true == valid_net_id(net));
  lb_net_atom_sink_pins_[net] = terminal_pins;
  lb_net_atom_source_pins_[net] = std::vector<AtomPinId>(1, src_pin);
}

void LbRouter::set_net_sink_waypoints(
  const NetId& net, const size_t& isink,
  const std::vector<LbRRNodeId>& waypoints) {
  VTR_ASSERT(true == valid_net_id(net));
  VTR_ASSERT(isink < lb_net_sink_waypoints_[net].size());
  lb_net_sink_waypoints_[net][isink] = waypoints;
}

void LbRouter::set_physical_pb_modes(
  const LbRRGraph& lb_rr_graph, const VprDeviceAnnotation& device_annotation) {
  /* Go through each node in the routing resource graph
   * Find the physical mode of each pb_graph_pin that is binded to the node
   * For input pins, the physical mode is a mode of its parent pb_type
   * For output pins, the physical mode is a mode of the parent pb_type of its
   * parent
   */
  for (const LbRRNodeId& node : lb_rr_graph.nodes()) {
    t_pb_graph_pin* pb_pin = lb_rr_graph.node_pb_graph_pin(node);
    if (nullptr == pb_pin) {
      routing_status_[node].mode = nullptr;
    } else {
      if (IN_PORT == pb_pin->port->type) {
        routing_status_[node].mode =
          device_annotation.physical_mode(pb_pin->parent_node->pb_type);
      } else {
        VTR_ASSERT(OUT_PORT == pb_pin->port->type);
        /* For top-level pb_graph node, the physical mode is nullptr */
        if (true == pb_pin->parent_node->is_root()) {
          routing_status_[node].mode = nullptr;
        } else {
          routing_status_[node].mode = device_annotation.physical_mode(
            pb_pin->parent_node->parent_pb_graph_node->pb_type);
          /* TODO: need to think about how to handle INOUT ports !!! */
        }
      }
    }
  }
}

bool LbRouter::try_route_segment(
  const LbRRGraph& lb_rr_graph, const AtomNetlist& atom_nlist,
  const NetId& net_idx, t_expansion_node& exp_node, const size_t& isrc,
  const size_t& isink, const LbRRNodeId& from_node,
  const LbRRNodeId& target_node, const bool& verbosity) {
  pq_.clear();

  /* Get lowest cost next node, repeat until a path is found or if it is
   * impossible to route */
  expand_rt(net_idx, net_idx, isrc, from_node);

  /* If we managed to expand the nodes to the target, routing for this target is
   * done. If not, we failed in routing. Therefore, the output of
   * try_expand_nodes() is inverted
   */
  bool routed =
    !try_expand_nodes(atom_nlist, lb_rr_graph, net_idx, exp_node, isrc, isink,
                      target_node, mode_status_.expand_all_modes, verbosity);

  /* Do not retry by expanding all the modes: the graph has only the physical
   * modes when repacking */

  if (true == routed) {
    /* Target is routed, add this to the route tree, clear data structures, and
     * keep going */
    VTR_ASSERT(exp_node.node_index == target_node);
    routed =
      !add_to_rt(lb_net_rt_trees_[net_idx][isrc], exp_node.node_index, net_idx);
  }

  if (false == routed) {
    VTR_LOGV(verbosity,
             "Routing was impossible from source pin '%s' to pin '%s'!\n",
             lb_rr_graph.node_pb_graph_pin(lb_net_sources_[net_idx][isrc])
               ->to_string()
               .c_str(),
             lb_rr_graph.node_pb_graph_pin(target_node)->to_string().c_str());
  } else if (mode_status_.expand_all_modes) {
    routed = !route_has_conflict(lb_rr_graph, lb_net_rt_trees_[net_idx][isrc]);
    if (false == routed) {
      VTR_LOGV(verbosity, "Routing was impossible due to modes!\n");
    }
  }

  /* Increment explored node indices only when routing is successful */
  if (true == routed) {
    explore_id_index_++;
    if (explore_id_index_ > 2000000000) {
      /* overflow protection */
      for (const LbRRNodeId& id : lb_rr_graph.nodes()) {
        explored_node_tb_[id].explored_id = UNDEFINED;
        explored_node_tb_[id].enqueue_id = UNDEFINED;
        explore_id_index_ = 1;
      }
    }
  } else {
    /* Route failed, reset the explore id index */
    reset_explored_node_tb();
    for (const LbRRNodeId& id : lb_rr_graph.nodes()) {
      explored_node_tb_[id].explored_id = UNDEFINED;
      explored_node_tb_[id].enqueue_id = UNDEFINED;
      explore_id_index_ = 1;
    }
  }

  return routed;
}

bool LbRouter::try_route_sink(const LbRRGraph& lb_rr_graph,
                              const AtomNetlist& atom_nlist,
                              const NetId& net_idx, t_expansion_node& exp_node,
                              const size_t& isrc, const size_t& isink,
                              const bool& verbosity) {
  /* Route to each waypoint in turn. Each part starts at or below the previous
   * waypoint, so that the sink is reached through all of them. A waypoint may
   * already be in the tree, when another sink shares it */
  LbRRNodeId from_node = lb_net_sources_[net_idx][isrc];
  for (const LbRRNodeId& waypoint : lb_net_sink_waypoints_[net_idx][isink]) {
    if (false == try_route_segment(lb_rr_graph, atom_nlist, net_idx, exp_node,
                                   isrc, isink, from_node, waypoint,
                                   verbosity)) {
      return false;
    }
    from_node = waypoint;
  }
  return try_route_segment(lb_rr_graph, atom_nlist, net_idx, exp_node, isrc,
                           isink, from_node, lb_net_sinks_[net_idx][isink],
                           verbosity);
}

void LbRouter::route_net_sinks(const LbRRGraph& lb_rr_graph,
                               const AtomNetlist& atom_nlist,
                               const NetId& net_idx, t_expansion_node& exp_node,
                               const size_t& isrc,
                               std::vector<bool>& sink_routed,
                               const bool& verbosity) {
  std::vector<size_t> sinks_to_route;
  bool has_waypoints = false;
  for (size_t isink = 0; isink < sink_routed.size(); ++isink) {
    /* Skip routed sinks */
    if (true == sink_routed[isink]) {
      continue;
    }
    sinks_to_route.push_back(isink);
    has_waypoints |= !lb_net_sink_waypoints_[net_idx][isink].empty();
  }

  /* A sink can take a node that another sink needs below its waypoints. Then
   * the other sink cannot be routed, although there is a route for both of
   * them. In this case, start again with the sink that failed. The number of
   * tries is limited to the number of sinks */
  for (size_t itry = 0; itry < sinks_to_route.size(); ++itry) {
    auto failed_sink = sinks_to_route.end();
    for (auto it = sinks_to_route.begin(); it != sinks_to_route.end(); ++it) {
      sink_routed[*it] = try_route_sink(lb_rr_graph, atom_nlist, net_idx,
                                        exp_node, isrc, *it, verbosity);
      if ((false == sink_routed[*it]) && has_waypoints) {
        failed_sink = it;
        break;
      }
    }
    /* A sink that cannot be routed on its own cannot be routed at all */
    if ((failed_sink == sinks_to_route.end()) ||
        (failed_sink == sinks_to_route.begin()) ||
        (itry + 1 == sinks_to_route.size())) {
      return;
    }
    for (const size_t& isink : sinks_to_route) {
      sink_routed[isink] = false;
    }
    std::rotate(sinks_to_route.begin(), failed_sink, failed_sink + 1);
    free_net_rt(lb_net_rt_trees_[net_idx][isrc]);
    lb_net_rt_trees_[net_idx][isrc] = nullptr;
    add_source_to_rt(net_idx, isrc);
  }
}

bool LbRouter::try_route_net(
  const LbRRGraph& lb_rr_graph, const AtomNetlist& atom_nlist,
  const NetId& net_idx, t_expansion_node& exp_node,
  std::unordered_map<const t_pb_graph_node*, const t_mode*>& mode_map,
  const bool& verbosity) {
  /* Quick check: if all the net can be skipped, we return route succeed */
  bool skip_route = true;
  for (size_t isrc = 0; isrc < lb_net_sources_[net_idx].size(); ++isrc) {
    if (false ==
        is_skip_route_net(lb_rr_graph, lb_net_rt_trees_[net_idx][isrc])) {
      skip_route = false;
      break;
    }
  }
  if (true == skip_route) {
    return true;
  }

  std::vector<bool> sink_routed(lb_net_sinks_[net_idx].size(), false);

  for (size_t isrc = 0; isrc < lb_net_sources_[net_idx].size(); ++isrc) {
    if (true ==
        is_skip_route_net(lb_rr_graph, lb_net_rt_trees_[net_idx][isrc])) {
      continue;
    }

    commit_remove_rt(lb_rr_graph, lb_net_rt_trees_[net_idx][isrc], RT_REMOVE,
                     mode_map);
    free_net_rt(lb_net_rt_trees_[net_idx][isrc]);
    lb_net_rt_trees_[net_idx][isrc] = nullptr;
    add_source_to_rt(net_idx, isrc);

    /* Route each sink of net */
    route_net_sinks(lb_rr_graph, atom_nlist, net_idx, exp_node, isrc,
                    sink_routed, verbosity);

    /* If any sinks are managed to be routed, we will try to save(commit)
     * results to route tree. During this process, we will check if there is any
     * nodes using different modes under the same pb_type
     * If so, we have conflicts and routing is considered to be failure
     */
    bool any_sink_routed = false;
    for (size_t isink = 0; isink < sink_routed.size(); ++isink) {
      if (true == sink_routed[isink]) {
        any_sink_routed = true;
        break;
      }
    }
    if (true == any_sink_routed) {
      commit_remove_rt(lb_rr_graph, lb_net_rt_trees_[net_idx][isrc], RT_COMMIT,
                       mode_map);
      if (true == mode_status_.is_mode_conflict) {
        VTR_LOGV(verbosity,
                 "Route fail due to mode conflicts when commiting the routing "
                 "tree!\n");
        for (size_t isink = 0; isink < sink_routed.size(); ++isink) {
          /* Change routed sinks to failure */
          if (true == sink_routed[isink]) {
            sink_routed[isink] = false;
          }
        }
      }
    }
  }

  /* Check the routing status for all the sinks */
  bool route_succeed = true;
  for (size_t isink = 0; isink < sink_routed.size(); ++isink) {
    if (false == sink_routed[isink]) {
      route_succeed = false;
      VTR_LOGV(verbosity, "Routing failed for sink pin '%s'!\n",
               lb_rr_graph.node_pb_graph_pin(lb_net_sinks_[net_idx][isink])
                 ->to_string()
                 .c_str());
      break;
    }
  }

  return route_succeed;
}

bool LbRouter::try_route(const LbRRGraph& lb_rr_graph,
                         const AtomNetlist& atom_nlist, const bool& verbosity) {
  /* Validate if the rr_graph is the one we used to initialize the router */
  VTR_ASSERT(true == matched_lb_rr_graph(lb_rr_graph));

  /* Ensure each net to be routed is valid */
  for (const NetId& net : lb_net_ids_) {
    VTR_ASSERT(true == check_net(lb_rr_graph, atom_nlist, net));
  }

  is_routed_ = false;

  bool is_impossible = false;

  mode_status_.is_mode_conflict = false;
  mode_status_.try_expand_all_modes = false;

  t_expansion_node exp_node;

  reset_explored_node_tb();

  /* Reset current routing */
  reset_net_rt();
  reset_routing_status();
  reset_bus_muxes();

  std::unordered_map<const t_pb_graph_node*, const t_mode*> mode_map;

  /* Iteratively remove congestion until a successful route is found.
   * Cap the total number of iterations tried so that if a solution does not
   * exist, then the router won't run indefinitely */
  pres_con_fac_ = params_.pres_fac;
  int max_iterations = params_.max_iterations;
  for (int iter = 0; iter < max_iterations && !is_routed_ && !is_impossible;
       iter++) {
    unsigned int inet;
    /* Iterate across all nets internal to logic block */
    for (inet = 0; inet < lb_net_ids_.size() && !is_impossible; inet++) {
      NetId net_idx = NetId(inet);

      if (false == try_route_net(lb_rr_graph, atom_nlist, net_idx, exp_node,
                                 mode_map, verbosity)) {
        is_impossible = true;
      }
    }

    if (!is_impossible) {
      is_routed_ = is_route_success(lb_rr_graph);
      if (!is_routed_) {
        update_bus_mux_preferred_sets(iter);
        if (0 <= first_bus_mux_conflict_iter_) {
          max_iterations = std::max(max_iterations, BUS_MUX_MAX_ITERATIONS);
        }
      }
    } else {
      --inet;
      VTR_LOG(
        "Net %lu '%s' is impossible to route within proposed %s cluster\n",
        inet, atom_nlist.net_name(lb_net_atom_net_ids_[NetId(inet)]).c_str(),
        lb_type_->name.c_str());
      VTR_LOG("\tNet source pin:\n");
      for (size_t isrc = 0; isrc < lb_net_sources_[NetId(inet)].size();
           ++isrc) {
        VTR_LOG(
          "\t\t%s\n",
          lb_rr_graph.node_pb_graph_pin(lb_net_sources_[NetId(inet)][isrc])
            ->to_string()
            .c_str());
      }
      VTR_LOG("\tNet sink pins:\n");
      for (size_t isink = 0; isink < lb_net_sinks_[NetId(inet)].size();
           ++isink) {
        VTR_LOG(
          "\t\t%s\n",
          lb_rr_graph.node_pb_graph_pin(lb_net_sinks_[NetId(inet)][isink])
            ->to_string()
            .c_str());
        for (const LbRRNodeId& waypoint :
             lb_net_sink_waypoints_[NetId(inet)][isink]) {
          VTR_LOG("\t\t\tthrough %s\n",
                  lb_rr_graph.node_pb_graph_pin(waypoint)->to_string().c_str());
        }
      }
      VTR_LOG("Please check your architecture XML to see if it is routable\n");
      if (std::any_of(lb_net_sink_waypoints_[NetId(inet)].begin(),
                      lb_net_sink_waypoints_[NetId(inet)].end(),
                      [](const std::vector<LbRRNodeId>& waypoints) {
                        return !waypoints.empty();
                      })) {
        VTR_LOG(
          "The pins listed with 'through' are given by the "
          "<pb_port_annotations> of the OpenFPGA architecture. Please check "
          "that the physical mode has a path through them\n");
      }

      is_routed_ = false;
    }
    pres_con_fac_ =
      std::min(pres_con_fac_ * params_.pres_fac_mult, MAX_PRES_CON_FAC);
  }

  if (!is_routed_ && !is_impossible) {
    report_bus_mux_conflicts(lb_rr_graph, atom_nlist);
  }

  if (is_routed_ && (false == check_sink_waypoints(lb_rr_graph, atom_nlist))) {
    is_routed_ = false;
  }

  /* TODO:
   * Let user to decide to how proceed upon the routing results:
   * - route success: save the results through public accessors to lb_nets_
   *                  print the route results to files
   * - route fail: report all the congestion nodes
   */
  return is_routed_;
}

/**************************************************
 * Private mutators
 *************************************************/
void LbRouter::fix_duplicate_equivalent_pins(const AtomContext& atom_ctx,
                                             const LbRRGraph& lb_rr_graph) {
  for (const NetId& ilb_net : lb_net_ids_) {
    // Collect all the sink terminals indicies which target a particular node
    std::map<LbRRNodeId, std::vector<int>> duplicate_terminals;
    for (size_t iterm = 0; iterm < lb_net_sinks_[ilb_net].size(); ++iterm) {
      LbRRNodeId node = lb_net_sinks_[ilb_net][iterm];

      duplicate_terminals[node].push_back(iterm);
    }

    for (auto kv : duplicate_terminals) {
      if (kv.second.size() < 2) continue;  // Only process duplicates

      // Remap all the duplicate terminals so they target the pin instead of the
      // sink
      for (size_t idup_term = 0; idup_term < kv.second.size(); ++idup_term) {
        int iterm =
          kv.second[idup_term];  // The index in terminals which is duplicated

        VTR_ASSERT(lb_net_atom_sink_pins_[ilb_net].size() ==
                   lb_net_sinks_[ilb_net].size());
        AtomPinId atom_pin = lb_net_atom_sink_pins_[ilb_net][iterm];
        VTR_ASSERT(atom_pin);

        const t_pb_graph_pin* pb_graph_pin = find_pb_graph_pin(
          atom_ctx.netlist(), atom_ctx.lookup().atom_pb_bimap(), atom_pin);
        VTR_ASSERT(pb_graph_pin);

        if (pb_graph_pin->port->equivalent == PortEquivalence::NONE)
          continue;  // Only need to remap equivalent ports

        // Remap this terminal to an explicit pin instead of the common sink
        LbRRNodeId pin_index =
          lb_rr_graph.find_node(e_lb_rr_type::INTERMEDIATE, pb_graph_pin);
        VTR_ASSERT(true == lb_rr_graph.valid_node_id(pin_index));

        VTR_LOG_WARN(
          "Found duplicate nets connected to logically equivalent pins. "
          "Remapping intra lb net %d (atom net %zu '%s') from common sink "
          "pb_route %d to fixed pin pb_route %d\n",
          size_t(ilb_net), size_t(lb_net_atom_net_ids_[ilb_net]),
          atom_ctx.netlist().net_name(lb_net_atom_net_ids_[ilb_net]).c_str(),
          kv.first, size_t(pin_index));

        VTR_ASSERT(
          1 == lb_rr_graph
                 .node_out_edges(
                   pin_index, &(pb_graph_pin->parent_node->pb_type->modes[0]))
                 .size());
        LbRRNodeId sink_index =
          lb_rr_graph.edge_sink_node(lb_rr_graph.node_out_edges(
            pin_index, &(pb_graph_pin->parent_node->pb_type->modes[0]))[0]);
        VTR_ASSERT(e_lb_rr_type::SINK == lb_rr_graph.node_type(sink_index));
        VTR_ASSERT_MSG(sink_index == lb_net_sinks_[ilb_net][iterm],
                       "Remapped pin must be connected to original sink");

        // Change the target
        lb_net_sinks_[ilb_net][iterm] = pin_index;
      }
    }
  }
}

// Check one edge for mode conflict.
bool LbRouter::check_edge_for_route_conflicts(
  std::unordered_map<const t_pb_graph_node*, const t_mode*>& mode_map,
  const t_pb_graph_pin* driver_pin, const t_pb_graph_pin* pin) {
  if (driver_pin == nullptr) {
    return false;
  }

  // Only check pins that are OUT_PORTs.
  if (pin == nullptr || pin->port == nullptr || pin->port->type != OUT_PORT) {
    return false;
  }
  VTR_ASSERT(!pin->port->is_clock);

  auto* pb_graph_node = pin->parent_node;
  VTR_ASSERT(pb_graph_node->pb_type == pin->port->parent_pb_type);

  const t_pb_graph_edge* edge = get_edge_between_pins(driver_pin, pin);
  VTR_ASSERT(edge != nullptr);

  auto mode_of_edge = edge->interconnect->parent_mode_index;
  auto* mode = &pb_graph_node->pb_type->modes[mode_of_edge];

  auto result = mode_map.insert(std::make_pair(pb_graph_node, mode));
  if (!result.second) {
    if (result.first->second != mode) {
      VTR_LOG(
        "Differing modes for block. Got %s mode, while previously was %s for "
        "interconnect %s.\n",
        mode->name, result.first->second->name,
        edge->interconnect->name.c_str());
      // The illegal mode is added to the pb_graph_node as it resulted in a
      // conflict during atom-to-atom routing. This mode cannot be used in the
      // consequent cluster generation try.
      auto it = illegal_modes_.find(pb_graph_node);
      if (it == illegal_modes_.end()) {
        illegal_modes_[pb_graph_node].push_back(result.first->second);
      } else {
        if (std::find(illegal_modes_.at(pb_graph_node).begin(),
                      illegal_modes_.at(pb_graph_node).end(),
                      result.first->second) ==
            illegal_modes_.at(pb_graph_node).end()) {
          it->second.push_back(result.first->second);
        }
      }

      // If the number of illegal modes equals the number of available mode for
      // a specific pb_graph_node it means that no cluster can be generated.
      // This resuts in a fatal error.
      if ((int)illegal_modes_.at(pb_graph_node).size() >=
          pb_graph_node->pb_type->num_modes) {
        VPR_FATAL_ERROR(
          VPR_ERROR_PACK,
          "There are no more available modes to be used. Routing Failed!");
      }

      return true;
    }
  }

  return false;
}

void LbRouter::commit_remove_rt(
  const LbRRGraph& lb_rr_graph, t_trace* rt, const e_commit_remove& op,
  std::unordered_map<const t_pb_graph_node*, const t_mode*>& mode_map) {
  int incr;

  if (nullptr == rt) {
    return;
  }

  LbRRNodeId inode = rt->current_node;

  /* Determine if node is being used or removed */
  if (op == RT_COMMIT) {
    incr = 1;
    if (routing_status_[inode].occ >= lb_rr_graph.node_capacity(inode)) {
      routing_status_[inode].historical_usage +=
        (routing_status_[inode].occ - lb_rr_graph.node_capacity(inode) +
         1); /* store historical overuse */
    }
  } else {
    incr = -1;
    explored_node_tb_[inode].inet = NetId::INVALID();
  }

  routing_status_[inode].occ += incr;
  VTR_ASSERT(routing_status_[inode].occ >= 0);

  t_pb_graph_pin* driver_pin = lb_rr_graph.node_pb_graph_pin(inode);

  /* Recursively update route tree */
  for (unsigned int i = 0; i < rt->next_nodes.size(); i++) {
    // Check to see if there is no mode conflict between previous nets.
    // A conflict is present if there are differing modes between a
    // pb_graph_node and its children.
    if (op == RT_COMMIT && mode_status_.try_expand_all_modes) {
      const LbRRNodeId& node = rt->next_nodes[i].current_node;
      t_pb_graph_pin* pin = lb_rr_graph.node_pb_graph_pin(node);

      if (check_edge_for_route_conflicts(mode_map, driver_pin, pin)) {
        mode_status_.is_mode_conflict = true;
      }
    }

    /* Update the input sets in use of the bus-based mux */
    const LbRREdgeId& edge = rt->next_nodes[i].prev_edge;
    if (0 <= edge_bus_muxes_[edge]) {
      int& set_occ =
        bus_muxes_[edge_bus_muxes_[edge]].set_occ[edge_bus_mux_sets_[edge]];
      set_occ += incr;
      VTR_ASSERT(set_occ >= 0);
    }

    commit_remove_rt(lb_rr_graph, &rt->next_nodes[i], op, mode_map);
  }
}

bool LbRouter::is_skip_route_net(const LbRRGraph& lb_rr_graph, t_trace* rt) {
  /* Validate if the rr_graph is the one we used to initialize the router */
  VTR_ASSERT(true == matched_lb_rr_graph(lb_rr_graph));

  if (rt == nullptr) {
    return false; /* Net is not routed, therefore must route net */
  }

  LbRRNodeId inode = rt->current_node;

  /* Determine if node is overused */
  if (routing_status_[inode].occ > lb_rr_graph.node_capacity(inode)) {
    /* Conflict between this net and another net at this node, reroute net */
    return false;
  }

  /* Recursively check that rest of route tree does not have a conflict */
  for (unsigned int i = 0; i < rt->next_nodes.size(); i++) {
    /* The bits of a bus-based mux use different input sets, or should all move
     * to another one, reroute net */
    const LbRREdgeId& edge = rt->next_nodes[i].prev_edge;
    if (0 <= edge_bus_muxes_[edge]) {
      const t_bus_mux& bus_mux = bus_muxes_[edge_bus_muxes_[edge]];
      if (bus_mux.has_conflict() ||
          ((0 <= bus_mux.preferred_set) &&
           (edge_bus_mux_sets_[edge] != bus_mux.preferred_set))) {
        return false;
      }
    }
    if (!is_skip_route_net(lb_rr_graph, &rt->next_nodes[i])) {
      return false;
    }
  }

  /* No conflict, this net's current route is legal, skip routing this net */
  return true;
}

bool LbRouter::add_to_rt(t_trace* rt, const LbRRNodeId& node_index,
                         const NetId& irt_net) {
  std::vector<std::pair<LbRRNodeId, LbRREdgeId>> trace_forward;
  t_trace* link_node;
  t_trace curr_node;

  /* Store path all the way back to route tree */
  LbRRNodeId rt_index = node_index;
  while (explored_node_tb_[rt_index].inet != irt_net) {
    trace_forward.push_back({rt_index, explored_node_tb_[rt_index].prev_edge});
    rt_index = explored_node_tb_[rt_index].prev_index;
    VTR_ASSERT(rt_index != LbRRNodeId::INVALID());
  }

  /* Find rt_index on the route tree */
  link_node = find_node_in_rt(rt, rt_index);
  if (link_node == nullptr) {
    VTR_LOG("Link node is nullptr. Routing impossible");
    return true;
  }

  /* Add path to root tree */
  while (!trace_forward.empty()) {
    curr_node.current_node = trace_forward.back().first;
    curr_node.prev_edge = trace_forward.back().second;
    link_node->next_nodes.push_back(curr_node);
    link_node = &link_node->next_nodes.back();
    trace_forward.pop_back();
  }

  return false;
}

void LbRouter::add_source_to_rt(const NetId& inet, const size_t& isrc) {
  /* TODO: Validate net id */
  VTR_ASSERT(nullptr == lb_net_rt_trees_[inet][isrc]);
  lb_net_rt_trees_[inet][isrc] = new t_trace;
  lb_net_rt_trees_[inet][isrc]->current_node = lb_net_sources_[inet][isrc];
}

void LbRouter::expand_rt_rec(t_trace* rt, const LbRRNodeId& prev_index,
                             const NetId& irt_net,
                             const int& explore_id_index) {
  t_expansion_node enode;

  /* Perhaps should use a cost other than zero */
  enode.cost = 0;
  enode.node_index = rt->current_node;
  enode.prev_index = prev_index;
  enode.prev_edge = rt->prev_edge;
  pq_.push(enode);
  explored_node_tb_[enode.node_index].inet = irt_net;
  explored_node_tb_[enode.node_index].explored_id = UNDEFINED;
  explored_node_tb_[enode.node_index].enqueue_id = explore_id_index;
  explored_node_tb_[enode.node_index].enqueue_cost = 0;
  explored_node_tb_[enode.node_index].prev_index = prev_index;
  explored_node_tb_[enode.node_index].prev_edge = rt->prev_edge;

  for (unsigned int i = 0; i < rt->next_nodes.size(); i++) {
    expand_rt_rec(&rt->next_nodes[i], rt->current_node, irt_net,
                  explore_id_index);
  }
}

void LbRouter::block_rt_rec(const t_trace* rt, const LbRRNodeId& except_node) {
  if (rt->current_node == except_node) {
    return;
  }
  /* Neither add the node to the queue nor expand it during this search */
  t_explored_node_stats& explored_node = explored_node_tb_[rt->current_node];
  explored_node.explored_id = explore_id_index_;
  explored_node.enqueue_id = explore_id_index_;
  explored_node.enqueue_cost = 0;

  for (const t_trace& next : rt->next_nodes) {
    block_rt_rec(&next, except_node);
  }
}

void LbRouter::expand_rt(const NetId& inet, const NetId& irt_net,
                         const size_t& isrc, const LbRRNodeId& from_node) {
  VTR_ASSERT(pq_.empty());

  t_trace* rt = lb_net_rt_trees_[inet][isrc];
  t_trace* from_rt = find_node_in_rt(rt, from_node);
  VTR_ASSERT(nullptr != from_rt);

  block_rt_rec(rt, from_node);
  expand_rt_rec(from_rt, LbRRNodeId::INVALID(), irt_net, explore_id_index_);
}

void LbRouter::expand_edges(const LbRRGraph& lb_rr_graph, t_mode* mode,
                            const LbRRNodeId& cur_inode, float cur_cost,
                            int net_fanout) {
  /* Validate if the rr_graph is the one we used to initialize the router */
  VTR_ASSERT(true == matched_lb_rr_graph(lb_rr_graph));

  t_expansion_node enode;
  int usage;
  float incr_cost;

  for (const LbRREdgeId& iedge : lb_rr_graph.node_out_edges(cur_inode, mode)) {
    /* Init new expansion node */
    enode.prev_index = cur_inode;
    enode.prev_edge = iedge;
    enode.node_index = lb_rr_graph.edge_sink_node(iedge);
    enode.cost = cur_cost;

    /* Determine incremental cost of using expansion node */
    usage = routing_status_[enode.node_index].occ + 1 -
            lb_rr_graph.node_capacity(enode.node_index);
    incr_cost = lb_rr_graph.node_intrinsic_cost(enode.node_index);
    incr_cost += lb_rr_graph.edge_intrinsic_cost(iedge);
    incr_cost +=
      params_.hist_fac * routing_status_[enode.node_index].historical_usage;
    if (usage > 0) {
      incr_cost *= (usage * pres_con_fac_);
    }

    /* Adjust cost so that higher fanout nets prefer higher fanout routing nodes
     * while lower fanout nets prefer lower fanout routing nodes */
    float fanout_factor = 1.0;
    t_mode* next_mode = routing_status_[enode.node_index].mode;
    /* Assume first mode if a mode hasn't been forced. */
    if (nullptr == next_mode) {
      /* If the node is mapped to a nullptr pb_graph_pin, this is a special
       * SINK. Use nullptr mode */
      if (nullptr == lb_rr_graph.node_pb_graph_pin(enode.node_index)) {
        next_mode = nullptr;
      } else if (true == is_primitive_pb_type(
                           lb_rr_graph.node_pb_graph_pin(enode.node_index)
                             ->parent_node->pb_type)) {
        /* For primitive node, we give nullptr as default */
        next_mode = nullptr;
      } else {
        next_mode = &(lb_rr_graph.node_pb_graph_pin(enode.node_index)
                        ->parent_node->pb_type->modes[0]);
      }
    }
    if (lb_rr_graph.node_out_edges(enode.node_index, next_mode).size() > 1) {
      fanout_factor = 0.85 + (0.25 / net_fanout);
    } else {
      fanout_factor = 1.15 - (0.25 / net_fanout);
    }

    incr_cost *= fanout_factor;
    /* Not a congestion of the node, so it does not scale with its cost */
    incr_cost += bus_mux_edge_cost(iedge);
    enode.cost = cur_cost + incr_cost;

    /* Add to queue if cost is lower than lowest cost path to this enode */
    if (explored_node_tb_[enode.node_index].enqueue_id == explore_id_index_) {
      if (enode.cost < explored_node_tb_[enode.node_index].enqueue_cost) {
        pq_.push(enode);
        /*
        if (nullptr != lb_rr_graph.node_pb_graph_pin(enode.node_index)) {
          VTR_LOG("Added node '%s' to priority queue\n",
                  lb_rr_graph.node_pb_graph_pin(enode.node_index)->to_string().c_str());
        }
         */
      }
    } else {
      explored_node_tb_[enode.node_index].enqueue_id = explore_id_index_;
      explored_node_tb_[enode.node_index].enqueue_cost = enode.cost;
      pq_.push(enode);
      /*
      if (nullptr != lb_rr_graph.node_pb_graph_pin(enode.node_index)) {
        VTR_LOG("Added node '%s' to priority queue\n",
                lb_rr_graph.node_pb_graph_pin(enode.node_index)->to_string().c_str());
      }
       */
    }
  }
}

void LbRouter::expand_node(const LbRRGraph& lb_rr_graph,
                           const t_expansion_node& exp_node,
                           const int& net_fanout) {
  /* Validate if the rr_graph is the one we used to initialize the router */
  VTR_ASSERT(true == matched_lb_rr_graph(lb_rr_graph));

  t_expansion_node enode;

  LbRRNodeId cur_node = exp_node.node_index;
  float cur_cost = exp_node.cost;
  t_mode* mode = routing_status_[cur_node].mode;
  if (nullptr == mode) {
    if (nullptr == lb_rr_graph.node_pb_graph_pin(cur_node)) {
      mode = nullptr;
    } else if (true ==
               is_primitive_pb_type(lb_rr_graph.node_pb_graph_pin(cur_node)
                                      ->parent_node->pb_type)) {
      mode = nullptr;
    } else {
      mode = &(lb_rr_graph.node_pb_graph_pin(cur_node)
                 ->parent_node->pb_type->modes[0]);
    }
  }

  /*
  if (nullptr != mode) {
    VTR_LOGV(lb_rr_graph.node_pb_graph_pin(cur_node),
             "Expand node '%s' by considering mode '%s'\n",
             lb_rr_graph.node_pb_graph_pin(cur_node)->to_string().c_str(),
             mode->name);
  }
   */
  expand_edges(lb_rr_graph, mode, cur_node, cur_cost, net_fanout);
}

void LbRouter::expand_node_all_modes(const LbRRGraph& lb_rr_graph,
                                     const t_expansion_node& exp_node,
                                     const int& net_fanout) {
  /* Validate if the rr_graph is the one we used to initialize the router */
  VTR_ASSERT(true == matched_lb_rr_graph(lb_rr_graph));

  LbRRNodeId cur_inode = exp_node.node_index;
  float cur_cost = exp_node.cost;
  t_mode* cur_mode = routing_status_[cur_inode].mode;
  auto* pin = lb_rr_graph.node_pb_graph_pin(cur_inode);

  for (const LbRREdgeId& edge : lb_rr_graph.node_out_edges(cur_inode)) {
    t_mode* mode = lb_rr_graph.edge_mode(edge);
    /* If a mode has been forced, only add edges from that mode, otherwise add
     * edges from all modes. */
    if (cur_mode != nullptr && mode != cur_mode) {
      continue;
    }

    /* Check whether a mode is illegal. If it is then the node will not be
     * expanded */
    bool is_illegal = false;
    if (pin != nullptr) {
      auto* pb_graph_node = pin->parent_node;
      if (0 == illegal_modes_.count(pb_graph_node)) {
        continue;
      }
      for (auto illegal_mode : illegal_modes_.at(pb_graph_node)) {
        if (mode == illegal_mode) {
          is_illegal = true;
          break;
        }
      }
    }

    if (is_illegal == true) {
      continue;
    }
    expand_edges(lb_rr_graph, mode, cur_inode, cur_cost, net_fanout);
  }
}

bool LbRouter::try_expand_nodes(const AtomNetlist& atom_nlist,
                                const LbRRGraph& lb_rr_graph,
                                const NetId& lb_net, t_expansion_node& exp_node,
                                const int& isrc, const int& isink,
                                const LbRRNodeId& target_node,
                                const bool& try_other_modes,
                                const bool& verbosity) {
  bool is_impossible = false;

  do {
    if (pq_.empty()) {
      /* No connection possible */
      is_impossible = true;

      if (true == verbosity) {
        // Print detailed debug info
        AtomNetId net_id = lb_net_atom_net_ids_[lb_net];
        AtomPinId driver_pin = lb_net_atom_source_pins_[lb_net][isrc];
        AtomPinId sink_pin = lb_net_atom_sink_pins_[lb_net][isink];
        LbRRNodeId driver_rr_node = lb_net_sources_[lb_net][isrc];

        VTR_LOG(
          "\t\t\tNo possible routing path from %s to %s: needed for net '%s' "
          "from net pin '%s'",
          describe_lb_rr_node(lb_rr_graph, driver_rr_node).c_str(),
          describe_lb_rr_node(lb_rr_graph, target_node).c_str(),
          atom_nlist.net_name(net_id).c_str(),
          atom_nlist.pin_name(driver_pin).c_str());
        VTR_LOGV(sink_pin, " to net pin '%s'",
                 atom_nlist.pin_name(sink_pin).c_str());
        VTR_LOG("\n");
      }
    } else {
      exp_node = pq_.top();
      pq_.pop();
      LbRRNodeId exp_inode = exp_node.node_index;

      if (explored_node_tb_[exp_inode].explored_id != explore_id_index_) {
        /* First time node is popped implies path to this node is the lowest
         * cost. If the node is popped a second time, then the path to that node
         * is higher than this path so ignore.
         */
        explored_node_tb_[exp_inode].explored_id = explore_id_index_;
        explored_node_tb_[exp_inode].prev_index = exp_node.prev_index;
        explored_node_tb_[exp_inode].prev_edge = exp_node.prev_edge;
        if (exp_inode != target_node) {
          if (!try_other_modes) {
            expand_node(lb_rr_graph, exp_node, lb_net_sinks_[lb_net].size());
          } else {
            expand_node_all_modes(lb_rr_graph, exp_node,
                                  lb_net_sinks_[lb_net].size());
          }
        }
      }
    }
  } while (exp_node.node_index != target_node && !is_impossible);

  return is_impossible;
}

/**************************************************
 * Private validators
 *************************************************/
bool LbRouter::matched_lb_rr_graph(const LbRRGraph& lb_rr_graph) const {
  return ((routing_status_.size() == lb_rr_graph.nodes().size()) &&
          (explored_node_tb_.size() == lb_rr_graph.nodes().size()));
}

bool LbRouter::valid_net_id(const NetId& net_id) const {
  return (size_t(net_id) < lb_net_ids_.size()) &&
         (net_id == lb_net_ids_[net_id]);
}

bool LbRouter::check_net(const LbRRGraph& lb_rr_graph,
                         const AtomNetlist& atom_nlist,
                         const NetId& net) const {
  if (false == atom_nlist.valid_net_id(lb_net_atom_net_ids_[net])) {
    return false;
  }
  if (lb_net_atom_sink_pins_[net].size() != lb_net_sinks_[net].size()) {
    VTR_LOGF_ERROR(__FILE__, __LINE__,
                   "Net '%lu' has unmatched atom pins and terminals.\n",
                   size_t(net));
    return false;
  }
  /* We must have 1 source and >1 terminal */
  if (1 > lb_net_sources_[net].size()) {
    VTR_LOGF_ERROR(__FILE__, __LINE__, "Net '%lu' has only %lu sources.\n",
                   size_t(net), lb_net_sources_[net].size());
    return false;
  }

  if (1 > lb_net_sinks_[net].size()) {
    VTR_LOGF_ERROR(__FILE__, __LINE__, "Net '%lu' has only %lu sinks.\n",
                   size_t(net), lb_net_sinks_[net].size());
    return false;
  }
  /* Each node must be valid */
  for (const LbRRNodeId& node : lb_net_sources_[net]) {
    if (false == lb_rr_graph.valid_node_id(node)) {
      VTR_LOGF_ERROR(__FILE__, __LINE__,
                     "Net '%lu' has invalid sink node in lb_rr_graph.\n",
                     size_t(net));
      return false;
    }
  }
  for (const LbRRNodeId& node : lb_net_sinks_[net]) {
    if (false == lb_rr_graph.valid_node_id(node)) {
      VTR_LOGF_ERROR(__FILE__, __LINE__,
                     "Net '%lu' has invalid sink node in lb_rr_graph.\n",
                     size_t(net));
      return false;
    }
  }

  /* A waypoint is a pin between the source and the sink */
  if (lb_net_sink_waypoints_[net].size() != lb_net_sinks_[net].size()) {
    VTR_LOGF_ERROR(__FILE__, __LINE__,
                   "Net '%lu' has unmatched waypoints and terminals.\n",
                   size_t(net));
    return false;
  }
  for (const std::vector<LbRRNodeId>& waypoints : lb_net_sink_waypoints_[net]) {
    for (const LbRRNodeId& node : waypoints) {
      if ((false == lb_rr_graph.valid_node_id(node)) ||
          (e_lb_rr_type::INTERMEDIATE != lb_rr_graph.node_type(node)) ||
          (nullptr == lb_rr_graph.node_pb_graph_pin(node))) {
        VTR_LOGF_ERROR(__FILE__, __LINE__,
                       "Net '%lu' has invalid waypoint node in lb_rr_graph.\n",
                       size_t(net));
        return false;
      }
    }
  }

  /* Each atom pin must be valid */
  for (const AtomPinId& pin : lb_net_atom_source_pins_[net]) {
    if (false == atom_nlist.valid_pin_id(pin)) {
      VTR_LOGF_ERROR(__FILE__, __LINE__,
                     "Net '%lu' has invalid source atom pin.\n", size_t(net));
      return false;
    }
  }
  for (const AtomPinId& pin : lb_net_atom_sink_pins_[net]) {
    if (false == atom_nlist.valid_pin_id(pin)) {
      VTR_LOGF_ERROR(__FILE__, __LINE__,
                     "Net '%lu' has invalid sink_ atom pin.\n", size_t(net));
      return false;
    }
  }

  return true;
}

/**************************************************
 * Private Initializer and cleaner
 *************************************************/
void LbRouter::build_bus_mux_lookup(const LbRRGraph& lb_rr_graph) {
  edge_bus_muxes_.resize(lb_rr_graph.edges().size(), -1);
  edge_bus_mux_sets_.resize(lb_rr_graph.edges().size(), -1);

  /* A mux is one interconnect of one pb_graph_node: each instance of a pb_type
   * has its own mux */
  std::map<std::pair<const t_interconnect*, const t_pb_graph_node*>, int>
    mux_indices;

  for (const LbRREdgeId& edge : lb_rr_graph.edges()) {
    const LbRRNodeId& src_node = lb_rr_graph.edge_src_node(edge);
    const LbRRNodeId& sink_node = lb_rr_graph.edge_sink_node(edge);
    const t_pb_graph_pin* src_pin = lb_rr_graph.node_pb_graph_pin(src_node);
    const t_pb_graph_pin* sink_pin = lb_rr_graph.node_pb_graph_pin(sink_node);
    if ((nullptr == src_pin) || (nullptr == sink_pin)) {
      continue;
    }
    /* Find the pb_graph edge of the physical mode that the edge represents. VPR
     * rejects two edges between the same pins, so there is only one */
    for (int iedge = 0; iedge < src_pin->num_output_edges; ++iedge) {
      const t_pb_graph_edge* pb_edge = src_pin->output_edges[iedge];
      if ((sink_pin != pb_edge->output_pin()) ||
          (lb_rr_graph.edge_mode(edge) != pb_edge->interconnect->parent_mode) ||
          (!pb_edge->is_bus_mux())) {
        continue;
      }
      const t_pb_graph_node* owner = pb_edge->bus_mux_owner();
      auto result = mux_indices.insert(
        {{pb_edge->interconnect, owner}, (int)bus_muxes_.size()});
      if (result.second) {
        bus_muxes_.push_back({pb_edge->interconnect, owner, {}, -1});
      }
      std::vector<int>& set_occ = bus_muxes_[result.first->second].set_occ;
      if ((size_t)pb_edge->driver_set >= set_occ.size()) {
        set_occ.resize(pb_edge->driver_set + 1, 0);
      }
      edge_bus_muxes_[edge] = result.first->second;
      edge_bus_mux_sets_[edge] = pb_edge->driver_set;
      break;
    }
  }
}

void LbRouter::reset_bus_muxes() {
  for (t_bus_mux& bus_mux : bus_muxes_) {
    std::fill(bus_mux.set_occ.begin(), bus_mux.set_occ.end(), 0);
    bus_mux.preferred_set = -1;
  }
  /* Same sequence for each block, so that results can be reproduced */
  bus_mux_rand_.seed(1);
  first_bus_mux_conflict_iter_ = -1;
}

void LbRouter::update_bus_mux_preferred_sets(const int& iter) {
  int max_num_sets = 0;
  bool any_conflict = false;
  for (const t_bus_mux& bus_mux : bus_muxes_) {
    max_num_sets = std::max(max_num_sets, (int)bus_mux.set_occ.size());
    any_conflict |= bus_mux.has_conflict();
  }
  if (!any_conflict) {
    return;
  }
  if (0 > first_bus_mux_conflict_iter_) {
    first_bus_mux_conflict_iter_ = iter;
  }

  /* The set that works for a mux may depend on the set of another mux which has
   * no conflict itself. If a conflict is left after the muxes had time to try
   * all their sets, move about half of the other muxes in use to a random set.
   * Then give the muxes the same time again, so that independent muxes can go
   * back to the set they need */
  int num_iters = iter - first_bus_mux_conflict_iter_;
  bool move_others = (0 < num_iters) && (0 == num_iters % (max_num_sets + 1));

  for (t_bus_mux& bus_mux : bus_muxes_) {
    if (bus_mux.has_conflict()) {
      if (0 > bus_mux.preferred_set) {
        /* First conflict: use the set that most of the bits use */
        bus_mux.preferred_set =
          std::max_element(bus_mux.set_occ.begin(), bus_mux.set_occ.end()) -
          bus_mux.set_occ.begin();
      } else {
        /* Some bits cannot use the preferred set: try the next one. All the
         * muxes move at once, so independent muxes do not wait for each other
         */
        bus_mux.preferred_set =
          (bus_mux.preferred_set + 1) % (int)bus_mux.set_occ.size();
      }
      continue;
    }
    bool in_use = std::any_of(bus_mux.set_occ.begin(), bus_mux.set_occ.end(),
                              [](const int& occ) { return 0 < occ; });
    if (move_others && in_use && (0 == (bus_mux_rand_() >> 16) % 2)) {
      bus_mux.preferred_set =
        (int)((bus_mux_rand_() >> 8) % bus_mux.set_occ.size());
    }
  }
}

void LbRouter::reset_explored_node_tb() {
  for (t_explored_node_stats& explored_node : explored_node_tb_) {
    explored_node.prev_index = LbRRNodeId::INVALID();
    explored_node.prev_edge = LbRREdgeId::INVALID();
    explored_node.explored_id = UNDEFINED;
    explored_node.inet = NetId::INVALID();
    explored_node.enqueue_id = UNDEFINED;
    explored_node.enqueue_cost = 0;
  }
}

void LbRouter::reset_net_rt() {
  for (const NetId& inet : lb_net_ids_) {
    for (size_t isrc = 0; isrc < lb_net_sources_[inet].size(); ++isrc) {
      free_net_rt(lb_net_rt_trees_[inet][isrc]);
      lb_net_rt_trees_[inet][isrc] = nullptr;
    }
  }
}

void LbRouter::reset_routing_status() {
  for (t_routing_status& status : routing_status_) {
    status.historical_usage = 0;
    status.occ = 0;
  }
}

void LbRouter::clear_nets() {
  /* TODO: Trace should no longer use pointers */
  reset_net_rt();

  lb_net_ids_.clear();
  lb_net_atom_net_ids_.clear();
  lb_net_atom_source_pins_.clear();
  lb_net_atom_sink_pins_.clear();
  lb_net_sources_.clear();
  lb_net_sinks_.clear();
  lb_net_sink_waypoints_.clear();
  lb_net_rt_trees_.clear();
}

void LbRouter::free_net_rt(t_trace* lb_trace) {
  if (lb_trace != nullptr) {
    for (unsigned int i = 0; i < lb_trace->next_nodes.size(); i++) {
      free_lb_trace(&lb_trace->next_nodes[i]);
    }
    lb_trace->next_nodes.clear();
    delete lb_trace;
  }
}

void LbRouter::free_lb_trace(t_trace* lb_trace) {
  if (lb_trace != nullptr) {
    for (unsigned int i = 0; i < lb_trace->next_nodes.size(); i++) {
      free_lb_trace(&lb_trace->next_nodes[i]);
    }
    lb_trace->next_nodes.clear();
  }
}

void LbRouter::reset_illegal_modes() { illegal_modes_.clear(); }

} /* end namespace openfpga */
