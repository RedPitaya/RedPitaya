#include "server_net_config_manager.h"
#include <filesystem>
#include "config_apply.h"
#include "logger_lib/file_logger.h"

ServerNetConfigManager::ServerNetConfigManager(std::string defualt_file_settings_path, broadcast_lib::EMode mode, std::string host, uint16_t port, uint8_t maxAdcChannels)
    : m_pBroadcast(nullptr), m_pNetConfManager(nullptr), m_file_settings(defualt_file_settings_path), m_mode(mode), m_maxADCChannels(maxAdcChannels) {
    m_pNetConfManager = std::make_shared<CNetConfigManager>();
    m_pNetConfManager->receivedCommandNotify.connect(&ServerNetConfigManager::receiveCommand, this);
    m_pNetConfManager->receivedStringNotify.connect(&ServerNetConfigManager::receiveValueStr, this);
    m_pNetConfManager->receivedConfigNotify.connect(&ServerNetConfigManager::receiveConfig, this);
    m_pNetConfManager->connectNotify.connect(&ServerNetConfigManager::connected, this);
    m_pNetConfManager->disconnectNotify.connect(&ServerNetConfigManager::disconnected, this);
    m_pNetConfManager->errorNotify.connect(&ServerNetConfigManager::serverError, this);

    // The settings are in place before a client can ask for them.
    if (!m_settings.readFromFile(defualt_file_settings_path)) {
        // a file that is there and does not read is kept for a look (a power cut, an edit by
        // hand), the defaults go in its place
        std::error_code ec;
        if (std::filesystem::exists(defualt_file_settings_path, ec)) {
            const std::string bad = defualt_file_settings_path + ".bad";
            std::filesystem::rename(defualt_file_settings_path, bad, ec);
            const std::string kept = ec ? "it could not be kept (" + ec.message() + ")" : "it is kept as " + bad;
            ERROR_LOG("The config file %s does not read: the default settings are used, %s", defualt_file_settings_path.c_str(), kept.c_str())
            aprintf(stderr, "[ERROR] The config file %s does not read: the default settings are used, %s\n", defualt_file_settings_path.c_str(), kept.c_str());
        }
        m_settings.resetDefault();
        m_settings.writeToFile(defualt_file_settings_path);
    }
    startServer(host, port);
}

ServerNetConfigManager::~ServerNetConfigManager() {
    stop();
}

auto ServerNetConfigManager::stop() -> void {
    // the replies queued last (the stops of the streams) still reach the client
    m_pNetConfManager->waitSent(std::chrono::milliseconds(500));
    if (m_pBroadcast) {
        m_pBroadcast->errorNotify.disconnect_all();
        m_pBroadcast->closeSocket();
        // Joins the broadcast thread, so its handler is not running into this object later.
        m_pBroadcast.reset();
    }
    m_pNetConfManager->stopAsioNet();
}

auto ServerNetConfigManager::startServer(std::string host, uint16_t port) -> void {
    m_pNetConfManager->startAsioNet(net_lib::M_SERVER, host, port);
}

auto ServerNetConfigManager::startBroadcast(uint8_t model, std::string mac, std::string host, uint16_t port, std::string features,
                                           broadcast_lib::CAsioBroadcastSocket::TargetProvider targets) -> void {
    m_pBroadcast = broadcast_lib::CAsioBroadcastSocket::create(model, mac, host, port);
    m_pBroadcast->setFeatures(features);
    if (targets)
        m_pBroadcast->setTargetProvider(targets);
    m_pBroadcast->errorNotify.connect([=, this](std::error_code er) {
        ERROR_LOG("Broadcast server error: %s (%d)", er.message().c_str(), er.value());
        errorNofiy(Errors::BROADCAST_ERROR);
    });
    m_pBroadcast->initServer(m_mode);
}

auto ServerNetConfigManager::setBroadcastAddress(std::string host) -> void {
    if (m_pBroadcast)
        m_pBroadcast->setIPAddress(host);
}

auto ServerNetConfigManager::isConnected() -> bool {
    return m_pNetConfManager->isConnected();
}

auto ServerNetConfigManager::connected(std::string host) -> void {
    {
        std::lock_guard lock(m_clientMtx);
        m_clientHost = host;
    }
    clientConnectedNofiy();
    if (m_mode == broadcast_lib::AB_SERVER_MASTER)
        m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_MASTER_CONNECTED);
    if (m_mode == broadcast_lib::AB_SERVER_SLAVE)
        m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_SLAVE_CONNECTED);
}

auto ServerNetConfigManager::disconnected(std::string host) -> void {
    {
        std::lock_guard lock(m_clientMtx);
        if (m_clientHost == host)
            m_clientHost.clear();
    }
    clientDisconnectedNofiy();
}

