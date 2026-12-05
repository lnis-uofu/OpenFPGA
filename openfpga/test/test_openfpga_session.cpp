/********************************************************************
 * Unit test of the tracking of inputs and stages by OpenFpgaSession:
 * allowed transitions, and invalidation of the stages that depend on
 * what is re-read or re-run
 *******************************************************************/
#include <cstdio>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "app_option_stage.h"
#include "openfpga_context.h"
#include "openfpga_session.h"

using openfpga::OpenFpgaInput;
using openfpga::OpenFpgaSession;
using openfpga::OpenFpgaStage;

static int num_failures = 0;

#define CHECK(cond)                                                         \
  do {                                                                      \
    if (!(cond)) {                                                          \
      std::fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, \
                   #cond);                                                  \
      ++num_failures;                                                       \
    }                                                                       \
  } while (false)

static const OpenFpgaInput all_inputs[] = {OpenFpgaInput::VPR_ARCH,
                                           OpenFpgaInput::OPENFPGA_ARCH,
                                           OpenFpgaInput::CIRCUIT};

/* All the stages, in the order they can be run along the main path */
static const OpenFpgaStage all_stages[] = {
  OpenFpgaStage::DESIGN,   OpenFpgaStage::DEVICE,   OpenFpgaStage::PACKED,
  OpenFpgaStage::PLACED,   OpenFpgaStage::ROUTED,   OpenFpgaStage::ANALYZED,
  OpenFpgaStage::REPACKED, OpenFpgaStage::BITSTREAM};

static void read_all_inputs(OpenFpgaSession& session) {
  for (const OpenFpgaInput& input : all_inputs) {
    CHECK(session.read_input(input));
  }
}

/* Read the inputs, then run the stages up to the one given, in order */
static void run_up_to(OpenFpgaSession& session, const OpenFpgaStage& last) {
  read_all_inputs(session);
  for (const OpenFpgaStage& stage : all_stages) {
    CHECK(session.complete(stage));
    if (stage == last) {
      return;
    }
  }
}

/* Run the whole flow */
static void run_all(OpenFpgaSession& session) {
  run_up_to(session, OpenFpgaStage::BITSTREAM);
}

/* Return true if the stages valid are exactly the ones given */
static bool reached_are(const OpenFpgaSession& session,
                        const std::vector<OpenFpgaStage>& expected) {
  return session.reached_stages() == expected;
}

static void test_initial_state() {
  OpenFpgaSession session;
  CHECK(session.uninitialized());
  CHECK(session.reached(OpenFpgaStage::UNINIT));
  for (const OpenFpgaStage& stage : all_stages) {
    CHECK(!session.reached(stage));
    CHECK(!session.can_run(stage));
  }
  /* Nothing runs to get to UNINIT */
  CHECK(!session.can_run(OpenFpgaStage::UNINIT));
  CHECK(!session.complete(OpenFpgaStage::UNINIT));
  CHECK(session.reached_stages().empty());
  for (const OpenFpgaInput& input : all_inputs) {
    CHECK(!session.has_input(input));
  }
  CHECK(!session.has_all_inputs());
  /* The circuit has to wait for the VPR architecture */
  CHECK(session.can_read(OpenFpgaInput::VPR_ARCH));
  CHECK(session.can_read(OpenFpgaInput::OPENFPGA_ARCH));
  CHECK(!session.can_read(OpenFpgaInput::CIRCUIT));
}

static void test_inputs() {
  OpenFpgaSession session;
  CHECK(!session.read_input(OpenFpgaInput::CIRCUIT));
  CHECK(!session.has_input(OpenFpgaInput::CIRCUIT));
  CHECK(session.uninitialized());

  CHECK(session.read_input(OpenFpgaInput::VPR_ARCH));
  CHECK(!session.uninitialized());
  CHECK(session.can_read(OpenFpgaInput::CIRCUIT));
  CHECK(!session.has_all_inputs());
  CHECK(!session.can_run(OpenFpgaStage::DEVICE));

  CHECK(session.read_input(OpenFpgaInput::CIRCUIT));
  CHECK(!session.has_all_inputs());
  CHECK(!session.can_run(OpenFpgaStage::DEVICE));
  CHECK(!session.complete(OpenFpgaStage::DEVICE));

  CHECK(session.read_input(OpenFpgaInput::OPENFPGA_ARCH));
  CHECK(session.has_all_inputs());
  CHECK(session.can_run(OpenFpgaStage::DEVICE));
}

static void test_input_orders() {
  /* The OpenFPGA architecture can come first, middle or last */
  const OpenFpgaInput orders[][3] = {
    {OpenFpgaInput::VPR_ARCH, OpenFpgaInput::CIRCUIT,
     OpenFpgaInput::OPENFPGA_ARCH},
    {OpenFpgaInput::VPR_ARCH, OpenFpgaInput::OPENFPGA_ARCH,
     OpenFpgaInput::CIRCUIT},
    {OpenFpgaInput::OPENFPGA_ARCH, OpenFpgaInput::VPR_ARCH,
     OpenFpgaInput::CIRCUIT}};
  for (const auto& order : orders) {
    OpenFpgaSession session;
    for (const OpenFpgaInput& input : order) {
      CHECK(session.read_input(input));
    }
    CHECK(session.has_all_inputs());
    CHECK(session.complete(OpenFpgaStage::DEVICE));
  }
}

static void test_forward_flow() {
  OpenFpgaSession session;
  read_all_inputs(session);
  /* Only DESIGN and DEVICE can run once the inputs are read */
  for (const OpenFpgaStage& stage : all_stages) {
    CHECK(session.can_run(stage) ==
          (stage == OpenFpgaStage::DESIGN || stage == OpenFpgaStage::DEVICE));
  }
  for (const OpenFpgaStage& stage : all_stages) {
    CHECK(session.can_run(stage));
    CHECK(session.complete(stage));
    CHECK(session.reached(stage));
  }
  CHECK(reached_are(session, std::vector<OpenFpgaStage>(std::begin(all_stages),
                                                        std::end(all_stages))));
}

