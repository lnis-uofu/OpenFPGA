/*********************************************************************
 * Member functions for class Shell
 ********************************************************************/
#include <algorithm>
#include <cstring>
#include <exception>
#include <fstream>

/* Headers from vtrutil library */
#include "vtr_assert.h"
#include "vtr_log.h"

/* Headers from openfpgautil library */
#include "openfpga_tokenizer.h"

/* Headers from readline library */
#include "openfpga_readline.h"

/* Headers from openfpgashell library */
#include "command_echo.h"
#include "command_parser.h"

/* Begin namespace openfpga */
namespace openfpga {

/*********************************************************************
 * Public constructors
 ********************************************************************/
template <class T>
Shell<T>::Shell() {
  name_ = std::string("shell_no_name");
  time_start_ = 0;
}

/************************************************************************
 * Public Accessors : aggregates
 ***********************************************************************/
template <class T>
std::string Shell<T>::name() const {
  return name_;
}

template <class T>
std::string Shell<T>::title() const {
  return title_;
}

template <class T>
typename Shell<T>::shell_command_range Shell<T>::commands() const {
  return vtr::make_range(command_ids_.begin(), command_ids_.end());
}

template <class T>
ShellCommandId Shell<T>::command(const std::string& name) const {
  /* Ensure that the name is unique in the command list */
  std::map<std::string, ShellCommandId>::const_iterator name_it =
    command_name2ids_.find(name);
  if (name_it == command_name2ids_.end()) {
    return ShellCommandId::INVALID();
  }
  return command_name2ids_.at(name);
}

template <class T>
std::string Shell<T>::command_description(const ShellCommandId& cmd_id) const {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  return command_description_[cmd_id];
}

template <class T>
ShellCommandClassId Shell<T>::command_class(
  const ShellCommandId& cmd_id) const {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  return command_classes_[cmd_id];
}

template <class T>
std::string Shell<T>::command_class_name(
  const ShellCommandClassId& cmd_class_id) const {
  VTR_ASSERT(true == valid_command_class_id(cmd_class_id));
  return command_class_names_[cmd_class_id];
}

template <class T>
const Command& Shell<T>::command(const ShellCommandId& cmd_id) const {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  return commands_[cmd_id];
}

template <class T>
const CommandContext& Shell<T>::command_context(
  const ShellCommandId& cmd_id) const {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  return command_contexts_[cmd_id];
}

template <class T>
std::vector<ShellCommandId> Shell<T>::command_dependency(
  const ShellCommandId& cmd_id) const {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  return command_dependencies_[cmd_id];
}

template <class T>
std::vector<ShellCommandId> Shell<T>::commands_by_class(
  const ShellCommandClassId& cmd_class_id) const {
  VTR_ASSERT(true == valid_command_class_id(cmd_class_id));
  return commands_by_classes_[cmd_class_id];
}

template <class T>
ShellCommandClassId Shell<T>::find_command_class(
  const std::string& name) const {
  auto found = command_class2ids_.find(name);
  return command_class2ids_.end() == found ? ShellCommandClassId::INVALID()
                                           : found->second;
}

template <class T>
std::string Shell<T>::registrar() const {
  return registrar_;
}

template <class T>
std::string Shell<T>::command_owner(const ShellCommandId& cmd_id) const {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  return command_owners_[cmd_id];
}

template <class T>
std::string Shell<T>::command_overrider(const ShellCommandId& cmd_id) const {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  return command_overriders_[cmd_id];
}

template <class T>
std::string Shell<T>::command_remover(const ShellCommandId& cmd_id) const {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  return command_removers_[cmd_id];
}

template <class T>
bool Shell<T>::command_removed(const ShellCommandId& cmd_id) const {
  return !command_remover(cmd_id).empty();
}

template <class T>
std::string Shell<T>::command_hider(const ShellCommandId& cmd_id) const {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  return command_hiders_[cmd_id];
}

template <class T>
std::string Shell<T>::command_hide_reason(const ShellCommandId& cmd_id) const {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  return command_hide_reasons_[cmd_id];
}

template <class T>
std::vector<std::string> Shell<T>::command_before_hook_owners(
  const ShellCommandId& cmd_id) const {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  std::vector<std::string> owners;
  for (const BeforeHook& hook : command_before_hooks_[cmd_id]) {
    owners.push_back(hook.owner);
  }
  return owners;
}

template <class T>
std::vector<std::string> Shell<T>::command_after_hook_owners(
  const ShellCommandId& cmd_id) const {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  std::vector<std::string> owners;
  for (const AfterHook& hook : command_after_hooks_[cmd_id]) {
    owners.push_back(hook.owner);
  }
  return owners;
}

template <class T>
std::vector<std::string> Shell<T>::after_any_hook_owners() const {
  std::vector<std::string> owners;
  for (const AfterHook& hook : after_any_hooks_) {
    owners.push_back(hook.owner);
  }
  return owners;
}

/************************************************************************
 * Public mutators
 ***********************************************************************/
template <class T>
void Shell<T>::set_name(const char* name) {
  name_ = std::string(name);
}

template <class T>
void Shell<T>::add_title(const char* title) {
  title_ = std::string(title);
}

template <class T>
void Shell<T>::set_registrar(const std::string& name) {
  registrar_ = name;
}

template <class T>
std::string Shell<T>::registrar_label(const std::string& owner) const {
  return owner.empty() ? name_ : "plugin '" + owner + "'";
}

template <class T>
ShellCommandId Shell<T>::registered_command(const std::string& name,
                                            const char* action) const {
  ShellCommandId cmd_id = command(name);
  if (ShellCommandId::INVALID() == cmd_id) {
    throw ShellRegistrationError(registrar_label(registrar_) + " cannot " +
                                 action + " the command '" + name +
                                 "', which is not defined");
  }
  if (command_removed(cmd_id)) {
    throw ShellRegistrationError(registrar_label(registrar_) + " cannot " +
                                 action + " the command '" + name +
                                 "', which was removed by " +
                                 registrar_label(command_removers_[cmd_id]));
  }
  return cmd_id;
}

/* Add a command with it description */
template <class T>
ShellCommandId Shell<T>::add_command(const Command& cmd, const char* descr,
                                     const bool& hidden) {
  /* Ensure that the name is unique in the command list */
  std::map<std::string, ShellCommandId>::const_iterator name_it =
    command_name2ids_.find(std::string(cmd.name()));
  if (name_it != command_name2ids_.end()) {
    const ShellCommandId defined = name_it->second;
    throw ShellRegistrationError(
      registrar_label(registrar_) + " cannot add the command '" + cmd.name() +
      "': it is " +
      (command_removed(defined)
         ? "a command removed by " + registrar_label(command_removers_[defined])
         : "defined by " + registrar_label(command_owners_[defined])));
  }

  /* This is a legal name. we can create a new id */
  ShellCommandId shell_cmd = ShellCommandId(command_ids_.size());
  command_ids_.push_back(shell_cmd);
  command_hidden_.push_back(hidden);
  commands_.emplace_back(cmd);
  command_contexts_.push_back(CommandContext(cmd));
  command_description_.push_back(descr);
  command_classes_.push_back(ShellCommandClassId::INVALID());
  command_execute_function_types_.emplace_back();
  command_const_execute_functions_.emplace_back();
  command_standard_execute_functions_.emplace_back();
  command_short_const_execute_functions_.emplace_back();
  command_short_execute_functions_.emplace_back();
  command_builtin_execute_functions_.emplace_back();
  command_plugin_execute_functions_.emplace_back();
  command_floating_execute_functions_.emplace_back();
  command_macro_execute_functions_.emplace_back();
  command_status_.push_back(
    CMD_EXEC_NONE); /* By default, the command should be marked as fatal error
                       as it has been never executed */
  command_dependencies_.emplace_back();
  command_alternatives_.emplace_back();
  command_owners_.push_back(registrar_);
  command_overriders_.emplace_back();
  command_removers_.emplace_back();
  command_hiders_.emplace_back();
  command_hide_reasons_.emplace_back();
  command_protected_.push_back(false);
  command_before_hooks_.emplace_back();
  command_after_hooks_.emplace_back();

  /* Register the name in the name2id map */
  command_name2ids_[cmd.name()] = shell_cmd;
  if (!hidden) {
    commands4autocomplete_.push_back(cmd.name());
  }

  return shell_cmd;
}

template <class T>
void Shell<T>::protect_command(const ShellCommandId& cmd_id) {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  command_protected_[cmd_id] = true;
}

template <class T>
ShellCommandId Shell<T>::override_command(const std::string& name) {
  const ShellCommandId cmd_id = registered_command(name, "override");
  if (registrar_.empty()) {
    throw ShellRegistrationError("Only a plugin overrides a command ('" + name +
                                 "')");
  }
  if (registrar_ == command_owners_[cmd_id]) {
    throw ShellRegistrationError(registrar_label(registrar_) +
                                 " cannot override its own command '" + name +
                                 "'");
  }
  if (!command_overriders_[cmd_id].empty()) {
    throw ShellRegistrationError(registrar_label(registrar_) +
                                 " cannot override the command '" + name +
                                 "', which is overridden by " +
                                 registrar_label(command_overriders_[cmd_id]));
  }
  command_overriders_[cmd_id] = registrar_;
  return cmd_id;
}

/* A plugin changes only its own commands and the ones it overrode; the shell
 * changes only its own */
template <class T>
static void check_may_change(const Shell<T>& shell,
                             const ShellCommandId& cmd_id, const char* action) {
  VTR_ASSERT(true == shell.valid_command_id(cmd_id));
  const std::string& name = shell.command(cmd_id).name();
  if (shell.command_removed(cmd_id)) {
    throw ShellRegistrationError("Cannot " + std::string(action) +
                                 " the command '" + name +
                                 "', which was removed");
  }
  if (shell.registrar() != shell.command_owner(cmd_id) &&
      shell.registrar() != shell.command_overrider(cmd_id)) {
    throw ShellRegistrationError(
      (shell.registrar().empty() ? shell.name()
                                 : "plugin '" + shell.registrar() + "'") +
      " cannot " + action + " the command '" + name + "' of " +
      (shell.command_owner(cmd_id).empty()
         ? shell.name()
         : "plugin '" + shell.command_owner(cmd_id) + "'") +
      " without overriding it");
  }
}

template <class T>
void Shell<T>::extend_command_options(
  const ShellCommandId& cmd_id, const std::function<void(Command&)>& extend) {
  check_may_change(*this, cmd_id, "change the options of");
  struct Option {
    std::string name;
    std::string short_name;
    bool required;
    bool require_value;
    e_option_value_type value_type;
  };
  std::vector<Option> before;
  for (const CommandOptionId& opt : commands_[cmd_id].options()) {
    before.push_back({commands_[cmd_id].option_name(opt),
                      commands_[cmd_id].option_short_name(opt),
                      commands_[cmd_id].option_required(opt),
                      commands_[cmd_id].option_require_value(opt),
                      commands_[cmd_id].option_require_value_type(opt)});
  }
  Command changed = commands_[cmd_id];
  extend(changed);
  if (changed.name() != commands_[cmd_id].name()) {
    throw ShellRegistrationError("The command '" + commands_[cmd_id].name() +
                                 "' cannot be renamed");
  }
  for (const Option& option : before) {
    const CommandOptionId opt = changed.option(option.name);
    if (CommandOptionId::INVALID() == opt ||
        changed.option_short_name(opt) != option.short_name ||
        changed.option_required(opt) != option.required ||
        changed.option_require_value(opt) != option.require_value ||
        changed.option_require_value_type(opt) != option.value_type) {
      throw ShellRegistrationError(
        "The option '" + option.name + "' of the command '" +
        commands_[cmd_id].name() +
        "' must stay as it is: options can only be added");
    }
  }
  commands_[cmd_id] = changed;
  command_contexts_[cmd_id] = CommandContext(commands_[cmd_id]);
}

template <class T>
void Shell<T>::deregister_command(const std::string& name) {
  const ShellCommandId cmd_id = registered_command(name, "remove");
  if (registrar_.empty()) {
    throw ShellRegistrationError("Only a plugin removes a command ('" + name +
                                 "')");
  }
  if (command_protected_[cmd_id]) {
    throw ShellRegistrationError(registrar_label(registrar_) +
                                 " cannot remove the command '" + name +
                                 "', which the shell needs");
  }
  for (const ShellCommandId& other : commands()) {
    if (other == cmd_id || command_removed(other)) {
      continue;
    }
    const std::vector<ShellCommandId>& deps = command_dependencies_[other];
    const std::vector<ShellCommandId>& alts = command_alternatives_[other];
    const bool depends =
      deps.end() != std::find(deps.begin(), deps.end(), cmd_id);
    const bool stands_for =
      alts.end() != std::find(alts.begin(), alts.end(), cmd_id);
    if (depends || stands_for) {
      throw ShellRegistrationError(
        registrar_label(registrar_) + " cannot remove the command '" + name +
        "': '" + commands_[other].name() + "' " +
        (depends ? "depends on it" : "has it as an alternative"));
    }
  }
  command_removers_[cmd_id] = registrar_;
  commands4autocomplete_.erase(std::remove(commands4autocomplete_.begin(),
                                           commands4autocomplete_.end(), name),
                               commands4autocomplete_.end());
}

template <class T>
void Shell<T>::hide_command(const std::string& name,
                            const std::string& reason) {
  const ShellCommandId cmd_id = registered_command(name, "hide");
  if (registrar_.empty()) {
    throw ShellRegistrationError("Only a plugin hides a command ('" + name +
                                 "')");
  }
  if (command_protected_[cmd_id]) {
    throw ShellRegistrationError(registrar_label(registrar_) +
                                 " cannot hide the command '" + name +
                                 "', which the shell needs");
  }
  if (!command_hiders_[cmd_id].empty() &&
      registrar_ != command_hiders_[cmd_id]) {
    throw ShellRegistrationError(
      registrar_label(registrar_) + " cannot hide the command '" + name +
      "', which is hidden by " + registrar_label(command_hiders_[cmd_id]));
  }
  command_hidden_[cmd_id] = true;
  command_hiders_[cmd_id] = registrar_;
  command_hide_reasons_[cmd_id] = reason;
  commands4autocomplete_.erase(std::remove(commands4autocomplete_.begin(),
                                           commands4autocomplete_.end(), name),
                               commands4autocomplete_.end());
}

template <class T>
void Shell<T>::on_before(const std::string& name,
                         const before_hook_type& hook) {
  const ShellCommandId cmd_id = registered_command(name, "hook");
  command_before_hooks_[cmd_id].push_back({registrar_, hook});
}

template <class T>
void Shell<T>::on_after(const std::string& name, const after_hook_type& hook) {
  const ShellCommandId cmd_id = registered_command(name, "hook");
  command_after_hooks_[cmd_id].push_back({registrar_, hook});
}

template <class T>
void Shell<T>::on_after_any(const after_hook_type& hook) {
  after_any_hooks_.push_back({registrar_, hook});
}

template <class T>
void Shell<T>::set_command_class(const ShellCommandId& cmd_id,
                                 const ShellCommandClassId& cmd_class_id) {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  VTR_ASSERT(true == valid_command_class_id(cmd_class_id));
  command_classes_[cmd_id] = cmd_class_id;
  /* Update the fast look-up to spot commands in a class */
  std::vector<ShellCommandId>::iterator it =
    std::find(commands_by_classes_[cmd_class_id].begin(),
              commands_by_classes_[cmd_class_id].end(), cmd_id);
  /* The command does not exist in the class, add it */
  if (it == commands_by_classes_[cmd_class_id].end()) {
    commands_by_classes_[cmd_class_id].push_back(cmd_id);
  }
}

template <class T>
void Shell<T>::set_command_const_execute_function(
  const ShellCommandId& cmd_id,
  std::function<int(const T&, const Command&, const CommandContext&)>
    exec_func) {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  check_may_change(*this, cmd_id, "set how to run");
  command_execute_function_types_[cmd_id] = CONST_STANDARD;
  command_const_execute_functions_[cmd_id] = exec_func;
}

template <class T>
void Shell<T>::set_command_execute_function(
  const ShellCommandId& cmd_id,
  std::function<int(T&, const Command&, const CommandContext&)> exec_func) {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  check_may_change(*this, cmd_id, "set how to run");
  command_execute_function_types_[cmd_id] = STANDARD;
  command_standard_execute_functions_[cmd_id] = exec_func;
}

template <class T>
void Shell<T>::set_command_const_execute_function(
  const ShellCommandId& cmd_id, std::function<int(const T&)> exec_func) {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  check_may_change(*this, cmd_id, "set how to run");
  command_execute_function_types_[cmd_id] = CONST_SHORT;
  command_short_const_execute_functions_[cmd_id] = exec_func;
}

template <class T>
void Shell<T>::set_command_execute_function(const ShellCommandId& cmd_id,
                                            std::function<int(T&)> exec_func) {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  check_may_change(*this, cmd_id, "set how to run");
  command_execute_function_types_[cmd_id] = SHORT;
  command_short_execute_functions_[cmd_id] = exec_func;
}

template <class T>
void Shell<T>::set_command_execute_function(const ShellCommandId& cmd_id,
                                            std::function<void()> exec_func) {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  check_may_change(*this, cmd_id, "set how to run");
  command_execute_function_types_[cmd_id] = BUILTIN;
  command_builtin_execute_functions_[cmd_id] = exec_func;
}

template <class T>
void Shell<T>::set_command_execute_function(
  const ShellCommandId& cmd_id, std::function<int(int, char**)> exec_func) {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  check_may_change(*this, cmd_id, "set how to run");
  command_execute_function_types_[cmd_id] = MACRO;
  command_macro_execute_functions_[cmd_id] = exec_func;
}

template <class T>
void Shell<T>::set_command_execute_function(
  const ShellCommandId& cmd_id,
  std::function<int(Shell<T>*, T&, const Command&, const CommandContext&)>
    exec_func) {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  check_may_change(*this, cmd_id, "set how to run");
  command_execute_function_types_[cmd_id] = PLUGIN;
  command_plugin_execute_functions_[cmd_id] = exec_func;
}

template <class T>
void Shell<T>::set_command_execute_function(
  const ShellCommandId& cmd_id,
  std::function<int(const Command&, const CommandContext&)> exec_func) {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  check_may_change(*this, cmd_id, "set how to run");
  command_execute_function_types_[cmd_id] = FLOATING;
  command_floating_execute_functions_[cmd_id] = exec_func;
}

template <class T>
void Shell<T>::set_command_dependency(
  const ShellCommandId& cmd_id,
  const std::vector<ShellCommandId>& dependent_cmds) {
  /* Validate the command id as well as each of the command dependency */
  check_may_change(*this, cmd_id, "set the dependencies of");
  for (ShellCommandId dependent_cmd : dependent_cmds) {
    VTR_ASSERT(true == valid_command_id(dependent_cmd));
    if (command_removed(dependent_cmd)) {
      throw ShellRegistrationError(
        "The command '" + commands_[cmd_id].name() + "' cannot depend on '" +
        commands_[dependent_cmd].name() + "', which was removed by " +
        registrar_label(command_removers_[dependent_cmd]));
    }
  }
  command_dependencies_[cmd_id] = dependent_cmds;
}

template <class T>
void Shell<T>::add_command_alternative(
  const ShellCommandId& cmd_id, const ShellCommandId& alternative_cmd_id) {
  VTR_ASSERT(true == valid_command_id(cmd_id));
  /* The registrar declares that its own command stands for another one */
  check_may_change(*this, alternative_cmd_id, "make an alternative of");
  if (command_removed(cmd_id)) {
    throw ShellRegistrationError(
      "The command '" + commands_[alternative_cmd_id].name() +
      "' cannot stand for '" + commands_[cmd_id].name() +
      "', which was removed");
  }
  command_alternatives_[cmd_id].push_back(alternative_cmd_id);
}

/* Add a command with it description */
template <class T>
ShellCommandClassId Shell<T>::add_command_class(const char* name) {
  /* Ensure that the name is unique in the command list */
  std::map<std::string, ShellCommandClassId>::const_iterator name_it =
    command_class2ids_.find(std::string(name));
  if (name_it != command_class2ids_.end()) {
    return ShellCommandClassId::INVALID();
  }

  /* This is a legal name. we can create a new id */
  ShellCommandClassId cmd_class =
    ShellCommandClassId(command_class_ids_.size());
  command_class_ids_.push_back(cmd_class);
  command_class_names_.push_back(std::string(name));

  /* Register the name in the name2id map */
  command_class2ids_[std::string(name)] = cmd_class;

  /* Register in the fast look-up for commands by classes */
  commands_by_classes_.emplace_back();

  return cmd_class;
}

/************************************************************************
 * Public executors
 ***********************************************************************/
template <class T>
void Shell<T>::run_interactive_mode(T& context, const bool& quiet_mode) {
  if (false == quiet_mode) {
    /* Reset timer since it does not come from another mode */
    time_start_ = std::clock();

    VTR_LOG("Start interactive mode of %s...\n", name().c_str());

    /* Print the title of the shell */
    if (!title().empty()) {
      VTR_LOG("%s\n", title().c_str());
    }
  }

  /* Wait for users input and execute the command */
  initialize_readline(commands4autocomplete_);
  std::string cmd_prompt = name() + std::string("> ");
  while (true) {
    std::string cmd_line = get_user_input(cmd_prompt);
    /* If the line is not empty:
     * Try to execute the command and
     * Add to history
     */
    if (!cmd_line.empty()) {
      /* Do not allow any hidden command to be directly called by users */
      execute_command(cmd_line.c_str(), context, false);
    }
  }
}

template <class T>
void Shell<T>::run_script_mode(const char* script_file_name, T& context,
                               const bool& batch_mode) {
  time_start_ = std::clock();

  VTR_LOG("Reading script file %s...\n", script_file_name);

  /* Print the title of the shell */
  if (!title().empty()) {
    VTR_LOG("%s\n", title().c_str());
  }

  std::string line;

  /* Create an input file stream */
  std::ifstream fp(script_file_name);

  if (!fp.is_open()) {
    /* Fail to open the file, ask user to check */
    VTR_LOG("Fail to open the script file: %s! Please check its location\n",
            script_file_name);
    return;
  }

  /* Consider that each line may not end due to the continued line charactor
   * Use cmd_line to conjunct multiple lines
   */
  std::string cmd_line;

  /* Read line by line */
  while (getline(fp, line)) {
    /* Skip empty line */
    if (true == line.empty()) {
      continue;
    }

    /* If the line that starts with '#', it is commented, we can skip */
    if ('#' == line.front()) {
      continue;
    }
    /* Try to split the line with '#', the string before '#' is the read command
     * we want */
    std::string cmd_part = line;
    std::size_t cmd_end_pos = line.find_first_of('#');
    /* If the full line has '#', we need the part before it */
    if (cmd_end_pos != std::string::npos) {
      cmd_part = line.substr(0, cmd_end_pos);
    }

    /* Remove the space at the end of the line
     * So that we can check easily if there is a continued line in the end
     */
    StringToken cmd_part_tokenizer(cmd_part);
    cmd_part_tokenizer.rtrim(std::string(" "));
    cmd_part = cmd_part_tokenizer.data();

    /* If the line ends with '\', this is a continued line, parse the next until
     * it ends */
    if ('\\' == cmd_part.back()) {
      /* Pop up the last charactor and conjunct to cmd_line */
      cmd_part.pop_back();

      if (!cmd_part.empty()) {
        cmd_line += cmd_part;
      }
      /* Not finished yet. Parse the next line */
      continue;
    } else {
      /* End of this line, if cmd_line is empty,
       * there is no previous lines, cache the part we have
       * and then execute the command
       */
      cmd_line += cmd_part;
    }

    /* Remove the space at the beginning of the line */
    StringToken cmd_line_tokenizer(cmd_line);
    cmd_line_tokenizer.ltrim(std::string(" "));
    cmd_line = cmd_line_tokenizer.data();

    /* Process the command only when the full command line in ended */
    if (!cmd_line.empty()) {
      VTR_LOG("\nCommand line to execute: %s\n", cmd_line.c_str());
      /* Do not allow any hidden command to be directly called by users */
      int status = execute_command(cmd_line.c_str(), context, false);
      /* Empty the line ready to start a new line */
      cmd_line.clear();

      /* Check the execution status of the command,
       * if fatal error happened, we should abort immediately
       */
      if (CMD_EXEC_FATAL_ERROR == status) {
        VTR_LOG("Fatal error occurred!\n");
        /* If in the batch mode, we will exit with errors */
        VTR_LOGV(batch_mode, "%s Abort\n", name_.c_str());
        if (batch_mode) {
          exit(CMD_EXEC_FATAL_ERROR);
        }
        /* If not in the batch mode, we will got to interactive mode */
        VTR_LOGV(!batch_mode, "Enter interactive mode\n");
        break;
      }
    }
  }
  fp.close();

  /* If not in batch mode, switch to interactive mode, stay tuned */
  if (!batch_mode) {
    run_interactive_mode(context, true);
  }
}

template <class T>
void Shell<T>::run_execute_mode(const char* command_lines, T& context) {
  time_start_ = std::clock();

  /* Print the title of the shell */
  if (!title().empty()) {
    VTR_LOG("%s\n", title().c_str());
  }

  std::string exec_lines = command_lines ? command_lines : "";
  size_t cmd_begin = 0;

  while (cmd_begin < exec_lines.size()) {
    size_t cmd_end = exec_lines.find(';', cmd_begin);
    if (std::string::npos == cmd_end) {
      cmd_end = exec_lines.size();
    }

    std::string cmd_line = exec_lines.substr(cmd_begin, cmd_end - cmd_begin);

    StringToken cmd_line_tokenizer(cmd_line);
    cmd_line_tokenizer.ltrim(std::string(" \t\n\r"));
    cmd_line_tokenizer.rtrim(std::string(" \t\n\r"));
    cmd_line = cmd_line_tokenizer.data();

    if (!cmd_line.empty()) {
      VTR_LOG("\nCommand line to execute: %s\n", cmd_line.c_str());
      /* Do not allow any hidden command to be directly called by users */
      int status = execute_command(cmd_line.c_str(), context, false);
      if (CMD_EXEC_FATAL_ERROR == status) {
        VTR_LOG("Fatal error occurred!\n");
        break;
      }
    }

    if (cmd_end == exec_lines.size()) {
      break;
    }
    cmd_begin = cmd_end + 1;
  }
}

template <class T>
void Shell<T>::print_commands(const bool& show_hidden) const {
  /* Print the commands by their classes */
  for (const ShellCommandClassId& cmd_class : command_class_ids_) {
    /* If there are only hidden commands inside, do not even need to show the
     * class name here */
    bool hidden_class = true;
    for (const ShellCommandId& cmd : commands_by_classes_[cmd_class]) {
      if (!command_hidden_[cmd] && !command_removed(cmd)) {
        hidden_class = false;
        break;
      }
    }

    /* Print the class name */
    if (!show_hidden && hidden_class) {
      continue;
    }
    VTR_LOG("%s:\n", command_class_names_[cmd_class].c_str());

    for (const ShellCommandId& cmd : commands_by_classes_[cmd_class]) {
      if ((!show_hidden && command_hidden_[cmd]) || command_removed(cmd)) {
        continue;
      }
      /* Where a command comes from, when it is not the shell's own */
      std::string origin;
      if (!command_owners_[cmd].empty()) {
        origin += " (plugin " + command_owners_[cmd] + ")";
      }
      if (!command_overriders_[cmd].empty()) {
        origin += " (overridden by plugin " + command_overriders_[cmd] + ")";
      }
      VTR_LOG("\t%s%s\n", commands_[cmd].name().c_str(), origin.c_str());
    }

    /* Put a new line in the end as a splitter */
    VTR_LOG("\n");
  }

  /* The commands that plugins removed */
  bool removed_title = false;
  for (const ShellCommandId& cmd : commands()) {
    if (!command_removed(cmd) || (!show_hidden && command_hidden_[cmd])) {
      continue;
    }
    if (!removed_title) {
      VTR_LOG("Removed by plugins:\n");
      removed_title = true;
    }
    VTR_LOG("\t%s (plugin %s)\n", commands_[cmd].name().c_str(),
            command_removers_[cmd].c_str());
  }
  if (removed_title) {
    VTR_LOG("\n");
  }

  /* The commands that plugins hid from the users, and what to use instead */
  bool hidden_title = false;
  for (const ShellCommandId& cmd : commands()) {
    if (show_hidden || command_hiders_[cmd].empty() || command_removed(cmd)) {
      continue;
    }
    if (!hidden_title) {
      VTR_LOG("Hidden by plugins:\n");
      hidden_title = true;
    }
    VTR_LOG("\t%s (plugin %s)%s%s\n", commands_[cmd].name().c_str(),
            command_hiders_[cmd].c_str(),
            command_hide_reasons_[cmd].empty() ? "" : ": ",
            command_hide_reasons_[cmd].c_str());
  }
  if (hidden_title) {
    VTR_LOG("\n");
  }

  /* Put a new line in the end as a splitter */
  VTR_LOG("\n");
}

template <class T>
int Shell<T>::exit_code() const {
  /* Check all the command status, if we see fatal errors or minor errors, we
   * drop an error code */
  int exit_code = 0;
  for (const int& status : command_status_) {
    if ((status == CMD_EXEC_FATAL_ERROR) || (status == CMD_EXEC_MINOR_ERROR)) {
      exit_code = 1;
      break;
    }
  }

  return exit_code;
}

template <class T>
int Shell<T>::execution_errors() const {
  /* Show error message if we detect any errors */
  int num_err = 0;

  for (const ShellCommandId& cmd : commands()) {
    if (command_status_[cmd] == CMD_EXEC_FATAL_ERROR) {
      VTR_LOG_ERROR("Command '%s' execution has fatal errors\n",
                    commands_[cmd].name().c_str());
      num_err++;
    }

    if (command_status_[cmd] == CMD_EXEC_MINOR_ERROR) {
      VTR_LOG_ERROR("Command '%s' execution has minor errors\n",
                    commands_[cmd].name().c_str());
      num_err++;
    }
  }

  return num_err;
}

template <class T>
void Shell<T>::exit(const int& init_err) const {
  /* Check all the command status, if we see fatal errors or minor errors, we
   * drop an error code */
  int shell_exit_code = exit_code() | init_err;

  /* Show error message if we detect any errors */
  int num_err = init_err;
  if (CMD_EXEC_SUCCESS != shell_exit_code) {
    VTR_LOG("\n");
    num_err += execution_errors();
  }

  VTR_LOG("\nFinish execution with %d errors\n", num_err);

  VTR_LOG("\nThe entire %s flow took %g seconds\n", name_.c_str(),
          (double)(std::clock() - time_start_) / (double)CLOCKS_PER_SEC);

  VTR_LOG("\nThank you for using %s!\n", name().c_str());

  std::exit(shell_exit_code);
}

/************************************************************************
 * Private executors
 ***********************************************************************/
template <class T>
int Shell<T>::execute_command(const char* cmd_line, T& common_context,
                              const bool& allow_hidden_command) {
  openfpga::StringToken tokenizer(cmd_line);
  tokenizer.add_delim(' ');
  /* Do not split the string in each quote "", as they should be a piece */
  std::vector<size_t> quote_anchors = tokenizer.find_positions('\"');
  /* Quote should be not be started with! */
  if (!quote_anchors.empty() && quote_anchors.front() == 0) {
    VTR_LOG(
      "Quotes (\") should NOT be the first charactor in command line: '%s'\n",
      cmd_line);
    return CMD_EXEC_FATAL_ERROR;
  }
  /* Quotes must be in pairs! */
  if (0 != quote_anchors.size() % 2) {
    VTR_LOG("Quotes (\") are not in pair in command line: '%s'\n", cmd_line);
    return CMD_EXEC_FATAL_ERROR;
  }
  /* Tokenize the line based on anchors */
  std::vector<std::string> tokens;
  if (quote_anchors.empty()) {
    tokens = tokenizer.split(" ");
  } else {
    tokens = tokenizer.split_by_chunks('\"');
  }

  /* Find if the command name is valid */
  ShellCommandId cmd_id = command(tokens[0]);
  if (ShellCommandId::INVALID() == cmd_id) {
    VTR_LOG("Try to call a command '%s' which is not defined!\n",
            tokens[0].c_str());
    return CMD_EXEC_FATAL_ERROR;
  }
  /* Do not allow hidden commands if specified */
  if (!allow_hidden_command) {
    if (!command_hiders_[cmd_id].empty() && !command_removed(cmd_id)) {
      VTR_LOG_ERROR("The command '%s' is hidden by plugin '%s'%s%s\n",
                    tokens[0].c_str(), command_hiders_[cmd_id].c_str(),
                    command_hide_reasons_[cmd_id].empty() ? "" : ": ",
                    command_hide_reasons_[cmd_id].c_str());
      return CMD_EXEC_FATAL_ERROR;
    }
    if (command_hidden_[cmd_id]) {
      VTR_LOG("Try to call a command '%s' which is not defined!\n",
              tokens[0].c_str());
      return CMD_EXEC_FATAL_ERROR;
    }
  }
  /* A command that a plugin removed */
  if (command_removed(cmd_id)) {
    VTR_LOG_ERROR("The command '%s' was removed by plugin '%s'\n",
                  tokens[0].c_str(), command_removers_[cmd_id].c_str());
    return CMD_EXEC_FATAL_ERROR;
  }

  /* Check the dependency graph to see if all the prequistics have been met */
  for (const ShellCommandId& dep_cmd : command_dependencies_[cmd_id]) {
    bool dep_met = (CMD_EXEC_NONE != command_status_[dep_cmd]) &&
                   (CMD_EXEC_FATAL_ERROR != command_status_[dep_cmd]);
    for (const ShellCommandId& alt_cmd : command_alternatives_[dep_cmd]) {
      dep_met = dep_met || ((CMD_EXEC_NONE != command_status_[alt_cmd]) &&
                            (CMD_EXEC_FATAL_ERROR != command_status_[alt_cmd]));
    }
    if (!dep_met) {
      VTR_LOG("Command '%s' is required to be executed before command '%s'!\n",
              commands_[dep_cmd].name().c_str(),
              commands_[cmd_id].name().c_str());
      /* Echo the command help desk */
      print_command_options(commands_[cmd_id]);
      command_status_[cmd_id] = CMD_EXEC_FATAL_ERROR;
      return CMD_EXEC_FATAL_ERROR;
    }
  }

  /* Parse the options. A macro command has its own parser: its tokens are
   * given to it as they are */
  if (MACRO != command_execute_function_types_[cmd_id]) {
    /* Reset the command parse results to initial status
     * Avoid conflict when calling the same command in the second time
     */
    command_contexts_[cmd_id].reset();
    if (false ==
        parse_command(tokens, commands_[cmd_id], command_contexts_[cmd_id])) {
      /* Echo the command */
      print_command_options(commands_[cmd_id]);
      command_status_[cmd_id] = CMD_EXEC_FATAL_ERROR;
      return CMD_EXEC_FATAL_ERROR;
    }

    /* Parse succeed. Let user to confirm selected options */
    print_command_context(commands_[cmd_id], command_contexts_[cmd_id]);
  }

  return run_command(cmd_id, common_context, tokens);
}

/* What a hook that threw says */
static inline std::string hook_exception_text() {
  try {
    throw;
  } catch (const std::exception& error) {
    return error.what();
  } catch (...) {
    return "an unknown exception";
  }
}

template <class T>
int Shell<T>::run_after_hooks(const ShellCommandId& cmd_id, T& common_context,
                              int status) {
  std::vector<const AfterHook*> hooks;
  for (const AfterHook& hook : command_after_hooks_[cmd_id]) {
    hooks.push_back(&hook);
  }
  for (const AfterHook& hook : after_any_hooks_) {
    hooks.push_back(&hook);
  }
  for (const AfterHook* hook : hooks) {
    try {
      hook->func(common_context, commands_[cmd_id], command_contexts_[cmd_id],
                 status);
    } catch (...) {
      VTR_LOG_ERROR("The hook of %s after the command '%s' failed: %s\n",
                    registrar_label(hook->owner).c_str(),
                    commands_[cmd_id].name().c_str(),
                    hook_exception_text().c_str());
      status = CMD_EXEC_FATAL_ERROR;
    }
  }
  return status;
}

template <class T>
int Shell<T>::run_command(const ShellCommandId& cmd_id, T& common_context,
                          const std::vector<std::string>& tokens) {
  /* The hooks before the command may refuse it */
  for (const BeforeHook& hook : command_before_hooks_[cmd_id]) {
    std::string refusal;
    try {
      refusal =
        hook.func(common_context, commands_[cmd_id], command_contexts_[cmd_id]);
    } catch (...) {
      refusal = "its hook failed: " + hook_exception_text();
    }
    if (!refusal.empty()) {
      VTR_LOG_ERROR("The command '%s' is refused by %s: %s\n",
                    commands_[cmd_id].name().c_str(),
                    registrar_label(hook.owner).c_str(), refusal.c_str());
      command_status_[cmd_id] =
        run_after_hooks(cmd_id, common_context, CMD_EXEC_FATAL_ERROR);
      return command_status_[cmd_id];
    }
  }

  /* Execute the command depending on the type of function !
   * A command that throws has failed: its status is set before the exception
   * goes on to the caller, so that the commands that depend on it are not
   * run on what it left. Otherwise the status of its previous run would stay.
   * The hooks after it see the failure
   */
  int status = CMD_EXEC_NONE;
  try {
    switch (command_execute_function_types_[cmd_id]) {
      case MACRO: {
        /* Convert the tokens from string to char */
        std::vector<std::vector<char>> args;
        std::vector<char*> argv;
        for (const std::string& token : tokens) {
          args.emplace_back(token.begin(), token.end());
          args.back().push_back('\0');
        }
        for (std::vector<char>& arg : args) {
          argv.push_back(arg.data());
        }
        status = command_macro_execute_functions_[cmd_id](
          static_cast<int>(argv.size()), argv.data());
        break;
      }
      case PLUGIN:
        status = command_plugin_execute_functions_[cmd_id](
          this, common_context, commands_[cmd_id], command_contexts_[cmd_id]);
        break;
      case CONST_STANDARD:
        status = command_const_execute_functions_[cmd_id](
          common_context, commands_[cmd_id], command_contexts_[cmd_id]);
        break;
      case STANDARD:
        status = command_standard_execute_functions_[cmd_id](
          common_context, commands_[cmd_id], command_contexts_[cmd_id]);
        break;
      case FLOATING:
        status = command_floating_execute_functions_[cmd_id](
          commands_[cmd_id], command_contexts_[cmd_id]);
        break;
      case CONST_SHORT:
        status = command_short_const_execute_functions_[cmd_id](common_context);
        break;
      case SHORT:
        status = command_short_execute_functions_[cmd_id](common_context);
        break;
      case BUILTIN:
        command_builtin_execute_functions_[cmd_id]();
        /* Built-in execution is always correct */
        status = CMD_EXEC_SUCCESS;
        break;
      default:
        /* This is not allowed! Error out */
        VTR_LOG_ERROR("Invalid type of execute function for command '%s'!\n",
                      commands_[cmd_id].name().c_str());
        /* Exit the shell using the exit() function inside this class! */
        return CMD_EXEC_FATAL_ERROR;
    }
  } catch (...) {
    command_status_[cmd_id] = CMD_EXEC_FATAL_ERROR;
    run_after_hooks(cmd_id, common_context, CMD_EXEC_FATAL_ERROR);
    throw;
  }

  /* Forbid users to return the status CMD_EXEC_NONE */
  if (CMD_EXEC_NONE == status) {
    VTR_LOG_ERROR(
      "It is illegal to return never-executed status for an executed "
      "command!\n");
    command_status_[cmd_id] = CMD_EXEC_NONE;
    return CMD_EXEC_FATAL_ERROR;
  }

  command_status_[cmd_id] = run_after_hooks(cmd_id, common_context, status);
  return command_status_[cmd_id];
}

/************************************************************************
 * Public invalidators/validators
 ***********************************************************************/
template <class T>
bool Shell<T>::valid_command_id(const ShellCommandId& cmd_id) const {
  return (size_t(cmd_id) < command_ids_.size()) &&
         (cmd_id == command_ids_[cmd_id]);
}

template <class T>
bool Shell<T>::valid_command_class_id(
  const ShellCommandClassId& cmd_class_id) const {
  return (size_t(cmd_class_id) < command_class_ids_.size()) &&
         (cmd_class_id == command_class_ids_[cmd_class_id]);
}

} /* End namespace openfpga */
