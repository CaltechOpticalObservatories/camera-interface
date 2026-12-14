/**
 * @file    archon_controller.cpp
 * @brief   implementation for Archon Interface Controller
 * @details These are hardware specific functions that the interface will use,
 *          not intended for direct-access by the user.
 * @author  David Hale <dhale@astro.caltech.edu>
 *
 */

#include <string_view>

#include "archon_controller.h"
#include "archon_config_keys.h"
#include "archon_interface.h"
#include <algorithm>

#include <array>
#include <fnmatch.h>
#include <cfenv>
#include <cmath>

namespace Camera {


  /***** Camera::ArchonController::ArchonController ***************************/
  /**
   * @brief      ArchonController constructor
   */
  ArchonController::ArchonController() :
    interface(nullptr),
    activebufs(3),
    framebuf(nullptr),
    framebuf_bytes(0),
    is_connected(false),
    is_powered(false),
    is_firmwareloaded(false),
    readout_time_msec(0),
    frameinfo{
      .index{0},
      .currentframe{0}
    }
  {
    // pre-size the modtype and modversion vectors to hold the max number of modules
    this->modtype.resize(MAXNMODS);
    this->modversion.resize(MAXNMODS);

    // pre-size frameinfo_t vectors to hold max number of buffers
    this->frameinfo.bufsample.resize(MAXNBUFS);
    this->frameinfo.bufcomplete.resize(MAXNBUFS);
    this->frameinfo.bufmode.resize(MAXNBUFS);
    this->frameinfo.bufbase.resize(MAXNBUFS);
    this->frameinfo.bufframen.resize(MAXNBUFS);
    this->frameinfo.bufwidth.resize(MAXNBUFS);
    this->frameinfo.bufheight.resize(MAXNBUFS);
    this->frameinfo.bufpixels.resize(MAXNBUFS);
    this->frameinfo.buflines.resize(MAXNBUFS);
    this->frameinfo.bufrawblocks.resize(MAXNBUFS);
    this->frameinfo.bufrawlines.resize(MAXNBUFS);
    this->frameinfo.bufrawoffset.resize(MAXNBUFS);
    this->frameinfo.buftimestamp.resize(MAXNBUFS);
    this->frameinfo.bufretimestamp.resize(MAXNBUFS);
    this->frameinfo.buffetimestamp.resize(MAXNBUFS);
  }
  /***** Camera::ArchonController::ArchonController ***************************/


  /***** Camera::ArchonController::~ArchonController **************************/
  /**
   * @brief      ArchonController destructor
   */
  ArchonController::~ArchonController() {
    delete[] framebuf;
  }
  /***** Camera::ArchonController::~ArchonController **************************/


  /***** Camera::ArchonController::set_interface ******************************/
  /**
   * @brief      initialize pointer to parent interface
   * @details    This allows Controller members to call back into ArchonInterface
   * @param[in]  _interface  pointer to parent Camera::ArchonInterface object
   *
   */
  void ArchonController::set_interface(ArchonInterface* _interface) {
    this->interface = _interface;

    // The Archon splits the exposure time into sec and msec, so camera_info's
    // base ExposureTime is replaced with the derived one. camera_info owns it
    // and is what an instrument reads; this class keeps the typed pointer.
    auto ptr = std::make_unique<ArchonExposureTime>();
    this->exposure_time = ptr.get();
    this->interface->camera_info.exposure_time = std::move(ptr);
  }
  /***** Camera::ArchonController::set_interface ******************************/


  /***** Camera::ArchonController::configure_controller ***********************/
  /**
   * @brief      parse the configuration file for controller-related parameters
   * @details    The config file has already been read into the Config class.
   * @throws     std::runtime_error
   *
   */
  void ArchonController::configure_controller() {
    const std::string function("Camera::ArchonController::configure_controller");
    logwrite(function, "");
    int numapplied=0, lastapplied=0;

    if (this->interface->configfile.n_rows < 1) throw std::runtime_error("empty configuration");

    // iterate through each row in config file
    for (int row=0; row < this->interface->configfile.n_rows; row++) {

      lastapplied=numapplied;

      // ARCHON_IP
      if (this->interface->configfile.param[row]=="ARCHON_IP") {
        this->archon.sethost( this->interface->configfile.arg[row] );
        this->archon_control.sethost( this->interface->configfile.arg[row] );
        numapplied++;
      }
      else
      // ARCHON_PORT
      if (this->interface->configfile.param[row]=="ARCHON_PORT") {
        try {
          this->archon.setport( std::stoi(this->interface->configfile.arg[row]) );
          this->archon_control.setport( std::stoi(this->interface->configfile.arg[row]) );
          numapplied++;
        }
        catch (const std::exception &e) {
          std::ostringstream oss;
          oss << "parsing " << this->interface->configfile.param[row]
                            << "=" << this->interface->configfile.arg[row] << ": " << e.what();
          throw std::runtime_error(oss.str());
        }
      }
      else
      // DEFAULT_FIRMWARE
      if (this->interface->configfile.param[row]=="DEFAULT_FIRMWARE") {
        this->firmware = this->interface->configfile.arg[row];
        numapplied++;
      }
      else
      // EXPTIME_SEC_PARAM
      if (this->interface->configfile.param[row]=="EXPTIME_SEC_PARAM") {
        this->sec_param = this->interface->configfile.arg[row];
        numapplied++;
      }
      else
      // EXPTIME_MSEC_PARAM
      if (this->interface->configfile.param[row]=="EXPTIME_MSEC_PARAM") {
        this->msec_param = this->interface->configfile.arg[row];
        numapplied++;
      }
      else
      // LONGEXPOSURE
      if (this->interface->configfile.param[row]=="LONGEXPOSURE") {
        this->is_longexposure = parse_bool(this->interface->configfile.arg[row]);
        numapplied++;
      }
      else
      // ABORT_PARAM
      if (this->interface->configfile.param[row]=="ABORT_PARAM") {
        this->abort_param = this->interface->configfile.arg[row];
        numapplied++;
      }
      else
      // EXPOSE_PARAM
      if (this->interface->configfile.param[row]=="EXPOSE_PARAM") {
        this->expose_param = this->interface->configfile.arg[row];
        numapplied++;
      }
      else
      // HEATER_TARGET_MIN
      if (this->interface->configfile.param[row]=="HEATER_TARGET_MIN") {
        try {
          this->heater_target_min_cfg = std::stof(this->interface->configfile.arg[row]);
          numapplied++;
        }
        catch (const std::exception &e) {
          std::ostringstream oss;
          oss << "parsing " << this->interface->configfile.param[row]
                            << "=" << this->interface->configfile.arg[row] << ": " << e.what();
          throw std::runtime_error(oss.str());
        }
      }
      else
      // HEATER_TARGET_MAX
      if (this->interface->configfile.param[row]=="HEATER_TARGET_MAX") {
        try {
          this->heater_target_max_cfg = std::stof(this->interface->configfile.arg[row]);
          numapplied++;
        }
        catch (const std::exception &e) {
          std::ostringstream oss;
          oss << "parsing " << this->interface->configfile.param[row]
                            << "=" << this->interface->configfile.arg[row] << ": " << e.what();
          throw std::runtime_error(oss.str());
        }
      }

      // publish and/or log applied configuration
      if (numapplied > lastapplied) {
        std::ostringstream oss;
        oss << "config:" << this->interface->configfile.param[row]
            << "=" << this->interface->configfile.arg[row];
        logwrite(function, oss.str());  // TODO publish?
      }
    }
  }
  /***** Camera::ArchonController::configure_controller ***********************/


  /***** Camera::ArchonController::abort **************************************/
  /**
   * @brief      set the abort parameter = 1
   * @details    This accomodates an ACF file which needs an abort parameter to
   *             be set in order to abort an operation and return to a previous
   *             state. This feature is optional. If no abort parameter is defined
   *             in the config file then no action takes place here, otherwise
   *             set that parameter to 1.
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonController::abort() {

    // if an abort parameter was not configured then nothing to do
    if (this->abort_param.empty()) return NO_ERROR;

    // otherwise set that parameter=1
    return this->set_parameter(this->abort_param, 1);
  }
  /***** Camera::ArchonController::abort **************************************/


  /***** Camera::ArchonController::connect ************************************/
  /**
   * @brief      parse the configuration file for controller-related parameters
   * @details    The config file has already been read into the Config class.
   * @throws     std::runtime_error
   *
   */
  void ArchonController::connect() {
    const std::string function("Camera::ArchonController::connect");

    // nothing to do if already connected
    if ( this->archon.isconnected() ) {
      logwrite(function, "camera connection already open");
      return;
    }

    // initialize camera connection
    try {
      this->archon.Connect();
      this->is_connected = this->archon.isconnected();
    }
    catch (const std::exception &e) {
      throw;
    }

    std::stringstream message;
    message << "socket connection to host " << this->archon.gethost()
            << " port " << this->archon.getport()
            << " established on fd " << this->archon.getfd();
    logwrite(function, message.str());

    // Dedicated control connection, used by stop_autofetch() so disabling
    // autofetch/freerun never depends on the primary connection's state.
    try {
      this->archon_control.Connect();
    }
    catch (const std::exception &e) {
      logwrite(function, "ERROR opening control connection: " + std::string(e.what()));
      throw;
    }

    // get the Archon system information for installed modules
    std::string reply;
    if (this->send_cmd(SYSTEM, reply) != NO_ERROR) {   // first the whole reply in one string
      throw std::runtime_error("getting SYSTEM information");
    }

    std::vector<std::string> lines, tokens;
    Tokenize( reply, lines, " " );              // then each line in a separate token "lines"

    for ( const auto &line : lines ) {
      Tokenize( line, tokens, "_=" );           // finally break each line into tokens to get module, type and version
      if ( tokens.size() != 3 ) continue;       // need 3 tokens

      std::string version;
      int module=0;
      int type=0;

      // get the module number
      //
      if ( tokens[0].compare( 0, 9, "BACKPLANE" ) == 0 ) {
        if ( tokens[1] == "VERSION" ) this->backplaneversion = tokens[2];
        continue;
      }

      // get the module and type of each module from MODn_TYPE
      //
      if ( (tokens[0].compare( 0, 3, "MOD" ) == 0) && (tokens[1] == "TYPE") ) {
        try {
          module = std::stoi(tokens[0].substr(3));
          type   = std::stoi(tokens[2]);
        }
        catch (const std::exception &e) {
          logwrite(function, "ERROR parsing module/type from \""+line+"\": "+std::string(e.what()));
          throw std::runtime_error("unexpected SYSTEM information");
        }
      }
      else continue;

      // validate module number
      //
      if (module<1 || module>MAXNMODS) {
        message.str(""); message << "module " << module << " outside range {1:" << MAXNMODS << "}";
        logwrite( function, message.str() );
        throw std::runtime_error("invalid module number");
      }

      // get the module version
      //
      if (tokens[1] == "VERSION") version = tokens[2]; else version = "";

      // now store it permanently
      //
      try {
        this->modtype.at(module-1)    = type;      // store the type in a vector indexed by module
        this->modversion.at(module-1) = version;   // store the type in a vector indexed by module
      }
      catch (const std::exception &e) {
        message.str(""); message << "requested module " << module << " out of range {1:" << MAXNMODS << "}";
        logwrite( function, message.str() );
        throw std::runtime_error("invalid module number");
      }

      // Use the module type to resize the gain and offset vectors,
      // but always use the largest possible value allowed.
      //
      int adchans=0;
      if (type == MODTYPE_ADC) adchans = ( adchans < MAXADCCHANS ? MAXADCCHANS : adchans );
      if (type == MODTYPE_ADM) adchans = ( adchans < MAXADMCHANS ? MAXADMCHANS : adchans );
      this->gain.resize( adchans );
      this->offset.resize( adchans );

      // Check that the AD modules are installed in the correct slot
      //
      if ( (type == MODTYPE_ADC || type == MODTYPE_ADM) && (module < 5 || module > 8) ) {
        message.str(""); message << "AD module (type=" << type << ") cannot be in slot " << module << ". Use slots 5-8";
        logwrite( function, message.str() );
        throw std::runtime_error(message.str());
      }
    } // end for ( auto line : lines )

    // empty the Archon log
    //
    this->fetchlog();

    // Make sure the following systemkeys are added.
    // They can be changed at any time by a command but since they have defaults
    // they don't require a command so this ensures they get into the systemkeys db.
    //
    std::stringstream keystr;
    keystr << "HDRSHIFT=" << this->n_hdrshift << "// number of HDR right-shift bits";
    this->interface->camera_info.systemkeys.addkey( keystr.str() );

    // Ensures these values are set on startup
    //
    if (this->get_frame_status() != NO_ERROR) {
      throw std::runtime_error("getting FRAME status");
    }

    if (this->lastframe==0) {
      for (int i=0; i<MAXNBUFS; ++i) {
        if (this->frameinfo.bufframen[i] > this->lastframe) {
          this->lastframe = this->frameinfo.bufframen[i];
          this->lasttimestamp = this->frameinfo.buftimestamp[i];
          this->frameinfo.index.store(i);
        }
      }
      if (this->lastframe==0) {
        this->frameinfo.index.store(0);
        this->lasttimestamp=0;
      }
    }
  }
  /***** Camera::ArchonController::connect ************************************/


  /***** Camera::ArchonController::get_bias_config ****************************/
  /**
   * @brief      create the bias configuration key and validate mod and chan
   * @details    This creates the configuration line needed as a key for both
   *             reading and writing a bias from and to the Archon configuration.
   * @return     bias_config_t structure
   * @throws     std::runtime_error
   *
   */
  std::vector<ArchonController::bias_bank_t> ArchonController::bias_banks(int modtype) {
    switch (modtype) {
      case MODTYPE_LVBIAS:
      case MODTYPE_LVXBIAS:
        return {{"LVLC",  1, 24, -14.0, +14.0, false, false},
                {"LVHC", 25,  6, -14.0, +14.0, true,  true}};
      case MODTYPE_HVBIAS:
      case MODTYPE_HVXBIAS:
        return {{"HVLC",  1, 24,   0.0, +31.0, false, false},
                {"HVHC", 25,  6,   0.0, +31.0, true,  true}};
      case MODTYPE_XVBIAS:
        return {{"XVP", 1, XVBIAS_CHANS_PER_POLARITY,
                 0.0, XVBIAS_VOLTS_MAGNITUDE, true, false},
                {"XVN", 1+XVBIAS_CHANS_PER_POLARITY, XVBIAS_CHANS_PER_POLARITY,
                 -XVBIAS_VOLTS_MAGNITUDE, 0.0, true, false}};
      default:
        return {};
    }
  }


  ArchonController::bias_config_t ArchonController::get_bias_config(int mod, int chan) const {
    std::ostringstream oss;

    if ( (mod < 1) || (mod > MAXNMODS) ) {
      oss << "module " << mod << ": outside range {1:" << MAXNMODS << "}";
      throw std::runtime_error(oss.str());
    }

    if (this->modtype[mod-1] == MODTYPE_NONE) {
      oss << "module " << mod << " not installed";
      throw std::runtime_error(oss.str());
    }

    const auto banks = bias_banks(this->modtype[mod-1]);
    if (banks.empty()) {
      oss << "module " << mod << " not a bias board";
      throw std::runtime_error(oss.str());
    }

    for (const auto &bank : banks) {
      if (chan < bank.first_chan || chan >= bank.first_chan + bank.count) continue;
      bias_config_t info;
      info.bank  = bank;
      info.index = chan - bank.first_chan + 1;
      info.vmin  = bank.vmin;
      info.vmax  = bank.vmax;
      return info;
    }

    oss << "bias channel " << chan << ": outside range {1:"
        << banks.back().first_chan + banks.back().count - 1 << "} for module " << mod;
    throw std::runtime_error(oss.str());
  }


  std::string ArchonController::bias_key(int mod, const bias_config_t &info, BiasField field) {
    std::ostringstream key;
    key << "MOD" << mod << "/" << info.bank.prefix << "_";
    switch (field) {
      case BiasField::VOLTS:         key << "V";      break;
      case BiasField::ORDER:         key << "ORDER";  break;
      case BiasField::ENABLE:        key << "ENABLE"; break;
      case BiasField::CURRENT_LIMIT: key << "IL";     break;
      case BiasField::LABEL:         key << "LABEL";  break;
    }
    key << info.index;
    return key.str();
  }


  /***** Camera::ArchonController::read_bias_channel **************************/
  /**
   * @brief      report every attribute one bias channel carries
   * @details    Values come from configuration memory, so they are what was
   *             asked of the board, not a measurement of what it is doing.
   */
  std::string ArchonController::read_bias_channel(int mod, int chan) const {
    const auto info = get_bias_config(mod, chan);

    auto value_of = [&](BiasField field) {
      const auto it = this->configmap.find(bias_key(mod, info, field));
      return it == this->configmap.end() ? std::string() : it->second.value;
    };

    const std::string label = value_of(BiasField::LABEL);

    std::ostringstream oss;
    oss << "MOD" << mod << " chan " << chan << " " << info.bank.prefix
        << " V=" << value_of(BiasField::VOLTS)
        << " ORDER=" << value_of(BiasField::ORDER);
    if (info.bank.has_enable)        oss << " ENABLE=" << value_of(BiasField::ENABLE);
    if (info.bank.has_current_limit) oss << " IL=" << value_of(BiasField::CURRENT_LIMIT);
    oss << " LABEL=\"" << label << "\"";
    return oss.str();
  }
  /***** Camera::ArchonController::read_bias_channel **************************/


  /***** Camera::ArchonController::set_bias_fields ****************************/
  /**
   * @brief      write one or more attributes of a bias channel, then apply once
   * @details    Batched because every APPLYMOD is a round trip, so setting
   *             three attributes separately would apply the module three times.
   */
  long ArchonController::set_bias_fields(int mod, int chan,
                                         const std::vector<std::pair<BiasField,std::string>> &fields,
                                         std::string &retstring) {
    const std::string function("Camera::ArchonController::set_bias_fields");

    if (!this->archon.isconnected()) {
      throw std::runtime_error("connection not open to controller");
    }

    const auto info = get_bias_config(mod, chan);
    std::ostringstream oss;
    config_pairs_t pairs;

    for (const auto &[field, value] : fields) {
      if (field == BiasField::ENABLE && !info.bank.has_enable) {
        oss << "bank " << info.bank.prefix << " has no enable";
        throw std::runtime_error(oss.str());
      }
      if (field == BiasField::CURRENT_LIMIT && !info.bank.has_current_limit) {
        oss << "bank " << info.bank.prefix << " has no current limit";
        throw std::runtime_error(oss.str());
      }
      if (field == BiasField::VOLTS) {
        const float volts = std::stof(value);
        if (volts < info.vmin || volts > info.vmax) {
          oss << volts << " outside range {" << info.vmin << ":" << info.vmax << "}";
          throw std::runtime_error(oss.str());
        }
      }
      if (field == BiasField::CURRENT_LIMIT) {
        const int milliamps = std::stoi(value);
        if (milliamps < 0 || milliamps > BIAS_CURRENT_LIMIT_MAX_MA) {
          oss << milliamps << " outside range {0:" << BIAS_CURRENT_LIMIT_MAX_MA << "} mA";
          throw std::runtime_error(oss.str());
        }
      }
      pairs.emplace_back(bias_key(mod, info, field), value);
    }

    this->set_config(pairs, true);

    retstring = read_bias_channel(mod, chan);
    logwrite(function, retstring);
    return NO_ERROR;
  }
  /***** Camera::ArchonController::set_bias_fields ****************************/