static void test_no_skipping() {
  OpenFpgaSession session;
  read_all_inputs(session);
  CHECK(!session.complete(OpenFpgaStage::PLACED));
  CHECK(session.reached_stages().empty());

  CHECK(session.complete(OpenFpgaStage::DESIGN));
  CHECK(session.complete(OpenFpgaStage::DEVICE));
  CHECK(!session.complete(OpenFpgaStage::PLACED));
  CHECK(!session.complete(OpenFpgaStage::ROUTED));
  CHECK(!session.complete(OpenFpgaStage::ANALYZED));
  CHECK(!session.complete(OpenFpgaStage::REPACKED));
  CHECK(!session.complete(OpenFpgaStage::BITSTREAM));
  /* A rejected stage leaves the session where it was */
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE}));

  CHECK(session.complete(OpenFpgaStage::PACKED));
  CHECK(!session.complete(OpenFpgaStage::ROUTED));
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE,
                              OpenFpgaStage::PACKED}));
}

static void test_branches() {
  OpenFpgaSession session;
  run_up_to(session, OpenFpgaStage::ROUTED);
  /* Both branches are open once routed */
  CHECK(session.can_run(OpenFpgaStage::ANALYZED));
  CHECK(session.can_run(OpenFpgaStage::REPACKED));
  CHECK(!session.can_run(OpenFpgaStage::BITSTREAM));

  /* Repacking does not wait for the analysis */
  CHECK(session.complete(OpenFpgaStage::REPACKED));
  CHECK(!session.reached(OpenFpgaStage::ANALYZED));
  CHECK(session.can_run(OpenFpgaStage::BITSTREAM));
  CHECK(session.complete(OpenFpgaStage::BITSTREAM));
  CHECK(!session.reached(OpenFpgaStage::ANALYZED));

  /* The analysis can come later and leaves the repacking alone */
  CHECK(session.complete(OpenFpgaStage::ANALYZED));
  CHECK(session.reached(OpenFpgaStage::REPACKED));
  CHECK(session.reached(OpenFpgaStage::BITSTREAM));

  /* Analysis first, then repacking */
  OpenFpgaSession other;
  run_up_to(other, OpenFpgaStage::ANALYZED);
  CHECK(other.complete(OpenFpgaStage::REPACKED));
  CHECK(other.reached(OpenFpgaStage::ANALYZED));
}

static void test_rerun_invalidates_dependents() {
  OpenFpgaSession session;
  run_all(session);

  /* Routing again drops both branches */
  CHECK(session.complete(OpenFpgaStage::ROUTED));
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE,
                              OpenFpgaStage::PACKED, OpenFpgaStage::PLACED,
                              OpenFpgaStage::ROUTED}));

  /* Placing again drops the routing and what follows */
  run_all(session);
  CHECK(session.complete(OpenFpgaStage::PLACED));
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE,
                              OpenFpgaStage::PACKED, OpenFpgaStage::PLACED}));
  CHECK(session.can_run(OpenFpgaStage::ROUTED));
  CHECK(!session.can_run(OpenFpgaStage::ANALYZED));
  CHECK(!session.can_run(OpenFpgaStage::REPACKED));

  /* Packing again drops everything but the device */
  run_all(session);
  CHECK(session.complete(OpenFpgaStage::PACKED));
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE,
                              OpenFpgaStage::PACKED}));

  /* Running the device again drops the stages after it, and keeps the
   * design and the inputs */
  run_all(session);
  CHECK(session.complete(OpenFpgaStage::DEVICE));
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE}));
  CHECK(session.has_all_inputs());
}

static void test_rerun_sibling_branches() {
  OpenFpgaSession session;
  run_all(session);

  /* Repacking again drops the bitstream only */
  CHECK(session.complete(OpenFpgaStage::REPACKED));
  CHECK(session.reached(OpenFpgaStage::ANALYZED));
  CHECK(session.reached(OpenFpgaStage::ROUTED));
  CHECK(!session.reached(OpenFpgaStage::BITSTREAM));

  /* The analysis can be repeated and drops nothing */
  run_all(session);
  CHECK(session.complete(OpenFpgaStage::ANALYZED));
  CHECK(session.reached(OpenFpgaStage::REPACKED));
  CHECK(session.reached(OpenFpgaStage::BITSTREAM));

  /* The last stage can be repeated */
  CHECK(session.complete(OpenFpgaStage::BITSTREAM));
  CHECK(session.reached(OpenFpgaStage::BITSTREAM));
}

static void test_reread_inputs() {
  OpenFpgaSession session;
  run_all(session);

  /* Reading the OpenFPGA architecture again drops the stages, not the inputs */
  CHECK(session.read_input(OpenFpgaInput::OPENFPGA_ARCH));
  CHECK(session.reached_stages().empty());
  CHECK(session.has_all_inputs());
  CHECK(session.can_run(OpenFpgaStage::DEVICE));

  /* Reading the circuit again drops the stages */
  CHECK(session.complete(OpenFpgaStage::DEVICE));
  CHECK(session.read_input(OpenFpgaInput::CIRCUIT));
  CHECK(session.reached_stages().empty());
  CHECK(session.has_all_inputs());

  /* Reading the VPR architecture again drops the circuit as well */
  CHECK(session.complete(OpenFpgaStage::DEVICE));
  CHECK(session.read_input(OpenFpgaInput::VPR_ARCH));
  CHECK(session.reached_stages().empty());
  CHECK(session.has_input(OpenFpgaInput::VPR_ARCH));
  CHECK(session.has_input(OpenFpgaInput::OPENFPGA_ARCH));
  CHECK(!session.has_input(OpenFpgaInput::CIRCUIT));
  CHECK(!session.has_all_inputs());
  /* The device is made from the architectures, without the circuit */
  CHECK(session.can_run(OpenFpgaStage::DEVICE));
  CHECK(!session.can_run(OpenFpgaStage::PACKED));
  CHECK(session.can_read(OpenFpgaInput::CIRCUIT));

  /* The flow can then go on */
  CHECK(session.read_input(OpenFpgaInput::CIRCUIT));
  CHECK(session.complete(OpenFpgaStage::DEVICE));
}

