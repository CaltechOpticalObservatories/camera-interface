/**
 * @file    archon_interface.cpp
 * @brief   implementation of Archon Interface
 * @details These functions are available to the user.
 * @author  David Hale <dhale@astro.caltech.edu>
 *
 */

#include "archon_interface.h"
#include "archon_controller.h"
#include "utilities.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace Camera {

  namespace {
    constexpr double MSEC_PER_SEC = 1000.0;

    // "<value> [ s | ms ]", returned as seconds. A unit on the argument overrides
    // the configured one for this command only.
    double exptime_sec_from(const std::string &args, bool default_is_sec) {
      size_t numeric_end = 0;
      const double value = std::stod(args, &numeric_end);  // throws on a non-numeric argument

      std::string unit = args.substr(numeric_end);
      unit.erase(std::remove_if(unit.begin(), unit.end(),
                                [](unsigned char c) { return std::isspace(c); }),
                 unit.end());

      if (unit.empty()) return default_is_sec ? value : value / MSEC_PER_SEC;
      if (caseCompareString(unit, "s") || caseCompareString(unit, "sec")) return value;
      if (caseCompareString(unit, "ms") || caseCompareString(unit, "msec")) return value / MSEC_PER_SEC;

      throw std::invalid_argument("unrecognized unit \""+unit+"\", expected s or ms");
    }

    bool is_integer(const std::string &token) {
      return !token.empty() && std::all_of(token.begin(), token.end(),
                                            [](unsigned char c) { return std::isdigit(c); });
    }

    // Split args into channel-address tokens and the rest; a label with spaces is quoted
    std::vector<std::string> tokenize_with_label(const std::string &args) {
      std::vector<std::string> tokens;
      std::string rest = args;
      if (!args.empty() && args.front() == '"') {
        const auto close = args.find('"', 1);
        if (close == std::string::npos) throw std::invalid_argument("unterminated quoted label");
        tokens.push_back(args.substr(1, close - 1));
        rest = args.substr(close + 1);
      }
      std::vector<std::string> remaining;
      Tokenize(rest, remaining, " ");
      tokens.insert(tokens.end(), remaining.begin(), remaining.end());
      return tokens;
    }

    // Resolve "<mod> <chan>" or "<label>" at the front of tokens, returning the index after it
    template <typename Resolve>
    size_t resolve_channel(const std::vector<std::string> &tokens, Resolve resolve_label,
                           int &mod, int &chan) {
      if (tokens.empty()) throw std::runtime_error("expected <mod> <chan> or <label>");
      if (!is_integer(tokens.at(0))) {
        std::tie(mod, chan) = resolve_label(tokens.at(0));
        return 1;
      }
      if (tokens.size() < 2) throw std::runtime_error("expected <mod> <chan>");
      mod  = std::stoi(tokens.at(0));
      chan = std::stoi(tokens.at(1));
      return 2;
    }

    ArchonController::BiasField bias_field_from(const std::string &name) {
      std::string mutable_name = name;
      const std::string upper = to_uppercase(mutable_name);
      if (upper == "V")      return ArchonController::BiasField::VOLTS;
      if (upper == "ORDER")  return ArchonController::BiasField::ORDER;
      if (upper == "ENABLE") return ArchonController::BiasField::ENABLE;
      if (upper == "IL")     return ArchonController::BiasField::CURRENT_LIMIT;
      if (upper == "LABEL")  return ArchonController::BiasField::LABEL;
      throw std::invalid_argument("unrecognized field \""+name+"\", expected V ORDER ENABLE IL or LABEL");
    }
  }

  /***** Camera::ArchonInterface::ArchonInterface *****************************/
  /**
   * @brief      ArchonInterface constructor
   *
   */
  ArchonInterface::ArchonInterface() {
    {
    auto ptr=std::make_unique<ArchonController>();    // create an Archon-specific Controller object
    this->controller=ptr.get();                       // store typed pointer
    Interface::controller = std::move(ptr);           // transfer ownership to base class
    }

    controller->set_interface(this);                  // provides Controller access to my Interface
  }
  /***** Camera::ArchonInterface::ArchonInterface *****************************/


  /***** Camera::ArchonInterface::controller_cmd ******************************/
  /**
   * @brief      dispatcher for Archon-specific commands
   * @details    The server calls this for every name the core does not
   *             recognize centrally. It handles the commands unique to the
   *             Archon and passes any other name to instrument_cmd.
   * @param[in]  cmd        command
   * @param[in]  args       argument list
   * @param[out] retstring  return string
   * @return     ERROR|NO_ERROR|HELP
   *
   */
  long ArchonInterface::controller_cmd(const std::string &cmd,
                                       const std::string &args,
                                       std::string &retstring) {
    if ( cmd == CAMERAD_LOADTIMING ) {
      return this->load_timing(args, retstring);
    }
    else
    if ( cmd == CAMERAD_READACF ) {
      return this->read_acf(args);
    }
    else
    if ( cmd == "getp" ) {
      return this->get_parameter(args, retstring);
    }
    else
    if ( cmd == "inreg" ) {
      return this->set_vcpu_inreg(args, retstring);
    }
    else
    if ( cmd == "setp" ) {
      return this->set_parameter(args, retstring);
    }
    else
    if ( cmd == CAMERAD_ACFMODE ) {
      return this->acfmode(args, retstring);
    }
    else
    if ( cmd == CAMERAD_RAW ) {
      return this->raw(args, retstring);
    }
    else
    if ( cmd == CAMERAD_CONFIG ) {
      return this->config(args, retstring);
    }
    else
    if ( cmd == CAMERAD_CLOCK ) {
      return this->clock(args, retstring);
    }
    else
    if ( cmd == "autofetch_mode" ) {
      return this->autofetch_mode(args, retstring);
    }
    else
    if ( cmd == CAMERAD_HEATER ) {
      return this->heater(args, retstring);
    }
    else
    if ( cmd == CAMERAD_SENSOR ) {
      return this->sensor(args, retstring);
    }
    else {
      return this->instrument_cmd(cmd, args, retstring);
    }
  }
  /***** Camera::ArchonInterface::controller_cmd ******************************/


  /***** Camera::ArchonInterface::configure_interface *************************/
  /**
   * @brief      extract+apply interface-specific parameters from config file
   * @throws     std::runtime_error
   *
   */
  void ArchonInterface::configure_interface() {
    const std::string function("Camera::ArchonInterface::configure_interface");
    logwrite(function, "");
  }
  /***** Camera::ArchonInterface::configure_interface *************************/


  /***** Camera::ArchonInterface::abort ***************************************/
  /**
   * @brief      abort an exposure
   * @param[in]  args
   * @param[out] retstring
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonInterface::abort( const std::string args, std::string &retstring ) {
    const std::string function("Camera::ArchonInterface::abort");

    // set the class abort state
    this->set_abortstate();

    // set Archon abort parameter where applicable
    return this->controller->abort();
  }
  /***** Camera::ArchonInterface::abort ***************************************/


  /***** Camera::ArchonInterface::autodir *************************************/
  /**
   * @brief
   * @param[in]  args
   * @param[out] retstring
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonInterface::autodir( const std::string args, std::string &retstring ) {
    const std::string function("Camera::ArchonInterface::autodir");
    logwrite(function, "not yet implemented");
    return ERROR;
  }
  /***** Camera::ArchonInterface::autodir *************************************/


  /***** Camera::ArchonInterface::basename ************************************/
  /**
   * @brief      set or get the image basename
   * @param[in]  args       requested base name
   * @param[out] retstring  current base name
   * @return     ERROR | NO_ERROR | HELP
   *
   */
  long ArchonInterface::basename( const std::string args, std::string &retstring ) {
    const std::string function("Camera::ArchonInterface::basename");
    long error=NO_ERROR;

    // Help
    //
    if (args=="?" || args=="help") {
      retstring = CAMERAD_BASENAME;
      retstring.append( " [ <name> ]\n" );
      retstring.append( "  set or get image basename\n" );
      return HELP;
    }

    // Base name cannot contain a "/" because that would be a subdirectory,
    // and subdirectories are not checked here, only by imdir command.
    //
    if ( args.find('/') != std::string::npos ) {
      logwrite( function, "ERROR basename cannot contain '/' character" );
      error = ERROR;
    }
    // if name is supplied the set the image name
    else if ( !args.empty() ) {
      this->camera_info.base_name = args;
      error = NO_ERROR;
    }

    // In any case, log and return the current value.
    //
    logwrite(function, "base name is "+std::string(this->camera_info.base_name));
    retstring = this->camera_info.base_name;

    return error;
  }
  /***** Camera::ArchonInterface::basename ************************************/


  /***** Camera::ArchonInterface::bias ****************************************/
  /**
   * @brief      set a bias voltage
   * @param[in]  args       contains <mod> <chan> <volts>
   * @param[out] retstring  
   * @return     ERROR | NO_ERROR | HELP
   *
   */
  long ArchonInterface::bias( const std::string args, std::string &retstring ) {
    const std::string function("Camera::ArchonInterface::bias");
    long error;

    // Help
    if (args=="?" || args=="help") {
      retstring = CAMERAD_BIAS;
      retstring.append( " [ list [<mod>] | <channel> [ <volts> | <FIELD> <VAL> ... ] ]\n" );
      retstring.append( "  <channel> is <mod> <chan> or its LABEL, quoted if it has spaces\n" );
      retstring.append( "  list [<mod>]        report every configured bias channel\n" );
      retstring.append( "  <channel>           report one channel's attributes\n" );
      retstring.append( "  <channel> <volts>   set the voltage\n" );
      retstring.append( "  Fields: V ORDER ENABLE IL LABEL, set together in one apply\n" );
      return HELP;
    }

    try {
      const auto tokens = tokenize_with_label(args);
      if (tokens.empty()) throw std::runtime_error("expected <mod> <chan>, <label> or list");

      if (tokens.at(0) == "list") {
        const int mod = (tokens.size() > 1) ? std::stoi(tokens.at(1)) : 0;
        error = this->controller->list_biases(mod, retstring);
        logwrite(function, retstring);
        return error;
      }

      int mod = 0;
      int chan = 0;
      const size_t first = resolve_channel(tokens,
          [this](const std::string &label) { return this->controller->find_bias_label(label); }, mod, chan);

      if (tokens.size() == first) {
        retstring = this->controller->read_bias_channel(mod, chan);
        logwrite(function, retstring);
        return NO_ERROR;
      }

      std::vector<std::pair<ArchonController::BiasField,std::string>> fields;

      // A lone value keeps the original "bias <mod> <chan> <volts>" form
      if (tokens.size() == first + 1) {
        fields.emplace_back(ArchonController::BiasField::VOLTS, tokens.at(first));
      }
      else {
        if ((tokens.size()-first) % 2 != 0) throw std::runtime_error("expected <FIELD> <VAL> pairs");
        for (size_t i=first; i < tokens.size(); i+=2) {
          fields.emplace_back(bias_field_from(tokens.at(i)), tokens.at(i+1));
        }
      }

      error = this->controller->set_bias_fields(mod, chan, fields, retstring);
    }
    catch (const std::exception &e) {
      retstring=std::string(e.what());
      error=ERROR;
    }

    logwrite(function, retstring);
    return error;
  }
  /***** Camera::ArchonInterface::bias ****************************************/


  /***** Camera::ArchonInterface::clock ***************************************/
  /**
   * @brief      enable or disable a clock driver channel by label or number
   */
  long ArchonInterface::clock(const std::string &args, std::string &retstring) {
    const std::string function("Camera::ArchonInterface::clock");

    if (args.empty() || args=="?" || args=="help") {
      retstring = CAMERAD_CLOCK;
      retstring.append( " [ list [<mod>] | <channel> [ on | off | slewrate fast|slow <V/us> ] ]\n" );
      retstring.append( "  <channel> is <mod> <chan> or its LABEL, quoted if it has spaces\n" );
      retstring.append( "  list [<mod>]        report every configured clock channel\n" );
      retstring.append( "  <channel>           report its enable and slew rates\n" );
      retstring.append( "  <channel> on|off    write MODm/ENABLEi and apply the module\n" );
      retstring.append( "  <channel> slewrate fast|slow <V/us>\n" );
      retstring.append( "                      write MODm/FASTSLEWRATEi or SLOWSLEWRATEi (0.001 to 1000)\n" );
      return HELP;
    }

    try {
      const auto tokens = tokenize_with_label(args);
      if (tokens.empty()) throw std::runtime_error("expected <mod> <chan>, <label> or list");

      if (tokens.at(0) == "list") {
        retstring = this->controller->list_clocks(tokens.size() > 1 ? std::stoi(tokens.at(1)) : 0);
        return NO_ERROR;
      }

      int mod = 0;
      int chan = 0;
      const size_t first = resolve_channel(tokens,
          [this](const std::string &label) { return this->controller->find_clock_label(label); }, mod, chan);

      if (tokens.size() == first) {
        retstring = this->controller->read_clock(mod, chan);
        return NO_ERROR;
      }
      if (caseCompareString(tokens.at(first), "slewrate")) {
        if (tokens.size() != first + 3) throw std::runtime_error("expected slewrate fast|slow <V/us>");
        const auto &edge = tokens.at(first + 1);
        if (!caseCompareString(edge, "fast") && !caseCompareString(edge, "slow")) {
          throw std::runtime_error("expected fast or slow, got "+edge);
        }
        retstring = this->controller->set_clock_slewrate(mod, chan, caseCompareString(edge, "fast"),
                                                         tokens.at(first + 2));
        logwrite(function, retstring);
        return NO_ERROR;
      }
      if (tokens.size() != first + 1) throw std::runtime_error("expected on, off or slewrate");

      const auto &state = tokens.at(first);
      if (!caseCompareString(state, "on") && !caseCompareString(state, "off")) {
        throw std::runtime_error("expected on or off, got "+state);
      }
      retstring = this->controller->set_clock(mod, chan, caseCompareString(state, "on"));
    }
    catch (const std::exception &e) {
      return fail(function, retstring, e.what());
    }

    logwrite(function, retstring);
    return NO_ERROR;
  }
  /***** Camera::ArchonInterface::clock ***************************************/


  /***** Camera::ArchonInterface::bin *****************************************/
  /**
   * @brief
   * @param[in]  args
   * @param[out] retstring
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonInterface::bin( const std::string args, std::string &retstring ) {
    const std::string function("Camera::ArchonInterface::bin");
    logwrite(function, "not yet implemented");
    return ERROR;
  }
  /***** Camera::ArchonInterface::bin *****************************************/


  /***** Camera::ArchonInterface::connect_controller **************************/
  /**
   * @brief      connect to Archon controller
   * @param[in]  args
   * @param[out] retstring
   * @return     ERROR | NO_ERROR | HELP
   *
   */
  long ArchonInterface::connect_controller( const std::string args, std::string &retstring ) {
    const std::string function("Camera::ArchonInterface::connect_controller");

    // Help
    if (args=="?" || args=="help") {
      retstring = CAMERAD_OPEN;
      retstring.append( "\n" );
      retstring.append( "  open connection to Archon controller\n" );
      return HELP;
    }

    // connect to the controller
    try {
      this->controller->connect();
    }
    catch (const std::exception &e) {
      return fail(function, retstring, std::string(e.what()));
    }

    logwrite(function, "connected");

    return NO_ERROR;
  }
  /***** Camera::ArchonInterface::connect_controller **************************/


  /***** Camera::ArchonInterface::disconnect_controller ***********************/
  /**
   * @brief      general description
   * @details    This version fits the general description of all virtual functions
   *             inherited by the Camera::Interface base class and is overridden
   *             by an Archon-specific implementation.
   * @param[in]  args       not used
   * @param[out] retstring  contains help on request, otherwise not used
   * @return     HELP|ERROR|NO_ERROR
   *
   */
  long ArchonInterface::disconnect_controller(const std::string args, std::string &retstring) {
    // Help
    //
    if (args=="?" || args=="help") {
      retstring = CAMERAD_CLOSE;
      retstring.append( " \n" );
      retstring.append( "  Closes host connection to Archon controller.\n" );
      return HELP;
    }
    return disconnect_controller();
  }
  /***** Camera::ArchonInterface::disconnect_controller ***********************/
  /**
   * @brief      specialized version closes connection to Archon
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonInterface::disconnect_controller() {
    const std::string function("Camera::ArchonInterface::disconnect_controller");
    controller->archon_control.Close();
    long error = controller->archon.Close();
    if (error == NO_ERROR) {
      logwrite(function, "Archon connection terminated");
    }
    else {
      logwrite( function, "ERROR disconnecting Archon" );
    }
    return error;
  }
  /***** Camera::ArchonInterface::disconnect_controller ***********************/


  /***** Camera::ArchonInterface::exptime *************************************/
  /**
   * @brief      set/get the exposure time
   * @details    The argument, and the value reported back, are in the unit
   *             LONGEXPOSURE selects: sec when true (the default), else msec.
   *             An explicit unit on the argument overrides that for one command.
   * @param[in]  args        "<time> [ s | ms ]" exposure time in current units
   * @param[out] retstring   return string
   * @return     ERROR | NO_ERROR | HELP
   *
   */
  long ArchonInterface::exptime( const std::string args, std::string &retstring ) {
    const std::string function("Camera::ArchonInterface::exptime");
    const bool longexposure = this->controller->is_longexposure;
    // Help
    if (args=="?" || args=="help") {
      retstring = CAMERAD_EXPTIME;
      retstring.append( " [ <exptime> [ s | ms ] ]\n" );
      retstring.append( "  get or optionally set the exposure time, floating point.\n" );
      retstring.append( "  Without a unit the value is in " );
      retstring.append( longexposure ? "sec" : "msec" );
      retstring.append( ", which LONGEXPOSURE selects.\n" );
      return HELP;
    }

    // If an arg was supplied then use it to try to set the exptime
    if (!args.empty()) {
      try {
        this->set_exptime(exptime_sec_from(args, longexposure));
      }
      catch (const std::exception &e) {
        return fail(function, retstring, std::string(e.what()));
      }
    }

    // read the exptime from the class, reported in the configured unit
    const double exptime_sec = this->controller->exposure_time->get();
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(3)
        << (longexposure ? exptime_sec : exptime_sec * MSEC_PER_SEC);
    retstring = oss.str();

    return NO_ERROR;
  }
  /***** Camera::ArchonInterface::exptime *************************************/


  /***** Camera::ArchonInterface::set_exptime *********************************/
  /**
   * @brief      set the exposure time
   * @details    This function is used internally and is what actually sets
   *             the exposure time.
   * @param[in]  exptime  double-precision exposure time in seconds
   * @throws     std::exception
   *
   */
  void ArchonInterface::set_exptime(double exptime) {
    try {
      this->controller->set_exptime(exptime);
    }
    catch (const std::exception &e) {
      throw;
    }
  }
  /***** Camera::ArchonInterface::set_exptime *********************************/


  /***** Camera::ArchonInterface::expose **************************************/
  /**
   * @brief      initiates an exposure sequence
   * @details    
   * @param[in]  args       optionally contains number of repeats
   * @param[out] retstring  optional return string
   * @return     ERROR | NO_ERROR | HELP
   *
   */
  long ArchonInterface::expose( const std::string args, std::string &retstring ) {
    const std::string function("Camera::ArchonInterface::expose");

    // Help
    //
    if (args=="?" || args=="help") {
      retstring = CAMERAD_EXPOSE;
      retstring.append( " [ <nseq> ]\n" );
      retstring.append( "  where <nseq> is an optional number of sequences (default=1).\n" );
      retstring.append( "  Setting <nseq> is equivalent to sending \"expose\" <nseq> times.\n" );
      return HELP;
    }

    if (!this->controller->is_connected) {
      return fail(function, retstring, "not connected to controller");
    }
    if (!this->controller->is_powered) {
      return fail(function, retstring, "power is not on");
    }
    if (!this->is_exposuremode_set()) {
      return fail(function, retstring, "exposure mode not set!");
    }

    int nseq=1;

    if (!args.empty()) {
      try { nseq = std::stoi(args);
      }
      catch (const std::exception &e) {
        retstring="ERROR reading nseq: "+std::string(e.what());
        logwrite(function, retstring);
        return ERROR;
      }
    }

    this->begin_exposure(nseq);

    int failed = 0;
    this->is_exposing = true;
    for (int seq = 0; seq < nseq; ++seq) {
      if (do_expose() != NO_ERROR) ++failed;
    }
    this->is_exposing = false;

    ExposureResult result;
    if (failed > 0) {
      result.ok = false;
      result.message = std::to_string(failed) + " of " + std::to_string(nseq) + " exposures failed";
    }
    this->end_exposure(result);

    return NO_ERROR;
  }
  /***** Camera::ArchonInterface::expose **************************************/


  /***** Camera::ArchonInterface::exposure_mode *******************************/
  /**
   * @brief      interface function to set/get the exposure mode
   * @param[in]  args       requested mode
   * @param[out] retstring  contains current mode
   * @return     ERROR | NO_ERROR | HELP
   *
   */
  long ArchonInterface::exposure_mode( const std::string args, std::string &retstring ) {
    const std::string function("Camera::ArchonInterface::exposure_mode");

    // Help
    if (args=="?" || args=="help") {
      retstring = CAMERAD_EXPOSUREMODE;
      retstring.append( " [ <mode> [ <args> ... ]\n" );
      retstring.append( "  Set or get current exposure mode.\n" );
      retstring.append( "  Valid modes are: {" );

      auto modes = this->get_exposure_modes();
      for (const auto &mode : modes) { retstring.append(" "); retstring.append(mode); }

      retstring.append( " }\n" );
      retstring.append( "  and are not case-sensitive.\n" );
      retstring.append( "  Additional optional arguments are specific to the mode.\n" );
      return HELP;
    }

    // not specified is request to return current exposure mode
    if (args.empty()) {
      if ( !this->is_exposuremode_set() ) {
        logwrite(function, "ERROR exposure mode not set!");
        retstring="undefined";
        return ERROR;
      }
      retstring=this->exposuremode->get_type();
      retstring.append(this->exposuremode->get_args_string());
      return NO_ERROR;
    }

    // otherwise something was specified so try to set exposure mode.
    // The first arg is the mode.
    // If additional (optional) args present then they are mode-specified
    // and will be passed to the constructor of the ExposureMode object.
    //
    std::vector<std::string> tokens;
    Tokenize(args, tokens, " ");
    auto mode = tokens[0];
    tokens.erase(tokens.begin());

    long error=set_exposure_mode(mode, tokens);

    // always return current mode
    if ( !this->is_exposuremode_set() ) {
      logwrite(function, "ERROR exposure mode not set!");
      retstring="undefined";
      return ERROR;
    }

    // ExposureMode objects know their own type, you just have to ask politely.
    retstring=this->exposuremode->get_type();

    // append any optional mode-specific arguments, which you can get as a string
    retstring.append(this->exposuremode->get_args_string());

    logwrite(function, retstring);

    return error;
  }
  /***** Camera::ArchonInterface::exposure_mode *******************************/


  /***** Camera::ArchonInterface::get_exposure_modes **************************/
  /**
   * @brief      return a vector of strings of recognized exposure modes
   * @return     vector<string>
   *
   */
  std::vector<std::string> ArchonInterface::get_exposure_modes() {
    std::vector<std::string> modes;
    for (const auto &mode : Camera::ArchonExposureMode::ALLMODES) { modes.push_back(mode); }
    return modes;
  }
  /***** Camera::ArchonInterface::get_exposure_modes **************************/


  /***** Camera::ArchonInterface::set_exposure_mode ***************************/
  /**
   * @brief      sets the exposure mode by creating an ExposureMode object
   * @details    This creates the appropriate exposure mode object for the
   *             requested exposure mode, providing access to that mode's functions.
   *             Once an ExposureMode object is created, it can be queried for
   *             its type.
   * @param[in]  modein  string representing the exposure mode
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonInterface::set_exposure_mode(const std::string &modein, const std::vector<std::string> &modeargs) {

    if (caseCompareString(modein, ArchonExposureMode::RAW)) {
      this->exposuremode = std::make_shared<ExposureModeRaw>(this);
    }
    else
    if (caseCompareString(modein, ArchonExposureMode::SINGLE)) {
      this->exposuremode = std::make_shared<ExposureModeSingle>(this);
    }
    else
    if (caseCompareString(modein, ArchonExposureMode::RXRV)) {
      this->exposuremode = std::make_shared<ExposureModeRXRV>(this);
    }
    else
    if (caseCompareString(modein, ArchonExposureMode::UTR_RR)) {
      this->exposuremode = std::make_shared<ExposureModeUtrRR>(this);
    }
    else {
      logwrite("Camera::ArchonInterface::set_exposure_mode",
               "ERROR unrecognized exposure mode \""+modein+"\"");
      return ERROR;
    }
    return NO_ERROR;
  }
  /***** Camera::ArchonInterface::set_exposure_mode ***************************/


  /***** Camera::ArchonInterface::get_parameter *******************************/
  /**
   * @brief      get an Archon parameter value from Configuration
   * @param[in]  args       expected string "<parametername>"
   * @param[out] retstring  contains help on request, otherwise not used
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonInterface::get_parameter(const std::string &args, std::string &retstring) {
    const std::string function("Camera::ArchonInterface::get_parameter");

    // Help
    if (args=="?" || args=="help") {
      retstring = "getp";
      retstring.append( " <name>\n" );
      retstring.append( "  Reads Archon parameter <name> from configuration memory.\n" );
      return HELP;
    }

    // args should contain only a single word, the parameter name
    if (args.find_first_of(" \t\n\r") != std::string::npos) {
      return fail(function, retstring, "expected <name>");
    }

    // get the parameter value from the controller
    try {
      retstring = this->controller->get_parameter<std::string>(args);
      return NO_ERROR;
    }
    catch (const std::exception &e) {
      logwrite(function, std::string(e.what()));
      return ERROR;
    }
  }
  /***** Camera::ArchonInterface::get_parameter *******************************/


  /***** Camera::ArchonInterface::read_acf ************************************/
  /**
   * @brief      loads the ACF file into host only
   * @details    This is a wrapper to provide outside access to load the ACF
   *             file with write_to_archon = false.
   * @param[in]  filename  (optional) fully qualified path to ACF file. Pull from
   *                       config file if not supplied.
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonInterface::read_acf(const std::string &filename) {
    return( this->controller->load_acf(filename, false) );
  }
  /***** Camera::ArchonInterface::read_acf ************************************/


  /***** Camera::ArchonInterface::load_firmware *******************************/
  /**
   * @brief      general description of load firmware
   * @details    This version fits the general description of all virtual functions
   *             inherited by the Camera::Interface base class and is overridden
   *             by an Archon-specific implementation.
   * @param[in]  args       fully qualified path of ACF
   * @param[out] retstring  contains help on request, otherwise not used
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonInterface::load_firmware(const std::string &args, std::string &retstring) {
    // Help
    if (args=="?" || args=="help") {
      retstring = CAMERAD_LOAD;
      retstring.append( " <acf-file>\n" );
      retstring.append( "  Loads the ACF file and applies the complete Archon configuration.\n" );
      retstring.append( "  Archon power will be off after this operation.\n" );
      return HELP;
    }
    // call the work function
    return load_firmware(args);
  }
  /***** Camera::ArchonInterface::load_firmware *******************************/
  /**
   * @brief      loads the ACF file and applies the complete Archon Configuration
   * @param[in]  args       fully qualified path of ACF
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonInterface::load_firmware(const std::string &acffile) {
    const std::string function("Camera::ArchonInterface::load_firmware");
    logwrite(function, acffile);

    // clear the exposure mode, so that none is selected after a load
    //
    this->exposuremode.reset();

    // load the ACF file and write to Archon configuration memory
    //
    long error = this->controller->load_acf(acffile);

    // Parse and apply the complete system configuration from configuration memory.
    // Detector power will be off after this.
    //
    if (error == NO_ERROR) error = this->controller->send_cmd(APPLYALL);

    // read/clear Archon's internal error log
    //
    if (error != NO_ERROR) this->controller->fetchlog();

    // set the acfmode to DEFAULT
    //
    if (error == NO_ERROR) error = this->set_camera_mode(std::string("DEFAULT"));

    // TODO set exptime
    // TODO other instrument-specific defaults?

    return error;
  }
  /***** Camera::ArchonInterface::load_firmware *******************************/


  /***** Camera::ArchonInterface::load_timing *********************************/
  /**
   * @brief      loads the ACF file and applies the timing script and parameters only
   * @details    This version fits the general description of all virtual functions
   *             inherited by the Camera::Interface base class and is overridden
   *             by an Archon-specific implementation.
   * @param      acffile, specified ACF to load
   * @param      retstring, reference to string for return values
   * @return     ERROR | NO_ERROR | HELP
   *
   * This function is overloaded.
   *
   * This function loads the ACF file then sends the LOADTIMING command
   * which parses and compiles only the timing script and parameters.
   *
   */
  long ArchonInterface::load_timing( const std::string args, std::string &retstring ) {
    // Help
    if (args.empty() || args=="?" || args=="help") {
      retstring = CAMERAD_LOADTIMING;
      retstring.append( " <timing.acf>\n" );
      retstring.append( "  Loads <timing.acf> file into Archon, then sends the LOADTIMING command\n" );
      retstring.append( "  which parses and compiles only the timing script and parameters.\n" );
      return HELP;
    }
    // call the work function
    return( this->load_timing(args) );
  }
  /***** Camera::ArchonInterface::load_timing *********************************/
  /**
   * @brief      loads the ACF file and applies the timing script and parameters only
   * @details    This version calls the controller class functions to do the load.
   * @param      acffile, specified ACF to load
   * @return     ERROR | NO_ERROR
   *
   * This function is overloaded.
   *
   * This function loads the ACF file then sends the LOADTIMING command
   * which parses and compiles only the timing script and parameters.
   *
   */
  long ArchonInterface::load_timing(const std::string &filename) {
    // load the ACF file into configuration memory
    //
    long error = this->controller->load_acf( filename );

    // parse timing script and parameters and apply them to the system
    //
    if (error == NO_ERROR) error = this->controller->send_cmd(LOADTIMING);

    return error;
  }
  /***** Camera::ArchonInterface::load_timing *********************************/


  /***** Camera::ArchonInterface::acfmode *************************************/
  /**
   * @brief      applies an ACF mode section directly
   * @details    Applies the settings in the ACF file's [MODE_<name>] section.
   *             It does not select an exposure mode.
   * @param[in]  args       requested mode name (case-insensitive)
   * @param[out  retstring  current mode name
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonInterface::acfmode(const std::string &args, std::string &retstring) {
    const std::string function("Camera::ArchonInterface::acfmode");
    // Help
    if (args=="?" || args=="help") {
      retstring = CAMERAD_ACFMODE;
      retstring.append( " <name>\n" );
      retstring.append( "  Applies the settings of [MODE_<name>] in the ACF file.\n" );
      retstring.append( "  Does not select an exposure mode.\n" );
      retstring.append( "  Valid modes are: {" );
      for (const auto &mode : this->controller->modemap) {
        retstring.append(" "); retstring.append(mode.first);
      }
      retstring.append( " }\n" );
      return HELP;
    }
    // call the work function
    return( this->set_camera_mode(args) );
  }
  /***** Camera::ArchonInterface::acfmode *************************************/


  /***** Camera::ArchonInterface::set_camera_mode *****************************/
  /**
   * @brief      set a camera "mode"
   * @details    This version is for internal use.
   * @param[in]  modeselect  requested mode name
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonInterface::set_camera_mode(std::string modeselect) {
    const std::string function("Camera::ArchonInterface::set_camera_mode");
    logwrite(function, modeselect);

    // cannot changes while exposure in progress

    // firmware must be loaded first
    if ( !this->controller->is_firmwareloaded ) {
      logwrite(function, "ERROR no firmware loaded");
      return ERROR;
    }

    // requested mode must have been defined in the ACF
    if ( !is_mode_defined(to_uppercase(modeselect)) ) {
      logwrite(function, "ERROR undefined mode "+modeselect+" in ACF "+this->controller->firmware);
      return ERROR;
    }

    auto mode = &this->controller->modemap[modeselect];

    // clear selected mode, set only on success
    this->controller->selectedmode.clear();

    // load mode settings from .acf and apply to Archon
    if ( this->controller->load_mode_settings(mode) != NO_ERROR ) {
      return ERROR;
    }

    if ( this->set_image_geometry(mode) != NO_ERROR ) {
      return ERROR;
    }

    // if we made it all the way to the end then this is the selected mode
    this->controller->selectedmode = modeselect;

    return NO_ERROR;
  }
  /***** Camera::ArchonInterface::set_camera_mode *****************************/


  /***** Camera::ArchonInterface::set_image_geometry **************************/
  /**
   * @brief      sets image geometry parameters after selecting a mode
   * @details    This is for internal use.
   * @param[in]  mode  pointer to modeinfo_t struct from modemap
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonInterface::set_image_geometry(ArchonController::modeinfo_t* mode) {
    const std::string function("Camera::ArchonInterface::set_image_geometry");
    auto info = &this->camera_info;

    info->detector_pixels[0] = mode->geometry.pixelcount * mode->geometry.amps[0];
    info->detector_pixels[1] = mode->geometry.linecount * mode->geometry.amps[1];

    info->region_of_interest[0] = 1;
    info->region_of_interest[1] = info->detector_pixels[0];
    info->region_of_interest[2] = 1;
    info->region_of_interest[3] = info->detector_pixels[1];

    info->binning[0] = 1;
    info->binning[1] = 1;

    uint8_t bits_per_pixel = (mode->samplemode==1) ? 32 : 16;

    info->set_axes(bits_per_pixel);

    info->image_data_bytes =
      (uint32_t)floor( ((this->camera_info.image_memory * mode->geometry.num_detect) + BLOCK_LEN - 1)/BLOCK_LEN ) * BLOCK_LEN;

    if (info->image_data_bytes==0) {
      logwrite(function, "ERROR image data size is zero! check NUM_DETECT, HORI_AMPS, VERT_AMPS");
      return ERROR;
    }

    std::stringstream msg;
    msg << "detector=" << info->detector_pixels[0] << "x" << info->detector_pixels[1]
        << " image_memory=" << info->image_memory
        << " image_data_bytes=" << info->image_data_bytes
        << " num_detect=" << mode->geometry.num_detect
        << " amps=" << mode->geometry.amps[0] << "x" << mode->geometry.amps[1]
        << " pixelcount=" << mode->geometry.pixelcount
        << " linecount=" << mode->geometry.linecount
        << " samplemode=" << mode->samplemode;
    logwrite(function, msg.str());

    return NO_ERROR;
  }
  /***** Camera::ArchonInterface::set_image_geometry **************************/


  /***** Camera::ArchonInterface::set_parameter *******************************/
  /**
   * @brief      write Archon parameter to configuration memory
   * @param[in]  args       expected string "<parametername> <value>"
   * @param[out] retstring  contains help on request, otherwise not used
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonInterface::set_parameter(const std::string &args, std::string &retstring) {
    const std::string function("Camera::ArchonInterface::set_parameter");

    // Help
    if (args=="?" || args=="help") {
      retstring = "setp";
      retstring.append( " <name> <value> | list\n" );
      retstring.append( "  Sets Archon parameter <name> to <value>.\n" );
      retstring.append( "  <value> must be in range {0:1048575}.\n" );
      retstring.append( "  Or optional 'list' will return a list of configured parameters.\n" );
      return HELP;
    }

    // return the parammap on request
    if (args=="list") {
      for (const auto &p : this->controller->parammap) {
        retstring.append(p.first); retstring.append("\n");
      }
      return HELP;
    }

    // tokenize args, expect two: <name> <value>
    std::vector<std::string> tokens;
    Tokenize(args, tokens, " ");

    if (tokens.size() != 2) {
      return fail(function, retstring, "expected <name> <value>");
    }

    // set the parameter value on the controller
    try {
      int value = std::stoi(tokens[1]);
      return( this->controller->set_parameter(tokens[0], value) );
    }
    catch (const std::exception &e) {
      logwrite(function, std::string(e.what()));
      return ERROR;
    }
  }
  /***** Camera::ArchonInterface::set_parameter *******************************/


  /***** Camera::ArchonInterface::set_vcpu_inreg ******************************/
  /**
   * @brief      write to a VCPU input register
   * @param[in]  args  reference to string expects <module> <inreg> <value>
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonInterface::set_vcpu_inreg(const std::string &args, std::string &retstring) {
    const std::string function("Camera::ArchonInterface::set_vcpu_inreg");

    // must have loaded firmware // TODO implement a command to read the configuration 
    //                           //      memory from Archon, in order to remove this restriction.
    //
    if ( ! this->controller->is_firmwareloaded ) {
      return fail(function, retstring, "firmware not loaded");
    }

    return this->controller->set_vcpu_inreg(args);
  }
  /***** Camera::ArchonInterface::set_vcpu_inreg ******************************/


  /***** Camera::ArchonInterface::raw ****************************************/
  /**
   * @brief      configure and retrieve Archon RAW (pre-CDS) data
   * @param[in]  args       "config" | "set <KEY> <VAL> [...]" | "read"
   * @param[out] retstring  RAW configuration or retrieval summary
   * @return     ERROR | NO_ERROR | HELP
   *
   */
  long ArchonInterface::raw( const std::string args, std::string &retstring ) {
    const std::string function("Camera::ArchonInterface::raw");

    if (args=="?" || args=="help") {
      retstring = CAMERAD_RAW;
      retstring.append( " [ config | set <KEY> <VAL> [...] | read | pair ]\n" );
      retstring.append( "  config              report the RAW config keywords\n" );
      retstring.append( "  set <KEY> <VAL> ..  set RAW keyword(s) then apply\n" );
      retstring.append( "  read                retrieve RAW data in-band as 16-bit samples\n" );
      retstring.append( "  pair                retrieve the image and its RAW data under one lock\n" );
      retstring.append( "  Keys: RAWENABLE RAWSEL RAWSTARTLINE RAWENDLINE RAWSTARTPIXEL RAWSAMPLES\n" );
      retstring.append( "  RAWENABLE must be set before the exposure the raw data comes from\n" );
      return HELP;
    }

    std::size_t sep = args.find_first_of(" ");
    const std::string subcmd = args.substr(0, sep);
    const std::string subargs = (sep==std::string::npos) ? "" : args.substr(sep+1);

    if (subcmd.empty() || subcmd=="config") {
      return this->controller->get_raw_config(retstring);
    }
    if (subcmd=="set") {
      return this->controller->set_raw_config(subargs, retstring);
    }
    if (subcmd=="read") {
      return this->controller->read_raw(retstring);
    }
    if (subcmd=="pair") {
      return this->controller->read_image_and_raw(retstring);
    }

    logwrite(function, "ERROR unrecognized subcommand: "+subcmd);
    retstring = "unrecognized subcommand: "+subcmd;
    return ERROR;
  }
  /***** Camera::ArchonInterface::raw ****************************************/


  /***** Camera::ArchonInterface::config *************************************/
  /**
   * @brief      read or write Archon configuration memory at runtime
   * @param[in]  args       "<KEY> [...]" | "<KEY>=<VAL> [...]" | "list [<glob>]" | "diff"
   * @param[out] retstring  KEY=VALUE lines
   * @return     ERROR | NO_ERROR | HELP
   *
   */
  long ArchonInterface::config(const std::string &args, std::string &retstring) {
    const std::string function("Camera::ArchonInterface::config");

    if (args.empty() || args=="?" || args=="help") {
      retstring = CAMERAD_CONFIG;
      retstring.append( " [ <KEY> [...] | <KEY>=<VAL> [...] | list [<glob>] | diff ]\n" );
      retstring.append( "  <KEY> ...           read keys from configuration memory\n" );
      retstring.append( "  <KEY>=<VAL> ...     write keys, then apply each affected target once\n" );
      retstring.append( "  list [<glob>]       report keys matching glob, e.g. MOD9/*\n" );
      retstring.append( "  diff                report keys whose value differs from the ACF file\n" );
      retstring.append( "  constant <NAME>[=<VAL>]  read or write a constant by name, re-applying what uses it\n" );
      retstring.append( "  Values last until the next load\n" );
      return HELP;
    }

    std::vector<std::string> tokens;
    Tokenize(args, tokens, " ");

    try {
      if (tokens.at(0) == "list") {
        retstring = this->controller->list_config(tokens.size() > 1 ? tokens.at(1) : "*");
        return NO_ERROR;
      }
      if (tokens.at(0) == "diff") {
        retstring = this->controller->diff_config();
        return NO_ERROR;
      }

      ArchonController::config_pairs_t pairs;
      if (tokens.at(0) == "constant") {
        if (tokens.size() != 2) throw std::runtime_error("expected constant <NAME>[=<VAL>]");
        const auto &definition = tokens.at(1);
        const auto key = this->controller->constant_key(definition.substr(0, definition.find('=')));
        if (definition.find('=') == std::string::npos) {
          retstring = this->controller->read_config({key});
          return NO_ERROR;
        }
        pairs.emplace_back(key, definition);
      }
      else if (tokens.at(0).find('=') == std::string::npos) {
        retstring = this->controller->read_config(tokens);
        return NO_ERROR;
      }
      else {
        for (const auto &token : tokens) {
          const auto equals = token.find('=');
          if (equals == std::string::npos || equals == 0) {
            throw std::runtime_error("expected KEY=VALUE, got "+token);
          }
          pairs.emplace_back(token.substr(0, equals), token.substr(equals + 1));
        }
      }

      retstring = this->controller->set_config(pairs, !this->is_exposing);

      const auto selected = this->controller->modemap.find(this->controller->selectedmode);
      if (selected != this->controller->modemap.end() &&
          this->set_image_geometry(&selected->second) != NO_ERROR) {
        throw std::runtime_error("updating image geometry");
      }
    }
    catch (const std::exception &e) {
      return fail(function, retstring, e.what());
    }

    logwrite(function, retstring);
    return NO_ERROR;
  }
  /***** Camera::ArchonInterface::config *************************************/


  /***** Camera::ArchonInterface::heater **************************************/
  /**
   * @brief      heater control: set/get enable, target, PID, ramp, ilim, input
   * @param[in]  args       see help text below
   * @param[out] retstring  value(s) read back
   * @return     ERROR | NO_ERROR | HELP
   *
   */
  long ArchonInterface::heater(const std::string &args, std::string &retstring) {
    const std::string function("Camera::ArchonInterface::heater");

    // Help
    if (args=="?" || args=="help") {
      retstring = CAMERAD_HEATER;
      retstring.append( " <module> <A|B> [ <on|off> [target] | <target> | PID [<p> <i> <d>]\n" );
      retstring.append( "                              | RAMP [<on|off> [rate]] | ILIM [val] | INPUT [A|B|C] ]\n" );
      retstring.append( "  control heater A or B on the given module:\n" );
      retstring.append( "    no option       get enable state and target\n" );
      retstring.append( "    on|off [target] set enable state, optionally the target\n" );
      retstring.append( "    <target>        set the target\n" );
      retstring.append( "    PID             get/set the P, I, D parameters\n" );
      retstring.append( "    RAMP            get/set ramp enable and ramprate (1-32767)\n" );
      retstring.append( "    ILIM            get/set the current limit (0-10000)\n" );
      retstring.append( "    INPUT           get/set the input sensor (C requires HeaterX)\n" );
      return HELP;
    }

    // must have loaded firmware // TODO implement a command to read the configuration
    //                           //      memory from Archon, in order to remove this restriction.
    //
    if ( ! this->controller->is_firmwareloaded ) {
      return fail(function, retstring, "firmware not loaded");
    }

    return this->controller->heater(args, retstring);
  }
  /***** Camera::ArchonInterface::heater **************************************/


  /***** Camera::ArchonInterface::sensor **************************************/
  /**
   * @brief      set or get temperature sensor excitation current and averaging
   * @param[in]  args       <module> <A|B|C> [ <current> | AVG [ <N> ] ]
   * @param[out] retstring  current value (or averaging count) read back
   * @return     ERROR | NO_ERROR | HELP
   *
   */
  long ArchonInterface::sensor(const std::string &args, std::string &retstring) {
    const std::string function("Camera::ArchonInterface::sensor");

    // Help
    if (args=="?" || args=="help") {
      retstring = CAMERAD_SENSOR;
      retstring.append( " <module> <A|B|C> [ <current> | AVG [ <N> ] ]\n" );
      retstring.append( "  set or get RTD excitation current (nano-amps) for the given sensor,\n" );
      retstring.append( "  or with AVG set/get the digital averaging count N (1,2,4,...,256).\n" );
      retstring.append( "  sensor C requires a HeaterX module.\n" );
      return HELP;
    }

    // must have loaded firmware // TODO implement a command to read the configuration
    //                           //      memory from Archon, in order to remove this restriction.
    //
    if ( ! this->controller->is_firmwareloaded ) {
      return fail(function, retstring, "firmware not loaded");
    }

    return this->controller->sensor(args, retstring);
  }
  /***** Camera::ArchonInterface::sensor **************************************/


  /***** Camera::ArchonInterface::native **************************************/
  /**
   * @brief      send native commands directly to Archon and log result
   * @details    sends the command directly to Archon but does not parse any
   *             reply. @TODO publish the reply?
   * @param[in]  args       command to send to Archon Controller
   * @param[out] retstring  reply from Archon
   * @return     ERROR|NO_ERROR|BUSY, return from controller->send_cmd() call
   *
   */
  long ArchonInterface::native( const std::string args, std::string &retstring ) {
    const std::string function("Camera::ArchonInterface::native");

    // Help
    if (args.empty() || args=="?" || args=="help") {
      retstring = CAMERAD_NATIVE;
      retstring.append( " <cmd>\n" );
      retstring.append( "  Sends <cmd> directly to Archon without parsing the reply, other than\n" );
      retstring.append( "  to confirm that it did reply.\n" );
      return HELP;
    }
    // call the work function
    long error = this->controller->send_cmd(args, retstring);

    if (!retstring.empty()) {
      logwrite(function, retstring);
      // TODO publish the reply?
    }

    return error;
  }
  /***** Camera::ArchonInterface::native **************************************/


  /***** Camera::ArchonInterface::power ***************************************/
  /**
   * @brief      turn on controller bias power supplies
   * @param[in]  args       requested state or help, on|off|?
   * @param[out] retstring  contains power_status string on success
   * @return     ERROR | NO_ERROR | HELP
   *
   */
  long ArchonInterface::power(const std::string args, std::string &retstring) {
    const std::string function("Camera::ArchonInterface::power");

    // Help
    if (args=="?" || args=="help") {
      retstring = CAMERAD_POWER;
      retstring.append( " [ on | off ]\n" );
      retstring.append( "  Turn on|off Archon bias power supplies. If no arg supplied then\n" );
      retstring.append( "  return current state.\n" );
      return HELP;
    }

    // no arg returns state
    if (args.empty()) {
      try {
        retstring = this->controller->get_power();
        return NO_ERROR;
      }
      catch (const std::exception &e) {
        return fail(function, retstring, std::string(e.what()));
      }
    }

    // parse the requested state
    int state=0;
    if ( caseCompareString(args, "on") )  { state=1; }
    else
    if ( caseCompareString(args, "off") ) { state=0; }
    else {
      return fail(function, retstring, "expected {ON|OFF}");
    }
    // set the requested Archon power state returns the current state
    try {
      retstring = this->controller->set_power(state);
    }
    catch (const std::exception &e) {
      return fail(function, retstring, std::string(e.what()));
    }

    logwrite(function, retstring);

    return NO_ERROR;
  }
  /***** Camera::ArchonInterface::power ***************************************/


  /***** Camera::ArchonInterface::test ****************************************/
  /**
   * @brief
   * @param[in]  args
   * @param[out] retstring
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonInterface::test( const std::string args, std::string &retstring ) {
    const std::string function("Camera::ArchonInterface::test");

    std::vector<std::string> tokens;

    Tokenize(args, tokens, " ");

    if (tokens.size() < 1) {
      return fail(function, retstring, "no test name provided");
    }

    std::string testname(tokens[0]);

    if (testname=="?" || testname=="help") {
      retstring = "test";
      retstring.append( " <testname> [ <args> ]\n" );
      retstring.append( "  framestatus   prints Archon frame status to log\n" );
      retstring.append( "  showinfo      prints camera info and friends\n" );
      return HELP;
    }
    else
    if (testname=="framestatus") {
      this->controller->print_frame_status();
    }
    else
    if (testname=="showinfo") {
      if (!this->controller->is_connected) {
        return fail(function, retstring, "not connected to controller");
      }
      if (!this->controller->is_firmwareloaded) {
        return fail(function, retstring, "no firmware loaded");
      }
      retstring = "\n";
      std::ostringstream oss;
      oss << "is_powered = " << (this->controller->is_powered ? "true" : "false") << "\n";
      retstring.append(oss.str()); oss.str("");
      oss << "detector_pixels = " << this->camera_info.detector_pixels[0] << " " << this->camera_info.detector_pixels[1] << "\n";
      retstring.append(oss.str()); oss.str("");
      oss << "region_of_interest =";
      for (int i=0; i<4; i++) oss << " " << this->camera_info.region_of_interest[i];
      oss << "\n"; retstring.append(oss.str()); oss.str("");
      oss << "binning = " << this->camera_info.binning[0] << " " << this->camera_info.binning[1] << "\n";
      retstring.append(oss.str()); oss.str("");
      oss << "naxes = " << this->camera_info.naxes[0] << " " << this->camera_info.naxes[1] << "\n";
      retstring.append(oss.str()); oss.str("");
      oss << "cubedepth = " << this->camera_info.cubedepth << "\n";
      retstring.append(oss.str()); oss.str("");
      oss << "image_memory = " << this->camera_info.image_memory << " bytes\n";
      retstring.append(oss.str()); oss.str("");
      oss << "image_data_bytes = " << this->camera_info.image_data_bytes << " bytes\n";
      retstring.append(oss.str()); oss.str("");
      oss << "section_size = " << this->camera_info.section_size << " pix\n";
      retstring.append(oss.str()); oss.str("");
      auto modename = this->controller->selectedmode;
      auto mode = &this->controller->modemap[modename];
      oss << "selected camera mode = " << modename << "\n";
      retstring.append(oss.str()); oss.str("");
      if (!modename.empty()) {
        oss << "num_detect = " << mode->geometry.num_detect << "\n";
        retstring.append(oss.str()); oss.str("");
        oss << "hori_amps = " << mode->geometry.amps[0] << "\n";
        retstring.append(oss.str()); oss.str("");
        oss << "vert_amps = " << mode->geometry.amps[1] << "\n";
        retstring.append(oss.str()); oss.str("");
      }
      oss << "exposure mode = " << (this->exposuremode ? this->exposuremode->get_type() : "not_set") << "\n";
      retstring.append(oss.str()); oss.str("");
      oss << "PIXELCOUNT = " << mode->geometry.pixelcount << "\n";
      retstring.append(oss.str()); oss.str("");
      oss << "LINECOUNT = " << mode->geometry.linecount << "\n";
      retstring.append(oss.str()); oss.str("");
      oss << "SAMPLEMODE = " << mode->samplemode << " (" << (mode->samplemode==0 ? 16 : 32) << " bpp)\n";
      retstring.append(oss.str()); oss.str("");
      oss << "BIGBUF = " << mode->bigbuf << "\n";
      retstring.append(oss.str()); oss.str("");
    }
    else {
      return fail(function, retstring, "unknown test name \""+testname+"\"");
    }

    return NO_ERROR;

    if (!this->exposuremode) {
      return fail(function, retstring, "exposure mode undefined!");
    }

    logwrite(function, "calling exposuremode->expose() for mode"+this->exposuremode->get_type());

    this->exposuremode->test();
    this->exposuremode->expose();

    return NO_ERROR;
  }
  /***** Camera::ArchonInterface::test ****************************************/


  /***** Camera::ArchonInterface::allocate_framebuf ***************************/
  /**
   * @brief      allocate memory for frame buffer
   * @details    wraps Camera::Controller::allocate_framebuf
   * @param[in]  reqsz  requested frame buffer size in bytes
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonInterface::allocate_framebuf(uint32_t reqsz) {
    return controller->allocate_framebuf(reqsz);
  }
  /***** Camera::ArchonInterface::allocate_framebuf ***************************/


  /***** Camera::ArchonInterface::do_expose ***********************************/
  /**
   *
   */
  long ArchonInterface::do_expose() {
    const std::string function("Camera::ArchonInterface::do_expose");

    logwrite(function, "");

    this->exposuremode->is_producer_finished=false;  // tells consumer no more images coming
    this->exposuremode->is_producer_error=false;     // tells this thread is producer had an error
    this->exposuremode->is_consumer_error=false;     // tells this thread is consumer had an error

    // spawn two threads, a producer and a consumer
    //
    // The producer triggers the exposure and collect images into a FIFO queue.
    // The consumer pops images out of the queue for processing.
    // This spawns the threads identified by the current exposure mode.
    //
    std::thread producer(&ExposureMode::image_acquisition_thread, this->exposuremode.get());
    std::thread consumer(&ExposureMode::image_processing_thread, this->exposuremode.get());

    long error=NO_ERROR;

    producer.join();  // block here waiting for producer to finish
    {
    std::lock_guard<std::mutex> lock(this->exposuremode->queue_mutex);
    this->exposuremode->is_producer_finished=true;
    error |= (this->exposuremode->is_producer_error ? ERROR : NO_ERROR);  // propagates producer error
    }

    this->exposuremode->queue_cv.notify_all();

    consumer.join();  // block here waiting for consumer to finish

    error |= (this->exposuremode->is_consumer_error ? ERROR : NO_ERROR);  // propagates consumer error

    logwrite(function, "complete");

    return error;
  }
  /***** Camera::ArchonInterface::do_expose ***********************************/


  /***** Camera::ArchonInterface::autofetch_mode *****************************/
  /**
   * @brief      toggle Archon autofetch mode on or off
   * @param[in]  args       "true"|"1" to enable, "false"|"0" to disable, empty to query
   * @param[out] retstring  current autofetch state ("true" or "false")
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonInterface::autofetch_mode(const std::string &args, std::string &retstring) {
    const std::string function("Camera::ArchonInterface::autofetch_mode");

    if (!args.empty()) {
      std::string state = args;
      std::transform(state.begin(), state.end(), state.begin(), ::toupper);

      if (state == "TRUE" || state == "1") {
        if (this->controller->send_cmd("FASTAUTOFETCH1") != NO_ERROR) {
          return fail(function, retstring, "enabling autofetch mode");
        }
        this->is_autofetch_mode = true;
        logwrite(function, "enabled");
      }
      else if (state == "FALSE" || state == "0") {
        // Use the control connection, not send_cmd() on the data connection:
        // autofetch/freerun may be actively flooding the data connection
        // with unsolicited <QF frames, which makes send_cmd()'s reply
        // matching unreliable right when we most need to disable it.
        if (this->controller->stop_autofetch() != NO_ERROR) {
          return fail(function, retstring, "disabling autofetch mode");
        }
        this->is_autofetch_mode = false;
        logwrite(function, "disabled");
      }
      else {
        logwrite(function, "ERROR unrecognized argument: " + args);
        retstring = "invalid_argument";
        return ERROR;
      }
    }

    retstring = this->is_autofetch_mode ? "true" : "false";
    return NO_ERROR;
  }
  /***** Camera::ArchonInterface::autofetch_mode *****************************/

}
