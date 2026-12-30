.. _openfpga_bitstream_commands:

FPGA-Bitstream
--------------

build_bitstream
~~~~~~~~~~~~~~~

  Make the bitstream of the routed design of the flow run stage by stage (see :ref:`openfpga_vpr_commands`), in one command. It runs ``analysis`` when it is not reached, then ``link_openfpga_arch`` and ``build_fabric`` when they are not valid any more (they are kept when the routing did not change), then ``repack``, ``build_architecture_bitstream``, ``build_fabric_bitstream`` and ``write_fabric_bitstream``, without time stamps. The options of the link and of the fabric, and the fix-ups after the link (e.g., ``check_netlist_naming_conflict``, run with ``--fix``), are those of the recipe of the bitstream that a plugin set with the architectures it read (see :ref:`openfpga_shell_plugins`), or ``--sort_gsb_chan_node_in_edges`` and ``--compress_routing``. A recipe that says the device cannot make a bitstream refuses it.

  The simulation settings and the bitstream settings that the session read are used. When none were read, fixed simulation settings are written next to the file and read: the bitstream does not depend on them. Reading bitstream settings drops the bitstream; reading simulation settings makes the link again.

  A step that fails stops the command, with the step named. The answer is the one of ``report_bitstream``.

  .. option:: --file <string>

    The file of the fabric bitstream. Default: ``bitstream/<circuit>.bit`` (``.xml`` with ``--format xml``)

  .. option:: --format <string>

    ``plain_text`` (default) or ``xml``

  .. option:: --arch_file <string>

    Also write the architecture bitstream (XML) in this file. It takes time on a large device

  .. code-block::

    build_bitstream --file bitstream/top.bit

report_bitstream
~~~~~~~~~~~~~~~~

  Answer JSON about the bitstream of the session (kind ``bitstream``, ``openfpga_flow/schemas/bitstream.schema.json``) once ``BITSTREAM`` is reached: the file that ``build_bitstream`` wrote with its size and SHA-256, the number of configuration bits, the configuration protocol and its regions, the bits of each type of block under the top, the settings files, and the steps that ran and that were kept.

  .. option:: --limit <int>

    The most types of blocks listed (default: 50)

repack
~~~~~~

Repack the netlist to physical pbs
Repack is an essential procedure before building a bitstream, which aims to packing each programmable blocks by considering **only** the physical modes.
Repack's functionality are in the following aspects:

- It annotates the net mapping results from operating modes (considered by VPR) to the physical modes (considered by OpenFPGA)

- On a bus-based multiplexer (``<mux bus="true"/>`` in VPR architecture), all the bits share one select. Repack uses only the input set that VPR used on it, and does not use a bus-based multiplexer that VPR did not use. The bitstream generator selects that input set on the multiplexer. Repack finds the input set VPR used by the name of the multiplexer, so:

  - The physical mode must have the same bus-based multiplexers as the operating modes, with the same names and the same order of input sets. An operating mode cannot simplify a bus-based multiplexer of the physical mode, *e.g.*, into a ``<direct>``: repack would never use the physical multiplexer, and fail to route.
  - A name must denote a single bus-based multiplexer in the physical modes of a block. For instance, a bus-based multiplexer cannot be defined under a ``pb_type`` whose ``num_pb`` is larger than 1 in the physical mode.
  - Bus-based multiplexers of the operating modes that share a name are one multiplexer in the physical mode. VPR must use the same input set on all of them.

  For example, the physical mode ``mult_32x32`` and the operating mode ``mult_16x16`` of a fracturable multiplier define the same bus-based multiplexer ``a2a``:

  .. code-block:: xml

    <!-- Physical mode -->
    <mux name="a2a" input="mult_32x32_slice.A_cfg mult_32x32_slice.B_cfg" output="mult_32x32.a" bus="true"/>

    <!-- Operating mode: same name, same order of input sets -->
    <mux name="a2a" input="mult_16x16_slice.A_cfg mult_16x16_slice.B_cfg" output="mult_16x16.a" bus="true"/>

    <!-- Not allowed in the operating mode: repack would never use the physical a2a -->
    <direct name="a2a" input="mult_16x16_slice.A_cfg" output="mult_16x16.a"/>

  .. note:: Run VPR with ``--flat_routing on``. Otherwise, VPR may drive the bits of a bus-based multiplexer from different input sets. Repack checks the input sets VPR used before rerouting any block, and errors out if the physical modes cannot follow them, rather than programming an input set VPR did not use.