static void test_failed_input() {
  OpenFpgaSession session;
  run_all(session);

  session.fail_input(OpenFpgaInput::OPENFPGA_ARCH);
  CHECK(!session.has_input(OpenFpgaInput::OPENFPGA_ARCH));
  CHECK(session.has_input(OpenFpgaInput::VPR_ARCH));
  CHECK(session.has_input(OpenFpgaInput::CIRCUIT));
  CHECK(session.reached_stages().empty());

  /* A failure on the VPR architecture takes the circuit with it */
  session.fail_input(OpenFpgaInput::VPR_ARCH);
  CHECK(!session.has_input(OpenFpgaInput::VPR_ARCH));
  CHECK(!session.has_input(OpenFpgaInput::CIRCUIT));
  CHECK(session.uninitialized());
}

static void test_failure_message() {
  OpenFpgaSession session;
  run_all(session);

  /* The message is kept with the stage that failed, until it is forgotten */
  CHECK(nullptr == session.failure(OpenFpgaStage::ROUTED));
  session.fail(OpenFpgaStage::ROUTED, "no legal routing");
  CHECK(nullptr != session.failure(OpenFpgaStage::ROUTED));
  CHECK("no legal routing" == *session.failure(OpenFpgaStage::ROUTED));
  CHECK(nullptr == session.failure(OpenFpgaStage::PLACED));
  CHECK(!session.reached(OpenFpgaStage::ROUTED));
  CHECK(session.reached(OpenFpgaStage::PLACED));

  /* A failure without a message is not remembered */
  session.fail(OpenFpgaStage::PACKED);
  CHECK(nullptr == session.failure(OpenFpgaStage::PACKED));

  /* Running the stage again forgets it */
  run_all(session);
  session.fail(OpenFpgaStage::ROUTED, "again");
  CHECK(session.complete(OpenFpgaStage::ROUTED));
  CHECK(nullptr == session.failure(OpenFpgaStage::ROUTED));

  /* So does dropping the stage for another reason: an earlier stage that runs
   * again, an option that it depends on, or an input that is read again */
  session.fail(OpenFpgaStage::ROUTED, "once more");
  CHECK(session.complete(OpenFpgaStage::PLACED));
  CHECK(nullptr == session.failure(OpenFpgaStage::ROUTED));

  session.fail(OpenFpgaStage::ROUTED, "the width");
  std::string error;
  CHECK(session.set_app_option("router.route_chan_width", "21", error));
  CHECK(nullptr == session.failure(OpenFpgaStage::ROUTED));

  run_all(session);
  session.fail(OpenFpgaStage::ROUTED, "input");
  CHECK(session.read_input(OpenFpgaInput::CIRCUIT));
  CHECK(nullptr == session.failure(OpenFpgaStage::ROUTED));

  /* The session forgets everything on a reset */
  run_all(session);
  session.fail(OpenFpgaStage::PLACED, "reset");
  session.reset();
  CHECK(nullptr == session.failure(OpenFpgaStage::PLACED));
}

static void test_stage_log() {
  OpenFpgaSession session;
  run_all(session);

  /* What a stage printed, and its time, are kept with the stage */
  CHECK(nullptr == session.stage_log(OpenFpgaStage::PLACED));
  session.set_stage_log(OpenFpgaStage::PLACED, "placed");
  session.set_stage_seconds(OpenFpgaStage::PLACED, 1.5);
  CHECK("placed" == *session.stage_log(OpenFpgaStage::PLACED));
  CHECK(1.5 == *session.stage_seconds(OpenFpgaStage::PLACED));
  CHECK(nullptr == session.stage_log(OpenFpgaStage::PACKED));

  /* A stage that is not reached has none */
  session.fail(OpenFpgaStage::ROUTED);
  session.set_stage_log(OpenFpgaStage::ROUTED, "routed");
  CHECK(nullptr == session.stage_log(OpenFpgaStage::ROUTED));

  /* They are forgotten with the stage: when it runs again, or an earlier
   * stage does, and on a reset */
  CHECK(session.complete(OpenFpgaStage::PLACED));
  CHECK(nullptr == session.stage_log(OpenFpgaStage::PLACED));
  CHECK(nullptr == session.stage_seconds(OpenFpgaStage::PLACED));

  session.set_stage_log(OpenFpgaStage::PLACED, "again");
  session.set_stage_log(OpenFpgaStage::ROUTED, "routed");
  CHECK(session.complete(OpenFpgaStage::PACKED));
  CHECK(nullptr == session.stage_log(OpenFpgaStage::PLACED));

  run_all(session);
  session.set_stage_log(OpenFpgaStage::PACKED, "packed");
  session.reset();
  CHECK(nullptr == session.stage_log(OpenFpgaStage::PACKED));
}

