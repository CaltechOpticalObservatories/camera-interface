#include "gtest/gtest.h"
#include "../camerad/archon_config_keys.h"

using Camera::ArchonConfigKeys::apply_command;
using Camera::ArchonConfigKeys::defined_name;
using Camera::ArchonConfigKeys::parameter_name;
using Camera::ArchonConfigKeys::uses_name;

TEST(ArchonConfigKeysTest, ModuleKeysApplyTheirModule) {
  EXPECT_EQ(apply_command("MOD9/LVHC_V1", "3.3"), "APPLYMOD08");
  EXPECT_EQ(apply_command("MOD11/CLAMP1", "0"), "APPLYMOD0A");
}

TEST(ArchonConfigKeysTest, DioAndVcpuKeysApplyDio) {
  EXPECT_EQ(apply_command("MOD3/DIO_SOURCE1", "1"), "APPLYDIO02");
  EXPECT_EQ(apply_command("MOD3/VCPU_INREG0", "1"), "APPLYDIO02");
}

TEST(ArchonConfigKeysTest, CdsKeysApplyCds) {
  for (const auto *key : {"LINECOUNT", "PIXELCOUNT", "SAMPLEMODE", "TAPLINE3", "RAWSEL", "SHD2"}) {
    EXPECT_EQ(apply_command(key, "1"), "APPLYCDS") << key;
  }
}

TEST(ArchonConfigKeysTest, TimingKeysLoadTiming) {
  for (const auto *key : {"LINES", "LINE12", "STATES", "STATE3/NAME", "STATE3/MOD2", "PARAMETERS"}) {
    EXPECT_EQ(apply_command(key, "x"), "LOADTIMING") << key;
  }
}

TEST(ArchonConfigKeysTest, ParameterLoadsByName) {
  EXPECT_EQ(apply_command("PARAMETER4", "Exptime=100"), "LOADPARAM Exptime");
  EXPECT_THROW(apply_command("PARAMETER4", "100"), std::runtime_error);
}

TEST(ArchonConfigKeysTest, SystemKeysApplySystem) {
  EXPECT_EQ(apply_command("TRIGOUTFORCE", "1"), "APPLYSYSTEM");
}

TEST(ArchonConfigKeysTest, KeysNeedingFullApplyAreRefused) {
  for (const auto *key : {"IP", "PORT", "BIGBUF", "CONSTANT2", "CONSTANTS", "BACKPLANE_TYPE", "LINESX"}) {
    EXPECT_THROW(apply_command(key, "1"), std::runtime_error) << key;
  }
}

TEST(ArchonConfigKeysTest, DefinedNameReadsParameterAndConstant) {
  EXPECT_EQ(defined_name("CONSTANT3", "VCLK_HI=4.5"), "VCLK_HI");
  EXPECT_EQ(parameter_name("Exptime=100"), "Exptime");
  EXPECT_THROW(defined_name("CONSTANT3", "4.5"), std::runtime_error);
}

TEST(ArchonConfigKeysTest, UsesNameMatchesWholeIdentifiers) {
  EXPECT_TRUE(uses_name("VCLK_HI", "VCLK_HI"));
  EXPECT_TRUE(uses_name("VCLK_HI,1,0,-2.0,0,0", "VCLK_HI"));
  EXPECT_TRUE(uses_name("Idle; CALL Sub(NLOOP)", "NLOOP"));
  EXPECT_FALSE(uses_name("VCLK_HIGH", "VCLK_HI"));
  EXPECT_FALSE(uses_name("XVCLK_HI", "VCLK_HI"));
  EXPECT_FALSE(uses_name("4.5", ""));
}