  /***** Camera::ArchonController::list_biases ********************************/
  /**
   * @brief      report every configured bias channel, for one module or all
   * @param[in]  mod  module to report, or 0 for every bias board installed
   */
  long ArchonController::list_biases(int mod, std::string &retstring) const {
    std::ostringstream oss;

    for (int slot = 1; slot <= MAXNMODS; ++slot) {
      if (mod != 0 && slot != mod) continue;
      if (bias_banks(this->modtype[slot-1]).empty()) continue;

      for (const auto &bank : bias_banks(this->modtype[slot-1])) {
        for (int i = 0; i < bank.count; ++i) {
          const int chan = bank.first_chan + i;
          // Skip channels the ACF never defined; the board has them, the
          // configuration does not, so there is nothing to report
          bias_config_t probe;
          probe.bank = bank;
          probe.index = i + 1;
          if (this->configmap.find(bias_key(slot, probe, BiasField::VOLTS)) ==
              this->configmap.end()) continue;
          oss << read_bias_channel(slot, chan) << "\n";
        }
      }
    }

    retstring = oss.str();
    if (retstring.empty()) {
      retstring = (mod == 0) ? "no bias boards installed"
                             : "module "+std::to_string(mod)+" has no configured bias channels";
    }
    return NO_ERROR;
  }
  /***** Camera::ArchonController::list_biases ********************************/
  /***** Camera::ArchonController::get_bias_config ****************************/


  namespace {
    std::string clock_key(int mod, const char *field, int chan) {
      return "MOD"+std::to_string(mod)+"/"+field+std::to_string(chan);
    }

    // Exactly one match, so an ambiguous label never writes the wrong channel
    std::pair<int,int> only_match(const std::vector<std::pair<int,int>> &matches,
                                  const std::string &kind, const std::string &label) {
      if (matches.empty()) throw std::runtime_error("no "+kind+" channel labelled \""+label+"\"");
      if (matches.size() > 1) throw std::runtime_error(kind+" label \""+label+"\" is not unique");
      return matches.front();
    }
  }


  std::pair<int,int> ArchonController::find_bias_label(const std::string &label) const {
    std::vector<std::pair<int,int>> matches;
    for (int slot = 1; slot <= MAXNMODS; ++slot) {
      for (const auto &bank : bias_banks(this->modtype[slot-1])) {
        for (int i = 0; i < bank.count; ++i) {
          bias_config_t probe;
          probe.bank = bank;
          probe.index = i + 1;
          const auto entry = this->configmap.find(bias_key(slot, probe, BiasField::LABEL));
          if (entry != this->configmap.end() && entry->second.value == label) {
            matches.emplace_back(slot, bank.first_chan + i);
          }
        }
      }
    }
    return only_match(matches, "bias", label);
  }


  /***** Camera::ArchonController::find_clock_label ***************************/
  /**
   * @brief      find the clock channel whose MODm/LABELi is label
   * @details    Clock channels are recognised by their MODm/LABELi and
   *             MODm/ENABLEi keys, so Driver and DriverX boards need no type check.
   */
  std::pair<int,int> ArchonController::find_clock_label(const std::string &label) const {
    std::vector<std::pair<int,int>> matches;
    for (int mod = 1; mod <= MAXNMODS; ++mod) {
      for (int chan = 1; this->configmap.count(clock_key(mod, "ENABLE", chan)); ++chan) {
        const auto entry = this->configmap.find(clock_key(mod, "LABEL", chan));
        if (entry != this->configmap.end() && entry->second.value == label) matches.emplace_back(mod, chan);
      }
    }
    return only_match(matches, "clock", label);
  }


  std::string ArchonController::read_clock(int mod, int chan) const {
    const auto enable = this->configmap.find(clock_key(mod, "ENABLE", chan));
    if (enable == this->configmap.end()) {
      throw std::runtime_error("module "+std::to_string(mod)+" has no clock channel "+std::to_string(chan));
    }
    std::string reply = "MOD"+std::to_string(mod)+" chan "+std::to_string(chan)+" ENABLE="+enable->second.value;
    for (const char *field : {"FASTSLEWRATE", "SLOWSLEWRATE"}) {
      const auto rate = this->configmap.find(clock_key(mod, field, chan));
      if (rate != this->configmap.end()) reply += std::string(" ")+field+"="+rate->second.value;
    }
    const auto label = this->configmap.find(clock_key(mod, "LABEL", chan));
    return reply+" LABEL=\""+(label == this->configmap.end() ? "" : label->second.value)+"\"";
  }


  std::string ArchonController::list_clocks(int mod) const {
    std::string reply;
    for (int slot = 1; slot <= MAXNMODS; ++slot) {
      if (mod != 0 && slot != mod) continue;
      for (int chan = 1; this->configmap.count(clock_key(slot, "ENABLE", chan)); ++chan) {
        reply += this->read_clock(slot, chan) + "\n";
      }
    }
    if (reply.empty()) {
      return (mod == 0) ? "no clock channels configured"
                        : "module "+std::to_string(mod)+" has no clock channels";
    }
    return reply;
  }


  std::string ArchonController::set_clock(int mod, int chan, bool enable) {
    this->read_clock(mod, chan);
    this->set_config({{clock_key(mod, "ENABLE", chan), enable ? "1" : "0"}}, true);
    return this->read_clock(mod, chan);
  }


  /***** Camera::ArchonController::set_clock_slewrate *************************/
  /**
   * @brief      write MODm/FASTSLEWRATEi or SLOWSLEWRATEi, in V/us, and apply the module
   * @details    A rate that named a constant is replaced, so the reply reports the old value.
   */
  std::string ArchonController::set_clock_slewrate(int mod, int chan, bool fast, const std::string &rate) {
    constexpr double MIN_SLEW_RATE = 0.001;
    constexpr double MAX_SLEW_RATE = 1000.0;
    size_t parsed = 0;
    double value = 0.0;
    try { value = std::stod(rate, &parsed); } catch (const std::logic_error &) { parsed = 0; }
    if (parsed != rate.size() || !(value >= MIN_SLEW_RATE && value <= MAX_SLEW_RATE)) {
      throw std::runtime_error("slew rate must be a number from 0.001 to 1000 V/us, got "+rate);
    }
    this->read_clock(mod, chan);
    const std::string key = clock_key(mod, fast ? "FASTSLEWRATE" : "SLOWSLEWRATE", chan);
    const auto entry = this->configmap.find(key);
    if (entry == this->configmap.end()) throw std::runtime_error(key+" is not in the loaded ACF");
    const std::string previous = entry->second.value;
    this->set_config({{key, rate}}, true);
    return this->read_clock(mod, chan)+" (was "+previous+")";
  }


  /***** Camera::ArchonController::make_applymod_command **********************/
  /**
   * @brief      creates an APPLYMODx string
   * @returns    std::string
   *
   */
  std::string ArchonController::make_applymod_command(int mod) const {
    std::ostringstream oss;
    // Archon rejects lowercase hex, so MOD11 must be 0A, not 0a
    oss << "APPLYMOD"
        << std::setfill('0')
        << std::setw(2)
        << std::hex
        << std::uppercase
        << (mod-1);
    return oss.str();
  }
  /***** Camera::ArchonController::make_applymod_command **********************/




  /***** Camera::ArchonController::initiate_exposure **************************/
  /**
   * @brief      initiate an exposure by setting the parameter given by expose_param = nexp
   * @param[in]  nexp
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonController::initiate_exposure(const int &nexp) {
    logwrite("Camera::ArchonController::initiate_exposure", std::to_string(nexp));
    return( this->set_parameter(this->expose_param, nexp) );
  }
  /***** Camera::ArchonController::initiate_exposure **************************/


  /***** Camera::ArchonController::get_frame_status ***************************/
  /**
   * @brief      get Archon frame buffer status from FRAME command
   * @details    Sends the "FRAME" command to Archon, reads and parses the reply
   *             into framestatus structure.
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonController::get_frame_status() {
    const std::string function("Camera::ArchonController::get_frame_status");
    std::string reply;
    char message[512];
    long  error=NO_ERROR;

    // send FRAME command to get frame buffer status
    //
    if ( (error = this->send_cmd(FRAME, reply)) ) {
      if (error==ERROR) logwrite(function, "ERROR sending FRAME command");  // don't log here if BUSY
      return error;
    }

    // use direct pointer indexing for speed
    //
    const char* reply_ptr = reply.c_str();
    const char* reply_end = reply_ptr + reply.length();

    // reply is a continuous string of key=value pairs "TIMER=xxxx RBUF=xxxx " ... etc.
    // Find the key by reading chars up to the equal sign.
    //
    while (reply_ptr < reply_end) {

      // skip whitespace
      while (reply_ptr < reply_end && *reply_ptr==' ') reply_ptr++;
      if (reply_ptr > reply_end) break;

      // find key
      const char* key_start = reply_ptr;
      while (reply_ptr < reply_end && *reply_ptr != '=' && *reply_ptr != ' ') reply_ptr++;
      if (reply_ptr >= reply_end || *reply_ptr != '=') break;

      const std::string_view key(key_start, reply_ptr - key_start);
      reply_ptr++;  // skip "="

      // find value
      const char* value_start = reply_ptr;
      while (reply_ptr < reply_end && *reply_ptr != ' ') reply_ptr++;
      size_t valuelen = reply_ptr - value_start;

      // TIMER=XXXX pattern
      if (key == "TIMER") {
        this->frameinfo.timer.assign(value_start, valuelen);
      }
      else
      // RBUF=XXXX pattern
      if (key == "RBUF") {
        this->frameinfo.rbuf = std::atoi(value_start);
      }
      else
      // WBUF=XXXX pattern
      if (key == "WBUF") {
        this->frameinfo.wbuf = std::atoi(value_start);
      }
      else
      // BUFnXXXX=XXXX pattern...
      if (key.size()>3 && key[0]=='B' && key[1]=='U' && key[2]=='F') {
        int bufnum = key[3]-'1';  // convert to 0-based

        // match suffix; string_view compares length before bytes, so this
        // stays as cheap as the switch-on-length it replaces
        const std::string_view suffix = key.substr(4);

        if (suffix == "BASE") this->frameinfo.bufbase[bufnum] = std::strtoul(value_start, nullptr, 10);
        else if (suffix == "MODE") this->frameinfo.bufmode[bufnum] = std::atoi(value_start);
        else if (suffix == "FRAME") this->frameinfo.bufframen[bufnum] = std::atoi(value_start);
        else if (suffix == "WIDTH") this->frameinfo.bufwidth[bufnum] = std::atoi(value_start);
        else if (suffix == "LINES") this->frameinfo.buflines[bufnum] = std::atoi(value_start);
        else if (suffix == "SAMPLE") this->frameinfo.bufsample[bufnum] = std::atoi(value_start);
        else if (suffix == "PIXELS") this->frameinfo.bufpixels[bufnum] = std::atoi(value_start);
        else if (suffix == "HEIGHT") this->frameinfo.bufheight[bufnum] = std::atoi(value_start);
        else if (suffix == "COMPLETE") this->frameinfo.bufcomplete[bufnum] = std::atoi(value_start);
        else if (suffix == "RAWLINES") this->frameinfo.bufrawlines[bufnum] = std::atoi(value_start);
        else if (suffix == "TIMESTAMP") this->frameinfo.buftimestamp[bufnum] = std::strtoull(value_start, nullptr, 16);
        else if (suffix == "RAWOFFSET") this->frameinfo.bufrawoffset[bufnum] = std::strtoul(value_start, nullptr, 10);
        else if (suffix == "RAWBLOCKS") this->frameinfo.bufrawblocks[bufnum] = std::atoi(value_start);
        else if (suffix == "RETIMESTAMP") this->frameinfo.bufretimestamp[bufnum] = std::strtoull(value_start, nullptr, 16);
        else if (suffix == "FETIMESTAMP") this->frameinfo.buffetimestamp[bufnum] = std::strtoull(value_start, nullptr, 16);
      } // end if BUFnXXXX pattern
    } // end looping through reply

    int completed_index = -1;
    int newestframe=0, newestbuf;

    for (int i = 0; i < MAXNBUFS; ++i) {
      if (this->frameinfo.bufframen[i] > newestframe) {
        this->frameinfo.currentframe.store(this->frameinfo.bufframen[i]);
        if (this->frameinfo.bufcomplete[i]) {
          newestframe = this->frameinfo.bufframen[i];
          completed_index = i;
        }
      }
    }

    this->lastframe = newestframe;

    if (completed_index != -1) {
      this->lasttimestamp = this->frameinfo.buftimestamp[completed_index];
      this->frameinfo.index.store(completed_index);
      this->frameinfo.next_index = (completed_index + 1) % this->activebufs;
    }

    return error;
  }
  /***** Camera::ArchonController::get_frame_status ***************************/


  /***** Camera::ArchonController::get_parameter ******************************/
  /**
   * @brief      gets parameter value from Archon configuration memory
   * @details    This template function sends an RCONFIG command to Archon
   *             and returns a string. Another template version returns int.
   * @param[in]  parameter
   * @return     string value of parameter
   * @throws     std::runtime_error
   *
   */
  template<> std::string ArchonController::get_parameter<std::string>(const std::string &parameter) {
    const std::string function("Archon::Interface::read_parameter");

    // requested parameter must be in the parammap
    //
    if (this->parammap.find(parameter.c_str()) == this->parammap.end()) {
      throw std::runtime_error("parameter \""+parameter+"\" not found in ACF");
    }

    // form the RCONFIG command to send to Archon
    //
    std::ostringstream cmd;
    cmd << "RCONFIG"
        << std::uppercase << std::setfill('0') << std::setw(4) << std::hex
        << this->parammap[parameter.c_str()].line;

    std::string reply;

    // send RCONFIG command to Archon
    //
    if (this->send_cmd(cmd.str(), reply) != NO_ERROR) {
      throw std::runtime_error("sending "+cmd.str());
    }
    strip_newline(reply);

    // reply should now be of the form PARAMETERn=PARAMNAME=VALUE
    // check for that format by making sure it starts with PARAMETER
    // and contains two equal '=' signs
    //
    if ( (std::count(reply.begin(), reply.end(), '=') != 2) ||
         (reply.substr(0,9) != "PARAMETER") ) {
      throw std::runtime_error("malformed reply \""+reply+"\": expected PARAMETERn=NAME=VALUE");
    }

    // return just the VALUE here (find from the right)
    //
    size_t loc = reply.rfind('=');
    return reply.substr(++loc);
  }
  /***** Camera::ArchonController::get_parameter ******************************/
  /**
   * @brief      gets parameter value from Archon configuration memory
   * @details    This template version uses the string version and returns an integer.
   * @param[in]  parameter
   * @return     int value of parameter
   * @throws     std::runtime_error|std::exception
   *
   */
  template<> int ArchonController::get_parameter<int>(const std::string &parameter) {
    try {
      return std::stoi( this->get_parameter<std::string>(parameter) );
    }
    catch (const std::exception &e) {
      throw;
    }
  }
  /***** Camera::ArchonController::get_parameter ******************************/


  /***** Camera::ArchonController::get_timer **********************************/
  /**
   * @brief      read the 64 bit interal timer from the Archon controller
   * @details    Sends the "TIMER" command to Archon, reads back the reply, and
   *             stores the value as (unsigned long int) in the reference param.
   *             This is an internal 64 bit timer/counter. One tick of the counter
   *             is 10 ns.
   * @param[out] timer  reference to timer value
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonController::get_timer(uint64_t &timer) {
    const std::string function("Camera::ArchonController::get_timer");
    std::string reply;

    // send TIMER command
    //
    long error = this->send_cmd(TIMER, reply);
    if (error != NO_ERROR) {
      logwrite(function, "could not read Archon TIMER");
      return error;
    }

    std::vector<std::string> tokens;
    Tokenize(reply, tokens, "=");                   // Tokenize the reply

    // Response should be "TIMER=xxxx\n" so there needs
    // to be two tokens
    //
    if (tokens.size() != 2) {
      logwrite(function, "unrecognized response \""+reply+"\": expected TIMER=xxxx");
      return ERROR;
    }

    // Second token must be a hexidecimal string
    //
    strip_newline(tokens[1]);
    if (!std::all_of(tokens[1].begin(), tokens[1].end(), ::isxdigit)) {
      logwrite(function, "value \""+tokens[1]+"\" not a hexadecimal string");
      return ERROR;
    }

    // convert from hex string to integer and save return value
    //
    try { timer = std::stoul(tokens[1], nullptr, 16);
    }
    catch (const std::exception &e) {
      logwrite(function, std::string(e.what()));
      return ERROR;
    }

    return NO_ERROR;
  }
  /***** Camera::ArchonController::get_timer **********************************/


  /***** Camera::ArchonController::set_exptime ********************************/
  /**
   * @brief      set the exposure time on the controller
   * @details    This takes a floating point exposure time (sec) and writes it
   *             to the sec and/or msec parameters on the Archon, as appropriate.
   * @param[in]  exptime        exposure time in seconds
   * @throws     std::runtime_error
   * @throws     std::exception
   *
   */
  void ArchonController::set_exptime(double exptime) {
    // nothing to do if no connection open to controller
    if (!this->archon.isconnected()) {
      throw std::runtime_error("connection not open to controller");
    }

    if (this->msec_param.empty()) {
      throw std::runtime_error("exposure time parameters not in configuration");
    }

    // split() enforces the Archon's 20-bit parameter limit, so it is used even
    // when only the msec parameter is configured and the seconds part is unusable
    auto [sec, msec] = this->exposure_time->split(exptime);

    if (!this->sec_param.empty()) {
      if (set_parameter(sec_param, sec) != NO_ERROR || set_parameter(msec_param, msec) != NO_ERROR) {
        throw std::runtime_error("writing exposure time to controller");
      }
    }
    else {
      if (sec != 0) {
        throw std::runtime_error("exposure time needs a seconds parameter: "
                                 +std::to_string(exptime)+" sec exceeds 2^20 msec");
      }
      if (set_parameter(msec_param, msec) != NO_ERROR) {
        throw std::runtime_error("writing exposure time to controller");
      }
    }

    // Only reached when the controller took it, so the stored value is the real one
    this->exposure_time->set(exptime);
  }
  /***** Camera::ArchonController::set_exptime ********************************/


  /***** Camera::ArchonController::set_parameter ******************************/
  /**
   * @brief      set a parameter using FASTPREP, FASTLOADPARAM
   * @param[in]  parameter  reference to string parameter name
   * @param[in]  value      reference to int value
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonController::set_parameter(const std::string &parameter, const int &value) {
    const std::string function("Camera::ArchonController::set_parameter");
    long error=NO_ERROR;
    try {
      error |= this->prep_parameter(parameter, value);
      error |= this->load_parameter(parameter, value);
    }
    catch (const std::exception &e) {
      logwrite(function, "ERROR: "+std::string(e.what()));
      return ERROR;
    }

    std::ostringstream oss;
    oss << (error==ERROR ? "ERROR setting " : "set ") << parameter;
    logwrite(function, oss.str());

    return error;
  }
  /***** Camera::ArchonController::set_parameter ******************************/


  /***** Camera::ArchonController::prep_parameter *****************************/
  /**
   * @brief      sends Archon command FASTPREPPARAM <parameter> <value>
   * @param[in]  parameter  reference to string parameter name (64 chars)
   * @param[in]  value      reference to int value in range {0:1048575}
   * @throws     std::runtime_error
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonController::prep_parameter(const std::string &parameter, const int &value) {
    if (value < 0 || value > 0xFFFFF ) {
      throw std::runtime_error("prep_parameter \""+std::to_string(value)+"\" outside range {0:1048575}");
    }
    char cmd[88];
    SNPRINTF(cmd, "FASTPREPPARAM %s %d", parameter.c_str(), value);
    return ( this->send_cmd(cmd) );
  }
  /***** Camera::ArchonController::prep_parameter *****************************/


  /***** Camera::ArchonController::load_parameter *****************************/
  /**
   * @brief      sends Archon command FASTLOADPARAM <parameter> <value>
   * @param[in]  parameter  reference to string parameter name (64 chars)
   * @param[in]  value      reference to int value in range {0:1048575}
   * @throws     std::runtime_error
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonController::load_parameter(const std::string &parameter, const int &value) {
    if (value < 0 || value > 0xFFFFF ) {
      throw std::runtime_error("load_parameter \""+std::to_string(value)+"\" outside range {0:1048575}");
    }
    char cmd[88];
    SNPRINTF(cmd, "FASTLOADPARAM %s %d", parameter.c_str(), value);
    return ( this->send_cmd(cmd) );
  }
  /***** Camera::ArchonController::load_parameter *****************************/


