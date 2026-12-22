.. _launch_openfpga_shell:

Launch OpenFPGA Shell
---------------------

OpenFPGA employs a shell-like user interface, in order to integrate all the tools in a well-modularized way.
Currently, OpenFPGA shell is an unified platform to call ``vpr``, ``FPGA-Verilog``, ``FPGA-Bitstream``, ``FPGA-SDC`` and ``FPGA-SPICE``.
To launch OpenFPGA shell, users can choose two modes.

.. option::	--interactive or -i

  Launch OpenFPGA in interactive mode where users type-in command by command and get runtime results

.. option::	--file or -f

  Launch OpenFPGA in script mode where users write commands in scripts and FPGA will execute them

.. option:: --execute or -x
  
  Execute OpenFPGA command line(s) from a string. Commands should be separated by ``;``. All the commands will be executed in serial. For example, 

.. code-block::

  openfpga --execute "version;exit;"

.. option::	--batch_execution or -batch

  Execute OpenFPGA script in batch mode. This option is only valid for script mode.

  - If in batch mode, OpenFPGA will abort immediately when fatal errors occurred.
  - If not in batch mode, OpenFPGA will enter interactive mode when fatal errors occurred.

.. option:: --log_file or -l

  Specify the log file where logging messages will be outputted to. By default, the log file is disabled.

.. option:: --log_mode 

  Can be [ ``file`` | ``both`` ]. Specify if the logging messages should be shown in log file only or in both terminal and log file. If not specified, ``both`` is assumed.

.. option::	--version or -v

  Print version information of OpenFPGA

.. option::	--help or -h
	
  Show the help desk