auto ServerNetConfigManager::clientHost() -> std::string {
    std::lock_guard lock(m_clientMtx);
    return m_clientHost;
}

auto ServerNetConfigManager::receiveCommand(uint32_t command, std::string tag) -> void {
    auto c = static_cast<CNetConfigManager::ECommands>(command);

    if (c == CNetConfigManager::ECommands::CS_REQUEST_ADC_FPGA_START) {
        startADCNofiy();
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_DAC_FPGA_START) {
        startDACNofiy();
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_ADC_SERVER_START) {
        startStreamingNofiy();
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_ADC_SERVER_STOP) {
        stopStreamingNofiy();
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_DAC_SERVER_START) {
		dac_channels_t ac = dac_channels_t::fromString(tag);
		startDacStreamingNofiy(ac);
	}

	if (c == CNetConfigManager::ECommands::CS_REQUEST_DAC_SERVER_STOP) {
        stopDacStreamingNofiy();
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_GPIO_IN_SERVER_START) {
        if (startGpioInStreamingNofiy.slot_count() == 0) {
            sendGPIOInServerConfigErrorStopped();
        } else {
            startGpioInStreamingNofiy();
        }
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_GPIO_IN_SERVER_STOP) {
        if (stopGpioInStreamingNofiy.slot_count() == 0) {
            sendGPIOInServerStopped();
        } else {
            stopGpioInStreamingNofiy();
        }
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_GPIO_OUT_SERVER_START) {
        if (startGpioOutStreamingNofiy.slot_count() == 0) {
            sendGPIOOutServerConfigErrorStopped();
        } else {
            startGpioOutStreamingNofiy();
        }
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_GPIO_OUT_SERVER_STOP) {
        if (stopGpioOutStreamingNofiy.slot_count() == 0) {
            sendGPIOOutServerStopped(0);
        } else {
            stopGpioOutStreamingNofiy();
        }
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_SOFTWARE_TRIGGER) {
        CNetConfigManager::ETriggerTarget target;
        if (!CNetConfigManager::parseTriggerTarget(tag, target)) {
            m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_SOFTWARE_TRIGGER_FAIL, tag);
        } else if (softwareTriggerNofiy.slot_count() == 0) {
            sendSoftwareTriggerFail(target);
        } else {
            softwareTriggerNofiy(target);
        }
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_RECORD_STATUS) {
        if (recordStatusRequestNofiy.slot_count() == 0) {
            m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_RECORD_STATUS, "");
        } else {
            recordStatusRequestNofiy();
        }
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_TRIGGER_STATUS) {
        if (triggerStatusRequestNofiy.slot_count() == 0) {
            m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_TRIGGER_STATUS, "");
        } else {
            triggerStatusRequestNofiy();
        }
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_BOARD_INFO) {
        std::string info;
        {
            std::lock_guard lock(m_boardInfoMtx);
            info = m_boardInfo;
        }
        m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_BOARD_INFO, info);
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_GET_SERVER_MODE) {
        const auto mode = getSettings().getADCPassMode().value;
        if (mode == CStreamSettings::PassMode::FILE) {
            sendADCServerModeSD();
        } else if (mode == CStreamSettings::PassMode::NET) {
            sendADCServerModeTCP();
        }
        getServerModeNofiy();
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_SERVER_MEM_BLOCK_SIZE) {
        m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_MEM_BLOCK_SIZE, std::to_string(getSettings().getMemoryBlockSize()));
    }

    if (c == CNetConfigManager::ECommands::CS_REQUEST_SERVER_ACTIVE_CHANNELS) {
        const auto settings = getSettings();
		adc_channels_t ac;
		for (int i = 1; i <= 4 && i <= m_maxADCChannels; i++) {
			if (settings.getADCChannels(i).value == CStreamSettings::State::ON) {
				ac.enable((ADCChannels) (i - 1));
			}
		}
		m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_ACTIVE_CHANNELS, ac.toString());
	}

	if (c == CNetConfigManager::ECommands::CS_REQUEST_LOAD_SETTING_FROM_FILE) {
        // a file that does not read leaves the settings as they are
        const bool loaded = changeSettings([this](CStreamSettings& s) { return s.readFromFile(m_file_settings); });
		if (loaded) {
			getNewSettingsNofiy();
            m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_LOAD_SETTING_FROM_FILE_SUCCES);
		} else {
			m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_LOAD_SETTING_FROM_FILE_FAIL);
		}
	}

	if (c == CNetConfigManager::ECommands::CS_REQUEST_SAVE_SETTING_TO_FILE) {
		auto settings = getSettings();
		if (settings.writeToFile(m_file_settings)) {
			m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_SAVE_SETTING_TO_FILE_SUCCES);
		} else {
			m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_SAVE_SETTING_TO_FILE_FAIL);
		}
	}

	if (c == CNetConfigManager::ECommands::CS_REQUEST_SERVER_SETTINGS) {
		m_pNetConfManager->sendConfig(getSettings().toJson(), false);
	}

	if (c == CNetConfigManager::ECommands::CS_REQUEST_SERVER_SETTINGS_VARIABLE) {
        std::string value;
        {
            std::lock_guard lock(m_settingsMtx);
            value = m_settings.getValue(tag);
        }
        m_pNetConfManager->sendData(tag, value);
    }
}

