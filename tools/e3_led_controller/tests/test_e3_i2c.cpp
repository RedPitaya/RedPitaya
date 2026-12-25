/**
 * @brief Unit tests of e3_i2c_controller on simulated modules (firmware 1.0, 1.1, 1.2).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <string>
#include <vector>

#include "e3_i2c_cli.h"

namespace {

// The replies as I2C_protocol_v1r2.md gives them
class Module : public E3Io {
   public:
    explicit Module(int minor) : m_minor(minor) {}

    int state = PWR_ON;
    bool present = true;
    bool stolen = false;  // another program reads right after each write
    std::vector<uint8_t> commands;

    bool write(const E3Frame& f) override {
        if (!present)
            return false;
        if (f[0] == 0xE3 && f[1] == 0xAD && f[2] == 0x01)
            command(f[3]);
        if (stolen) {
            E3Frame dropped;
            read(dropped);
        }
        return true;
    }

    bool read(E3Frame& f) override {
        if (!present)
            return false;
        if (m_hw) {
            f = m_minor == 1 ? E3Frame{0xE3, 0xAD, 0x01, 0x00} : E3Frame{0xE3, 0xC0, 0x01, 0x00};
            m_hw = false;
        } else if (m_fw) {
            f = m_minor == 1 ? E3Frame{0xE3, 0xAD, 0x01, 0x01} : E3Frame{0xE3, 0xC1, 0x01, 0x02};
            m_fw = false;
        } else if (m_ack) {
            f = {0xE3, 0x33, 0x01, m_code};
            m_ack = false;
        } else {
            f = {0xE3, 0xAD, 0x01, static_cast<uint8_t>(state)};
        }
        return true;
    }

   private:
    void command(uint8_t cmd) {
        commands.push_back(cmd);
        if (m_minor >= 2)
            m_hw = m_fw = m_ack = false;
        if (m_minor >= 1 && cmd == 0xFC) {
            m_hw = true;
            return;
        }
        if (m_minor >= 1 && cmd == 0xFD) {
            m_fw = true;
            return;
        }
        m_ack = true;
        const bool off = state == PWR_OFF || state == PWR_RST || state == PWR_FAIL;
        if (cmd >= PWR_UP && cmd <= PWR_DWN_RST)
            m_code = m_minor >= 2 && off ? E3_NOK : E3_OK;
        else if (cmd == 0xFF || (cmd == 0xFE && m_minor >= 1))
            m_code = E3_OK;
        else
            m_code = cmd > PWR_FAIL ? E3_ERR : E3_NOK;
    }

    int m_minor;
    bool m_hw = false, m_fw = false, m_ack = false;
    uint8_t m_code = 0;
};

struct Result {
    int code;
    std::string out;
    std::string err;
};

Result run(E3Io& io, const std::vector<std::string>& args) {
    char *o = nullptr, *e = nullptr;
    size_t on = 0, en = 0;
    FILE* fo = open_memstream(&o, &on);
    FILE* fe = open_memstream(&e, &en);
    Result r{e3Cli(args, io, fo, fe), "", ""};
    fclose(fo);
    fclose(fe);
    r.out.assign(o, on);
    r.err.assign(e, en);
    free(o);
    free(e);
    return r;
}

class EveryFirmware : public testing::TestWithParam<int> {};
INSTANTIATE_TEST_SUITE_P(E3, EveryFirmware, testing::Values(0, 1, 2));

}  // namespace

TEST_P(EveryFirmware, FirmwareVersionInEveryState) {
    for (int state = PWR_OFF; state <= PWR_FAIL; state++) {
        Module m(GetParam());
        m.state = state;
        auto r = run(m, {"-wde", "FW_VER"});
        EXPECT_EQ(r.code, 0) << state;
        EXPECT_EQ(r.out, "1." + std::to_string(GetParam()) + "\n") << state;
    }
}

TEST_P(EveryFirmware, PowerCommandsAreAcknowledged) {
    for (std::string cmd : {"PWR_UP", "PWR_ON", "PWR_DWN", "PWR_DWN_RST"}) {
        Module m(GetParam());
        auto r = run(m, {"-wde", cmd, "-v"});
        EXPECT_EQ(r.code, E3_OK) << cmd;
        EXPECT_NE(r.err.find("(E3_OK)"), std::string::npos) << r.err;
        ASSERT_EQ(m.commands.size(), 1u) << "a power command is sent once";
    }
}

TEST_P(EveryFirmware, RefusedAndUnknownCommands) {
    Module m(GetParam());
    auto r = run(m, {"-we", "0x01", "PWR_OFF", "-v"});
    EXPECT_EQ(r.code, E3_NOK);
    EXPECT_NE(r.err.find("never allows"), std::string::npos) << r.err;
    EXPECT_EQ(run(m, {"-we", "0x01", "0x05"}).code, E3_NOK);
    EXPECT_EQ(run(m, {"-we", "0x01", "0x07"}).code, E3_ERR);
}

TEST_P(EveryFirmware, WriteOnlySendsTheCommandOnce) {
    Module m(GetParam());
    EXPECT_EQ(run(m, {"-wd", "PWR_DWN_RST"}).code, 0);
    EXPECT_EQ(m.commands, std::vector<uint8_t>{0x04});
}

TEST_P(EveryFirmware, AnUnreadReplyDoesNotChangeTheNextCommand) {
    for (std::string left : {"HW_VER", "FW_VER", "VERB"}) {
        Module m(GetParam());
        run(m, {"-w", "0x01", left});
        EXPECT_EQ(run(m, {"-we", "0x01", "PWR_ON"}).code, E3_OK) << left;
        run(m, {"-w", "0x01", left});
        EXPECT_EQ(run(m, {"-we", "0x01", "FW_VER"}).out, "1." + std::to_string(GetParam()) + "\n") << left;
        run(m, {"-w", "0x01", left});
        EXPECT_EQ(run(m, {"-wde", "PWR_ON"}).code, E3_OK) << left;
        EXPECT_EQ(m.commands.back(), PWR_ON);
    }
}

TEST_P(EveryFirmware, AnotherHwIdGivesNoReply) {
    for (int state : {PWR_UP, PWR_ON}) {
        Module m(GetParam());
        m.state = state;
        for (std::string cmd : {"PWR_ON", "FW_VER", "HW_VER"})
            EXPECT_EQ(run(m, {"-we", "0x02", cmd}).code, E3_EXIT_NO_REPLY) << cmd << " state " << state;
        EXPECT_TRUE(m.commands.empty());
    }
}

TEST_P(EveryFirmware, NoModule) {
    Module m(GetParam());
    m.present = false;
    EXPECT_EQ(run(m, {"-r"}).code, EXIT_FAILURE);
    EXPECT_EQ(run(m, {"-r", "-v"}).code, EXIT_FAILURE);
    EXPECT_EQ(run(m, {"-i"}).code, EXIT_FAILURE);
    EXPECT_EQ(run(m, {"-wd", "PWR_ON"}).code, EXIT_FAILURE);
    EXPECT_EQ(run(m, {"-wde", "PWR_ON"}).code, E3_EXIT_NO_REPLY);
    EXPECT_EQ(run(m, {"-we", "0x01", "PWR_ON"}).code, E3_EXIT_NO_REPLY);
}

TEST_P(EveryFirmware, Info) {
    Module m(GetParam());
    m.state = PWR_UP;
    auto r = run(m, {"-i"});
    EXPECT_EQ(r.code, 0);
    EXPECT_EQ(r.out, "FW version = 1." + std::to_string(GetParam()) + "\nHW version = 0x01\nState = 0x01 (PWR_UP)\n");
}

TEST(E3I2c, HardwareVersion) {
    for (int minor : {1, 2}) {
        Module m(minor);
        auto r = run(m, {"-wde", "HW_VER"});
        EXPECT_EQ(r.code, 0);
        EXPECT_EQ(r.out, "0x01\n");
    }
    Module old(0);
    auto r = run(old, {"-wde", "HW_VER"});
    EXPECT_EQ(r.code, E3_ERR);
    EXPECT_NE(r.err.find("Firmware 1.0"), std::string::npos) << r.err;
}

TEST(E3I2c, StateChangeIsRefusedWhileTheBoardIsOff) {
    Module m(2);
    m.state = PWR_FAIL;
    auto r = run(m, {"-wde", "PWR_ON", "-v"});
    EXPECT_EQ(r.code, E3_NOK);
    EXPECT_NE(r.err.find("not allowed in the current state"), std::string::npos) << r.err;
}

TEST(E3I2c, AReplyReadByAnotherProgramIsNotTakenForAnAnswer) {
    Module m(2);
    m.stolen = true;
    EXPECT_EQ(run(m, {"-we", "0x01", "PWR_ON"}).code, E3_EXIT_NO_REPLY);
    EXPECT_EQ(run(m, {"-we", "0x01", "FW_VER"}).code, E3_EXIT_NO_REPLY);
}

TEST(E3I2c, ReadDecodesEveryReply) {
    Module m(2);
    EXPECT_EQ(run(m, {"-r"}).out, "E3AD0102\n");
    m.state = PWR_FAIL;
    EXPECT_NE(run(m, {"-r", "-v"}).err.find("PWR_FAIL"), std::string::npos);
    run(m, {"-w", "0x01", "HW_VER"});
    EXPECT_EQ(run(m, {"-r"}).out, "E3C00100\n");
    run(m, {"-w", "0x01", "FW_VER"});
    EXPECT_EQ(run(m, {"-r", "-v"}).err, "FW version = 1.2\n");
    run(m, {"-w", "0x01", "0x07"});
    EXPECT_NE(run(m, {"-r", "-v"}).err.find("E3_ERR"), std::string::npos);
}

TEST(E3I2c, BadArgumentsSendNothing) {
    Module m(2);
    for (const std::vector<std::string>& args :
         {std::vector<std::string>{}, {"-x"}, {"-w"}, {"-w", "0x01"}, {"-wd"}, {"-wd", "0x104"}, {"-wd", "PWR"}, {"-w", "0x101", "PWR_ON"}, {"-wd", "0x"}, {"-wd", ""}})
        EXPECT_EQ(run(m, args).code, EXIT_FAILURE);
    EXPECT_TRUE(m.commands.empty());
}

TEST(E3I2c, Numbers) {
    EXPECT_EQ(e3ParseCommand("2"), 2);
    EXPECT_EQ(e3ParseCommand("0xFe"), 0xFE);
    EXPECT_EQ(e3ParseCommand("WDT"), 0xFE);
    EXPECT_EQ(e3ParseCommand("0x104"), std::nullopt);
}
