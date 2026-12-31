.. _dev_manual_repacker:

Repacker
========

This chapter explains how the ``repack`` command works internally and why it is designed the way it is.
For the user-facing command options, see :ref:`openfpga_bitstream_commands`.
For the constraint file format, see :ref:`file_formats_repack_design_constraints`.

The source code lives in ``openfpga/src/repack`` (the algorithm) and ``openfpga/src/utils/physical_pb_utils.*`` (the physical pb data base).
The command wrapper is ``openfpga/src/base/openfpga_repack_template.h``.

.. note:: This chapter describes the behavior of the code in the repository.
   Where a statement is an interpretation of design intent rather than something enforced by the code, it is marked as such.

Why repack exists
-----------------

VPR packs a netlist into *operating modes* of a complex block.
Operating modes are what the architecture author wrote for the packer: they may expose several alternative implementations of the same hardware (e.g., a fracturable LUT written as ``n1_lut4`` and ``n2_lut3``) and they include modes that exist only to help the packer (e.g., the *wire* mode of a LUT).

The fabric that OpenFPGA builds has only one implementation of each block: the *physical mode*.
The physical mode is marked in the OpenFPGA architecture file (``physical_mode`` annotations in :ref:`annotate_vpr_arch`).
The bitstream must describe how the physical hardware is configured, so the packing result has to be translated from operating modes to the physical mode.

Repack does this translation.
It takes the clustered netlist produced by VPR and produces, for every clustered block, a ``PhysicalPb``: the same clustering expressed on the physical pb_graph, with every net assigned to physical pins and every atom block assigned to a physical primitive.

Inputs and outputs
------------------

Inputs:

- The VPR atom netlist, clustering context and the per-cluster ``pb_route`` (the intra-cluster routing result from VPR).
- ``VprDeviceAnnotation``: operating-to-physical mappings (``physical_mode``, ``physical_pb_graph_node``, ``physical_pb_graph_pin``, circuit model of each pb_type).
- ``VprClusteringAnnotation``: nets renamed by VPR during routing (see ``pb_pin_fixup``) and the physical equivalent site of each block.
- ``VprBitstreamAnnotation``: per-pb_type bitstream and MIF sources.
- Optional: repack design constraints (pin constraints, ignored global nets).

Outputs:

- One ``PhysicalPb`` per clustered block, stored in ``VprClusteringAnnotation`` (``add_physical_pb``).
- Physical LUT truth tables, built by ``build_physical_lut_truth_tables`` after repack.
- One physical lb_rr_graph per logical block type, stored in ``VprDeviceAnnotation``.

Pipeline
--------

``repack_template`` (``openfpga_repack_template.h``) runs:

1. Parse options and the optional design-constraint XML.
2. ``pack_physical_pbs`` (``repack.cpp``):

   a. ``check_clusters_vpr_bus_mux_input_sets``: check that VPR used one input set on each bus mux of each cluster.
   b. ``build_physical_lb_rr_graphs``: build one routing graph per logical block type, physical modes only.
   c. ``repack_clusters``: for each clustered block, route it on the physical graph and save the result.
   d. ``identify_physical_pb_wire_lut_created_by_repack``: flag LUT outputs that carry a pass-through net but are not known as wire LUTs yet.

3. ``build_physical_lut_truth_tables``: compute the truth table of every physical LUT output, including wire LUTs.

``repack`` requires ``build_fabric`` to have run first (the command dependency is enforced by the shell).

Physical routing resource graph
-------------------------------

``build_physical_lb_rr_graph.cpp`` builds an ``LbRRGraph`` per logical block type.
It is derived from the VPR packer's lb_rr_graph, with one key difference: **only the physical mode of each pb_type is walked.**

Node types:

- Every input and clock pin of every pb_graph_node is an ``LB_INTERMEDIATE`` node with capacity 1.
- Output pins of non-primitive nodes are ``LB_INTERMEDIATE``; output pins of primitive nodes are ``LB_SOURCE``.
- Every input port of a primitive gets an ``LB_SINK``. If the port declares pin equivalence, the pins of that port share one sink whose capacity is the number of pins; otherwise each pin has its own sink.
- Three special nodes exist per graph: an external source, an external sink, and an external-interconnect node. The external-interconnect node connects all root outputs back to root inputs at cost 1000, so the router avoids leaving the block unless necessary.

Edges:

- An edge exists only if the pb_graph edge's interconnect belongs to the physical mode of its parent pb_type.
- Normal edges cost 1.

Consequences that developers should keep in mind:

- A primitive is a terminal: nets end at its inputs (sink) or start at its outputs (source). **The graph has no path through a primitive.** There is a TODO in the source about modelling the LUT wire mode, but it is not done.
- Consequently, the router cannot create a pass-through net by itself. A net appears on a LUT output pin only if the VPR ``pb_route`` already placed it there (see :ref:`dev_manual_repacker_wire_luts`).
- "Primitive" is not ``blif_model``-based for LUTs. ``is_primitive_pb_type`` (``utils/pb_type_utils.cpp``) treats a ``LUT_CLASS`` pb_type with the wire mode plus the regular LUT mode as a primitive. The inner VPR-created LUT children are *not* primitives for OpenFPGA.

Building the nets to route
--------------------------

This is the most intricate part of repack (``add_lb_router_nets`` in ``repack.cpp``).
The router needs, for every net, a list of source nodes and a list of sink nodes in the physical graph.
The only source of truth for *which* sinks a net has is the VPR ``pb_route``, which is expressed on operating pins.
Repack therefore walks the ``pb_route`` and translates each operating pin to its physical pin through ``VprDeviceAnnotation::physical_pb_graph_pin``.

There are two families of nets.

Nets entering through a root input pin
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

The source is the root input pin node.
Complications that the code handles:

- **Net renaming.** VPR may move a net to another pin of an equivalent port during routing. ``VprClusteringAnnotation`` records the actual net per pin, and ``pb_pin_mapped_nets`` is built from it. The ``pb_route`` can therefore be out of date for root pins. For ``PortEquivalence::FULL`` ports, traces are matched by port; for ``NONE`` ports, by exact pin. ``INSTANCE`` equivalence is not supported (asserted).
- **Pin constraints.** A ``pin_constraint`` can force a net onto a pin or declare it ``OPEN``. The behavior is a four-case table (packing mapped/unmapped x constraint mapped/unmapped) documented in the source at the "Bypass unmapped pins" comment. In short: a constrained net is routed from the constrained pin but its *sinks* are found from the packing result of the net.
- **Ignored global nets.** Global nets may be excluded from given pins (``ignore_net`` or ``--ignore_global_nets_on_pins``). Their sinks are cached per net and appended to the net routed from the permitted pin, so that one routed net covers all sinks. A trace that is the only one for a net is never ignored.
- **Direct paths.** If the whole path from a root pin to the sinks is made of direct interconnect, ``rec_direct_search_sink_pb_graph_pins`` finds the sinks without walking the ``pb_route``.

Nets driven by a primitive output
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

The source is the physical equivalent (``LB_SOURCE``) of the operating primitive's output pin.
Sinks are found by walking the ``pb_route`` until a primitive input or a root output is reached.
Primitive outputs that drive nothing inside the cluster are skipped with a warning, because an empty sink list indicates an inconsistent ``pb_route``.

Annotated pins
^^^^^^^^^^^^^^

A primitive pin has a physical image, but the pins between two primitives, or between a root pin and a primitive, have none by default, and the router finds its own path.
``<pb_port_annotations>`` (see :ref:`annotate_vpr_arch_pb_port_annotation`) binds some of these pins to physical pins; ``annotate_pb_port_annotations`` stores the pairs in ``VprDeviceAnnotation::annotated_physical_pb_graph_pin``.
While walking the ``pb_route``, repack records the annotated pins on the way to each sink. Their physical pins become the *waypoints* of the sink: the route to the sink must go through them, in this order.
If a sink fails because the other sinks of its net took the nodes it needs, the net is routed again with this sink first (``route_net_sinks``). Within one sink, the parts between waypoints are routed in order and never revised, so a path that only exists when an early part makes a detour is not found.
If two nets of a block need the same physical pin, repack fails and names both operating pins.
A path found by ``rec_direct_search_sink_pb_graph_pins`` has no waypoints, because it is direct in every mode.

Sink-to-atom-pin matching
^^^^^^^^^^^^^^^^^^^^^^^^^

``add_lb_router_net_to_route`` (``lb_router_utils.cpp``) pairs every sink node with an atom pin so that the router can report failures in netlist terms. A sink that has no atom pin inside the cluster (for example a net leaving through a root output) uses the first available atom sink pin of the net as a stand-in.

The router
----------

``LbRouter`` (``lb_router.cpp``) is derived from the VPR packer's intra-cluster router: a negotiated-congestion (PathFinder-style) router.