static void test_failure() {
  OpenFpgaSession session;

  /* A failed stage and the ones that depend on it are dropped */
  run_all(session);
  session.fail(OpenFpgaStage::PLACED);
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE,
                              OpenFpgaStage::PACKED}));
  CHECK(session.can_run(OpenFpgaStage::PLACED));
  CHECK(!session.can_run(OpenFpgaStage::ROUTED));

  /* Only the branch that fails is dropped */
  run_all(session);
  session.fail(OpenFpgaStage::ANALYZED);
  CHECK(!session.reached(OpenFpgaStage::ANALYZED));
  CHECK(session.reached(OpenFpgaStage::REPACKED));
  CHECK(session.reached(OpenFpgaStage::BITSTREAM));

  run_all(session);
  session.fail(OpenFpgaStage::REPACKED);
  CHECK(session.reached(OpenFpgaStage::ANALYZED));
  CHECK(!session.reached(OpenFpgaStage::REPACKED));
  CHECK(!session.reached(OpenFpgaStage::BITSTREAM));

  run_all(session);
  session.fail(OpenFpgaStage::BITSTREAM);
  CHECK(session.reached(OpenFpgaStage::REPACKED));
  CHECK(!session.reached(OpenFpgaStage::BITSTREAM));

  /* A failure of the device drops the stages after it, and keeps the design
   * and the inputs */
  run_all(session);
  session.fail(OpenFpgaStage::DEVICE);
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN}));
  CHECK(session.has_all_inputs());
  CHECK(session.can_run(OpenFpgaStage::DEVICE));

  /* Failing a stage that was not reached changes nothing */
  run_up_to(session, OpenFpgaStage::PACKED);
  session.fail(OpenFpgaStage::ANALYZED);
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE,
                              OpenFpgaStage::PACKED}));
  OpenFpgaSession fresh;
  fresh.fail(OpenFpgaStage::ROUTED);
  fresh.fail(OpenFpgaStage::UNINIT);
  CHECK(fresh.uninitialized());

  /* The session recovers by running the stage again */
  run_up_to(session, OpenFpgaStage::ROUTED);
  session.fail(OpenFpgaStage::ANALYZED);
  CHECK(session.complete(OpenFpgaStage::ANALYZED));
}

static void test_reset() {
  OpenFpgaSession session;
  run_up_to(session, OpenFpgaStage::ROUTED);
  session.reset();
  CHECK(session.uninitialized());
  CHECK(session.reached_stages().empty());
  CHECK(!session.has_all_inputs());
  CHECK(!session.can_run(OpenFpgaStage::DEVICE));
  CHECK(!session.can_read(OpenFpgaInput::CIRCUIT));
}

static void test_names() {
  CHECK(openfpga::to_string(OpenFpgaStage::UNINIT) == "UNINIT");
  CHECK(openfpga::to_string(OpenFpgaStage::DEVICE) == "DEVICE");
  CHECK(openfpga::to_string(OpenFpgaStage::PACKED) == "PACKED");
  CHECK(openfpga::to_string(OpenFpgaStage::PLACED) == "PLACED");
  CHECK(openfpga::to_string(OpenFpgaStage::ROUTED) == "ROUTED");
  CHECK(openfpga::to_string(OpenFpgaStage::ANALYZED) == "ANALYZED");
  CHECK(openfpga::to_string(OpenFpgaStage::REPACKED) == "REPACKED");
  CHECK(openfpga::to_string(OpenFpgaStage::BITSTREAM) == "BITSTREAM");
  CHECK(openfpga::to_string(OpenFpgaInput::VPR_ARCH) == "VPR_ARCH");
  CHECK(openfpga::to_string(OpenFpgaInput::OPENFPGA_ARCH) == "OPENFPGA_ARCH");
  CHECK(openfpga::to_string(OpenFpgaInput::CIRCUIT) == "CIRCUIT");
}

static void test_vpr_generation() {
  OpenFpgaSession session;
  CHECK(0 == session.vpr_generation());
  session.set_vpr_generation(7);
  CHECK(7 == session.vpr_generation());
  /* Resetting forgets the inputs and the stages, not the generation */
  session.reset();
  CHECK(7 == session.vpr_generation());
}

static void test_linked_generation() {
  OpenFpgaSession session;
  CHECK(0 == session.linked_generation());
  session.set_linked_generation(3);
  CHECK(3 == session.linked_generation());
  /* What was linked is forgotten with the flow */
  session.reset();
  CHECK(0 == session.linked_generation());
}

static void test_input_file() {
  OpenFpgaSession session;
  /* An input that is not read has no file, and one read without a file too */
  CHECK(session.input_file(OpenFpgaInput::VPR_ARCH).empty());
  session.read_input(OpenFpgaInput::VPR_ARCH, "/a/arch.xml");
  session.read_input(OpenFpgaInput::OPENFPGA_ARCH, "/a/openfpga.xml");
  session.read_input(OpenFpgaInput::CIRCUIT, "/a/c.blif");
  CHECK("/a/arch.xml" == session.input_file(OpenFpgaInput::VPR_ARCH));
  CHECK("/a/openfpga.xml" == session.input_file(OpenFpgaInput::OPENFPGA_ARCH));
  CHECK("/a/c.blif" == session.input_file(OpenFpgaInput::CIRCUIT));

  /* Reading an input again replaces its file */
  session.read_input(OpenFpgaInput::OPENFPGA_ARCH, "/b/openfpga.xml");
  CHECK("/b/openfpga.xml" == session.input_file(OpenFpgaInput::OPENFPGA_ARCH));

  /* The circuit is dropped with the VPR architecture it was read against */
  session.read_input(OpenFpgaInput::VPR_ARCH, "/b/arch.xml");
  CHECK("/b/arch.xml" == session.input_file(OpenFpgaInput::VPR_ARCH));
  CHECK(session.input_file(OpenFpgaInput::CIRCUIT).empty());
  CHECK("/b/openfpga.xml" == session.input_file(OpenFpgaInput::OPENFPGA_ARCH));

  /* A failed input is forgotten, and so is the circuit when it is the VPR
   * architecture */
  session.read_input(OpenFpgaInput::CIRCUIT, "/b/c.blif");
  session.fail_input(OpenFpgaInput::CIRCUIT);
  CHECK(session.input_file(OpenFpgaInput::CIRCUIT).empty());
  session.read_input(OpenFpgaInput::CIRCUIT, "/b/c.blif");
  session.fail_input(OpenFpgaInput::VPR_ARCH);
  CHECK(session.input_file(OpenFpgaInput::VPR_ARCH).empty());
  CHECK(session.input_file(OpenFpgaInput::CIRCUIT).empty());

  session.reset();
  CHECK(session.input_file(OpenFpgaInput::OPENFPGA_ARCH).empty());
}