  /***** Camera::ArchonController::print_frame_status *************************/
  /**
   * @brief      prints Archon frame buffer status to the log
   * @details    Call get_frame_status() first, then formats and prints.
   *
   */
  void ArchonController::print_frame_status() {
    const std::string function("Camera::ArchonController::print_frame_status");

    this->get_frame_status();

    std::ostringstream message;
    int bufn;
    char statestr[ArchonController::MAXNBUFS][4];
    auto index = this->frameinfo.index.load();

    // write as log message
    //
    message.str(""); message << "    buf base       rawoff     frame ready lines rawlines rblks width height state";
    logwrite(function, message.str());
    message.str(""); message << "    --- ---------- ---------- ----- ----- ----- -------- ----- ----- ------ -----";
    logwrite(function, message.str());
    message.str("");
    for (bufn=0; bufn < ArchonController::MAXNBUFS; bufn++) {
      memset(statestr[bufn], '\0', 4);
      if ( (this->frameinfo.rbuf-1) == bufn)   strcat(statestr[bufn], "R");
      if ( (this->frameinfo.wbuf-1) == bufn)   strcat(statestr[bufn], "W");
      if ( this->frameinfo.bufcomplete[bufn] ) strcat(statestr[bufn], "C");
    }
    for (bufn=0; bufn < ArchonController::MAXNBUFS; bufn++) {
      message << std::setw(3) << (bufn==index ? "-->" : "") << " ";                       // buf
      message << std::setw(3) << bufn+1 << " ";
      message << "0x" << std::uppercase << std::setfill('0') << std::setw(8) << std::hex
              << this->frameinfo.bufbase[bufn] << " ";                                                    // base
      message << "0x" << std::uppercase << std::setfill('0') << std::setw(8) << std::hex
              << this->frameinfo.bufrawoffset[bufn] << " ";                                               // rawoff
      message << std::setfill(' ') << std::setw(5) << std::dec << this->frameinfo.bufframen[bufn] << " "; // frame
      message << std::setw(5) << this->frameinfo.bufcomplete[bufn] << " ";                                // ready
      message << std::setw(5) << this->frameinfo.buflines[bufn] << " ";                                   // lines
      message << std::setw(8) << this->frameinfo.bufrawlines[bufn] << " ";                                // rawlines
      message << std::setw(5) << this->frameinfo.bufrawblocks[bufn] << " ";                               // rblks
      message << std::setw(5) << this->frameinfo.bufwidth[bufn] << " ";                                   // width
      message << std::setw(6) << this->frameinfo.bufheight[bufn] << " ";                                  // height
      message << std::setw(5) << statestr[bufn];                                                          // state
      logwrite(function, message.str());
      message.str("");
    }
  }
  /***** Camera::ArchonController::print_frame_status *************************/


  /***** Camera::ArchonController::send_cmd ***********************************/
  /**
   * @brief      send a command to Archon
   * @details    This function is overloaded.
   *             Use this form when the calling function doesn't need a reply.
   * @param[in]  cmd    command to send
   * @return     ERROR | BUSY | NO_ERROR
   *
   */
  long ArchonController::send_cmd(const std::string &cmd) {
    std::string reply;
    return( this->send_cmd(cmd, reply) );
  }
  /***** Camera::ArchonController::send_cmd ***********************************/
  /**
   * @brief      send a command to Archon
   * @details    This function is overloaded. This version returns a reply.
   * @param[in]  cmd    command to send
   * @param[out] reply  string contains reply
   * @return     ERROR | BUSY | NO_ERROR
   *
   */
  long ArchonController::send_cmd(const std::string &cmd, std::string &reply) {
    std::string function = "Camera::ArchonController::send_cmd";
    char check[4];
    int  retval;
    int  error = NO_ERROR;

    // nothing to do if no connection open to controller
    if (!this->archon.isconnected()) {
      logwrite( function, "ERROR connection not open to controller" );
      return ERROR;
    }

    // Blocks to protect against simultaneous access, automatically
    // unlocks on return.
    //
    std::lock_guard<std::mutex> lock(archon_mutex);

    // The archon busy atomic flag is also needed because FETCH can keep
    // Archon busy for longer than the duration of this function.
    //
    if ( this->archon_busy.test_and_set() ) {
      logwrite(function, "ERROR Archon busy: ignored command \""+cmd+"\"");
      return BUSY;
    }

    // build command: ">xxCOMMAND\n" where xx=hex msgref and COMMAND=command
    //
    char buf[256];
    msgref = (msgref + 1) % 256;       // increment msgref for each new command sent
    int len = std::snprintf(buf, sizeof(buf), ">%02X%s\n", msgref, cmd.c_str());
    std::string scmd(buf, len);

    // build the command checksum: msgref used to check that reply matches command
    //
    SNPRINTF(check, "<%02X", msgref);

    // send the command
    //
    if ( (this->archon.Write(scmd)) == -1) {
      logwrite( function, "ERROR writing to camera socket");
      this->archon_busy.clear();
      return ERROR;
    }

    // For the FETCH command we don't wait for a reply, but return immediately.
    // FETCH results in a binary response which is handled elsewhere (in read_frame).
    // Must also distinguish this from the FETCHLOG command, for which we do wait
    // for a normal reply.
    //
    // Do not clear the archon_busy flag because Archon is still busy!
    // The read_frame() function will have to clear this flag when it is
    // done reading the data.
    //
    if (cmd.size() >= 5 && memcmp(cmd.data(), "FETCH", 5)==0 &&
       (cmd.size() < 8 || memcmp(cmd.data(), "FETCHLOG", 8) != 0)) return NO_ERROR;

    // For all other commands, receive the reply.
    // In autofetch mode, the Archon may interleave unsolicited <QF frame data
    // on the socket, possibly in the same read as this command's own reply
    // (e.g. the Expose trigger, whose reply can race a fast readout). Route
    // any such bytes to autofetch_carryover instead of discarding them, since
    // read_autofetch_frame() needs every byte of the frame stream.
    //
    constexpr size_t BUFSZ = 64*1024;
    auto buffer = std::make_unique<char[]>(BUFSZ+1);
    reply.clear();
    do {
      if ( (retval=this->archon.Poll()) <= 0) {
        if (retval==0) { logwrite(function, "Poll timeout waiting for response from Archon command (maybe unrecognized command?)"); error=TIMEOUT; }
        if (retval<0)  { logwrite(function, "Poll error waiting for response from Archon command"); error=ERROR; }
        break;
      }
      retval = this->archon.Read(buffer.get(), BUFSZ);
      if (retval <= 0) {
        logwrite( function, "ERROR reading Archon" );
        break;
      }
      buffer[retval] = '\0';

      if (this->interface->is_autofetch_mode &&
          retval >= 3 && std::memcmp(buffer.get(), "<QF", 3) == 0) {
        this->autofetch_carryover.append(buffer.get(), static_cast<size_t>(retval));
        continue;
      }

      char* newline = static_cast<char*>(std::memchr(buffer.get(), '\n', retval));
      if (this->interface->is_autofetch_mode && newline != nullptr) {
        const size_t reply_len = static_cast<size_t>(newline - buffer.get()) + 1;
        reply.append(buffer.get(), reply_len);
        if (reply_len < static_cast<size_t>(retval)) {
          this->autofetch_carryover.append(buffer.get() + reply_len, static_cast<size_t>(retval) - reply_len);
        }
        break;
      }

      reply.append(buffer.get(), retval);
      if (newline != nullptr) break;
    } while(retval>0);

    // If there was an Archon error then clear the busy flag and get out now
    //
    if ( error != NO_ERROR ) {
      this->archon_busy.clear();
      return error;
    }

    // The first three bytes of the reply should contain the msgref of the
    // command, which can be used as a check that the received reply belongs
    // to the command which was sent.
    //
    // Error processing command (no other information is provided by Archon)
    //
    if (!reply.empty() && reply[0]=='?') {
      error = ERROR;
      logwrite(function, "ERROR from Archon processing \""+cmd+"\"");
    }
    // First 3 bytes of reply must equal checksum else reply doesn't belong to command
    if (reply.size()<3 || std::memcmp(reply.data(), check, 3) != 0) {
      error = ERROR;
      std::string hdr = reply;
      try { scmd.erase(scmd.find("\n"), 1); } catch(...) { }
      logwrite(function, "ERROR command-reply mismatch for \""+cmd+"\": expected "+check+" but received "+reply);
    }
    else {
      // command and reply are a matched pair
      error = NO_ERROR;
      reply.erase(0, 3);                             // strip off the msgref from the reply
    }

    // clear the busy flag
    this->archon_busy.clear();

    return error;
  }
  /***** Camera::ArchonController::send_cmd ***********************************/


  /***** Camera::ArchonController::send_control_cmd ****************************/
  /**
   * @brief      send a command on the dedicated control connection
   * @details    For commands that must succeed even while the primary
   *             connection is flooded with unsolicited autofetch/freerun
   *             <QF frame data (e.g. disabling it). archon_control never
   *             receives frame pushes, so no frame-aware parsing is needed.
   * @param[in]  cmd    command to send
   * @param[out] reply  string contains reply
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonController::send_control_cmd(const std::string &cmd, std::string &reply) {
    const std::string function("Camera::ArchonController::send_control_cmd");
    char check[4];
    int retval;
    long error = NO_ERROR;

    if (!this->archon_control.isconnected()) {
      logwrite(function, "ERROR control connection not open to controller");
      return ERROR;
    }

    std::lock_guard<std::mutex> lock(this->control_mutex);

    char buf[256];
    this->control_msgref = (this->control_msgref + 1) % 256;
    int len = std::snprintf(buf, sizeof(buf), ">%02X%s\n", this->control_msgref, cmd.c_str());
    std::string scmd(buf, len);

    SNPRINTF(check, "<%02X", this->control_msgref);

    if (this->archon_control.Write(scmd) == -1) {
      logwrite(function, "ERROR writing to control socket");
      return ERROR;
    }

    constexpr size_t BUFSZ = 4096;
    auto buffer = std::make_unique<char[]>(BUFSZ);
    reply.clear();
    do {
      if ((retval = this->archon_control.Poll()) <= 0) {
        logwrite(function, retval==0 ? "Poll timeout waiting for control response"
                                      : "Poll error waiting for control response");
        return ERROR;
      }
      retval = this->archon_control.Read(buffer.get(), BUFSZ);
      if (retval <= 0) {
        logwrite(function, "ERROR reading control socket");
        return ERROR;
      }
      reply.append(buffer.get(), static_cast<size_t>(retval));
    } while (std::memchr(reply.data(), '\n', reply.size()) == nullptr);

    if (!reply.empty() && reply[0] == '?') {
      error = ERROR;
      logwrite(function, "ERROR from Archon processing \""+cmd+"\" on control connection");
    }
    if (reply.size() < 3 || std::memcmp(reply.data(), check, 3) != 0) {
      error = ERROR;
      logwrite(function, "ERROR control command-reply mismatch for \""+cmd+"\": expected "+check+" but received "+reply);
    }
    else {
      reply.erase(0, 3);
    }

    return error;
  }
  /***** Camera::ArchonController::send_control_cmd ****************************/


  /***** Camera::ArchonController::send_control_cmd ****************************/
  long ArchonController::send_control_cmd(const std::string &cmd) {
    std::string reply;
    return this->send_control_cmd(cmd, reply);
  }
  /***** Camera::ArchonController::send_control_cmd ****************************/


  /***** Camera::ArchonController::stop_autofetch ******************************/
  /**
   * @brief      disable autofetch/freerun and reset the data connection
   * @details    The primary connection (archon) may be flooded with
   *             unsolicited <QF frame data at the time this is called,
   *             which makes send_cmd()'s normal reply matching unreliable —
   *             a real reply can be delayed indefinitely behind a
   *             continuous stream, or a Read() can land mid-frame and be
   *             misread as reply text. Disable from the control connection
   *             instead (never sees frame pushes), then discard the data
   *             connection outright rather than draining an unknown-size
   *             backlog of already-buffered frames.
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonController::stop_autofetch() {
    const std::string function("Camera::ArchonController::stop_autofetch");
    long error = NO_ERROR;

    if (this->send_control_cmd("FASTPREPPARAM freerun 0") != NO_ERROR) error = ERROR;
    if (this->send_control_cmd("FASTLOADPARAM freerun 0") != NO_ERROR) error = ERROR;
    if (this->send_control_cmd("FASTPREPPARAM Expose 0")  != NO_ERROR) error = ERROR;
    if (this->send_control_cmd("FASTLOADPARAM Expose 0")  != NO_ERROR) error = ERROR;
    if (this->send_control_cmd("FASTAUTOFETCH0")          != NO_ERROR) error = ERROR;

    if (error != NO_ERROR) {
      logwrite(function, "ERROR one or more disable commands failed");
    }

    this->archon.Close();
    this->autofetch_carryover.clear();
    try {
      this->archon.Connect();
    }
    catch (const std::exception &e) {
      logwrite(function, "ERROR reconnecting data connection: " + std::string(e.what()));
      return ERROR;
    }

    logwrite(function, "autofetch/freerun stopped, data connection reset");
    return error;
  }
  /***** Camera::ArchonController::stop_autofetch ******************************/


  /***** Camera::ArchonController::fetch **************************************/
  /**
   * @brief      fetch an Archon frame buffer
   * @param[in]  bufferaddress
   * @param[in]  bufferblocks
   * @return     NO_ERROR | ERROR
   *
   */
  long ArchonController::fetch(uint64_t bufferaddress, uint32_t bufferblocks) {
    const std::string function("Camera::ArchonController::fetch");
    char message[256];
    auto index = this->frameinfo.index.load();
    uint32_t maxblocks  = (uint32_t)(1.5E9 / this->activebufs / 1024 );
    uint64_t minaddress = this->frameinfo.bufbase[index];                       // start of the buffer being read
    uint64_t maxaddress = minaddress + (uint64_t)maxblocks * BLOCK_LEN;         // end of that buffer
    uint64_t endaddress = bufferaddress + (uint64_t)bufferblocks * BLOCK_LEN;   // end of the request

    if (bufferaddress < minaddress || endaddress > maxaddress) {
      SNPRINTF(message, "fetch Archon buffer requested 0x%0lX:0x%0lX outside buffer 0x%0lX:0x%0lX",
               bufferaddress, endaddress, minaddress, maxaddress);
      logwrite(function, std::string(message));
      return ERROR;
    }
    if ( bufferblocks > maxblocks ) {
      SNPRINTF(message, "fetch Archon buffer requested blocks 0x%0X exceeds 0x%0X", bufferblocks, maxblocks);
      logwrite(function, std::string(message));
      return ERROR;
    }

    char buf[32];
    SNPRINTF(buf, "FETCH%08" PRIX64 "%08" PRIX32, bufferaddress, bufferblocks);

    // Sending send_cmd( FETCH ) will set the archon busy flag and not clear it.
    // If there's an error then send_cmd() probably cleared it but it's OK to
    // make sure that it's cleared here.
    //
    if ( this->send_cmd( std::string(buf) ) == ERROR ) {
      logwrite(function, "ERROR: sending FETCH command. Aborting read.");
      this->archon_busy.clear();
      this->unlock_buffer();
      return ERROR;
    }

    return NO_ERROR;
  }
  /***** Camera::ArchonController::fetch **************************************/


  /***** Camera::ArchonController::fetchlog ***********************************/
  /**
   * @brief  fetch the archon log entry and log the response
   * @return NO_ERROR or ERROR,  return value from send_cmd call
   *
   * Send the FETCHLOG command to, then read the reply from Archon.
   * Fetch until the log is empty. Log the response.
   *
   */
  long ArchonController::fetchlog() {
    const std::string function("Camera::ArchonController::fetchlog");
    std::string reply;
    std::stringstream message;
    long  retval;

    // send FETCHLOG command while reply is not (null)
    //
    do {
      if ( (retval=this->send_cmd(FETCHLOG, reply)) != NO_ERROR ) {  // send command here
        logwrite( function, "ERROR calling FETCHLOG" );
        return retval;
      }
      if (reply != "(null)") {
        try {
            reply.erase(reply.find('\n'), 1);
        } catch(...) { }             // strip newline
        logwrite(function, reply);                                   // log reply here
      }
    } while (reply != "(null)");                                     // stop when reply is (null)

    return retval;
  }
  /***** Camera::ArchonController::fetchlog ***********************************/