auto ServerNetConfigManager::receiveValueStr(std::string key, std::string value) -> void {
    if (setSettingsParameter(key, value)) {
        m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_SETTINGS_GET_SUCCESS);
        getNewSettingsNofiy();
    } else {
        m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_SETTINGS_GET_FAIL);
    }
}

auto ServerNetConfigManager::changeSettings(const std::function<bool(CStreamSettings&)>& change) -> bool {
    CStreamSettings before;
    CStreamSettings after;
    {
        std::lock_guard lock(m_settingsMtx);
        before = m_settings;
        after = m_settings;
        if (!change(after) || (m_validator && !m_validator(after)))
            return false;
        m_settings = after;
    }
    settingsChangedNofiy(before, after);
    return true;
}

auto ServerNetConfigManager::setSettingsValidator(std::function<bool(const CStreamSettings&)> validator) -> void {
    std::lock_guard lock(m_settingsMtx);
    m_validator = std::move(validator);
}

auto ServerNetConfigManager::setSettingsParameter(const std::string& key, const std::string& value) -> bool {
    return changeSettings([&](CStreamSettings& s) { return s.setValue(key, value); });
}

auto ServerNetConfigManager::receiveConfig(std::string value) -> void {
    // Applied over the current settings: a client that does not know some keys leaves them as
    // they are. A value that is not taken fails the whole document.
    const bool applied = changeSettings([&](CStreamSettings& s) { return applyConfigJson(value, s); });
    if (applied) {
        m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_SETTINGS_GET_SUCCESS);
        getNewSettingsNofiy();
    } else {
        m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_SETTINGS_GET_FAIL);
    }
}

auto ServerNetConfigManager::serverError(std::error_code) -> void {
    errorNofiy(Errors::SERVER_INTERNAL);
}

auto ServerNetConfigManager::sendConfigFileMissed() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_CONFIG_FILE_MISSED);
}

auto ServerNetConfigManager::sendADCStarted() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_ADC_FPGA_START_ADC_DONE);
}

auto ServerNetConfigManager::sendDACStarted() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_DAC_FPGA_START_DONE);
}

auto ServerNetConfigManager::sendADCServerStartedTCP() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_ADC_SERVER_STARTED_TCP);
}

auto ServerNetConfigManager::sendADCServerStartedSD() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_ADC_SERVER_STARTED_SD);
}

auto ServerNetConfigManager::sendADCServerModeTCP() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_SERVER_MODE_TCP);
}

auto ServerNetConfigManager::sendADCServerModeSD() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_SERVER_MODE_SD);
}

auto ServerNetConfigManager::sendDACServerStarted() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_DAC_SERVER_STARTED);
}

auto ServerNetConfigManager::sendDACServerStartedSD() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_DAC_SERVER_STARTED_SD);
}

auto ServerNetConfigManager::sendServerStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_ADC_SERVER_STOPPED);
}

auto ServerNetConfigManager::sendServerNoChannelsStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_ADC_SERVER_STOPPED_NO_CHANNELS);
}

auto ServerNetConfigManager::sendServerMemoryErrorStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_ADC_SERVER_STOPPED_MEM_ERROR);
}

auto ServerNetConfigManager::sendServerMemoryModifyStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_ADC_SERVER_STOPPED_MEM_MODIFY);
}

auto ServerNetConfigManager::sendServerConfigErrorStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_ADC_SERVER_STOPPED_CONFIG_ERROR);
}

auto ServerNetConfigManager::sendServerStoppedSDFull() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_ADC_SERVER_STOPPED_SD_FULL);
}

auto ServerNetConfigManager::sendServerStoppedDone() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_ADC_SERVER_STOPPED_SD_DONE);
}

auto ServerNetConfigManager::sendDACServerStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_DAC_SERVER_STOPPED);
}

auto ServerNetConfigManager::sendDACServerMemoryErrorStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_DAC_SERVER_STOPPED_MEM_ERROR);
}