static void test_imported_file() {
  OpenFpgaSession session;
  /* Only a valid stage has a file */
  session.set_imported(OpenFpgaStage::PACKED, "a.net");
  CHECK(session.imported_file(OpenFpgaStage::PACKED).empty());

  session.read_input(OpenFpgaInput::VPR_ARCH);
  session.read_input(OpenFpgaInput::OPENFPGA_ARCH);
  session.read_input(OpenFpgaInput::CIRCUIT);
  session.complete(OpenFpgaStage::DESIGN);
  session.complete(OpenFpgaStage::DEVICE);
  session.complete(OpenFpgaStage::PACKED);
  session.set_imported(OpenFpgaStage::PACKED, "a.net");
  CHECK("a.net" == session.imported_file(OpenFpgaStage::PACKED));
  session.complete(OpenFpgaStage::PLACED);
  session.set_imported(OpenFpgaStage::PLACED, "a.place");

  /* Running a stage forgets its file and the ones after it, not before */
  session.complete(OpenFpgaStage::PLACED);
  CHECK("a.net" == session.imported_file(OpenFpgaStage::PACKED));
  CHECK(session.imported_file(OpenFpgaStage::PLACED).empty());

  session.set_imported(OpenFpgaStage::PLACED, "a.place");
  /* An option of the packing drops the packing and what follows */
  std::string error;
  CHECK(session.set_app_option("cluster.timing_gain_weight", "0.5", error));
  CHECK(session.imported_file(OpenFpgaStage::PACKED).empty());
  CHECK(session.imported_file(OpenFpgaStage::PLACED).empty());

  session.complete(OpenFpgaStage::DEVICE);
  session.complete(OpenFpgaStage::PACKED);
  session.set_imported(OpenFpgaStage::PACKED, "a.net");
  session.reset();
  CHECK(session.imported_file(OpenFpgaStage::PACKED).empty());
}

/* A design directory that is read is a design that is loaded, also when its
 * RTL is not synthesized and there is no circuit */
static void test_design_loaded() {
  OpenFpgaSession session;
  CHECK(session.read_input(OpenFpgaInput::VPR_ARCH));
  CHECK(session.read_input(OpenFpgaInput::OPENFPGA_ARCH));
  CHECK(session.complete(OpenFpgaStage::DEVICE));

  /* DESIGN is reached with no circuit; DEVICE is kept */
  session.load_design();
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE}));
  /* Packing needs the netlist: a design without a circuit cannot be packed */
  CHECK(!session.can_run(OpenFpgaStage::PACKED));
  CHECK(!session.complete(OpenFpgaStage::PACKED));
  /* Loading it again changes nothing */
  session.load_design();
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE}));

  /* Reading the circuit drops every stage, as an input does, and VPR reaching
   * DESIGN again makes it a design with a circuit that can be packed */
  CHECK(session.read_input(OpenFpgaInput::CIRCUIT));
  CHECK(session.reached_stages().empty());
  CHECK(session.complete(OpenFpgaStage::DESIGN));
  CHECK(session.complete(OpenFpgaStage::DEVICE));
  CHECK(session.can_run(OpenFpgaStage::PACKED));

  /* Reading an input drops it, as it drops every stage */
  session.reset();
  CHECK(session.read_input(OpenFpgaInput::VPR_ARCH));
  session.load_design();
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN}));
  CHECK(session.read_input(OpenFpgaInput::OPENFPGA_ARCH));
  CHECK(session.reached_stages().empty());
}

static void test_design_stage() {
  OpenFpgaSession session;
  CHECK(session.read_input(OpenFpgaInput::VPR_ARCH));
  CHECK(session.read_input(OpenFpgaInput::OPENFPGA_ARCH));
  /* The device is made from the architectures alone, without the design */
  CHECK(!session.can_run(OpenFpgaStage::DESIGN));
  CHECK(session.complete(OpenFpgaStage::DEVICE));
  CHECK(!session.can_run(OpenFpgaStage::PACKED));
  CHECK(reached_are(session, {OpenFpgaStage::DEVICE}));

  /* The design is the circuit read; packing needs it */
  CHECK(session.read_input(OpenFpgaInput::CIRCUIT));
  CHECK(session.reached_stages().empty());
  CHECK(session.complete(OpenFpgaStage::DEVICE));
  CHECK(!session.can_run(OpenFpgaStage::PACKED));
  CHECK(session.complete(OpenFpgaStage::DESIGN));
  /* DESIGN and DEVICE are side by side: completing one keeps the other */
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE}));
  CHECK(session.complete(OpenFpgaStage::PACKED));
  CHECK(session.complete(OpenFpgaStage::PLACED));
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE,
                              OpenFpgaStage::PACKED, OpenFpgaStage::PLACED}));

  /* A change of the design drops packing and what follows, and keeps the
   * device */
  session.fail(OpenFpgaStage::DESIGN);
  CHECK(reached_are(session, {OpenFpgaStage::DEVICE}));
  CHECK(!session.can_run(OpenFpgaStage::PACKED));
  CHECK(session.complete(OpenFpgaStage::DESIGN));
  CHECK(session.complete(OpenFpgaStage::PACKED));
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE,
                              OpenFpgaStage::PACKED}));

  /* A change of the device keeps the design */
  session.fail(OpenFpgaStage::DEVICE);
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN}));

  /* Dropping the circuit drops the design, and every stage */
  CHECK(session.complete(OpenFpgaStage::DEVICE));
  session.drop_input(OpenFpgaInput::CIRCUIT);
  CHECK(session.reached_stages().empty());
  CHECK(!session.can_run(OpenFpgaStage::DESIGN));

  /* Another circuit drops the design too */
  run_up_to(session, OpenFpgaStage::PACKED);
  CHECK(session.read_input(OpenFpgaInput::CIRCUIT));
  CHECK(session.reached_stages().empty());

  /* Every stage but DEVICE comes after DESIGN, and every stage but DESIGN
   * comes after DEVICE */
  for (const OpenFpgaStage& stage : all_stages) {
    CHECK(openfpga::stage_follows(stage, OpenFpgaStage::DESIGN) ==
          (OpenFpgaStage::DEVICE != stage));
    CHECK(openfpga::stage_follows(stage, OpenFpgaStage::DEVICE) ==
          (OpenFpgaStage::DESIGN != stage));
  }
  CHECK(openfpga::to_string(OpenFpgaStage::DESIGN) == "DESIGN");
}