  /***** Camera::ArchonController::load_acf ***********************************/
  /**
   * @brief      loads the ACF file into configuration memory (no APPLY!)
   * @details    This is an internal-use function which performs the detailed
   *             steps of loading and parsing an ACF file, from disk, into
   *             the class and Archon configuration memory. Essentially, it
   *             performs the WCONFIG but nothing else, nothing is applied
   *             and the timing cores are not reset. This function will be
   *             called by load_timing() and load_firmware().
   * @param[in]  acffile          (optional) fully qualified path to ACF file
   * @param[in]  write_to_archon  (optional) true=write to Archon, false=host only
   * @return     ERROR | NO_ERROR
   *
   * This function loads the optionally specified file into configuration memory
   * (if not specified, then the file specified by DEFAULT_FIRMWARE will be used).
   * While the ACF is being read, an internal database (STL map) is being
   * created to allow lookup access to the ACF file or parameters.
   *
   * The [MODE_XXX] sections are also parsed and parameters as a function
   * of mode are saved in their own database.
   *
   * This function only loads (WCONFIGxxx) the configuration memory; it does
   * not apply it to the system. Therefore, this function must be followed
   * with a LOADTIMING or APPLYALL command, for example.
   *
   * If write_to_archon is false then the Archon is not written to at all.
   * The ACF is read only into host memory. This is useful in case camerad
   * is stopped and restarted, it can use this to know about the previously
   * loaded ACF.
   *
   */
  long ArchonController::load_acf(const std::string &filename_in, bool write_to_archon) {
    const std::string function("Camera::ArchonController::load_acf");
    std::stringstream message;
    std::fstream filestream;  // I/O stream class
    std::string line;         // the line read from the acffile
    std::string mode;
    std::string keyword, keystring, keyvalue, keytype, keycomment;
    std::stringstream sscmd;
    std::string key, value;

    int      linecount;  // the Archon configuration line number is required for writing back to config memory
    long     error=NO_ERROR;
    bool     parse_config=false;

    std::string filename(filename_in);

    if (filename_in.empty()) filename = this->firmware;

    // try to open the file
    //
    try {
      filestream.open(filename, std::ios_base::in);
    }
    catch(const std::exception &e) {
      logwrite( function, "ERROR opening \""+filename+"\": "+std::string(e.what()));
      return ERROR;
    }

    if ( ! filestream.is_open() || ! filestream.good() ) {
      logwrite(function, "ERROR opening \""+filename+"\"");
      return ERROR;
    }

    logwrite(function, filename);

    if ( write_to_archon ) {
      logwrite( function, "will write ACF to Archon" );
    }
    else {
      logwrite( function, "reading ACF into host memory only" );
    }

    // The CPU in Archon is single threaded, so it checks for a network
    // command, then does some background polling (reading bias voltages etc.),
    // then checks again for a network command.  "POLLOFF" disables this
    // background checking, so network command responses are very fast.
    // The downside is that bias voltages, temperatures, etc. are not updated
    // until you give a "POLLON".
    //
    if (write_to_archon) error = this->send_cmd(POLLOFF);

    // clear configuration memory for this controller
    //
    if (error == NO_ERROR && write_to_archon) error = this->send_cmd(CLEARCONFIG);

    if ( error != NO_ERROR  && write_to_archon) {
        logwrite( function, "ERROR: could not prepare Archon for new ACF" );
        return error;
    }

    // Any failure after clearing the configuration memory will mean
    // no firmware is loaded.
    //
    this->is_firmwareloaded=false;

    this->modemap.clear();                       // file is open, clear all modes
    this->configmap.clear();
    this->parammap.clear();

    linecount = 0;                               // init Archon configuration line number

    while ( getline(filestream, line) ) {        // note that getline discards the newline "\n" character

      // don't start parsing until [CONFIG] and stop on a newline or [SYSTEM]
      //
      if (line == "[CONFIG]") { parse_config=true;  continue; }
      if (line == "\n"      ) { parse_config=false; continue; }
      if (line == "[SYSTEM]") { parse_config=false; continue; }

      std::string savedline = line;              // save un-edited line for error reporting

      // parse mode sections, looking for "[MODE_xxxxx]"
      //
      if (line.substr(0,6)=="[MODE_") {          // this is a mode section
        try {
          line.erase(line.find('['), 1);         // erase the opening square bracket
          line.erase(line.find(']'), 1);         // erase the closing square bracket
        }
        catch(const std::exception &e) {
          logwrite(function, "ERROR parsing \""+savedline+"\": "+std::string(e.what())+": expected [MODE_xxxx]");
          filestream.close();
          return ERROR;
        }
        if ( ! line.empty() ) {                  // What's remaining should be MODE_xxxxx
          mode = line.substr(5);                 // everything after "MODE_" is the mode name
          std::transform( mode.begin(), mode.end(), mode.begin(), ::toupper );    // make uppercase

          // got a mode, now check if one of this name has already been located
          // and put into the modemap
          //
          if ( this->modemap.find(mode) != this->modemap.end() ) {
            logwrite(function, "ERROR duplicate definition of mode "+mode+": load aborted");
            filestream.close();
            return ERROR;
          }
          else {
            parse_config = true;
            message.str(""); message << "detected mode: " << mode; logwrite(function, message.str());
            this->modemap[mode].rawenable=-1;    // initialize to -1, require it be set somewhere in the ACF
                                                 // this also ensures something is saved in the modemap for this mode
          }

        }
        else {                                   // somehow there's no xxx left after removing "[MODE_" and "]"
          logwrite(function, "ERROR malformed mode section \""+savedline+"\": expected [MODE_xxxx]");
          filestream.close();
          return ERROR;
        }
      }

      // Everything else is for parsing configuration lines so if we didn't get [CONFIG] then
      // skip to the next line.
      //
      if (!parse_config) continue;

      // replace any TAB characters with a space
      //
      string_replace_char(line, "\t", " ");

      // replace any backslash characters with a forward slash
      //
      string_replace_char(line, "\\", "/");

      // erase all quotes
      try {
          line.erase( std::remove(line.begin(), line.end(), '"'), line.end() );
      } catch(...) { }

      // Initialize key, value strings used to form WCONFIG KEY=VALUE command.
      // As long as key stays empty then the WCONFIG command is not written to the Archon.
      // This is what keeps TAGS: in the [MODE_xxxx] sections from being written to Archon,
      // because these do not populate key.
      //
      key="";
      value="";

      //  ************************************************************
      // Store actual Archon parameters in their own STL map IN ADDITION to the map
      // in which all other keywords are store, so that they can be accessed in
      // a different way.  Archon PARAMETER KEY=VALUE paris are formatted as:
      // PARAMETERn=ParameterName=value
      // where "PARAMETERn" is the key and "ParameterName=value" is the value.
      // However, it is logical to access them by ParameterName only. That is what the
      // parammap is for, hence the need for this STL map indexed on only the "ParameterName"
      // portion of the value. Conversely, the configmap is indexed by the key.
      //
      // parammap stores ONLY the parameters, which are identified as PARAMETERxx="paramname=value"
      // configmap stores every configuration line sent to Archon (which includes parameters)
      //
      // In order to modify these keywords in Archon, the entire above phrase
      // (KEY=VALUE pair) must be preserved along with the line number on which it
      // occurs in the config file.
      // ************************************************************

      // Look for TAGS: in the .acf file mode sections
      //
      // If tag is "ACF:" then it's a .acf line (could be a parameter or configuration)
      //
      if (line.compare(0,4,"ACF:")==0) {
        std::vector<std::string> tokens;
        line = line.substr(4);              // strip off the "ACF:" portion
        std::string acf_key, acf_value;

        try {
          Tokenize(line, tokens, "="); // separate into tokens by "="

          if (tokens.size() == 1) {                    // KEY=, the VALUE is empty
            acf_key   = tokens[0];
            acf_value = "";

          } else if (tokens.size() == 2) {             // KEY=VALUE
                acf_key   = tokens[0];
                acf_value = tokens[1];

          } else {
                logwrite(function, "ERROR malformed ACF line \""+savedline+": expected KEY=VALUE");
                filestream.close();
                return ERROR;
          }

          bool keymatch = false;

          // If this key is in the main parammap then store it in the modemap's parammap for this mode
          if (this->parammap.find( acf_key ) != this->parammap.end()) {
            this->modemap[mode].parammap[ acf_key ].name  = acf_key;
            this->modemap[mode].parammap[ acf_key ].value = acf_value;
            keymatch = true;
          }

          // If this key is in the main configmap, then store it in the modemap's configmap for this mode
          //
          if (this->configmap.find( acf_key ) != this->configmap.end()) {
            this->modemap[mode].configmap[ acf_key ].value = acf_value;
            keymatch = true;
          }

          // If this key is neither in the parammap nor in the configmap then return an error
          //
          if ( ! keymatch ) {
            message.str("");
            message << "[MODE_" << mode << "] ACF directive: " << acf_key << "=" << acf_value << " is not a valid parameter or configuration key";
            logwrite(function, message.str());
            filestream.close();
            return ERROR;
          }

        } catch (const std::exception &e) {
          logwrite(function, "ERROR extracting KEY=VAUE pair from \""+savedline+"\": "+std::string(e.what()));
          filestream.close();
          return ERROR;
        }
        // end if (line.compare(0,4,"ACF:")==0)

      } else if (line.compare(0,5,"ARCH:")==0) {
          // The "ARCH:" tag is for internal (Archon_interface) variables
          // using the KEY=VALUE format.
          //
          std::vector<std::string> tokens;
          line = line.substr(5);                                            // strip off the "ARCH:" portion
          Tokenize(line, tokens, "=");                                      // separate into KEY, VALUE tokens
          if (tokens.size() != 2) {
            logwrite(function, "ERROR malformed ARCH line \""+savedline+"\": expected ARCH:KEY=VALUE");
            filestream.close();
            return ERROR;
          }
          if ( tokens[0] == "NUM_DETECT" ) {
            this->modemap[mode].geometry.num_detect = std::stoi( tokens[1] );

          } else if ( tokens[0] == "HORI_AMPS" ) {
            this->modemap[mode].geometry.amps[0] = std::stoi( tokens[1] );

          } else if ( tokens[0] == "VERT_AMPS" ) {
            this->modemap[mode].geometry.amps[1] = std::stoi( tokens[1] );

          } else {
            logwrite(function, "ERROR unrecognized internal parameter "+tokens[0]);
            filestream.close();
            return ERROR;
          }
          // end else if (line.compare(0,5,"ARCH:")==0)

      } else if (line.compare(0,5,"FITS:")==0) {
          // the "FITS:" tag is used to write custom keyword entries of the form "FITS:KEYWORD=VALUE/COMMENT"
          //
          std::vector<std::string> tokens;
          line = line.substr(5);           // strip off the "FITS:" portion

          // First, tokenize on the equal sign "=".
          // The token left of "=" is the keyword. Immediate right is the value
          Tokenize(line, tokens, "=");
          if (tokens.size() != 2) {    // need at least two tokens at this point
            logwrite(function, "ERROR malformed FITS command "+savedline+": expected KEYWORD=VALUE/COMMENT");
            filestream.close();
            return ERROR;
          }
          // Keyed by the untruncated name so a lookup can use the name the ACF
          // wrote; the 8-character limit applies only to the card itself
          const std::string full_keyword = tokens[0];
          keyword   = full_keyword.substr(0,8);
          keystring = tokens[1];                    // tokenize the rest in a moment
          keycomment = "";                          // initialize comment, assumed empty unless specified below

          // Next, tokenize on the slash "/".
          // The token left of "/" is the value. Anything to the right is a comment.
          //
          Tokenize(keystring, tokens, "/");

          if (tokens.empty()) {          // no tokens found means no "/" characeter which means no comment
            keyvalue = keystring;        // therefore the keyvalue is the entire string
          }

          if (not tokens.empty()) {         // at least one token
            keyvalue = tokens[0];
          }

          if (tokens.size() == 2) {      // If there are two tokens here then the second is a comment
            keycomment = tokens[1];
          }

          if (tokens.size() > 2) {       // everything below this has been covered
            logwrite(function, "ERROR malformed FITS command "+savedline+": expected KEYWORD=VALUE/COMMENT");
            logwrite(function, "ERROR too many \"/\" in comment string? "+keystring);
            filestream.close();
            return ERROR;
          }

          // Save all the user keyword information in a map for later
          this->modemap[mode].acfkeys.keydb[full_keyword].keyword    = keyword;
          this->modemap[mode].acfkeys.keydb[full_keyword].keytype    = this->interface->camera_info.userkeys.get_keytype(keyvalue);
          this->modemap[mode].acfkeys.keydb[full_keyword].keyvalue   = keyvalue;
          this->modemap[mode].acfkeys.keydb[full_keyword].keycomment = keycomment;
          // end if (line.compare(0,5,"FITS:")==0)
          //
          // ----- all done looking for "TAGS:" -----
          //

      } else if ( (line.compare(0,11,"PARAMETERS=")!=0) &&   // not the "PARAMETERS=xx line
            (line.compare(0, 9,"PARAMETER"  )==0) ) {  // but must start with "PARAMETER"
          // If this is a PARAMETERn=ParameterName=value KEY=VALUE pair...
          //

          std::vector<std::string> tokens;
          Tokenize(line, tokens, "=");                  // separate into PARAMETERn, ParameterName, value tokens

          if (tokens.size() != 3) {
            logwrite(function, "ERROR malformed parameter line "+savedline+": expected PARAMETERn=Param=value");
            filestream.close();
            return ERROR;
          }

          // Tokenize broke everything up at the "=" and
          // we need all three parts, but we also need a version containing the last
          // two parts together, "ParameterName=value" so re-assemble them here.
          //
          std::stringstream paramnamevalue;
          paramnamevalue << tokens[1] << "=" << tokens[2];             // reassemble ParameterName=value string

          // build an STL map "configmap" indexed on PARAMETERn, the part before the first "=" sign
          //
          this->configmap[ tokens[0] ].line  = linecount;              // configuration line number
          this->configmap[ tokens[0] ].value = paramnamevalue.str();   // configuration value for PARAMETERn

          // build an STL map "parammap" indexed on ParameterName so that we can look up by the actual name
          //
          this->parammap[ tokens[1] ].key   = tokens[0];    // PARAMETERn
          this->parammap[ tokens[1] ].name  = tokens[1];    // ParameterName
          this->parammap[ tokens[1] ].value = tokens[2];    // value
          this->parammap[ tokens[1] ].line  = linecount;    // line number

          // assemble a KEY=VALUE pair used to form the WCONFIG command
          key   = tokens[0];                                      // PARAMETERn
          value = paramnamevalue.str();                           // ParameterName=value
          // end If this is a PARAMETERn=ParameterName=value KEY=VALUE pair...

      } else {
          // ...otherwise, for all other KEY=VALUE pairs, there is only the value and line number
          // to be indexed by the key. Some lines may be equal to blank, e.g. "CONSTANTx=" so that
          // only one token is made
          //
          std::vector<std::string> tokens;
          // Tokenize will return a size=1 even if there are no delimiters,
          // so work around this by first checking for delimiters
          // before calling Tokenize.
          //
          if (line.find_first_of('=', 0) == std::string::npos) {
            continue;
          }

          Tokenize(line, tokens, "=");                            // separate into KEY, VALUE tokens
          if (tokens.empty()) {
            continue;                                             // nothing to do here if no tokens (ie no "=")
          }

          key = tokens[0];                                        // not empty so at least one token is the KEY
          value.clear();                                          // VALUE can be empty (e.g. labels not required)

          if ( tokens.size() > 1 ) {                              // at least one more token is the value
            value = tokens[1];                                    // VALUE (there is a second token)
          }

          if ( tokens.size() > 2 ) {                              // more tokens are possible
            for ( size_t i=2; i<tokens.size(); ++i ) {            // loop through remaining tokens
              value += "=" + tokens[i];                           // and put them back together as the VALUE
            }
          }

          this->configmap[ tokens[0] ].line  = linecount;
          this->configmap[ tokens[0] ].value = value;
      } // end else

      // Form the WCONFIG command to Archon and
      // write the config line to the controller memory (if key is not empty).
      //
      if ( !key.empty() ) {                                     // value can be empty but key cannot
        sscmd.str("");
        sscmd << "WCONFIG"
              << std::uppercase << std::setfill('0') << std::setw(4) << std::hex
              << linecount
              << key << "=" << value << "\n";
        // send the WCONFIG command here
        if (error == NO_ERROR && write_to_archon) error = this->send_cmd(sscmd.str());
        linecount++;
      } // end if ( !key.empty() && !value.empty() )
    } // end while ( getline(filestream, line) )

    this->configlines = linecount;  // save the number of configuration lines

    // re-enable background polling
    //
    if (error == NO_ERROR && write_to_archon) error = this->send_cmd(POLLON);

    filestream.close();
    if (error == NO_ERROR) {
      logwrite(function, "loaded Archon Config File OK");
      this->is_firmwareloaded = true;

      // now that every [MODE_*] configmap is fully populated, parse each mode's
      // tapline layout into its tapinfo_t (amp name, direction, gain, offset)
      for (auto &[modename, modeinfo] : this->modemap) {
        this->parse_tapinfo(modeinfo);
      }

      this->acf_values.clear();
      for (const auto &[key, entry] : this->configmap) this->acf_values[key] = entry.value;

      // add to systemkeys keyword database
      //
      std::stringstream keystr;
      keystr << "FIRMWARE=" << filename << "// controller firmware";
      this->interface->camera_info.systemkeys.addkey( keystr.str() );
    }

    // on success, the class variable is what was just loaded
    //
    if (error==NO_ERROR) {
      this->firmware = filename;
    }
    else error=this->fetchlog();

    return error;
  }
  /***** Camera::ArchonController::load_acf ***********************************/


  /***** Camera::ArchonController::load_mode_settings *************************/
  /**
   * @brief      loads parameters and keywords for a given mode
   * @details    The ACF may contain optional sections tagged as [MODE_xxxx]
   *             which may contain parameters, keywords, etc. This function
   *             applies those configuration parameters to the Archon.
   * @param[in]  mode  pointer to modeinfo_t struct from modemap
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonController::load_mode_settings(modeinfo_t* mode) {
    const std::string function("Camera::ArchonController::load_mode_settings");

    try {
      this->refresh_derived_state(mode);

      // Read geometry from the mode's configmap (not the global one) since each
      // mode section can override LINECOUNT/PIXELCOUNT
      auto get_mode_value = [&](const std::string &key, int &out) {
        auto it = mode->configmap.find(key);
        if (it != mode->configmap.end()) {
          out = std::stoi(it->second.value);
        } else {
          this->get_configmap_value(key, out);
        }
      };
      get_mode_value("LINECOUNT",  mode->geometry.linecount);
      get_mode_value("PIXELCOUNT", mode->geometry.pixelcount);
    }
    catch (const std::exception &e) {
      logwrite(function, "ERROR: "+std::string(e.what()));
      return ERROR;
    }

    // Write geometry to the Archon so the controller matches the selected mode
    bool changed = false;
    write_config_key("LINECOUNT",  std::to_string(mode->geometry.linecount).c_str(),  changed);
    write_config_key("PIXELCOUNT", std::to_string(mode->geometry.pixelcount).c_str(), changed);

    if (changed) {
      // WCONFIG only stages LINECOUNT/PIXELCOUNT into config memory; APPLYCDS
      // activates the new readout geometry in the timing/CDS core without
      // power-cycling the detector (unlike APPLYALL).
      if (this->send_cmd(APPLYCDS) != NO_ERROR) {
        logwrite(function, "ERROR applying mode geometry (APPLYCDS) to controller");
        return ERROR;
      }
      logwrite(function, "applied mode geometry to controller");
    }

    for (const auto &[name, info] : mode->parammap) {
      try {
        this->set_parameter(name, std::stoi(info.value));
      } catch (const std::exception &e) {
        logwrite(function, "ERROR applying mode param "+name+"="+info.value+": "+e.what());
        return ERROR;
      }
    }

    return NO_ERROR;
  }
  /***** Camera::ArchonController::load_mode_settings *************************/


  /***** Camera::ArchonController::parse_tapinfo *****************************/
  /**
   * @brief      populate a mode's tapinfo_t from its TAPLINEn configmap entries
   * @details    Called once per mode after the ACF is parsed, so that each
   *             modemap entry carries its tapline layout alongside the other
   *             per-mode parameters (geometry, params, etc.). Each TAPLINEn is a
   *             string "<amp><dir>,<gain>,<offset>", e.g. "AM54L,1,0", where the
   *             amp name is "AM54" and the trailing L/R is the readout direction.
   *             An empty value ("") means that slot is not read out: it is
   *             skipped and does not count toward num_taps.
   * @param[in,out]  mode  reference to the modeinfo_t to populate
   *
   */
  void ArchonController::parse_tapinfo(modeinfo_t &mode) {
    const std::string function("Camera::ArchonController::parse_tapinfo");

    mode.tapinfo.num_taps = 0;

    for (int i = 0; i < 16; ++i) {
      auto it = mode.configmap.find("TAPLINE" + std::to_string(i));
      if (it == mode.configmap.end()) continue;

      std::string val = it->second.value;
      val.erase(std::remove(val.begin(), val.end(), '"'), val.end());  // drop quotes
      if (val.empty()) continue;                                       // unused tap slot

      std::stringstream ss(val);
      std::string name, gain, offset;
      std::getline(ss, name,   ',');
      std::getline(ss, gain,   ',');
      std::getline(ss, offset, ',');

      const int t = mode.tapinfo.num_taps;

      // split "AM54L" into amp name "AM54" and readout direction "L"/"R"
      if (!name.empty() && (name.back()=='L' || name.back()=='R')) {
        mode.tapinfo.readoutdir[t] = std::string(1, name.back());
        mode.tapinfo.ampname[t]    = name.substr(0, name.size()-1);
      } else {
        mode.tapinfo.readoutdir[t].clear();
        mode.tapinfo.ampname[t] = name;
      }

      try { mode.tapinfo.gain[t]   = gain.empty()   ? 1.0f : std::stof(gain);   }
      catch (const std::exception &) { mode.tapinfo.gain[t]   = 1.0f; }
      try { mode.tapinfo.offset[t] = offset.empty() ? 0.0f : std::stof(offset); }
      catch (const std::exception &) { mode.tapinfo.offset[t] = 0.0f; }

      ++mode.tapinfo.num_taps;
    }

    // sanity-check against the ACF TAPLINES key, which drives controller readout
    auto it = mode.configmap.find("TAPLINES");
    if (it != mode.configmap.end()) {
      try {
        int declared = std::stoi(it->second.value);
        if (declared != mode.tapinfo.num_taps) {
          logwrite(function, "WARNING TAPLINES="+std::to_string(declared)+" but "
                             +std::to_string(mode.tapinfo.num_taps)+" non-empty taplines parsed");
        }
      }
      catch (const std::exception &e) {
        logwrite(function, "ERROR parsing TAPLINES: "+std::string(e.what()));
      }
    }
  }
  /***** Camera::ArchonController::parse_tapinfo *****************************/