- It re-routes all the nets by considering the programmable interconnects in physical modes **only**, and records the pin each routed pin is driven from. The bitstream generator configures each multiplexer to select the pin recorded for its output.

  .. note:: This must be done before bitstream generator and testbench generation. Strongly recommend it is done after all the fix-up have been applied

  .. option:: --design_constraints

    Apply design constraints from an external file.
    Normally, repack takes the net mapping from VPR packing and routing results.
    Alternatively, repack can accept the design constraints, in particular, net remapping, from an XML-based design constraint description.
    See details in :ref:`file_formats_repack_design_constraints`.

  .. warning:: Design constraints are designed to help repacker to identify which clock net to be mapped to which pin, so that multi-clock benchmarks can be correctly implemented, in the case that VPR may not have sufficient vision on clock net mapping. **Try not to use design constraints to remap any other types of nets!!!**

  .. option:: --ignore_global_nets_on_pins

    Specify the mapping results of global nets should be ignored on which pins of a ``pb_type``. For example, ``--ignore_global_nets_on_pins clb.I[0:11]``. Once specified, the mapping results on the pins for all the global nets, such as clock, reset *etc.*, are ignored. Routing traces will be appeneded to other pins where the same global nets are mapped to.

  .. note::  - This option is designed for global nets which are applied to both data path and global networks. For example, a reset signal is mapped to both a LUT input and the reset pin of a FF. Suggest not to use the option in other purposes!
  - For repack options, the constraints specified by ``--ignore_global_nets_on_pins`` have higher priority than those set by ``ignore_net``. When the constraints from ``--ignore_global_nets_on_pins`` are satisfied, those from ``ignore_net`` will not be checked. For more information on ``ignore_net``, see :ref:`file_formats_repack_design_constraints`.

  .. warning:: Users must specify the size/width of the pin. Currently, OpenFPGA cannot infer the pin size from the architecture!!!

  .. option:: --verbose

    Show verbose log

build_architecture_bitstream
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

  Decode VPR implementing results to an fabric-independent bitstream database

  .. option:: --read_file <string>

    Read the fabric-independent bitstream from an XML file. Accept compressed version if the file name ends with '.gz'. When this is enabled, bitstream generation will NOT consider VPR results. See details at :ref:`file_formats_architecture_bitstream`.

  .. option:: --write_file <string>

    Output the fabric-independent bitstream to an XML file. See details at :ref:`file_formats_architecture_bitstream`. If the file name ends with '.gz', the output file will be automatically compressed.

  .. option:: --unused_mux_config  <string>

    Specify the strategy to select the input for unused muxes. The default is ``auto``.

    - ``auto``: Uses OpenFPGA's default strategy. Constant inputs will be considered if the MUX circuit model has any. When constant inputs are not available, the first input will be used.
    - ``first``: Configures the first input of any unused mux
    - ``last``: Configures the last input of any unused mux
    - ``unused_input``: If MUX does not have a constant input, selects the lowest unused input for each driver (if available at the mux input). If no unmapped input is available, it will print warning and fallback to the auto strategy.

  .. option:: --no_time_stamp

    Do not print time stamp in bitstream files

  .. option:: --verbose

    Show verbose log

build_fabric_bitstream
~~~~~~~~~~~~~~~~~~~~~~

  Build a sequence for every configuration bits in the bitstream database for a specific FPGA fabric

  .. option:: --verbose

    Show verbose log