- The outer loop runs up to ``max_iterations``; ``pres_con_fac_`` grows by ``pres_fac_mult`` each iteration.
- For each net, each source and each sink: seed the priority queue from the existing route tree, expand with Dijkstra until the sink is reached, then commit the tree.
- A sink with waypoints is routed in parts: from the source to the first waypoint, and so on to the sink. The search of each part is seeded only from the part of the route tree at and below the previous waypoint, and cannot use the rest of the tree. Otherwise the sink could be reached from above a waypoint. After routing, ``check_sink_waypoints`` checks every route again.
- Node cost is ``(intrinsic + edge intrinsic + hist_fac * history)``, multiplied by a congestion factor when over capacity and by a fanout factor that favours high-fanout nodes for high-fanout nets.
- ``set_physical_pb_modes`` pins every node to its physical mode, so ``expand_node`` never explores a non-physical mode. The fallback that retries with all modes (``expand_all_modes``) is commented out for repack on purpose: the graph has no non-physical edges. ``expand_node_all_modes`` is therefore not exercised by repack.
- A mode conflict at commit time (two edges selecting different modes of the same pb_graph_node) fails the route.
- If any net is impossible, the router prints the source pin and sink pins and repack returns ``CMD_EXEC_FATAL_ERROR`` for the whole command. There is no partial result.

Bus-based muxes
^^^^^^^^^^^^^^^

A bus-based mux (``<mux bus="true">``) selects one input *set* for the whole bus.
In the physical mode the bits of such a mux share one select, so the router must not use different sets for different bits.
A mux is identified by its interconnect and the pb_graph_node that has it, so every instance of a pb_type has its own mux. Names play no role.

- Before any cluster is routed, ``check_vpr_bus_mux_input_sets`` finds from the ``pb_route`` driver of each pin which ``driver_set`` VPR used on each mux. If VPR used two sets on one mux, it reports an error (the suggested remedy is VPR ``--flat_routing on``).
- ``LbRouter`` keeps every physical mux on one input set. It counts the bits routed through each set. A mux with bits on two sets makes the iteration fail, as an overused node does.
- ``bus_mux_edge_cost`` makes an edge of another set than the one in use expensive, but not forbidden. A bit that can only use another set still gets a route, which shows the conflict.
- After a failed iteration, ``update_bus_mux_preferred_sets`` gives each mux with a conflict a preferred set: first the set that most bits use, then the next one in each iteration. All these muxes move at once, so independent muxes do not wait for each other. Nets that use another set than the preferred one are rerouted.
- If a conflict is left after the muxes had time to try all their sets, the sets of several muxes depend on each other. About half of the other muxes in use then move to a random set, and all muxes get the same time again to settle. This repeats until the block is routed. The random sequence is the same for every block and every run.
- The search is a heuristic: a legal combination of sets may be missed. A block with a conflict on a bus-based mux gets up to ``BUS_MUX_MAX_ITERATIONS`` iterations, other blocks ``max_iterations``. If the iterations run out, the router reports the mux, its sets and the nets on each set.

The router does not copy the input set VPR chose. Where the choice matters, bind the pins with ``<pb_port_annotations>`` (see "Annotated pins").

Design decision: the preferred set is tried in turn rather than left to congestion costs alone. With costs only, one bit that is tied to a set does not outweigh the many free bits on another set, and the mux may never settle.

Saving results
--------------

``repack_cluster`` builds the ``PhysicalPb`` in two stages:

1. ``rec_update_physical_pb_from_operating_pb`` walks the *operating* pb tree (mapped modes and used children only). For every primitive it copies: the atom block, mode bits, MIF data, fixed bitstream and mode-select bitstream from EBLIF params/attributes, and the nets on the primitive's pins (``pb_route``). Unused LUT children that only carry a routed net (VPR wire mode) are marked as wire LUT outputs.
2. ``save_lb_router_results_to_physical_pb`` copies the router's result: every node of every net tree gets its net written onto the corresponding physical pin.

If the physical equivalent site differs from the logical site, ``Logical2PhysicalPbMap`` provides a 1:1 map of pb_types, pb_graph_nodes and pins. It fails if the two sites are not structurally identical apart from the top-level name.

.. _dev_manual_repacker_wire_luts:

Wire LUTs
---------

A wire LUT passes a net from a LUT input to a LUT output without logic. Two kinds are tracked:

- **Created by VPR's packer.** The LUT is in its wire mode in the operating pb. It is flagged while walking the operating pb (``mark_physical_pb_wired_lut_outputs``).
- **Detected after repack.** ``identify_one_physical_pb_wire_lut_created_by_repack`` flags a LUT output that (1) is driven by LUT mux logic, (2) carries a net, (3) is not already flagged, (4) has a net driver that is not an atom block of this LUT, and (5) whose net also appears on a LUT input.