static void test_required_stage() {
  CHECK(openfpga::required_stage(OpenFpgaStage::UNINIT) ==
        OpenFpgaStage::UNINIT);
  CHECK(openfpga::required_stage(OpenFpgaStage::DESIGN) ==
        OpenFpgaStage::UNINIT);
  CHECK(openfpga::required_stage(OpenFpgaStage::DEVICE) ==
        OpenFpgaStage::UNINIT);
  CHECK(openfpga::required_stage(OpenFpgaStage::PACKED) ==
        OpenFpgaStage::DEVICE);
  CHECK(openfpga::required_stage(OpenFpgaStage::PLACED) ==
        OpenFpgaStage::PACKED);
  CHECK(openfpga::required_stage(OpenFpgaStage::ROUTED) ==
        OpenFpgaStage::PLACED);
  CHECK(openfpga::required_stage(OpenFpgaStage::ANALYZED) ==
        OpenFpgaStage::ROUTED);
  CHECK(openfpga::required_stage(OpenFpgaStage::REPACKED) ==
        OpenFpgaStage::ROUTED);
  CHECK(openfpga::required_stage(OpenFpgaStage::BITSTREAM) ==
        OpenFpgaStage::REPACKED);
}

static void test_context_has_session() {
  OpenfpgaContext context;
  const OpenfpgaContext& const_context = context;
  CHECK(const_context.session().uninitialized());
  CHECK(context.mutable_session().read_input(OpenFpgaInput::VPR_ARCH));
  CHECK(const_context.session().has_input(OpenFpgaInput::VPR_ARCH));
}

/* The device is made from the architectures alone; packing needs the
 * design */
static void test_device_without_circuit() {
  OpenFpgaSession session;
  CHECK(session.read_input(OpenFpgaInput::VPR_ARCH));
  CHECK(!session.has_architectures());
  CHECK(session.read_input(OpenFpgaInput::OPENFPGA_ARCH));
  CHECK(session.has_architectures());
  CHECK(!session.has_all_inputs());
  CHECK(session.can_run(OpenFpgaStage::DEVICE));
  CHECK(session.complete(OpenFpgaStage::DEVICE));
  CHECK(!session.can_run(OpenFpgaStage::PACKED));
  CHECK(!session.complete(OpenFpgaStage::PACKED));
  CHECK(session.read_input(OpenFpgaInput::CIRCUIT));
  CHECK(session.can_run(OpenFpgaStage::DEVICE));
  CHECK(session.complete(OpenFpgaStage::DEVICE));
  CHECK(!session.can_run(OpenFpgaStage::PACKED));
  CHECK(session.complete(OpenFpgaStage::DESIGN));
  CHECK(session.complete(OpenFpgaStage::DEVICE));
  CHECK(session.can_run(OpenFpgaStage::PACKED));
}

/* With the analytical placer, the packing and the placement are one result:
 * what drops the placement drops the packing */
static void test_analytical_placer() {
  OpenFpgaSession session;
  std::string error;
  CHECK(!session.analytical_placer());
  run_up_to(session, OpenFpgaStage::ROUTED);
  CHECK(session.set_app_option("place.placer", "analytical", error));
  CHECK(session.analytical_placer());
  /* place.placer tunes the packing */
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE}));
  CHECK(session.complete(OpenFpgaStage::PACKED));
  CHECK(session.complete(OpenFpgaStage::PLACED));
  CHECK(session.complete(OpenFpgaStage::ROUTED));
  CHECK(session.set_app_option("place.seed", "7", error));
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE}));
  CHECK(session.complete(OpenFpgaStage::PACKED));
  CHECK(session.complete(OpenFpgaStage::PLACED));
  session.fail(OpenFpgaStage::PLACED, "");
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE}));
  /* The classic placer keeps the packing */
  CHECK(session.set_app_option("place.placer", "classic", error));
  CHECK(session.complete(OpenFpgaStage::PACKED));
  CHECK(session.complete(OpenFpgaStage::PLACED));
  CHECK(session.set_app_option("place.seed", "8", error));
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE,
                              OpenFpgaStage::PACKED}));
}

/* What a plugin keeps with the architectures goes when one is read */
static void test_architecture_state() {
  OpenFpgaSession session;
  std::string error;
  run_up_to(session, OpenFpgaStage::ROUTED);
  session.set_attachment("example.data", "{\"a\":1}");
  session.set_attachment("example.more", "[]");
  CHECK("{\"a\":1}" == session.attachment("example.data"));
  CHECK(session.attachment("example.none").empty());
  CHECK(session.attachment_keys() ==
        std::vector<std::string>({"example.data", "example.more"}));
  session.clear_attachment("example.more");
  CHECK(session.attachment_keys() ==
        std::vector<std::string>({"example.data"}));

  /* A channel width with an owner is read only: the same value is fine */
  CHECK(session.set_app_option("router.route_chan_width", "30", error));
  session.set_fixed_channel_width_owner("the device 'x'");
  CHECK(
    session.fixed_option("router.route_chan_width").find("the device 'x'") !=
    std::string::npos);
  CHECK(session.fixed_option("place.seed").empty());
  CHECK(session.set_app_option("router.route_chan_width", "30", error));
  CHECK(!session.set_app_option("router.route_chan_width", "32", error));
  CHECK(error.find("read only") != std::string::npos);
  CHECK(!session.reset_app_option("router.route_chan_width"));

  /* The cache options go back to their default with the architectures */
  CHECK(session.set_app_option("filename.read_rr_graph_file", "g.xml", error));
  session.set_cache_options({"filename.read_rr_graph_file"});
  CHECK(!session.app_options().is_default("filename.read_rr_graph_file"));

  /* The circuit keeps them */
  CHECK(session.read_input(OpenFpgaInput::CIRCUIT));
  CHECK(!session.attachment("example.data").empty());
  CHECK(!session.fixed_channel_width_owner().empty());

  /* An architecture drops them all */
  CHECK(session.read_input(OpenFpgaInput::OPENFPGA_ARCH));
  CHECK(session.attachment_keys().empty());
  CHECK(session.fixed_channel_width_owner().empty());
  CHECK(session.fixed_option("router.route_chan_width").empty());
  CHECK(session.app_options().is_default("filename.read_rr_graph_file"));
  CHECK(session.cache_options().empty());
  CHECK(session.set_app_option("router.route_chan_width", "32", error));

  /* And so does an architecture that fails, and reset() */
  session.set_attachment("example.data", "1");
  session.fail_input(OpenFpgaInput::VPR_ARCH);
  CHECK(session.attachment_keys().empty());
  session.set_attachment("example.data", "1");
  session.reset();
  CHECK(session.attachment_keys().empty());
}

