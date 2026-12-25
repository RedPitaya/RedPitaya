/**
 * @brief e3_i2c_controller against the source code of the module's firmware 1.2.
 *
 * firmware/QSPI_eMMC_code_v1r2.ino is an unchanged copy of the released sketch, it runs on a
 * simulated Arduino core. For a new firmware replace the copy: a difference between the protocol
 * and the tool then fails here, without a module.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "Wire.h"
#include "e3_i2c_cli.h"

namespace fw {
// The Arduino builder declares the functions of a sketch by itself
void LED_on(int);
void LED_off(int);
void I2C_check_state(uint8_t);
#include "firmware/QSPI_eMMC_code_v1r2.ino"
}  // namespace fw

namespace {

constexpr int PIN_BUTTON = PA1, PIN_CONNECTOR = PA0, PIN_KICK = PA4, PIN_POR = PA6, PIN_PWR = PB1;

struct Result {
    int code;
    std::string out;
    std::string err;
};

class Firmware : public testing::Test, public E3Io {
   protected:
    bool linuxRuns = true;

    void SetUp() override {
        static bool started = false;
        simPins[PIN_BUTTON] = simPins[PIN_CONNECTOR] = HIGH;
        if (!started)
            fw::setup();
        started = true;
        spin(100);
        // The button held for 4 s forces the power off, that also brings the watchdog back
        if (fw::RP_PWR_state != fw::PWR_OFF)
            button(4500);
        linuxRuns = true;
        ASSERT_EQ(fw::RP_PWR_state, fw::PWR_OFF);
    }

    bool write(const E3Frame& f) override {
        fw::Wire0.rx.assign(f.begin(), f.end());
        fw::Wire0.received(static_cast<int>(f.size()));
        return true;
    }

    bool read(E3Frame& f) override {
        fw::Wire0.requested();
        if (fw::Wire0.tx.size() != f.size())
            return false;
        std::copy(fw::Wire0.tx.begin(), fw::Wire0.tx.end(), f.begin());
        return true;
    }

    // Red Pitaya kicks the watchdog while Linux runs, its supply follows the PWR_ON pin (low = on)
    void spin(unsigned long ms) {
        for (; ms > 0; ms--) {
            simMillis++;
            if (linuxRuns && simMillis % 250 == 0)
                simPins[PIN_KICK] ^= 1;
            simPins[PIN_POR] = simPins[PIN_PWR] == LOW;
            fw::loop();
        }
    }

    void button(unsigned long ms) {
        simPins[PIN_BUTTON] = LOW;
        spin(ms);
        simPins[PIN_BUTTON] = HIGH;
        spin(100);
    }

    void boot() {
        button(700);
        ASSERT_EQ(fw::RP_PWR_state, fw::PWR_UP);
        spin(31000);
        ASSERT_EQ(fw::RP_PWR_state, fw::PWR_ON);
    }

    Result run(const std::vector<std::string>& args) {
        char *o = nullptr, *e = nullptr;
        size_t on = 0, en = 0;
        FILE* fo = open_memstream(&o, &on);
        FILE* fe = open_memstream(&e, &en);
        Result r{e3Cli(args, *this, fo, fe), "", ""};
        fclose(fo);
        fclose(fe);
        r.out.assign(o, on);
        r.err.assign(e, en);
        free(o);
        free(e);
        return r;
    }
};

}  // namespace

TEST_F(Firmware, VersionsInEveryState) {
    for (int state = PWR_OFF; state <= PWR_FAIL; state++) {
        fw::RP_PWR_state = static_cast<fw::RP_State>(state);
        const auto version = run({"-wde", "FW_VER"});
        EXPECT_EQ(version.code, 0) << state;
        EXPECT_EQ(version.out, "1.2\n") << state;
        EXPECT_EQ(run({"-wde", "HW_VER"}).code, 0) << state;
    }
    fw::RP_PWR_state = fw::PWR_OFF;
}

TEST_F(Firmware, StateNamesAreTheSame) {
    for (int state = PWR_OFF; state <= PWR_FAIL; state++)
        EXPECT_EQ(e3StateName(static_cast<uint8_t>(state)), fw::state_name(static_cast<uint8_t>(state)));
}

TEST_F(Firmware, StatusFollowsTheBoot) {
    boot();
    const auto r = run({"-r", "-v"});
    EXPECT_EQ(r.code, 0);
    EXPECT_NE((r.out + r.err).find("PWR_ON"), std::string::npos) << r.out << r.err;
}

TEST_F(Firmware, AnswersToEveryCommand) {
    boot();
    EXPECT_EQ(run({"-wde", "PWR_OFF"}).code, E3_NOK);
    EXPECT_EQ(run({"-wde", "0x05"}).code, E3_NOK);
    EXPECT_EQ(run({"-wde", "0x06"}).code, E3_NOK);
    EXPECT_EQ(run({"-wde", "0x07"}).code, E3_ERR);
    EXPECT_EQ(run({"-wde", "0xFB"}).code, E3_ERR);
    spin(100);
    EXPECT_EQ(fw::RP_PWR_state, fw::PWR_ON);
}

TEST_F(Firmware, TogglesChangeTheModuleAndNotTheState) {
    boot();
    EXPECT_EQ(run({"-wde", "WDT"}).code, E3_OK);
    EXPECT_TRUE(fw::wdt_disable);
    EXPECT_EQ(run({"-wde", "WDT"}).code, E3_OK);
    EXPECT_FALSE(fw::wdt_disable);
    const bool verbose = fw::verb_out;
    EXPECT_EQ(run({"-wde", "VERB"}).code, E3_OK);
    EXPECT_NE(fw::verb_out, verbose);
    EXPECT_EQ(run({"-wde", "VERB"}).code, E3_OK);
    EXPECT_EQ(fw::verb_out, verbose);
    spin(100);
    EXPECT_EQ(fw::RP_PWR_state, fw::PWR_ON);
}

TEST_F(Firmware, PowerCommandsAreRefusedWhileOff) {
    for (const char* cmd : {"PWR_UP", "PWR_ON", "PWR_DWN", "PWR_DWN_RST"})
        EXPECT_EQ(run({"-wde", cmd}).code, E3_NOK) << cmd;
    spin(100);
    EXPECT_EQ(fw::RP_PWR_state, fw::PWR_OFF);
}

TEST_F(Firmware, PowerDown) {
    boot();
    EXPECT_EQ(run({"-wde", "PWR_DWN"}).code, E3_OK);
    spin(10);
    EXPECT_EQ(fw::RP_PWR_state, fw::PWR_DWN);
    EXPECT_EQ(simPins[PIN_PWR], LOW);
    linuxRuns = false;
    spin(25000);
    EXPECT_EQ(fw::RP_PWR_state, fw::PWR_OFF);
    EXPECT_EQ(simPins[PIN_PWR], HIGH);
}

TEST_F(Firmware, PowerDownAndReset) {
    boot();
    EXPECT_EQ(run({"-wde", "PWR_DWN_RST"}).code, E3_OK);
    spin(10);
    EXPECT_EQ(fw::RP_PWR_state, fw::PWR_DWN_RST);
    linuxRuns = false;
    spin(21000);
    EXPECT_EQ(fw::RP_PWR_state, fw::PWR_RST);
    EXPECT_EQ(simPins[PIN_PWR], HIGH);
    linuxRuns = true;
    spin(5000 + 31000);
    EXPECT_EQ(fw::RP_PWR_state, fw::PWR_ON);
    EXPECT_EQ(simPins[PIN_PWR], LOW);
}

TEST_F(Firmware, StatusReadsOfTheServiceDoNotDisturb) {
    boot();
    E3Frame f;
    for (int i = 0; i < 5; i++)
        ASSERT_TRUE(read(f));
    EXPECT_EQ(run({"-wde", "FW_VER"}).out, "1.2\n");
    ASSERT_TRUE(read(f));
    EXPECT_EQ(e3ReplyType(f), E3Reply::Status);
    EXPECT_EQ(f[3], PWR_ON);
}