The truth-table stage (``build_physical_truth_table.cpp``) requires every output that carries a net to be either a real logic LUT (use the driver atom block's truth table) or a flagged wire LUT (build a pass-through table). That is why the detection pass is mandatory: an unflagged pass-through would hit an assertion in that stage.

.. note:: Experiment, not a guarantee. Running ``repack`` on eight random 4-LUT/FF designs with the ``k4_frac_N4_tileable_40nm`` architecture created no wire LUTs in the detection pass; all wire LUTs came from VPR. Because the lb_rr_graph has no path through a LUT, the router cannot create a pass-through by itself, so the detection pass currently looks like a safety net. A pass-through that VPR created but the first pass did not reach (for example under an unnamed intermediate pb, where ``rec_update_physical_pb_from_operating_pb`` skips non-primitive children without a name) would be reported here as "created by repacker". We have not found a design that triggers this.

Design decisions
----------------

Operating modes need not be a subset of the physical mode
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Repack only requires that pb_types can be matched between the operating and physical modes; it does *not* require that every operating interconnect exists in the physical mode. Interconnect is rerouted on the physical graph.

This includes bus-based multiplexers: an operating mode may have a ``<direct>`` in place of one (see "Bus-based muxes" above).

Rationale:

- The operating and physical hierarchies often differ (for example ``lut3inter/ble3/lut3`` versus ``fabric/frac_logic/frac_lut4``), so "subset of interconnect" is not even well defined without a pin map between different trees.
- Equivalent pins (LUT inputs, cluster input ports) can be swapped by VPR after routing; something has to apply such swaps consistently.
- Architects can write operating modes for packing quality and still have a simple physical mode.

Costs of this decision, which developers should be aware of:

- Repack can fail on a clustering that VPR found legal (``Reroute failed``).
- VPR's timing and power analysis assumed VPR's intra-cluster paths; rerouted paths may differ. This is not currently measured or reported.
- Much of ``repack.cpp`` exists to reconstruct VPR's intent for the router: net remapping, constraints, ignored global nets, and annotated pins (which pin part of the routing back to VPR's choice).

Possible directions (not implemented; for discussion): report how many nets were rerouted differently from VPR; try a direct translation of the ``pb_route`` first and use the router only for clusters where an operating edge has no physical image; or add an architecture-time check that lists operating interconnects without a physical image.

Physical-only graph, no mode search
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Edges outside the physical mode are never added, and the router is told every node's mode up front. This keeps the search small and guarantees that a successful route is physically realizable without a post-check. The cost is that anything that needs a non-physical edge (such as a path through a LUT) cannot be represented.

Net identity from ``pb_route``, not from the netlist
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Sinks come from the VPR ``pb_route`` instead of the atom netlist so that repack reproduces the same *sink set* VPR packed, including sinks of nets that leave and re-enter a cluster. The price is the reconciliation code described above, since ``pb_route`` can be stale for root pins after VPR's pin swaps.

Fail the whole command on the first unroutable cluster
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

``repack_clusters`` returns at the first failing block. Because a partial ``PhysicalPb`` set would produce an incorrect bitstream, no partial result is kept. Validation that does not depend on routing (the bus-mux input sets VPR used) runs for all blocks first so that user errors are reported together.

Known issues
------------

The following were found by reading the code; none was reproduced with a test. Treat them as leads and confirm before fixing.

- ``repack.cpp``, ``add_lb_router_nets``: when ``pb_route_indices`` is empty but ignored global-net sinks exist, ``pb_route_index`` is never assigned and is then used to look up ``packing_source_pb_pin``.
- ``repack.cpp``: the ``VTR_ASSERT_SAFE`` in the valid-constrained-net branch asserts that the net is *invalid*.
- ``repack.cpp``: when a constrained net name does not exist, the warning says the constraint is dropped, but the pin's packed net is also not routed.
- ``repack.cpp``: the verbose "Source node" message for root-input nets prints the operating pin on both sides.
- ``lb_router.cpp``: ``expand_node_all_modes`` skips edges when the node has no illegal modes, which looks inverted. It is not used by repack.
- ``physical_pb_utils.cpp``, ``rec_update_physical_pb_from_operating_pb``: in the ``.attr`` branches of the fixed-bitstream and mode-select-bitstream copy, the comparison is ``==`` with ``continue``, the opposite of the ``.param`` branches. Attributes would be applied from every name except the requested one.
- ``build_physical_lb_rr_graph.cpp`` and ``rec_update_physical_pb_from_operating_pb`` call ``exit()`` on errors. This is a problem for callers that embed OpenFPGA (for example the Python binding), since a bad input terminates the host process.
- ``alloc_and_load_pb_graph_pin_lookup_from_index`` is rebuilt for every cluster; it could be built once per logical block type.

Debugging repack
----------------

- Use ``repack --verbose`` to print every net's source and sink pins, the constraint decisions, and the wire LUT outputs that are flagged.
- A routing failure prints the net name, source pin and sink pins. Check that the sink pins exist in the physical mode and that the physical mode contains a path for them.
- Wire-LUT assertions in the truth-table stage (``is_wired_lut``) mean a net reached a LUT output without being flagged. Compare the LUT's input nets and output net in the verbose log.
- When repack reports that VPR drove a bus mux from different input sets, run VPR with ``--flat_routing on`` first.