/* The generation of a stage changes each time it completes */
static void test_stage_generation() {
  OpenFpgaSession session;
  CHECK(0 == session.stage_generation(OpenFpgaStage::DEVICE));
  run_up_to(session, OpenFpgaStage::PLACED);
  const uint64_t placed = session.stage_generation(OpenFpgaStage::PLACED);
  const uint64_t device = session.stage_generation(OpenFpgaStage::DEVICE);
  CHECK(0 != placed && 0 != device && placed != device);
  CHECK(session.complete(OpenFpgaStage::PLACED));
  CHECK(placed != session.stage_generation(OpenFpgaStage::PLACED));
  CHECK(device == session.stage_generation(OpenFpgaStage::DEVICE));
  CHECK(0 == session.stage_generation(OpenFpgaStage::ROUTED));
  session.fail(OpenFpgaStage::PLACED);
  CHECK(0 == session.stage_generation(OpenFpgaStage::PLACED));
}

/* An option of a plugin: its owner, its stage, and the names it may have */
static void test_registered_app_option() {
  const openfpga::AppOptionValue value =
    openfpga::AppOptionValue::make_int(3, "A number of the plugin");
  openfpga::register_app_option("myplugin", "myplugin.level", value,
                                OpenFpgaStage::ROUTED);
  /* Again, by the same plugin (a second shell): fine */
  openfpga::register_app_option("myplugin", "myplugin.level", value,
                                OpenFpgaStage::ROUTED);
  for (const auto& wrong : {std::make_pair("myplugin", "other.level"),
                            std::make_pair("other", "myplugin.level"),
                            std::make_pair("myplugin", "myplugin.a.b"),
                            std::make_pair("place", "place.seed"),
                            std::make_pair("myplugin", "place.seed"),
                            std::make_pair("myplugin", "place.a.b"),
                            std::make_pair("myplugin", ".level"),
                            std::make_pair("myplugin", "myplugin.")}) {
    bool refused = false;
    try {
      openfpga::register_app_option(wrong.first, wrong.second, value,
                                    OpenFpgaStage::ROUTED);
    } catch (const std::invalid_argument&) {
      refused = true;
    }
    CHECK(refused);
  }
  CHECK("myplugin" == openfpga::app_option_owner("myplugin.level"));
  CHECK("vpr" == openfpga::app_option_owner("place.seed"));
  CHECK("openfpga" == openfpga::app_option_owner("place.placer"));
  CHECK(openfpga::app_option_owner("nothing.here").empty());
  OpenFpgaStage stage = OpenFpgaStage::DEVICE;
  CHECK(openfpga::app_option_stage("myplugin.level", stage));
  CHECK(OpenFpgaStage::ROUTED == stage);

  /* An option in the group of an engine: the owner is still the plugin, and
   * the stage is the one it gave, not the one of the group */
  openfpga::register_app_option("myplugin", "general.myplugin_corner", value,
                                OpenFpgaStage::PLACED);
  CHECK("myplugin" == openfpga::app_option_owner("general.myplugin_corner"));
  CHECK(openfpga::app_option_stage("general.myplugin_corner", stage));
  CHECK(OpenFpgaStage::PLACED == stage);
  /* Another plugin cannot take it, nor the options of the engines */
  bool taken = false;
  try {
    openfpga::register_app_option("another", "general.myplugin_corner", value,
                                  OpenFpgaStage::PLACED);
  } catch (const std::invalid_argument&) {
    taken = true;
  }
  CHECK(taken);

  /* A session made after has it, and changing it drops its stage */
  OpenFpgaSession session;
  std::string error;
  run_up_to(session, OpenFpgaStage::ANALYZED);
  CHECK(session.set_app_option("myplugin.level", "4", error));
  CHECK(reached_are(session, {OpenFpgaStage::DESIGN, OpenFpgaStage::DEVICE,
                              OpenFpgaStage::PACKED, OpenFpgaStage::PLACED}));
}

/* A default that a device gives: the value follows it, a reset gives it
 * back, and the engine is still given what differs from its own default */