write_fabric_bitstream
~~~~~~~~~~~~~~~~~~~~~~

  Output the fabric bitstream database to a specific file format

  .. option:: --file <string> or -f <string>

    Output the fabric bitstream to a file. If the file name ends with '.gz', the output file will be automatically compressed.

  .. option:: --format <string>

    Specify the file format [``plain_text`` | ``xml``]. By default is ``plain_text``.
    See file formats in :ref:`file_formats_fabric_bitstream_xml` and :ref:`file_formats_fabric_bitstream_plain_text`.

  .. option:: --filter_value <int>

    .. warning:: Value filter is only applicable to XML file format!

    Specify the value to be keep in the bitstream file. Can be [``0`` | ``1`` ]. By default is ``none``, which means no filter is applied.
    When specified, only the bit with the filter value is written to the file.
    See file formats in :ref:`file_formats_fabric_bitstream_xml`.

  .. option:: --path_only

    .. warning:: This is only applicable to XML file format!

    Specify that only the ``path`` attribute is kept in the bitstream file. By default is ``off``.
    When specified, only the ``path`` attribute is written to the file.
    Regarding the ``path`` attribute, See file formats in :ref:`file_formats_fabric_bitstream_xml`.

  .. option:: --value_only

    .. warning:: This is only applicable to XML file format!

    Specify that only the ``value`` attribute is kept in the bitstream file. By default is ``off``.
    When specified, only the ``value`` attribute is written to the file.
    Regarding the ``value`` attribute, see file formats in :ref:`file_formats_fabric_bitstream_xml`.

  .. option:: --trim_path

    .. warning:: This is only applicable to XML file format!

    .. warning:: This is an option for power user! Suggest only to use when you enable the ``--group_config_block`` option when building a fabric (See details in :ref:`cmd_build_fabric`).

    Specify that the ``path`` will be trimed by 1 level in resulting bitstream file. By default is ``off``.
    When specified, the hierarchy of ``path`` will be reduced by 1. For example, the original path is ``fpga_top.tile_1__1_.config_block.sub_mem.mem_out[0]``, the path after trimming is ``fpga_top.tile_1__1_.config_block.mem_out[0]``.
    Regarding the ``path`` attribute, see file formats in :ref:`file_formats_fabric_bitstream_xml`.

  .. option:: --fast_configuration

    Reduce the bitstream size when outputing by skipping dummy configuration bits. It is applicable to configuration chain, memory bank and frame-based configuration protocols. For configuration chain, when enabled, the zeros at the head of the bitstream will be skipped. For memory bank and frame-based, when enabled, all the zero configuration bits will be skipped. So ensure that your memory cells can be correctly reset to zero with a reset signal.

    .. warning:: Fast configuration is only applicable to plain text file format!

    .. note:: If both reset and set ports are defined in the circuit modeling for programming, OpenFPGA will pick the one that will bring largest benefit in speeding up configuration.

  .. option:: --keep_dont_care_bits

    Keep don't care bits (``x``) in the outputted bitstream file. This is only applicable to plain text file format. If not enabled, the don't care bits are converted to either logic ``0`` or ``1``.

  .. option:: --no_time_stamp

    Do not print time stamp in bitstream files

  .. option:: --verbose

    Show verbose log

write_io_mapping
~~~~~~~~~~~~~~~~

  Output the I/O mapping information to a file

  .. option:: --file <string> or -f <string>

    Specify the file name where the I/O mapping will be outputted to.
    See file formats in :ref:`file_format_io_mapping_file`.

  .. option:: --no_time_stamp

    Do not print time stamp in bitstream files

  .. option:: --verbose

    Show verbose log

report_bitstream_distribution
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

  Output the bitstream distribution to a file

  .. option:: --file <string> or -f <string>

    Specify the file name where the bitstream distribution will be outputted to.
    When the file name ends with ".gz", the output file will be automatically compressed.
    See file formats in :ref:`file_format_bitstream_distribution_file`.

  .. option:: --depth <int> or -d <int>

    Specify the maximum depth of the block which should appear in the block

  .. option:: --no_time_stamp

    Do not print time stamp in bitstream files

  .. option:: --verbose

    Show verbose log