  /***** Camera::ArchonController::lock_buffer ********************************/
  /**
   * @brief      lock Archon frame buffer
   * @param[in]  buffernumber
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonController::lock_buffer(int buffernumber) {
    char cmd[8];
    SNPRINTF(cmd, "LOCK%d", buffernumber);
    if (this->send_cmd(std::string(cmd)) != NO_ERROR) {
      logwrite("Camera::ArchonController::lock_buffer", "ERROR sending "+std::string(cmd));
      return ERROR;
    }
    return NO_ERROR;
  }
  /***** Camera::ArchonController::lock_buffer ********************************/


  /***** Camera::ArchonController::unlock_buffer ******************************/
  /**
   * @brief      unlock Archon frame buffer
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonController::unlock_buffer() {
    if (this->send_cmd(UNLOCK) != NO_ERROR) {
      logwrite("Camera::ArchonController::unlock_buffer", "ERROR sending UNLOCK");
      return ERROR;
    }
    return NO_ERROR;
  }
  /***** Camera::ArchonController::unlock_buffer ******************************/


  /***** Camera::ArchonController::get_configmap_value ************************/
  /**
   * @brief      get the VALUE from configmap for a givenn KEY and assign to a variable
   * @param[in]  key_in is the KEY
   * @param[out] value_out reference to variable to contain the VALUE
   * @throws     std::runtime_error
   *
   * This is a template class function so the &value_out reference can be any type.
   * Throws runtime_error if the key_in KEY is not found, otherwise the VALUE
   * associated with key_in is assigned to &value_out.
   *
   */
  template <class T>
  void ArchonController::get_configmap_value(const std::string &key_in, T &value_out) {
    if ( this->configmap.find(key_in) != this->configmap.end() ) {
      std::istringstream( this->configmap[key_in].value  ) >> value_out;
    }
    else {
      std::ostringstream oss;
      oss << "key \"" << key_in << "\" not in configuration";
      throw std::runtime_error(oss.str());
    }
  }
  /***** Camera::ArchonController::get_configmap_value ************************/


  /***** Camera::ArchonController::get_status_key *****************************/
  /**
   * @brief      get value for the indicated key from the Archon "STATUS" string
   * @param[in]  key    key to extract from STATUS
   * @param[out] value  value of key
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonController::get_status_key(const std::string &key, std::string &value) {
    const std::string function("Camera::ArchonController::get_status_key");
    std::stringstream message;
    std::string reply;

    long error = this->send_cmd( STATUS, reply );  // first the whole reply in one string

    if ( error != NO_ERROR ) return error;

    std::vector<std::string> lines, tokens;
    Tokenize( reply, lines, " " );                 // then each line in a separate token "lines"

    for ( auto line : lines ) {
      Tokenize( line, tokens, "=" );               // break each line into tokens to get KEY=value
      if ( tokens.size() != 2 ) continue;          // need 2 tokens
      try {
        if ( tokens.at(0) == key ) {               // looking for the KEY
          value = tokens.at(1);                    // found the KEY= status here
          break;                                   // done looking
        } else continue;
      }
      catch (const std::exception &e) {            // should be impossible
        logwrite(function, "ERROR: "+std::string(e.what()));
        return ERROR;
      }
    }
    return NO_ERROR;
  }
  /***** Camera::ArchonController::get_status_key *****************************/


  /***** Camera::ArchonController::set_power **********************************/
  /**
   * @brief      turn on|off controller bias power supplies
   * @param[in]  state  0=off, 1=on
   * @return     string power state
   * @throws     std::runtime_error
   *
   */
  std::string ArchonController::set_power(int state) {
    // must be connected
    if (!this->archon.isconnected()) {
      throw std::runtime_error("connection not open to controller");
    }

    // set power according to state
    switch( state ) {
      case 0:   // send POWEROFF command to Archon and wait 200ms to ensure off
                if ( this->send_cmd(POWEROFF) == NO_ERROR ) {
                  std::this_thread::sleep_for(std::chrono::milliseconds(200));
                }
                break;
      case 1:   // send POWERON command to Archon and wait 2s to ensure stable
                if ( this->send_cmd(POWERON) == NO_ERROR ) {
                  std::this_thread::sleep_for(std::chrono::seconds(2));
                }
                break;
      default:  throw std::runtime_error("invalid state: expected 0|1");
    }

    // get_power on return sets the class power_status variable
    return( this->get_power() );
  }
  /***** Camera::ArchonController::set_power **********************************/


  /***** Camera::ArchonController::get_power **********************************/
  /**
   * @brief      get Archon power status
   * @param[in]  power  reference to string to return the power_status
   * @return     string  Archon power status
   * @throws     std::runtime_error
   *
   */
  std::string ArchonController::get_power() {

    // Read the Archon power state directly from Archon,
    // which will be a string representation of an integer.
    std::string power_status_key;
    if (this->get_status_key("POWER", power_status_key) != NO_ERROR) {
      throw std::runtime_error("reading status key: POWER");
    }

    // convert that string into a real integer
    int status=-1;
    try { status = std::stoi( power_status_key ); }
    catch (const std::exception &e) {
      throw std::runtime_error("parsing status key \""+power_status_key+"\": "+std::string(e.what()));
    }

    // power_status has 5 different states. this is only true if state is POWER_ON
    this->is_powered=false;

    // convert that integer into a human readable string
    // set the power status (or not) depending on the value extracted from the STATUS message
    switch( status ) {
      case -1:                                  // no POWER token found in status message
        throw std::runtime_error("no POWER token found in status message");
      case  0:                                  // usually an internal error
        this->power_status = POWER_UNKNOWN;
        break;
      case  1:                                  // no configuration applied
        this->power_status = POWER_NOT_CONFIGURED;
        break;
      case  2:                                  // power is off
        this->power_status = POWER_OFF;
        break;
      case  3:                                  // some modules powered, some not
        this->power_status = POWER_INTERMEDIATE;
        break;
      case  4:                                  // power is on
        this->power_status = POWER_ON;
        this->is_powered=true;
        break;
      case  5:                                  // system is in standby
        this->power_status = POWER_STANDBY;
        break;
      default:                                  // should be impossible
        throw std::runtime_error("unknown power status: "+power_status_key);
    }

    // return variable is the class power status
    return this->power_status;
  }
  /***** Camera::ArchonController::get_power **********************************/


  /***** Camera::ArchonController::allocate_framebuf **************************/
  /**
   * @brief      allocate memory for frame buffer
   * @param[in]  reqsz  size in bytes of Archon frame buffer
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonController::allocate_framebuf(uint32_t reqsz) {
    const std::string function("Camera::ArchonController::allocate_framebuf");
    try {
      if (reqsz>0) {
        delete[] this->framebuf;
        this->framebuf = new char[reqsz];
        this->framebuf_bytes = reqsz;
      }
      else throw std::runtime_error("invalid requested size");
    }
    catch(const std::exception &e) {
      logwrite(function, "ERROR allocating framebuf: "+std::string(e.what()));
      this->framebuf_bytes = 0;
    }
    return (this->framebuf_bytes>0 ? NO_ERROR : ERROR);
  }
  /***** Camera::ArchonController::allocate_framebuf **************************/


  long ArchonController::read_frame(frametype_t type, char* &imagebufferptr) {
    if (this->lock_newest_buffer() != NO_ERROR) return ERROR;

    long error = this->fetch_region(type, imagebufferptr);

    if (error == NO_ERROR) error = this->unlock_buffer();

    return error;
  }
  /***** Camera::ArchonController::read_frame *********************************/


  /***** Camera::ArchonController::lock_newest_buffer *************************/
  /**
   * @brief      lock the buffer holding the newest frame, for reading
   */
  long ArchonController::lock_newest_buffer() {
    const std::string function("Camera::ArchonController::lock_newest_buffer");
    char message[256];

    const int bufready = this->frameinfo.index.load() + 1;

    if (bufready < 1 || bufready > this->activebufs) {
      SNPRINTF(message, "invalid Archon buffer %d requested. Expected {1:%d}", bufready, this->activebufs);
      logwrite(function, std::string(message));
      return ERROR;
    }

    if (this->lock_buffer(bufready) == ERROR) {
      logwrite(function, "ERROR locking frame buffer");
      return ERROR;
    }
    return NO_ERROR;
  }
  /***** Camera::ArchonController::lock_newest_buffer *************************/


  /***** Camera::ArchonController::fetch_region *******************************/
  /**
   * @brief      fetch one region of the locked buffer into caller memory
   * @details    Assumes the buffer is already locked, so several regions of the
   *             same frame can be fetched under one lock.
   */
  long ArchonController::fetch_region(frametype_t type, char* &imagebufferptr) {
    const std::string function("Camera::ArchonController::fetch_region");
    char message[256];
    int retval;
    char check[5], header[5];
    int bytesread, totalbytesread, toread;
    uint64_t bufaddr;
    unsigned int block, bufblocks=0;
    long error = ERROR;
    int num_detect = this->modemap[this->selectedmode].geometry.num_detect;
    auto index = this->frameinfo.index.load();

    logwrite(function, "");

    this->frametype = type;

    // Send the FETCH command to read the memory buffer from the Archon backplane.
    // Archon replies with one binary response per requested block. Each response
    // has a message header.
    //
    switch (this->frametype) {
      case Camera::ArchonController::FRAME_RAW:
        // RAW data lives at bufbase + rawoffset; block count derives from the
        // RAW geometry (RAWSAMPLES x rawlines x 2 bytes), never image_memory
        bufaddr   = this->frameinfo.bufbase[index] + this->frameinfo.bufrawoffset[index];
        bufblocks = (this->raw_frame_bytes() + BLOCK_LEN - 1) / BLOCK_LEN;
        break;

      case Camera::ArchonController::FRAME_IMAGE: {
        // Archon buffer base address
        bufaddr   = this->frameinfo.bufbase[index];

        // Size the fetch from the Archon-reported buffer dimensions (BUFnWIDTH/
        // HEIGHT from the FRAME command).
        const int    fw  = this->frameinfo.bufwidth[index];
        const int    fh  = this->frameinfo.bufheight[index];
        const int    fbpp = (this->frameinfo.bufsample[index]==1) ? 4 : 2;
        size_t frame_bytes = static_cast<size_t>(fw) * fh * fbpp * num_detect;
        if (fw <= 0 || fh <= 0) {  // Archon reported nothing usable; fall back
          logwrite(function, "WARNING Archon buffer dims unavailable; using camera_info.image_memory");
          frame_bytes = static_cast<size_t>(this->interface->camera_info.image_memory) * num_detect;
        }
        bufblocks = (unsigned int) floor( (frame_bytes + BLOCK_LEN - 1) / BLOCK_LEN );

        // read_frame writes bufblocks*BLOCK_LEN bytes into framebuf with no bounds
        // check, so grow it here if the reported frame is larger than allocated.
        const uint32_t needed = bufblocks * BLOCK_LEN;
        if (imagebufferptr == this->framebuf && needed > this->framebuf_bytes) {
          if (this->allocate_framebuf(needed) != NO_ERROR) {
            logwrite(function, "ERROR growing framebuf to hold Archon frame");
            return ERROR;
          }
          imagebufferptr = this->framebuf;  // realloc moved the buffer
        }
        break;
      }

      default:  // should be impossible
        SNPRINTF(message, "unknown frame type specified: %d: expected FRAME_RAW | FRAME_IMAGE", this->frametype);
        logwrite(function, std::string(message));
        return(ERROR);
        break;
    }

    // send the FETCH command.
    // This will set the archon_busy flag, but not clear it (except on error).
    //
    error = this->fetch(bufaddr, bufblocks);

    if ( error != NO_ERROR ) {
      logwrite(function, "ERROR fetching Archon buffer");
      return error;
    }

    // Read the data from the connected socket into memory, one block at a time
    //
    totalbytesread = 0;
    for (block=0; block<bufblocks; block++) {

      // Are there data to read?
      if ( (retval=this->archon.Poll()) <= 0) {
        if (retval==0) { SNPRINTF(message, "Poll timeout waiting for Archon frame data"); error = ERROR;   }  // TODO should error=TIMEOUT?
        if (retval<0)  { SNPRINTF(message, "Poll error waiting for Archon frame data");   error = ERROR;   }
        if ( error != NO_ERROR ) logwrite(function, std::string(message));
        break;                         // breaks out of for loop
      }

      // Wait for a block+header Bytes to be available
      // (but don't wait more than 1 second -- this should be tens of microseconds or less)
      //
      auto start = std::chrono::steady_clock::now();             // start a timer now

      while ( this->archon.Bytes_ready() < (BLOCK_LEN+4) ) {
        auto now = std::chrono::steady_clock::now();             // check the time again
        std::chrono::duration<double> diff = now-start;          // calculate the duration
        if (diff.count() > 5) {                                   // break while loop if duration > 5 seconds
          logwrite(function, "timeout waiting for data from Archon");
          error = ERROR;
          break;                       // breaks out of while loop
        }
      }
      if ( error != NO_ERROR ) break;  // needed to also break out of for loop on error

      // Check message header
      //
      SNPRINTF(check, "<%02X:", this->msgref);
      if ( (retval=this->archon.Read(header, 4)) != 4 ) {
        SNPRINTF(message, "code %d reading Archon frame header", retval);
        logwrite(function, std::string(message));
        error = ERROR;
        break;                         // break out of for loop
      }

      if (header[0] == '?') {  // Archon retured an error
        SNPRINTF(message, "Archon returned \'?\' reading %s data", (this->frametype==Camera::ArchonController::FRAME_RAW?"raw ":"image "));
        logwrite(function, std::string(message));
        this->fetchlog();      // check the Archon log for error messages
        error = ERROR;
        break;                         // break out of for loop
      }
      else if (strncmp(header, check, 4) != 0) {
        SNPRINTF(message, "Archon command-reply mismatch reading %s data. header=%s check=%s",
                          (this->frametype==Camera::ArchonController::FRAME_RAW?"raw ":"image "), header, check);
        logwrite(function, std::string(message));
        error = ERROR;
        break;                         // break out of for loop
      }

      // Read the frame contents
      //
      bytesread = 0;
      do {
        toread = BLOCK_LEN - bytesread;
        if ( (retval=this->archon.Read(imagebufferptr, (size_t)toread)) > 0 ) {
          bytesread += retval;         // this will get zeroed after each block
          totalbytesread += retval;    // this won't (used only for info purposes)
          imagebufferptr += retval;    // advance pointer
        }
      } while (bytesread < BLOCK_LEN);

    } // end of loop: for (block=0; block<bufblocks; block++)

    // Archon has sent its data so clear the archon busy flag to
    // allow other threads to access the Archon now.
    //
    this->archon_busy.clear();

    // If we broke out of the for loop for an error then report incomplete read
    //
    if ( error==ERROR || block < bufblocks) {
      SNPRINTF(message, "incomplete frame read %d bytes: %d of %d 1024-byte blocks",
                        totalbytesread, block, bufblocks);
      logwrite(function, std::string(message));
      this->print_frame_status();
    }

    return error;
  }
  /***** Camera::ArchonController::fetch_region *******************************/


  /***** Camera::ArchonController::is_raw_config_key *************************/
  /**
   * @brief      return true if key is one of the settable RAW config keywords
   */
  bool ArchonController::is_raw_config_key(const std::string &key) {
    for (const auto* raw_key : {"RAWENABLE", "RAWSEL", "RAWSTARTLINE",
                                "RAWENDLINE", "RAWSTARTPIXEL", "RAWSAMPLES"}) {
      if (key == raw_key) return true;
    }
    return false;
  }
  /***** Camera::ArchonController::is_raw_config_key *************************/


  /***** Camera::ArchonController::raw_geometry ****************************/
  /**
   * @brief      resolve RAW capture geometry for the newest buffer
   * @details    Prefers the controller-reported BUFnRAWBLOCKS/BUFnRAWLINES,
   *             which already account for the per-line rounding to whole
   *             1024-byte blocks. Falls back to the config keys when the
   *             controller has not reported them (e.g. emulator). The line
   *             range is inclusive: RAWSTARTLINE=0,RAWENDLINE=1 is two lines.
   */
  ArchonController::raw_geometry_t ArchonController::raw_geometry() const {
    const auto index = this->frameinfo.index.load();
    raw_geometry_t geom;
    geom.samples         = static_cast<uint32_t>(this->rawinfo.samples);
    geom.blocks_per_line = static_cast<uint32_t>(this->frameinfo.bufrawblocks[index]);
    geom.lines           = static_cast<uint32_t>(this->frameinfo.bufrawlines[index]);
    geom.from_config     = (geom.blocks_per_line == 0 || geom.lines == 0);

    if (geom.from_config) {
      geom.blocks_per_line =
        (static_cast<size_t>(geom.samples) * sizeof(uint16_t) + BLOCK_LEN - 1) / BLOCK_LEN;
      const int span = this->rawinfo.endline - this->rawinfo.startline + 1;
      geom.lines = span > 0 ? static_cast<uint32_t>(span) : 0u;
    }
    return geom;
  }
  /***** Camera::ArchonController::raw_geometry ****************************/


  /***** Camera::ArchonController::raw_frame_bytes **************************/
  /**
   * @brief      padded, size-aware byte count for one RAW fetch
   * @details    Each line occupies whole 1024-byte blocks, so the fetch reads
   *             blocks_per_line x lines blocks. RAW samples are always 16-bit;
   *             RAWSTARTPIXEL only sets where sampling begins in a line and so
   *             does not change the count.
   */
  uint32_t ArchonController::raw_frame_bytes() const {
    const raw_geometry_t geom = this->raw_geometry();
    return geom.blocks_per_line * geom.lines * BLOCK_LEN;
  }
  /***** Camera::ArchonController::raw_frame_bytes **************************/


  /***** Camera::ArchonController::get_raw_config **************************/
  /**
   * @brief      report the current RAW configuration keywords
   * @param[out] retstring  space-delimited KEY=VALUE pairs
   */
  long ArchonController::get_raw_config(std::string &retstring) {
    std::ostringstream oss;
    for (const auto* key : {"RAWENABLE", "RAWSEL", "RAWSTARTLINE",
                            "RAWENDLINE", "RAWSTARTPIXEL", "RAWSAMPLES"}) {
      auto it = this->configmap.find(key);
      oss << key << "=" << (it != this->configmap.end() ? it->second.value : "?") << " ";
    }
    retstring = oss.str();
    return NO_ERROR;
  }
  /***** Camera::ArchonController::get_raw_config **************************/


  /***** Camera::ArchonController::set_raw_config **************************/
  /**
   * @brief      set one or more RAW config keywords then APPLYCDS
   * @param[in]  args       "KEY VALUE [KEY VALUE ...]"
   * @param[out] retstring  resulting RAW configuration
   */
  long ArchonController::set_raw_config(const std::string &args, std::string &retstring) {
    const std::string function("Camera::ArchonController::set_raw_config");

    std::vector<std::string> tokens;
    Tokenize(args, tokens, " ");
    if (tokens.empty() || tokens.size() % 2 != 0) {
      logwrite(function, "ERROR expected KEY VALUE pairs");
      retstring = "expected KEY VALUE pairs";
      return ERROR;
    }

    config_pairs_t pairs;
    for (size_t i = 0; i < tokens.size(); i += 2) {
      std::string key = tokens[i];
      std::transform(key.begin(), key.end(), key.begin(), ::toupper);
      if (!is_raw_config_key(key)) {
        logwrite(function, "ERROR unknown RAW key: "+key);
        retstring = "unknown RAW key: "+key;
        return ERROR;
      }
      pairs.emplace_back(key, tokens[i+1]);
    }

    try {
      this->set_config(pairs, true);
    }
    catch (const std::exception &e) {
      logwrite(function, "ERROR "+std::string(e.what()));
      retstring = e.what();
      return ERROR;
    }

    return this->get_raw_config(retstring);
  }
  /***** Camera::ArchonController::set_raw_config **************************/