static void test_session_default_of_an_option() {
  OpenFpgaSession session;
  std::string error;
  run_up_to(session, OpenFpgaStage::ANALYZED);
  const std::string core_default =
    session.app_options().core_default_of("place.seed").to_string();

  /* An option at its default takes the new one, and its stage is dropped */
  CHECK(session.set_app_option_default("place.seed", "4", error));
  CHECK("4" == session.app_options().find("place.seed")->to_string());
  CHECK("4" == session.app_options().default_of("place.seed").to_string());
  CHECK(session.app_options().is_default("place.seed"));
  CHECK(!session.app_options().is_core_default("place.seed"));
  CHECK(core_default ==
        session.app_options().core_default_of("place.seed").to_string());
  CHECK(!session.reached(OpenFpgaStage::PLACED));
  CHECK(session.reached(OpenFpgaStage::PACKED));

  /* A change is a change from the default of the device, and a reset gives
   * the default of the device */
  CHECK(session.set_app_option("place.seed", "9", error));
  CHECK(!session.app_options().is_default("place.seed"));
  CHECK(session.reset_app_option("place.seed"));
  CHECK("4" == session.app_options().find("place.seed")->to_string());

  /* A value that the person changed stays when the default changes */
  CHECK(session.set_app_option("place.seed", "9", error));
  CHECK(session.set_app_option_default("place.seed", "5", error));
  CHECK("9" == session.app_options().find("place.seed")->to_string());
  CHECK("5" == session.app_options().default_of("place.seed").to_string());

  /* Nothing changes if the default is refused */
  CHECK(!session.set_app_option_default("place.seed", "abc", error));
  CHECK(!session.set_app_option_default("place.nope", "1", error));
  CHECK("5" == session.app_options().default_of("place.seed").to_string());

  /* The other sessions have the default of the engine */
  OpenFpgaSession other;
  CHECK(other.app_options().is_core_default("place.seed"));
  CHECK(core_default ==
        other.app_options().default_of("place.seed").to_string());

  /* The defaults of the engine again: the value that was at the default
   * follows, the one that was changed does not */
  CHECK(session.reset_app_option("place.seed"));
  CHECK(
    session.set_app_option_default("router.max_router_iterations", "7", error));
  session.reset_app_option_defaults();
  CHECK(core_default == session.app_options().find("place.seed")->to_string());
  CHECK(session.app_options().is_core_default("router.max_router_iterations"));
  CHECK(session.app_options().is_default("router.max_router_iterations"));
}

/* The settings, the link, the fabric and the output of build_bitstream
 * and the recipe that a plugin sets */
static void test_bitstream_state() {
  OpenFpgaSession session;
  run_all(session);
  session.set_vpr_generation(3);
  CHECK(!session.link_current() && !session.fabric_current());
  session.set_linked_generation(3);
  CHECK(session.link_current() && !session.fabric_current());
  session.set_fabric_built();
  CHECK(session.fabric_current());

  openfpga::BitstreamOutput output;
  output.file = "a.bit";
  session.set_bitstream_output(output);
  CHECK(nullptr != session.bitstream_output());

  /* Simulation settings: the link and the fabric go, the stages stay */
  session.read_settings("simulation_setting", "sim.xml", false);
  CHECK(!session.link_current() && !session.fabric_current());
  CHECK(session.reached(OpenFpgaStage::BITSTREAM));
  CHECK(nullptr != session.bitstream_output());
  CHECK(session.settings_files("simulation_setting") ==
        std::vector<std::string>({"sim.xml"}));

  /* Bitstream settings: REPACKED and BITSTREAM go too, and the output */
  session.set_linked_generation(3);
  session.read_settings("bitstream_setting", "a.xml", false);
  session.read_settings("bitstream_setting", "b.xml", true);
  CHECK(session.settings_files("bitstream_setting") ==
        std::vector<std::string>({"a.xml", "b.xml"}));
  CHECK(!session.link_current());
  CHECK(!session.reached(OpenFpgaStage::REPACKED));
  CHECK(!session.reached(OpenFpgaStage::BITSTREAM));
  CHECK(session.reached(OpenFpgaStage::ANALYZED));
  CHECK(nullptr == session.bitstream_output());
  session.read_settings("bitstream_setting", "c.xml", false);
  CHECK(session.settings_files("bitstream_setting") ==
        std::vector<std::string>({"c.xml"}));

  /* The output is set only when BITSTREAM is reached, and goes with it */
  session.set_bitstream_output(output);
  CHECK(nullptr == session.bitstream_output());
  CHECK(session.complete(OpenFpgaStage::REPACKED));
  CHECK(session.complete(OpenFpgaStage::BITSTREAM));
  session.set_bitstream_output(output);
  CHECK(nullptr != session.bitstream_output());
  CHECK(session.complete(OpenFpgaStage::ROUTED));
  CHECK(nullptr == session.bitstream_output());

  /* A new link drops the fabric; the recipe goes with the architecture */
  session.set_linked_generation(3);
  session.set_fabric_built();
  session.set_linked_generation(3);
  CHECK(!session.fabric_current());
  openfpga::BitstreamRecipe recipe;
  recipe.supported = false;
  recipe.owner = "the device 'x'";
  session.set_bitstream_recipe(recipe);
  CHECK(!session.bitstream_recipe().supported);
  CHECK("the device 'x'" == session.bitstream_recipe().owner);
  CHECK(session.read_input(OpenFpgaInput::OPENFPGA_ARCH));
  CHECK(session.bitstream_recipe().supported);
  CHECK(session.bitstream_recipe().owner.empty());
  CHECK(session.bitstream_recipe().fabric_options ==
        std::vector<std::string>({"--compress_routing"}));
}

int main() {
  test_initial_state();
  test_architecture_state();
  test_stage_generation();
  test_registered_app_option();
  test_session_default_of_an_option();
  test_device_without_circuit();
  test_analytical_placer();
  test_inputs();
  test_input_orders();
  test_forward_flow();
  test_no_skipping();
  test_branches();
  test_rerun_invalidates_dependents();
  test_rerun_sibling_branches();
  test_reread_inputs();
  test_failed_input();
  test_failure();
  test_failure_message();
  test_stage_log();
  test_reset();
  test_names();
  test_vpr_generation();
  test_linked_generation();
  test_input_file();
  test_imported_file();
  test_required_stage();
  test_design_stage();
  test_design_loaded();
  test_context_has_session();
  test_bitstream_state();

  if (0 != num_failures) {
    std::fprintf(stderr, "%d check(s) failed\n", num_failures);
    return 1;
  }
  std::printf("All OpenFpgaSession tests passed\n");
  return 0;
}