auto ServerNetConfigManager::sendDACServerMemoryModifyStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_DAC_SERVER_STOPPED_MEM_MODIFY);
}

auto ServerNetConfigManager::sendDACServerConfigErrorStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_DAC_SERVER_STOPPED_CONFIG_ERROR);
}

auto ServerNetConfigManager::sendDACServerStoppedSDDone() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_DAC_SERVER_STOPPED_SD_DONE);
}

auto ServerNetConfigManager::sendDACServerStoppedSDEmpty() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_DAC_SERVER_STOPPED_SD_EMPTY);
}

auto ServerNetConfigManager::sendDACServerStoppedSDBroken() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_DAC_SERVER_STOPPED_SD_BROKEN);
}

auto ServerNetConfigManager::sendDACServerStoppedSDMissingFile() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_DAC_SERVER_STOPPED_SD_MISSING);
}

auto ServerNetConfigManager::sendGPIOInServerStarted() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_IN_SERVER_STARTED);
}

auto ServerNetConfigManager::sendGPIOInServerStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_IN_SERVER_STOPPED);
}

auto ServerNetConfigManager::sendGPIOInServerMemoryErrorStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_IN_SERVER_STOPPED_MEM_ERROR);
}

auto ServerNetConfigManager::sendGPIOInServerConfigErrorStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_IN_SERVER_STOPPED_CONFIG_ERROR);
}

auto ServerNetConfigManager::sendGPIOOutServerStarted() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_OUT_SERVER_STARTED);
}

auto ServerNetConfigManager::sendGPIOOutServerStopped(uint64_t waitClocks) -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_OUT_SERVER_STOPPED, std::to_string(waitClocks));
}

auto ServerNetConfigManager::sendGPIOOutServerMemoryErrorStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_OUT_SERVER_STOPPED_MEM_ERROR);
}

auto ServerNetConfigManager::sendGPIOOutServerConfigErrorStopped() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_OUT_SERVER_STOPPED_CONFIG_ERROR);
}

auto ServerNetConfigManager::sendGPIOInServerStartedSD() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_IN_SERVER_STARTED_SD);
}

auto ServerNetConfigManager::sendGPIOInServerStoppedSDFull() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_IN_SERVER_STOPPED_SD_FULL);
}

auto ServerNetConfigManager::sendGPIOInServerStoppedSDDone() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_IN_SERVER_STOPPED_SD_DONE);
}

auto ServerNetConfigManager::sendGPIOInServerStoppedSDBroken() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_IN_SERVER_STOPPED_SD_BROKEN);
}

auto ServerNetConfigManager::sendGPIOOutServerStartedSD() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_OUT_SERVER_STARTED_SD);
}

auto ServerNetConfigManager::sendGPIOOutServerStoppedSDDone(uint64_t waitClocks) -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_OUT_SERVER_STOPPED_SD_DONE, std::to_string(waitClocks));
}

auto ServerNetConfigManager::sendGPIOOutServerStoppedSDEmpty() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_OUT_SERVER_STOPPED_SD_EMPTY);
}

auto ServerNetConfigManager::sendGPIOOutServerStoppedSDBroken() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_OUT_SERVER_STOPPED_SD_BROKEN);
}

auto ServerNetConfigManager::sendGPIOOutServerStoppedSDMissingFile() -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_GPIO_OUT_SERVER_STOPPED_SD_MISSING);
}

auto ServerNetConfigManager::sendSoftwareTriggerDone(CNetConfigManager::ETriggerTarget target) -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_SOFTWARE_TRIGGER_DONE, std::to_string(target));
}

auto ServerNetConfigManager::sendSoftwareTriggerFail(CNetConfigManager::ETriggerTarget target) -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_SOFTWARE_TRIGGER_FAIL, std::to_string(target));
}

auto ServerNetConfigManager::setBoardInfo(const BoardInfoMessage& info) -> void {
    std::lock_guard lock(m_boardInfoMtx);
    m_boardInfo = info.toJson();
}

auto ServerNetConfigManager::sendRecordStatus(const RecordStatus& status) -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_RECORD_STATUS, status.toJson());
}

auto ServerNetConfigManager::sendTriggerStatus(const TriggerStatus& status) -> bool {
    return m_pNetConfManager->sendCommand(CNetConfigManager::ECommands::CS_RESPONSE_TRIGGER_STATUS, status.toJson());
}

auto ServerNetConfigManager::getSettings() -> const CStreamSettings {
    std::lock_guard lock(m_settingsMtx);
    return m_settings;
}

auto ServerNetConfigManager::getSettingsRef() -> CStreamSettings& {
    return m_settings;
}

auto ServerNetConfigManager::setMode(broadcast_lib::EMode mode) -> void {
    m_mode = mode;
}