  /***** Camera::ArchonController::raw_frame_keys **************************/
  /**
   * @brief      build the provenance keys describing a RAW capture
   * @details    An AD channel and an ADM channel arrive as an identical uint16
   *             block sampled at different rates, so the samples cannot be
   *             interpreted without RAWSEL and the installed module types.
   * @return     shared_ptr suitable for FrameMetadata::frame_keys
   */
  std::shared_ptr<const Common::FitsKeys> ArchonController::raw_frame_keys() const {
    auto keys = std::make_shared<Common::FitsKeys>();
    keys->addkey("RAWSEL", this->rawinfo.adchan, "Archon RAWSEL, channel captured");

    // RAWSEL's channels per slot is 4 in the manual but 18 in the Archon GUI,
    // so report every candidate slot rather than derive one from an unknown stride
    for (int slot = AD_SLOT_FIRST;
         slot <= AD_SLOT_LAST && slot <= static_cast<int>(this->modtype.size()); ++slot) {
      keys->addkey("RAWMOD"+std::to_string(slot), this->modtype[slot-1],
                   "MODn_TYPE of slot "+std::to_string(slot));
    }

    keys->addkey("RAWSAMP",  static_cast<int>(this->rawinfo.samples),    "RAWSAMPLES");
    keys->addkey("RAWSLINE", static_cast<int>(this->rawinfo.startline),  "RAWSTARTLINE");
    keys->addkey("RAWELINE", static_cast<int>(this->rawinfo.endline),    "RAWENDLINE");
    keys->addkey("RAWSPIX",  static_cast<int>(this->rawinfo.startpixel), "RAWSTARTPIXEL");
    return keys;
  }
  /***** Camera::ArchonController::raw_frame_keys **************************/


  /***** Camera::ArchonController::read_raw *******************************/
  /**
   * @brief      retrieve RAW (pre-CDS) data from the newest frame buffer
   * @details    Reads the size-aware RAW region as 16-bit unsigned samples and
   *             dispatches it in-band as a (RAWSAMPLES x rawlines) frame,
   *             independent of the post-CDS pixel mode.
   * @param[out] retstring  "samples=<w> lines=<h> bytes=<n>"
   */
  long ArchonController::read_raw(std::string &retstring) {
    const std::string function("Camera::ArchonController::read_raw");

    // Without this the fetch returns whatever sits at the raw offset, since a
    // controller with capture off is indistinguishable from one reporting nothing
    if (this->rawinfo.enable == 0) {
      logwrite(function, "ERROR RAW capture is disabled");
      retstring = "RAW capture is disabled; set it with \"raw set RAWENABLE 1\"";
      return ERROR;
    }

    long error = this->get_frame_status();
    if (error != NO_ERROR) {
      logwrite(function, "ERROR getting frame status");
      retstring = "frame status query failed";
      return error;
    }

    const raw_geometry_t geom = this->raw_geometry();
    if (geom.samples == 0 || geom.lines == 0) {
      logwrite(function, "ERROR RAW geometry is empty; check RAW config");
      retstring = "invalid RAW geometry";
      return ERROR;
    }

    // Raw is captured with the frame, so a buffer filled before RAWENABLE was set
    // holds none and reports zero, leaving only the config keys to size the fetch
    if (geom.from_config) {
      logwrite(function, "WARNING controller reports no raw data in this buffer; "
                         "using configured geometry");
    }

    const size_t fetch_bytes = static_cast<size_t>(geom.blocks_per_line) * geom.lines * BLOCK_LEN;
    std::shared_ptr<char[]> raw_buffer(new char[fetch_bytes]);
    char* bufptr = raw_buffer.get();

    if (this->read_frame(FRAME_RAW, bufptr) != NO_ERROR) {
      logwrite(function, "ERROR reading RAW frame");
      retstring = "read failed";
      return ERROR;
    }

    // The Archon pads each raw line out to whole 1024-byte blocks, so copy only
    // the valid RAWSAMPLES from each line into a contiguous lines x samples array
    const size_t line_stride = static_cast<size_t>(geom.blocks_per_line) * BLOCK_LEN;
    const size_t payload_samples = static_cast<size_t>(geom.lines) * geom.samples;
    std::vector<uint16_t> samples(payload_samples);
    for (uint32_t line = 0; line < geom.lines; ++line) {
      std::memcpy(samples.data() + static_cast<size_t>(line) * geom.samples,
                  raw_buffer.get() + line * line_stride,
                  static_cast<size_t>(geom.samples) * sizeof(uint16_t));
    }

    const auto index = this->frameinfo.index.load();
    const size_t payload_bytes = payload_samples * sizeof(uint16_t);

    Camera::FrameMetadata meta;
    meta.frame_number    = this->frameinfo.bufframen[index];
    meta.timestamp       = this->frameinfo.buftimestamp[index];
    meta.width           = geom.samples;
    meta.height          = geom.lines;
    meta.bytes_per_pixel = sizeof(uint16_t);
    meta.stream          = RAW_STREAM;
    meta.frame_keys      = this->raw_frame_keys();
    this->interface->dispatch_frame(reinterpret_cast<const char*>(samples.data()),
                                    payload_bytes, meta);

    std::ostringstream oss;
    oss << "samples=" << geom.samples << " lines=" << geom.lines << " bytes=" << payload_bytes;
    retstring = oss.str();
    logwrite(function, retstring);
    return NO_ERROR;
  }
  /***** Camera::ArchonController::read_raw *******************************/


  /***** Camera::ArchonController::read_image_and_raw *************************/
  /**
   * @brief      fetch the image and the RAW region of one buffer, under one lock
   * @details    Fetching them separately unlocks in between, which lets a new
   *             frame land in the buffer, so the two halves need not describe
   *             the same exposure. Holding one lock across both guarantees a
   *             matched pair. Dispatches the image first, then the RAW capture.
   * @param[out] retstring  a summary of both payloads
   */
  long ArchonController::read_image_and_raw(std::string &retstring) {
    const std::string function("Camera::ArchonController::read_image_and_raw");

    if (this->rawinfo.enable == 0) {
      logwrite(function, "ERROR RAW capture is disabled");
      retstring = "RAW capture is disabled; set it with \"raw set RAWENABLE 1\"";
      return ERROR;
    }

    if (this->get_frame_status() != NO_ERROR) {
      logwrite(function, "ERROR getting frame status");
      retstring = "frame status query failed";
      return ERROR;
    }

    const int num_detect = this->modemap[this->selectedmode].geometry.num_detect;
    if (num_detect != 1) {
      logwrite(function, "ERROR pair fetch supports one detector, not "+std::to_string(num_detect));
      retstring = "pair fetch supports a single detector";
      return ERROR;
    }

    const auto index = this->frameinfo.index.load();
    const uint32_t width  = static_cast<uint32_t>(this->frameinfo.bufwidth[index]);
    const uint32_t height = static_cast<uint32_t>(this->frameinfo.bufheight[index]);
    const uint32_t bytes_per_pixel = (this->frameinfo.bufsample[index] == 1) ? 4 : 2;
    if (width == 0 || height == 0) {
      logwrite(function, "ERROR buffer reports no image; has a frame completed?");
      retstring = "buffer holds no image";
      return ERROR;
    }

    const raw_geometry_t geom = this->raw_geometry();
    if (geom.samples == 0 || geom.lines == 0) {
      logwrite(function, "ERROR RAW geometry is empty; check RAW config");
      retstring = "invalid RAW geometry";
      return ERROR;
    }
    if (geom.from_config) {
      logwrite(function, "WARNING controller reports no raw data in this buffer; "
                         "using configured geometry");
    }

    const size_t raw_fetch_bytes =
      static_cast<size_t>(geom.blocks_per_line) * geom.lines * BLOCK_LEN;
    std::shared_ptr<char[]> raw_buffer(new char[raw_fetch_bytes]);

    if (this->lock_newest_buffer() != NO_ERROR) {
      retstring = "could not lock the frame buffer";
      return ERROR;
    }

    // Both fetches advance their pointer, so keep the originals for dispatch
    char* image_start = this->framebuf;
    char* image_cursor = image_start;
    long error = this->fetch_region(FRAME_IMAGE, image_cursor);
    image_start = this->framebuf;   // a grow inside fetch_region moves it

    char* raw_cursor = raw_buffer.get();
    if (error == NO_ERROR) error = this->fetch_region(FRAME_RAW, raw_cursor);

    // A failed fetch can leave block data unread, which UNLOCK would consume as
    // its own reply, and the next LOCKn replaces this lock anyway
    if (error == NO_ERROR) error = this->unlock_buffer();

    if (error != NO_ERROR) {
      logwrite(function, "ERROR fetching the image and RAW pair");
      retstring = "pair fetch failed";
      return ERROR;
    }

    // The Archon pads each raw line out to whole blocks, so copy only the valid
    // samples into a contiguous lines x samples array
    const size_t line_stride = static_cast<size_t>(geom.blocks_per_line) * BLOCK_LEN;
    const size_t payload_samples = static_cast<size_t>(geom.lines) * geom.samples;
    std::vector<uint16_t> samples(payload_samples);
    for (uint32_t line = 0; line < geom.lines; ++line) {
      std::memcpy(samples.data() + static_cast<size_t>(line) * geom.samples,
                  raw_buffer.get() + line * line_stride,
                  static_cast<size_t>(geom.samples) * sizeof(uint16_t));
    }

    Camera::FrameMetadata meta;
    meta.frame_number    = this->frameinfo.bufframen[index];
    meta.timestamp       = this->frameinfo.buftimestamp[index];
    meta.width           = width;
    meta.height          = height;
    meta.bytes_per_pixel = bytes_per_pixel;
    this->interface->dispatch_frame(image_start,
                                    static_cast<size_t>(width) * height * bytes_per_pixel,
                                    meta);

    meta.width           = geom.samples;
    meta.height          = geom.lines;
    meta.bytes_per_pixel = sizeof(uint16_t);
    meta.stream          = RAW_STREAM;
    meta.frame_keys      = this->raw_frame_keys();
    this->interface->dispatch_frame(reinterpret_cast<const char*>(samples.data()),
                                    payload_samples * sizeof(uint16_t), meta);

    std::ostringstream oss;
    oss << "frame=" << meta.frame_number
        << " image=" << width << "x" << height
        << " raw=" << geom.samples << "x" << geom.lines;
    retstring = oss.str();
    logwrite(function, retstring);
    return NO_ERROR;
  }
  /***** Camera::ArchonController::read_image_and_raw *************************/


  /***** Camera::ArchonController::wait_for_readout ***************************/
  /**
   * @brief      creates a wait until the next completed frame buffer is ready
   * @return     ERROR|NO_ERROR
   *
   */
  long ArchonController::wait_for_readout() {
    const std::string function("Camera::ArchonController::wait_for_readout");
    char message[256];
    long error = NO_ERROR;
    bool done = false;

    // fills frameinfo structure
    get_frame_status();

    // local copies
    int index                  = this->frameinfo.index.load();
    int latest_completed_frame = this->lastframe;
    int newframe               = this->frameinfo.currentframe.load();

    SNPRINTF(message, "waiting for new frame: lastframe=%d frameinfo.index=%d", this->lastframe, index);
    logwrite(function, std::string(message));

    // waittime is 10% over the specified readout time
    // and will be used to keep track of timeout errors
    //
    double waittime_ms = this->readout_time_msec * 1.1;      // this is in msec

    // readout_time_msec defaults to 0 and is currently never populated, which
    // would leave the loop below with no timeout and able to hang forever if a
    // frame never arrives. Fall back to a timeout derived from the exposure
    // time plus a generous fixed margin so acquisition can never freeze
    // silently; a late/missing frame becomes a logged timeout error instead.
    //
    if ( waittime_ms <= 0 ) {
      const double fallback_margin_ms = 10000.0;            // 10 s over exposure time
      waittime_ms = this->get_exptime()*1000.0 + fallback_margin_ms;
    }

    // the timeout timer is always enabled now that waittime_ms is guaranteed > 0
    //
    bool timeout_timer_enabled = true;

    uint64_t start_ns   = get_clock_time_nsec();             // returns nanoseconds
    uint64_t timeout_ns = (uint64_t)(waittime_ms * 1e6);     // convert waittime msec to nsec
    uint32_t pollcount  = 0;
    uint32_t busycount  = 0;
    int previous_frame  = this->lastframe;                   // initial frame number set once

    // Poll frame status until current frame is not the last frame and the buffer is ready to read.
    // The last frame was recorded before the readout was triggered in get_frame().
    //
    while ( !done && !this->interface->is_aborted() ) {

      error = this->get_frame_status();

      latest_completed_frame = this->lastframe;
      newframe               = this->frameinfo.currentframe.load();

      if (error == ERROR) {
        done = true;
        logwrite(function, "ERROR unable to get frame status");
        break;
      }
      else
      // If Archon is busy then ignore it, keep trying for up to ~ 3 second
      // (300000 attempts, ~10us between attempts)
      //
      if (error == BUSY) {
        if ( ++busycount > 30000 ) {
          done = true;
          logwrite(function, "ERROR received BUSY from Archon too many times trying to get frame status");
          break;
        }
        else {
          usleep(10); // reduces polling frequency
          continue;
        }
      }
      else busycount=0;

//    SNPRINTF(message, "previous_frame=%d latest_completed_frame=%d newframe=%d bufcomplete[%d]=%s",
//             previous_frame, latest_completed_frame, newframe, index, frameinfo.bufcomplete[index]?"T":"F");
//    logwrite(function, std::string(message));

      // latest completed frame number +1 above frame number coming in here,
      // then a new frame has arrived.
      //
      int frame_arrived = latest_completed_frame - (previous_frame+1);
      if (frame_arrived==0) {
        done  = true;
        error = NO_ERROR;
        break;
      }
      else
      // latest completed frame number more than +1 above frame number coming in here,
      // then at least one frame has been skipped.
      //
      if ( frame_arrived > 0 ) {
        SNPRINTF(message, "ERROR missed %d frame%s", frame_arrived, (frame_arrived>1?"s":""));
        logwrite(function, std::string(message));
        this->abort();
        done = true;
        error = ERROR;
        break;
      }

      // If the frame isn't done by the predicted time then
      // enough time has passed to trigger a timeout error.
      //
      if (timeout_timer_enabled &&
          ++pollcount >= 1000   &&
          (get_clock_time_nsec()-start_ns) > timeout_ns) {
        pollcount=0;
        done = true;
        error = ERROR;
        SNPRINTF(message, "timeout waiting for new frame exceeded %lf msec. lastframe=%d", waittime_ms, this->lastframe);
        logwrite(function, std::string(message));
        break;
      }

      usleep(10);  // reduces polling frequency
    } // end while (done == false && not this->camera.is_aborted)

    if ( error != NO_ERROR ) {
      logwrite(function, "ERROR waiting for readout");
      return error;
    }

    if ( this->interface->is_aborted() ) {
      logwrite(function, "wait for readout stopped by external signal");
      this->abort();
    }
#ifdef LOGLEVEL_DEBUG
    else {
      logwrite(function, "received currentframe: "+std::to_string(latest_completed_frame)+
                         " at TS "+std::to_string(this->lasttimestamp));
    }
#endif

    return NO_ERROR;
  }
  /***** Camera::ArchonController::wait_for_readout ***************************/


  /***** Camera::ArchonController::write_config_key ***************************/
  /**
   * @brief      write a configuration KEY=VALUE pair to the Archon controller
   * @details    This function is overloaded. Use this version for char values.
   * @param[in]  key       char pointer to key
   * @param[in]  newvalue  char pointer to value
   * @param[out] changed   set true if changed
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonController::write_config_key( const char* key, const char* newvalue, bool &changed ) {
    const std::string function("Camera::ArchonController::write_config_key");
    long error=NO_ERROR;

    if ( key==nullptr || newvalue==nullptr ) {
      error = ERROR;
      logwrite( function, "ERROR key|value cannot have NULL" );
    }
    else
    if ( this->configmap.find(key) == this->configmap.end() ) {
      error = ERROR;
      logwrite(function, "ERROR key '"+std::string(key)+"' not in configuration");
    }
    else
    if ( this->configmap[key].value == newvalue ) {
      // If no change in value then don't send the command
      error = NO_ERROR;
      logwrite(function, "key '"+std::string(key)+"' not written. no change in value");
    }
    else {
    /**
     * Format and send the Archon WCONFIG command
     * to write the KEY=VALUE pair to controller memory
     */
      std::ostringstream sscmd;
      sscmd << "WCONFIG"
            << std::uppercase << std::setfill('0') << std::setw(4) << std::hex
            << this->configmap[key].line
            << key
            << "="
            << newvalue;
      
      error = this->send_cmd((char*)sscmd.str().c_str());             // send the WCONFIG command here

      sscmd.str(""); sscmd << key << "=" << newvalue << (error==ERROR ? " not written":" written");

      if (error==NO_ERROR) {
        this->configmap[key].value = newvalue;                        // save newvalue in the STL map
        changed = true;
      }
      logwrite(function, sscmd.str());
    }
    return error;
  }
  /***** Camera::ArchonController::write_config_key ***************************/
  /**
   * @brief      write a configuration KEY=VALUE pair to the Archon controller
   * @details    This function is overloaded. Use this version for integer values.
   * @param[in]  key       pointer to key
   * @param[in]  newvalue  integer value
   * @param[out] changed   set true if changed
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonController::write_config_key( const char* key, int newvalue, bool &changed ) {
    std::stringstream newvaluestr;
    newvaluestr << newvalue;
    return ( write_config_key(key, newvaluestr.str().c_str(), changed) );
  }
  /***** Camera::ArchonController::write_config_key ***************************/


  /***** Camera::ArchonController::set_config *********************************/
  /**
   * @brief      write a batch of configuration keys, then activate each once
   * @details    Every key is validated before anything is written, so a bad
   *             key leaves the controller untouched. Each distinct apply
   *             command is sent once, after all writes.
   * @param[in]  pairs         KEY, VALUE pairs using the ACF's key names
   * @param[in]  allow_timing  false refuses keys that need LOADTIMING
   * @return     the written keys as KEY=VALUE lines
   * @throws     std::runtime_error
   */
  std::string ArchonController::set_config(const config_pairs_t &pairs, bool allow_timing) {
    if (!this->is_firmwareloaded) throw std::runtime_error("no firmware loaded");
    if (!this->archon.isconnected()) throw std::runtime_error("connection not open to controller");
    if (pairs.empty()) throw std::runtime_error("expected KEY=VALUE");

    std::vector<std::string> commands;
    for (const auto &[key, value] : pairs) {
      const auto entry = this->configmap.find(key);
      if (entry == this->configmap.end()) throw std::runtime_error(key+" not in configuration");

      const bool is_definition = ArchonConfigKeys::is_indexed(key, "PARAMETER") ||
                                 ArchonConfigKeys::is_indexed(key, "CONSTANT");
      if (is_definition && ArchonConfigKeys::defined_name(key, value) !=
                           ArchonConfigKeys::defined_name(key, entry->second.value)) {
        throw std::runtime_error(key+" cannot rename what it defines");
      }

      const auto key_commands = ArchonConfigKeys::is_indexed(key, "CONSTANT")
          ? this->constant_apply_commands(ArchonConfigKeys::defined_name(key, value))
          : std::vector<std::string>{ArchonConfigKeys::apply_command(key, value)};
      for (const auto &command : key_commands) {
        if (ArchonConfigKeys::is_timing_command(command) && !allow_timing) {
          throw std::runtime_error(key+" needs LOADTIMING, refused during an exposure");
        }
        if (std::find(commands.begin(), commands.end(), command) == commands.end()) {
          commands.push_back(command);
        }
      }
    }

    // LOADTIMING also loads every parameter
    if (std::find(commands.begin(), commands.end(), LOADTIMING) != commands.end()) {
      const auto is_loadparam = [](const std::string &command) { return command.rfind("LOADPARAM ", 0) == 0; };
      commands.erase(std::remove_if(commands.begin(), commands.end(), is_loadparam), commands.end());
    }

    std::vector<std::string> keys;
    keys.reserve(pairs.size());
    for (const auto &[key, value] : pairs) {
      bool changed = false;
      if (this->write_config_key(key.c_str(), value.c_str(), changed) != NO_ERROR) {
        throw std::runtime_error("writing "+key);
      }
      if (ArchonConfigKeys::is_indexed(key, "PARAMETER")) {
        this->parammap[ArchonConfigKeys::parameter_name(value)].value = value.substr(value.find('=') + 1);
      }
      keys.push_back(key);
    }

    for (const auto &command : commands) {
      if (this->send_cmd(command) != NO_ERROR) throw std::runtime_error(command+" failed");
    }

    const auto selected = this->modemap.find(this->selectedmode);
    this->refresh_derived_state(selected == this->modemap.end() ? nullptr : &selected->second);

    return this->read_config(keys);
  }
  /***** Camera::ArchonController::set_config *********************************/


  /***** Camera::ArchonController::read_config ********************************/
  /**
   * @brief      report configuration keys as KEY=VALUE lines
   * @throws     std::runtime_error for a key not in the configuration
   */
  std::string ArchonController::read_config(const std::vector<std::string> &keys) const {
    std::string reply;
    for (const auto &key : keys) {
      const auto entry = this->configmap.find(key);
      if (entry == this->configmap.end()) throw std::runtime_error(key+" not in configuration");
      reply += key + "=" + entry->second.value + "\n";
    }
    return reply;
  }
  /***** Camera::ArchonController::read_config ********************************/


  /***** Camera::ArchonController::list_config ********************************/
  /**
   * @brief      report every configuration key matching a shell glob
   */
  std::vector<std::string> ArchonController::constant_apply_commands(const std::string &name) const {
    std::vector<std::string> commands;
    for (const auto &[key, entry] : this->configmap) {
      if (ArchonConfigKeys::is_indexed(key, "CONSTANT") || ArchonConfigKeys::is_indexed(key, "PARAMETER")) continue;
      if (!ArchonConfigKeys::uses_name(entry.value, name)) continue;
      try {
        auto command = ArchonConfigKeys::apply_command(key, entry.value);
        if (std::find(commands.begin(), commands.end(), command) == commands.end()) {
          commands.push_back(std::move(command));
        }
      }
      catch (const std::runtime_error &e) {
        throw std::runtime_error("constant "+name+" is used by "+e.what());
      }
    }
    return commands;
  }


  std::string ArchonController::constant_key(const std::string &name) const {
    for (const auto &[key, entry] : this->configmap) {
      if (ArchonConfigKeys::is_indexed(key, "CONSTANT") &&
          ArchonConfigKeys::defined_name(key, entry.value) == name) {
        return key;
      }
    }
    throw std::runtime_error("no constant named "+name);
  }


  std::string ArchonController::list_config(const std::string &pattern) const {
    std::string reply;
    for (const auto &[key, entry] : this->configmap) {
      if (fnmatch(pattern.c_str(), key.c_str(), 0) == 0) reply += key + "=" + entry.value + "\n";
    }
    return reply;
  }
  /***** Camera::ArchonController::list_config ********************************/


  /***** Camera::ArchonController::diff_config ********************************/
  /**
   * @brief      report keys whose live value differs from the ACF file
   * @details    One line per key, "KEY=<live>" then a tab and "ACF=<file>".
   */
  std::string ArchonController::diff_config() const {
    std::string reply;
    for (const auto &[key, entry] : this->configmap) {
      const auto file = this->acf_values.find(key);
      if (file != this->acf_values.end() && file->second != entry.value) {
        reply += key + "=" + entry.value + "\tACF=" + file->second + "\n";
      }
    }
    return reply;
  }
  /***** Camera::ArchonController::diff_config ********************************/


  /***** Camera::ArchonController::refresh_derived_state **********************/
  /**
   * @brief      re-read the values camerad caches from configuration memory
   * @param[in]  mode  mode to refresh, or nullptr when none is selected
   */
  void ArchonController::refresh_derived_state(modeinfo_t* mode) {
    this->get_configmap_value("RAWENABLE", this->rawinfo.enable);
    this->get_configmap_value("RAWSEL", this->rawinfo.adchan);
    this->get_configmap_value("RAWSAMPLES", this->rawinfo.samples);
    this->get_configmap_value("RAWSTARTLINE", this->rawinfo.startline);
    this->get_configmap_value("RAWENDLINE", this->rawinfo.endline);
    this->get_configmap_value("RAWSTARTPIXEL", this->rawinfo.startpixel);

    if (mode == nullptr) return;

    this->get_configmap_value("SAMPLEMODE", mode->samplemode);
    // 32-bit sample mode doubles the width of every pixel the Archon delivers
    this->interface->camera_info.bitpix = (mode->samplemode == 1) ? 32 : 16;

    this->get_configmap_value("BIGBUF", mode->bigbuf);
    this->get_configmap_value("FRAMEMODE", mode->geometry.framemode);
    this->get_configmap_value("RAWENABLE", mode->rawenable);
    this->get_configmap_value("LINECOUNT", mode->geometry.linecount);
    this->get_configmap_value("PIXELCOUNT", mode->geometry.pixelcount);
  }
  /***** Camera::ArchonController::refresh_derived_state **********************/


  /***** Camera::ArchonController::parse_system_configuration *****************/
  /**
   * @brief      write a configuration KEY=VALUE pair to the Archon controller
   * @brief
   * @param[in]  message
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonController::parse_system_configuration(const std::string &message) {
    const std::string function("Camera::ArchonController::get_system_configuration");
    if ( this->archon.isconnected() ) {
      logwrite(function, "ERROR Archon connection not open");
      return ERROR;
    }

    std::vector<std::string> lines, tokens;
    Tokenize( message, lines, " " );                  // then each line in a separate token "lines"

    for ( const auto &line : lines ) {
      Tokenize( line, tokens, "_=" );                 // finally break each line into tokens to get module, type and version
      if ( tokens.size() != 3 ) continue;             // need 3 tokens

      std::string version;
      int module=0;
      int type=0;

      // get the module number
      //
      if ( tokens[0].compare( 0, 9, "BACKPLANE" ) == 0 ) {
        if ( tokens[1] == "VERSION" ) this->backplaneversion = tokens[2];
        continue;
      }

      // get the module and type of each module from MODn_TYPE
      //
      if ( ( tokens[0].compare( 0, 3, "MOD" ) == 0 ) && ( tokens[1] == "TYPE" ) ) {
        try {
          module = std::stoi( tokens[0].substr(3) );
          type   = std::stoi( tokens[2] );
        }
        catch (const std::exception &e) {
          std::stringstream err;
          err << "ERROR parsing module or type from " << tokens[0] << "=" << tokens[1] << ": " << e.what();
          logwrite( function, err.str() );
          return ERROR;
        }

      } else continue;

      // get the module version
      //
      if ( tokens[1] == "VERSION" ) version = tokens[2]; else version = "";

      // now store it permanently
      //
      if ( (module > 0) && (module <= MAXNMODS) ) {
        try {
          this->modtype.at(module-1)    = type;       // store the type in a vector indexed by module
          this->modversion.at(module-1) = version;    // store the type in a vector indexed by module

        }
        catch (const std::out_of_range &e) {
          std::stringstream err;
          err << "ERROR module " << module << " out of range {1:" << MAXNMODS << "}";
          logwrite( function, err.str() );
        }
      }
      else {                                          // else should never happen
        std::stringstream err;
        err << "ERROR module " << module << " outside range {1:" << MAXNMODS << "}";
        logwrite( function, err.str() );
        return ERROR;
      }

      // Use the module type to resize the gain and offset vectors,
      // ADC module is type 2
      // ADM module is type 17
      //
      if (type==2 || type==17) {
        const auto size = (type==2) ? MAXADCCHANS : MAXADMCHANS;
        this->gain.resize( size );
        this->offset.resize( size );

        // Check that the AD modules are installed in the correct slot
        if ( module < 5 || module > 8 ) {
          std::stringstream err;
          err << "AD module (type=" << type << ") cannot be in slot " << module << ". Use slots 5-8";
          logwrite( function, err.str() );
          return ERROR;
        }
      }

    } // end for ( auto line : lines )

    return NO_ERROR;
  }
  /***** Camera::ArchonController::parse_system_configuration *****************/


  /***** Camera::ArchonController::set_vcpu_inreg *****************************/
  /**
   * @brief      write to a VCPU input register
   * @param[in]  args  reference to string expects <module> <inreg> <value>
   * @return     ERROR | NO_ERROR
   *
   */
  long ArchonController::set_vcpu_inreg(const std::string &args) {
    const std::string function("Camera::ArchonController::set_vcpu_inreg");

    // VCPU requires a minimum backplane version
    //
    std::ostringstream message;
    int ret = compare_versions( this->backplaneversion, REV_VCPU );
    if ( ret < 0 ) {
      if ( ret == -999 ) {
        message << "comparing backplane version " << this->backplaneversion << " to " << REV_VCPU;
      }
      else {
        message << "requires backplane version " << REV_VCPU << " or newer. ("
                << this->backplaneversion << " detected)";
      }
      logwrite(function, message.str());
      return ERROR;
    }

    // parse the args
    //
    std::istringstream iss(args);
    int module, reg, value;
    if (!(iss >> module >> reg >> value)) {
      logwrite(function, "ERROR expected (integers): <module> <reg> <value>");
      return ERROR;
    }

    // check that requested module is valid
    //
    if (module < 1 || module > this->modtype.size()) {
      logwrite(function, "ERROR invalid module '"+std::to_string(module)+"'");
      return ERROR;
    }

    switch ( this->modtype[ module-1 ] ) {
      case 0:
        message << "ERROR requested module " << module << " not installed";
        logwrite(function, message.str());
        return ERROR;
      case 3:  // LVBias
      case 5:  // Heater
      case 7:  // HS
      case 9:  // LVXBias
      case 10: // LVDS
      case 11: // HeaterX
        break;
      default:
        message << "ERROR requested module " << module << " does not contain a VCPU";
        logwrite(function, message.str());
        return ERROR;
    }

    // check that register number is valid
    //
    if ( reg < 0 || reg > 15 ) {
      message << "ERROR requested register " << reg << " outside range {0:15}";
      logwrite(function, message.str());
      return ERROR;
    }

    // check that value is within range
    //
    if ( value < 0 || value > 65535 ) {
      message << "ERROR requested value " << value << " outside range {0:65535}";
      logwrite(function, message.str());
      return ERROR;
    }

    std::ostringstream inreg_key;
    bool changed = false;
    inreg_key << "MOD" << module << "/VCPU_INREG" << reg;
    long error = this->write_config_key( inreg_key.str().c_str(), value, changed );

    if (error==NO_ERROR) {
      std::ostringstream applystr;
      applystr << "APPLYDIO"
               << std::setfill('0')
               << std::setw(2)
               << std::hex
               << std::uppercase
               << (module-1);
      error = this->send_cmd(applystr.str());
    }
    return error;
  }
  /***** Camera::ArchonController::set_vcpu_inreg *****************************/


  /***** Camera::ArchonController::heater *************************************/
  /**
   * @brief      heater control: set/get enable, target, PID, ramp, ilim, input
   * @param[in]  args       see forms below
   * @param[out] retstring  space-delimited value(s) read back
   * @return     ERROR | NO_ERROR
   *
   * Valid forms (heater A or B on the given module):
   *   <module> <A|B>                      get enable + target
   *   <module> <A|B> <on|off> [target]    set enable (and optionally target)
   *   <module> <A|B> <target>             set target
   *   <module> <A|B> PID [<p> <i> <d>]    get/set PID parameters
   *   <module> <A|B> RAMP [<on|off> [rate]] get/set ramp and ramprate
   *   <module> <A|B> ILIM [value]         get/set current limit
   *   <module> <A|B> INPUT [A|B|C]        get/set input sensor (C: HeaterX only)
   *
   * A single command can touch several configuration keys, so the keys to read
   * or write are collected into heaterconfig (and, for writes, the matching
   * values into heatervalue) before being applied and read back together.
   *
   */
  long ArchonController::heater(std::string args, std::string &retstring) {
    const std::string function("Camera::ArchonController::heater");
    std::ostringstream message;

    // RAMP (and therefore heater) requires a minimum backplane version
    //
    int ret = compare_versions( this->backplaneversion, REV_RAMP );
    if ( ret < 0 ) {
      if ( ret == -999 ) {
        message << "ERROR comparing backplane version " << this->backplaneversion << " to " << REV_RAMP;
      }
      else {
        message << "ERROR requires backplane version " << REV_RAMP << " or newer. ("
                << this->backplaneversion << " detected)";
      }
      logwrite(function, message.str());
      return ERROR;
    }

    std::transform( args.begin(), args.end(), args.begin(), ::toupper );  // make uppercase

    std::vector<std::string> tokens;
    Tokenize(args, tokens, " ");

    // At minimum there must be two tokens, <module> <A|B>
    //
    if ( tokens.size() < 2 ) {
      logwrite(function, "ERROR expected at least two arguments: <module> <A|B>");
      return ERROR;
    }

    // module and heaterid are common to every form
    //
    int module;
    std::string heaterid;  //!< A | B
    try {
      module   = std::stoi( tokens.at(0) );
      heaterid = tokens.at(1);
      if ( heaterid != "A" && heaterid != "B" ) {
        logwrite(function, "ERROR invalid heater "+heaterid+": expected <module> <A|B>");
        return ERROR;
      }
    }
    catch ( std::invalid_argument & ) {
      logwrite(function, "ERROR converting heater <module> "+tokens.at(0)+" to integer");
      return ERROR;
    }
    catch ( std::out_of_range & ) {
      logwrite(function, "ERROR heater <module> "+tokens.at(0)+" outside integer range");
      return ERROR;
    }

    // check that the requested module is valid
    //
    if ( module < 1 || module > static_cast<int>(this->modtype.size()) ) {
      logwrite(function, "ERROR invalid module '"+std::to_string(module)+"'");
      return ERROR;
    }
    switch ( this->modtype[ module-1 ] ) {
      case MODTYPE_NONE:
        logwrite(function, "ERROR module "+std::to_string(module)+" not installed");
        return ERROR;
      case MODTYPE_HEATER:
      case MODTYPE_HEATERX:
        break;
      default:
        logwrite(function, "ERROR module "+std::to_string(module)+" not a heater board");
        return ERROR;
    }

    // heater target min/max depends on backplane version
    //
    float heater_target_min, heater_target_max;
    ret = compare_versions( this->backplaneversion, REV_HEATERTARGET );
    if ( ret == -999 ) {
      message << "ERROR comparing backplane version " << this->backplaneversion << " to " << REV_HEATERTARGET;
      logwrite(function, message.str());
      return ERROR;
    }
    else if ( ret == -1 ) {
      heater_target_min = -150.0;
      heater_target_max =   50.0;
    }
    else {
      heater_target_min = -250.0;
      heater_target_max =   50.0;
    }

    // .cfg overrides take precedence over the version-based defaults,
    // but must still fall within the range the module actually supports
    //
    if ( this->heater_target_min_cfg ) {
      if ( *this->heater_target_min_cfg < heater_target_min || *this->heater_target_min_cfg > heater_target_max ) {
        message << "ERROR configured heater_target_min " << *this->heater_target_min_cfg
                << " outside module range {" << heater_target_min << ":" << heater_target_max << "}";
        logwrite(function, message.str());
        return ERROR;
      }
      heater_target_min = *this->heater_target_min_cfg;
    }
    if ( this->heater_target_max_cfg ) {
      if ( *this->heater_target_max_cfg < heater_target_min || *this->heater_target_max_cfg > heater_target_max ) {
        message << "ERROR configured heater_target_max " << *this->heater_target_max_cfg
                << " outside module range {" << heater_target_min << ":" << heater_target_max << "}";
        logwrite(function, message.str());
        return ERROR;
      }
      heater_target_max = *this->heater_target_max_cfg;
    }

    std::vector<std::string> heaterconfig;  //!< configuration keys to read or write
    std::vector<std::string> heatervalue;   //!< values for the keys being written
    bool readonly=false;
    std::ostringstream ss;
    const std::string base = "MOD"+std::to_string(module)+"/HEATER"+heaterid;

    // 2 tokens: <module> <A|B>  -> read ENABLE, TARGET
    //
    if ( tokens.size() == 2 ) {
      readonly = true;
      heaterconfig.push_back( base+"ENABLE" );
      heaterconfig.push_back( base+"TARGET" );
    }
    // 3 tokens: <module> <A|B> < ON | OFF | PID | RAMP | ILIM | INPUT | target >
    //
    else if ( tokens.size() == 3 ) {
      if ( tokens[2] == "ON" ) {
        heaterconfig.push_back( base+"ENABLE" ); heatervalue.emplace_back("1");
      }
      else if ( tokens[2] == "OFF" ) {
        heaterconfig.push_back( base+"ENABLE" ); heatervalue.emplace_back("0");
      }
      else if ( tokens[2] == "RAMP" ) {
        readonly = true;
        heaterconfig.push_back( base+"RAMP" );
        heaterconfig.push_back( base+"RAMPRATE" );
      }
      else if ( tokens[2] == "PID" ) {
        readonly = true;
        heaterconfig.push_back( base+"P" );
        heaterconfig.push_back( base+"I" );
        heaterconfig.push_back( base+"D" );
      }
      else if ( tokens[2] == "ILIM" ) {
        readonly = true;
        heaterconfig.push_back( base+"IL" );
      }
      else if ( tokens[2] == "INPUT" ) {
        readonly = true;
        heaterconfig.push_back( base+"SENSOR" );
      }
      else {  // bare <target>
        float target;
        try {
          target = std::stof( tokens[2] );
          if ( target < heater_target_min || target > heater_target_max ) {
            message << "ERROR requested heater target " << target << " outside range {"
                    << heater_target_min << ":" << heater_target_max << "}";
            logwrite(function, message.str());
            return ERROR;
          }
        }
        catch ( std::invalid_argument & ) {
          logwrite(function, "ERROR converting heater <target> "+tokens[2]+" to float");
          return ERROR;
        }
        catch ( std::out_of_range & ) {
          logwrite(function, "ERROR heater <target> "+tokens[2]+" outside range of float");
          return ERROR;
        }
        heaterconfig.push_back( base+"TARGET" ); heatervalue.push_back( tokens[2] );
      }
    }
    // 4 tokens: ON <target> | RAMP <on|off|rate> | ILIM <value> | INPUT <A|B|C>
    //
    else if ( tokens.size() == 4 ) {
      if ( tokens[2] == "ON" ) {       // ON <target>
        float target;
        try {
          target = std::stof( tokens[3] );
          if ( target < heater_target_min || target > heater_target_max ) {
            message << "ERROR requested heater target " << target << " outside range {"
                    << heater_target_min << ":" << heater_target_max << "}";
            logwrite(function, message.str());
            return ERROR;
          }
        }
        catch ( std::invalid_argument & ) {
          logwrite(function, "ERROR converting heater <target> "+tokens[3]+" to float");
          return ERROR;
        }
        catch ( std::out_of_range & ) {
          logwrite(function, "ERROR heater <target> "+tokens[3]+" outside range of float");
          return ERROR;
        }
        heaterconfig.push_back( base+"ENABLE" ); heatervalue.emplace_back("1");
        heaterconfig.push_back( base+"TARGET" ); heatervalue.push_back( tokens[3] );
      }
      else if ( tokens[2] == "RAMP" ) {     // RAMP <on|off|rate>
        if ( tokens[3] == "ON" || tokens[3] == "OFF" ) {
          heaterconfig.push_back( base+"RAMP" );
          heatervalue.emplace_back( tokens[3] == "ON" ? "1" : "0" );
        }
        else {                              // RAMP <ramprate>
          int ramprate;
          try {
            ramprate = std::stoi( tokens[3] );
            if ( ramprate < 1 || ramprate > 32767 ) {
              logwrite(function, "ERROR heater ramprate "+std::to_string(ramprate)+" outside range {1:32767}");
              return ERROR;
            }
          }
          catch ( std::invalid_argument & ) {
            logwrite(function, "ERROR converting RAMP <ramprate> "+tokens[3]+" to integer");
            return ERROR;
          }
          catch ( std::out_of_range & ) {
            logwrite(function, "ERROR RAMP <ramprate> "+tokens[3]+" outside range of integer");
            return ERROR;
          }
          heaterconfig.push_back( base+"RAMPRATE" ); heatervalue.push_back( tokens[3] );
        }
      }
      else if ( tokens[2] == "ILIM" ) {     // ILIM <value>
        int il_value;
        try {
          il_value = std::stoi( tokens[3] );
          if ( il_value < 0 || il_value > 10000 ) {
            logwrite(function, "ERROR heater ilim "+std::to_string(il_value)+" outside range {0:10000}");
            return ERROR;
          }
        }
        catch ( std::invalid_argument & ) {
          logwrite(function, "ERROR converting ILIM <value> "+tokens[3]+" to integer");
          return ERROR;
        }
        catch ( std::out_of_range & ) {
          logwrite(function, "ERROR ILIM <value> "+tokens[3]+" outside range of integer");
          return ERROR;
        }
        heaterconfig.push_back( base+"IL" ); heatervalue.push_back( tokens[3] );
      }
      else if ( tokens[2] == "INPUT" ) {    // INPUT <A|B|C>
        std::string sensorid;
        if ( tokens[3] == "A" )      sensorid = "0";
        else if ( tokens[3] == "B" ) sensorid = "1";
        else if ( tokens[3] == "C" ) {
          sensorid = "2";
          if ( this->modtype[ module-1 ] != MODTYPE_HEATERX ) {
            logwrite(function, "ERROR sensor C not supported on module "+std::to_string(module)+": HeaterX module required");
            return ERROR;
          }
        }
        else {
          logwrite(function, "ERROR invalid sensor "+tokens[3]+": expected <module> <A|B> INPUT <A|B|C>");
          return ERROR;
        }
        heaterconfig.push_back( base+"SENSOR" ); heatervalue.push_back( sensorid );
      }
      else {
        logwrite(function, "ERROR expected ON | RAMP | ILIM | INPUT for 3rd argument but got "+tokens[2]);
        return ERROR;
      }
    }
    // 5 tokens: <module> <A|B> RAMP ON <ramprate>
    //
    else if ( tokens.size() == 5 ) {
      if ( tokens[2] != "RAMP" || tokens[3] != "ON" ) {
        logwrite(function, "ERROR expected RAMP ON <ramprate> but got "+tokens[2]+" "+tokens[3]+" "+tokens[4]);
        return ERROR;
      }
      int ramprate;
      try {
        ramprate = std::stoi( tokens[4] );
        if ( ramprate < 1 || ramprate > 32767 ) {
          logwrite(function, "ERROR heater ramprate "+std::to_string(ramprate)+" outside range {1:32767}");
          return ERROR;
        }
      }
      catch ( std::invalid_argument & ) {
        logwrite(function, "ERROR expected RAMP ON <ramprate> but unable to convert <ramprate> "+tokens[4]+" to integer");
        return ERROR;
      }
      catch ( std::out_of_range & ) {
        logwrite(function, "ERROR expected RAMP ON <ramprate> but <ramprate> "+tokens[4]+" outside range of integer");
        return ERROR;
      }
      heaterconfig.push_back( base+"RAMP" );     heatervalue.emplace_back("1");
      heaterconfig.push_back( base+"RAMPRATE" ); heatervalue.push_back( tokens[4] );
    }
    // 6 tokens: <module> <A|B> PID <p> <i> <d>
    //
    else if ( tokens.size() == 6 ) {
      if ( tokens[2] != "PID" ) {
        logwrite(function, "ERROR expected PID <p> <i> <d> but got "+tokens[2]+" "+tokens[3]+" "+tokens[4]+" "+tokens[5]);
        return ERROR;
      }

      // fractional PID requires a minimum backplane version; older backplanes
      // need the values rounded to integers
      //
      bool fractionalpid_ok;
      ret = compare_versions( this->backplaneversion, REV_FRACTIONALPID );
      if ( ret == -999 ) {
        message << "ERROR comparing backplane version " << this->backplaneversion << " to " << REV_FRACTIONALPID;
        logwrite(function, message.str());
        return ERROR;
      }
      fractionalpid_ok = ( ret != -1 );

      try {
        if ( !fractionalpid_ok &&
             ( tokens[3].find('.') != std::string::npos ||
               tokens[4].find('.') != std::string::npos ||
               tokens[5].find('.') != std::string::npos ) ) {
          fesetround(FE_TONEAREST);  // round halfway cases away from zero
          tokens[3] = std::to_string( std::lrint( std::stof( tokens[3] ) ) );
          tokens[4] = std::to_string( std::lrint( std::stof( tokens[4] ) ) );
          tokens[5] = std::to_string( std::lrint( std::stof( tokens[5] ) ) );
          logwrite(function, "NOTICE fractional heater PID requires backplane version "+REV_FRACTIONALPID+
                             " or newer ("+this->backplaneversion+" detected); PIDs rounded to "+
                             tokens[3]+" "+tokens[4]+" "+tokens[5]);
        }
        float pid_p = std::stof( tokens[3] );
        float pid_i = std::stof( tokens[4] );
        float pid_d = std::stof( tokens[5] );
        if ( pid_p < 0 || pid_p > 10000 || pid_i < 0 || pid_i > 10000 || pid_d < 0 || pid_d > 10000 ) {
          logwrite(function, "ERROR one or more heater PID values outside range {0:10000}");
          return ERROR;
        }
      }
      catch ( std::invalid_argument & ) {
        logwrite(function, "ERROR converting one or more heater PID values to numbers: "+tokens[3]+" "+tokens[4]+" "+tokens[5]);
        return ERROR;
      }
      catch ( std::out_of_range & ) {
        logwrite(function, "ERROR one or more heater PID values outside range: "+tokens[3]+" "+tokens[4]+" "+tokens[5]);
        return ERROR;
      }
      heaterconfig.push_back( base+"P" ); heatervalue.push_back( tokens[3] );
      heaterconfig.push_back( base+"I" ); heatervalue.push_back( tokens[4] );
      heaterconfig.push_back( base+"D" ); heatervalue.push_back( tokens[5] );
    }
    else {
      logwrite(function, "ERROR received "+std::to_string(tokens.size())+" arguments but expected 2, 3, 4, 5, or 6");
      return ERROR;
    }

    long error = NO_ERROR;

    if ( ! readonly ) {
      // heaterconfig and heatervalue must stay in lock-step
      //
      if ( heaterconfig.size() != heatervalue.size() ) {
        logwrite(function, "ERROR BUG DETECTED: heaterconfig/heatervalue size mismatch");
        return ERROR;
      }

      // write each configuration line, counting failures
      //
      size_t error_count = 0;
      for ( size_t i=0; i < heaterconfig.size(); ++i ) {
        bool changed = false;
        error = this->write_config_key( heaterconfig[i].c_str(), heatervalue[i].c_str(), changed );
        if ( error != NO_ERROR ) {
          logwrite(function, "ERROR writing configuration "+heaterconfig[i]+"="+heatervalue[i]);
          ++error_count;
        }
        else if ( !changed ) {
          logwrite(function, "heater configuration "+heaterconfig[i]+"="+heatervalue[i]+" unchanged");
        }
        else {
          logwrite(function, "updated heater configuration "+heaterconfig[i]+"="+heatervalue[i]);
        }
      }

      // apply the module unless every write failed
      //
      if ( error_count == heaterconfig.size() ) {
        return ERROR;
      }
      if ( this->send_cmd( make_applymod_command(module) ) != NO_ERROR ) {
        logwrite(function, "ERROR applying heater configuration");
        return ERROR;
      }
    }

    // read back each key, concatenating the values into one space-delimited string
    //
    std::ostringstream retss;
    for ( const auto &key : heaterconfig ) {
      std::string value;
      try {
        this->get_configmap_value( key, value );
      }
      catch ( const std::exception &e ) {
        logwrite(function, "ERROR reading heater configuration "+key+": "+e.what());
        return ERROR;
      }

      // ENABLE/RAMP store 0|1 -> present as OFF|ON; SENSOR stores 0|1|2 -> A|B|C
      //
      if ( (key.size() >= 6 && key.substr( key.size()-6 ) == "ENABLE") ||
           (key.size() >= 4 && key.substr( key.size()-4 ) == "RAMP") ) {
        if ( value == "0" )      value = "OFF";
        else if ( value == "1" ) value = "ON";
        else {
          logwrite(function, "ERROR bad value "+value+" from configuration, expected 0 or 1");
          return ERROR;
        }
      }
      else if ( key.size() >= 6 && key.substr( key.size()-6 ) == "SENSOR" ) {
        if ( value == "0" )      value = "A";
        else if ( value == "1" ) value = "B";
        else if ( value == "2" ) value = "C";
        else {
          logwrite(function, "ERROR bad value "+value+" from configuration, expected 0, 1, or 2");
          return ERROR;
        }
      }
      retss << value << " ";
      logwrite(function, key+"="+value);
    }
    retstring = retss.str();

    return NO_ERROR;
  }
  /***** Camera::ArchonController::heater *************************************/


  /***** Camera::ArchonController::sensor *************************************/
  /**
   * @brief      set or get temperature sensor excitation current and averaging
   * @param[in]  args       <module> <A|B|C> [ <current> | AVG [ <N> ] ]
   * @param[out] retstring  current value (or averaging count) read back
   * @return     ERROR | NO_ERROR
   *
   * <current> is the RTD excitation current in nano-amps. The AVG form sets or
   * gets the digital averaging count N (a power of two, 1..256). Sensor C is
   * supported only on HeaterX (modtype 11) boards.
   *
   */
  long ArchonController::sensor(std::string args, std::string &retstring) {
    const std::string function("Camera::ArchonController::sensor");
    std::ostringstream message;

    // requires a minimum backplane version
    //
    int ret = compare_versions( this->backplaneversion, REV_SENSORCURRENT );
    if ( ret < 0 ) {
      if ( ret == -999 ) {
        message << "ERROR comparing backplane version " << this->backplaneversion << " to " << REV_SENSORCURRENT;
      }
      else {
        message << "ERROR requires backplane version " << REV_SENSORCURRENT << " or newer. ("
                << this->backplaneversion << " detected)";
      }
      logwrite(function, message.str());
      return ERROR;
    }

    std::transform( args.begin(), args.end(), args.begin(), ::toupper );  // make uppercase

    std::vector<std::string> tokens;
    Tokenize( args, tokens, " " );

    // At minimum there must be two tokens, <module> <sensorid>
    //
    if ( tokens.size() < 2 ) {
      logwrite(function, "ERROR expected at least two arguments: <module> <A|B|C>");
      return ERROR;
    }

    // Get the module and sensorid
    //
    int module;
    std::string sensorid;  //!< A | B | C
    try {
      module   = std::stoi( tokens.at(0) );
      sensorid = tokens.at(1);

      if ( sensorid != "A" && sensorid != "B" && sensorid != "C" ) {
        message << "ERROR invalid sensor " << sensorid << ": expected <module> <A|B|C> [ <current> | AVG [ <N> ] ]";
        logwrite(function, message.str());
        return ERROR;
      }
    }
    catch ( std::invalid_argument & ) {
      message << "ERROR parsing \"" << args << "\": expected <module> <A|B|C> [ <current> | AVG [ <N> ] ]";
      logwrite(function, message.str());
      return ERROR;
    }
    catch ( std::out_of_range & ) {
      message << "ERROR argument outside range in \"" << args << "\"";
      logwrite(function, message.str());
      return ERROR;
    }

    // check that the requested module is valid
    //
    if ( module < 1 || module > static_cast<int>(this->modtype.size()) ) {
      logwrite(function, "ERROR invalid module '"+std::to_string(module)+"'");
      return ERROR;
    }
    switch ( this->modtype[ module-1 ] ) {
      case MODTYPE_NONE:
        logwrite(function, "ERROR module "+std::to_string(module)+" not installed");
        return ERROR;
      case MODTYPE_HEATER:
      case MODTYPE_HEATERX:
        break;
      default:
        logwrite(function, "ERROR module "+std::to_string(module)+" is not a heater board");
        return ERROR;
    }

    // sensor C is supported only on HeaterX cards
    //
    if ( sensorid == "C" && this->modtype[ module-1 ] != MODTYPE_HEATERX ) {
      logwrite(function, "ERROR sensor C not supported on module "+std::to_string(module)+": HeaterX module required");
      return ERROR;
    }

    bool readonly=true;              //!< true reads, false writes
    std::ostringstream sensorconfig; //!< configuration key to read or write
    std::string sensorvalue;         //!< value to write

    // 2 tokens reads the current,
    //   <module> <A|B|C>
    //
    if ( tokens.size() == 2 ) {
      sensorconfig << "MOD" << module << "/SENSOR" << sensorid << "CURRENT";
    }
    // 3 tokens either writes the current or reads the average,
    //   <module> <A|B|C> <current> | AVG
    //
    else if ( tokens.size() == 3 ) {
      if ( tokens[2] == "AVG" ) {
        sensorconfig << "MOD" << module << "/SENSOR" << sensorid << "FILTER";
      }
      else {
        int current_val=-1;
        try {
          current_val = std::stoi( tokens[2] );
        }
        catch ( std::invalid_argument & ) {
          logwrite(function, "ERROR parsing \""+args+"\": expected \"AVG\" or integer for arg 3");
          return ERROR;
        }
        catch ( std::out_of_range & ) {
          logwrite(function, "ERROR parsing \""+args+"\": arg 3 outside integer range");
          return ERROR;
        }
        if ( current_val < 0 || current_val > 1600000 ) {
          logwrite(function, "ERROR requested current "+std::to_string(current_val)+" outside range {0:1600000}");
          return ERROR;
        }
        readonly = false;
        sensorconfig << "MOD" << module << "/SENSOR" << sensorid << "CURRENT";
        sensorvalue = tokens[2];
      }
    }
    // 4 tokens writes the average,
    //   <module> <A|B|C> AVG <N>
    //
    else if ( tokens.size() == 4 ) {
      if ( tokens[2] != "AVG" ) {
        logwrite(function, "ERROR invalid syntax \""+tokens[2]+"\": expected <module> <A|B|C> AVG <N>");
        return ERROR;
      }
      int filter_val=-1;
      try {
        filter_val = std::stoi( tokens[3] );
      }
      catch ( std::invalid_argument & ) {
        logwrite(function, "ERROR parsing \""+args+"\": expected integer for arg 4");
        return ERROR;
      }
      catch ( std::out_of_range & ) {
        logwrite(function, "ERROR parsing \""+args+"\": arg 4 outside integer range");
        return ERROR;
      }
      readonly = false;
      sensorconfig << "MOD" << module << "/SENSOR" << sensorid << "FILTER";

      // the configuration stores an index into the power-of-two averaging counts
      //
      switch ( filter_val ) {
        case   1: sensorvalue = "0"; break;
        case   2: sensorvalue = "1"; break;
        case   4: sensorvalue = "2"; break;
        case   8: sensorvalue = "3"; break;
        case  16: sensorvalue = "4"; break;
        case  32: sensorvalue = "5"; break;
        case  64: sensorvalue = "6"; break;
        case 128: sensorvalue = "7"; break;
        case 256: sensorvalue = "8"; break;
        default:
          logwrite(function, "ERROR requested average "+std::to_string(filter_val)+" outside range {1,2,4,8,16,32,64,128,256}");
          return ERROR;
      }
    }
    else {
      logwrite(function, "ERROR received "+std::to_string(tokens.size())+" arguments but expected 2, 3, or 4");
      return ERROR;
    }

    const std::string sensorkey = sensorconfig.str();
    long error = NO_ERROR;

    if ( ! readonly ) {
      // write the config line, then apply it to the module
      //
      bool changed = false;
      error = this->write_config_key( sensorkey.c_str(), sensorvalue.c_str(), changed );
      if ( error == NO_ERROR ) error = this->send_cmd( make_applymod_command(module) );

      if ( error != NO_ERROR ) {
        message << "ERROR writing sensor configuration: " << sensorkey << "=" << sensorvalue;
      }
      else if ( !changed ) {
        message << "sensor configuration: " << sensorkey << "=" << sensorvalue << " unchanged";
      }
      else {
        message << "updated sensor configuration: " << sensorkey << "=" << sensorvalue;
      }
      logwrite(function, message.str());
      if ( error != NO_ERROR ) return error;
    }

    // read back the configuration line
    //
    std::string value;
    try {
      this->get_configmap_value( sensorkey, value );
    }
    catch ( const std::exception &e ) {
      logwrite(function, "ERROR reading sensor configuration "+sensorkey+": "+e.what());
      return ERROR;
    }
    retstring = value;

    // a FILTER key holds an index, so map it back to the human averaging count
    //
    if ( sensorkey.size() >= 6 && sensorkey.substr( sensorkey.size()-6 ) == "FILTER" ) {
      const std::array<std::string,9> filter = { "1", "2", "4", "8", "16", "32", "64", "128", "256" };
      int findex=0;
      try {
        findex = std::stoi( value );
        retstring = filter.at( findex );
      }
      catch ( const std::exception & ) {
        logwrite(function, "ERROR bad filter index \""+value+"\" read back from configuration");
        return ERROR;
      }
    }

    message.str(""); message << sensorkey << "=" << value << " (" << retstring << ")";
    logwrite(function, message.str());

    return NO_ERROR;
  }
  /***** Camera::ArchonController::sensor *************************************/


  /***** Camera::ArchonExposureTime::split ************************************/
  /**
   * @brief      split the exposure time into sec+msec
   * @details    Exposure time is represented as double precision seconds
   *             but the Archon needs whole number seconds and/or milliseconds.
   *             Archon parameters are limited to 20-bits. When it fits,
   *             assign the exposure time to msec only, otherwise overflow
   *             into sec.
   *             This is only a tool and does not set any class variables.
   * @param[in]  value  double precision seconds
   * @return     pair{sec,msec}
   * @throws     std::runtime_error
   */
  std::pair<uint32_t,uint32_t> ArchonExposureTime::split(double value) {
    if (std::isnan(value)) throw std::runtime_error("value not a number");
    if (value < 0) throw std::runtime_error("value can't be negative");

    uint32_t totmsec;  // total exposure time in msec
    uint32_t sec;      // whole number of seconds
    uint32_t msec;     // whole number of msec

    // total exposure time in msec
    totmsec = static_cast<uint32_t>(std::round(value*1000.0));

    // if it fits in 20 bits then assign it all to msec
    if (totmsec <= 0xFFFFF) {
      sec  = 0;
      msec = totmsec;
    }
    else
    // otherwise assign it to seconds
    if (totmsec/1000 <= 0xFFFFF) {
      sec  = totmsec / 1000;
      msec = totmsec % 1000;
    }
    else throw std::runtime_error("value exceeds 2^20 sec");

    // return the pair
    return {sec,msec};
  }
  /***** Camera::ArchonExposureTime::split ************************************/


  /***** Camera::ArchonExposureTime::set **************************************/
  /**
   * @brief      set the exposure time
   * @details    This uses the class split() tool and sets class variables.
   * @param[in]  value  double precision seconds
   * @throws     std::runtime_error
   */
  void ArchonExposureTime::set(double value) {
    try {
      auto [sec,msec]   = split(value);
      this->sec_part    = sec;
      this->msec_part   = msec;
      this->exptime_sec = sec + msec/1000.0;  // store value rounded to nearest msec
    }
    catch (const std::exception &e) { throw; }
  }
  /***** Camera::ArchonExposureTime::set **************************************/


  /***** Camera::ArchonExposureTime::get_pair *********************************/
  /**
   * @brief      return the sec,msec parts as a pair
   * @return     sec,msec
   */
  std::pair<uint32_t,uint32_t> ArchonExposureTime::get_pair() const {
    return {this->sec_part, this->msec_part};
  }
  /***** Camera::ArchonExposureTime::get_pair *********************************/

}
