# check if download cache directory is available
DL ?= dl

INSTALL_DIR ?= build
STREAMING ?= MASTER

CPU_CORES = $(shell ./get_cpu_ram.sh)

################################################################################
# versioning system
################################################################################

# Required OS version
LINUX_VER = 3.05
BUILD_NUMBER ?= dev
REVISION ?= $(shell git rev-parse --short HEAD)
VERSION = $(LINUX_VER)-$(BUILD_NUMBER)

export BUILD_NUMBER
export REVISION
export VERSION
export LINUX_VER
BUILD_MODE ?= Release
BUILD_UNIT_TESTS ?= ON
VERBOSE = OFF
CMAKEVAR=-DINSTALL_DIR=$(abspath $(INSTALL_DIR)) -DCMAKE_BUILD_TYPE=$(BUILD_MODE)  -DVERSION=$(VERSION) -DLINUX_VER=$(LINUX_VER) -DBUILD_NUMBER=$(BUILD_NUMBER) -DREVISION=$(REVISION) -DCMAKE_VERBOSE_MAKEFILE:BOOL=$(VERBOSE) -DBUILD_UNIT_TESTS:BOOL=$(BUILD_UNIT_TESTS)
################################################################################
#
################################################################################

CUR_DIR = $(PWD)

all: api nginx examples  apps-tools apps-pro startupsh scpi


$(DL):
	test -d $@ || mkdir -p $@

$(INSTALL_DIR):
	test -d $@ || mkdir -p $@

################################################################################
# API libraries
################################################################################

LIBRP_DIR       		= rp-api/api
LIBRP_HW_DIR    		= rp-api/api-hw
LIBRP_HW_CAN_DIR  		= rp-api/api-hw-can
LIBRP_HW_PROFILES_DIR	= rp-api/api-hw-profiles
LIBRP_HW_CALIB_DIR		= rp-api/api-hw-calib
LIBRP_CALIB_DIR		    = rp-api/api-calib
LIBRP250_12_DIR 		= rp-api/api-250-12
LIBRP_DSP_DIR   		= rp-api/api-dsp
LIBRP_SWEEP_DIR  		= rp-api/api-sweep
LIBRPAPP_DIR    		= rp-api/api-app
LIBRP_FORMATTER_DIR   	= rp-api/api-formatter
LIBRP_ARB_DIR		   	= rp-api/api-arb
LIBRP_UPDATER_DIR		= rp-api/api-updater
LIBRP_LA_DIR		   	= rp-api/api-la
LIBRP_PTCC_DIR		   	= rp-api/api-ptcc
LIBRP_CLI_DIR		   	= rp-api/api-cli
ECOSYSTEM_DIR   		= Applications/ecosystem

.PHONY: api librp librp250_12 librp_hw librp_dsp librp_hw_profiles librp_hw_calibration librp_hw_can librparb librp_sweep librpapp librpla libptcc librp_cli

api: librp librp_hw librp_hw_can librp_dsp librpapp librp_formatter librparb librp_sweep librpla librpupdater librp_calibration libptcc librp_cli

librp: librp250_12 librp_hw_calibration librp_hw_profiles
	cmake -B$(abspath $(LIBRP_DIR)/build) -S$(abspath $(LIBRP_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_DIR)/build install -j$(CPU_CORES)

librp_hw:
	cmake -B$(abspath $(LIBRP_HW_DIR)/build) -S$(abspath $(LIBRP_HW_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_HW_DIR)/build install -j$(CPU_CORES)

librp_hw_can: librp
	cmake -B$(abspath $(LIBRP_HW_CAN_DIR)/build) -S$(abspath $(LIBRP_HW_CAN_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_HW_CAN_DIR)/build install -j$(CPU_CORES)

librp_hw_calibration: librp_hw_profiles
	cmake -B$(abspath $(LIBRP_HW_CALIB_DIR)/build) -S$(abspath $(LIBRP_HW_CALIB_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_HW_CALIB_DIR)/build install -j$(CPU_CORES)

librp_calibration: librp
	cmake -B$(abspath $(LIBRP_CALIB_DIR)/build) -S$(abspath $(LIBRP_CALIB_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_CALIB_DIR)/build install -j$(CPU_CORES)

librp_hw_profiles:
	cmake -B$(abspath $(LIBRP_HW_PROFILES_DIR)/build) -S$(abspath $(LIBRP_HW_PROFILES_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_HW_PROFILES_DIR)/build install -j$(CPU_CORES)

librp_dsp: librp
	cmake -B$(abspath $(LIBRP_DSP_DIR)/build) -S$(abspath $(LIBRP_DSP_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_DSP_DIR)/build install -j$(CPU_CORES)

librp_sweep: librp
	cmake -B$(abspath $(LIBRP_SWEEP_DIR)/build) -S$(abspath $(LIBRP_SWEEP_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_SWEEP_DIR)/build install -j$(CPU_CORES)

librp_cli:
	cmake -B$(abspath $(LIBRP_CLI_DIR)/build) -S$(abspath $(LIBRP_CLI_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_CLI_DIR)/build install -j$(CPU_CORES)

librp_formatter:
	cmake -B$(abspath $(LIBRP_FORMATTER_DIR)/build) -S$(abspath $(LIBRP_FORMATTER_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_FORMATTER_DIR)/build install -j$(CPU_CORES)

librp250_12: librp_hw librp_hw_profiles
	cmake -B$(LIBRP250_12_DIR)/build -S$(LIBRP250_12_DIR) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP250_12_DIR)/build install -j$(CPU_CORES)

librpapp: librp librp_dsp
	cmake -B$(abspath $(LIBRPAPP_DIR)/build) -S$(abspath $(LIBRPAPP_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRPAPP_DIR)/build install -j$(CPU_CORES)

librparb: librp
	cmake -B$(abspath $(LIBRP_ARB_DIR)/build) -S$(abspath $(LIBRP_ARB_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_ARB_DIR)/build install -j$(CPU_CORES)

librpupdater:
	cmake -B$(abspath $(LIBRP_UPDATER_DIR)/build) -S$(abspath $(LIBRP_UPDATER_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_UPDATER_DIR)/build install -j$(CPU_CORES)

librpla:  librp
	cmake -B$(abspath $(LIBRP_LA_DIR)/build) -S$(abspath $(LIBRP_LA_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_LA_DIR)/build install -j$(CPU_CORES)

libptcc:  librp
	cmake -B$(abspath $(LIBRP_PTCC_DIR)/build) -S$(abspath $(LIBRP_PTCC_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_PTCC_DIR)/build install -j$(CPU_CORES)


################################################################################
# Web API libraries
################################################################################

LIBRP_SYSTEM_DIR	= rp-web-api/rp-system
LIBRP_CLIENT_DIR	= rp-web-api/rp-client
LIBRP_WEBSOCKET_DIR	= rp-web-api/rp-websocket


.PHONY: librpsystem librpclient librpwebsocket

web-api: librpsystem librpclient librpwebsocket

librpsystem: api nginx
	cmake -B$(abspath $(LIBRP_SYSTEM_DIR)/build) -S$(abspath $(LIBRP_SYSTEM_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_SYSTEM_DIR)/build install -j$(CPU_CORES)

librpclient: librpwebsocket api
	cmake -B$(abspath $(LIBRP_CLIENT_DIR)/build) -S$(abspath $(LIBRP_CLIENT_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LIBRP_CLIENT_DIR)/build install -j$(CPU_CORES)

librpwebsocket: api
# Release build mode is enabled because there is not enough RAM when building on RP
	cmake -B$(abspath $(LIBRP_WEBSOCKET_DIR)/build) -S$(abspath $(LIBRP_WEBSOCKET_DIR)) $(CMAKEVAR) -DCMAKE_BUILD_TYPE=Release
	$(MAKE) -C $(LIBRP_WEBSOCKET_DIR)/build install


################################################################################
# Red Pitaya ecosystem
################################################################################

# directories
NGINX_DIR       = Bazaar/nginx

# targets
NGINX           = $(INSTALL_DIR)/sbin/nginx
IDGEN           = $(INSTALL_DIR)/sbin/idgen
SOCKPROC        = $(INSTALL_DIR)/sbin/sockproc

WEBSOCKETPP_TAG = 0.8.2
LUANGINX_TAG    = v0.10.32rc1
LUARESTY_TAG    = v0.1.35rc1
LUARESTY_L_TAG  = v0.15
NGINX_TAG       = 1.31.2
SOCKPROC_TAG    = master

WEBSOCKETPP_URL = https://github.com/RedPitaya/websocketpp/archive/$(WEBSOCKETPP_TAG).tar.gz
LIBJSON_URL     = https://github.com/RedPitaya/libjson/archive/refs/tags/7.6.3.tar.gz
LUANGINX_URL    = https://codeload.github.com/openresty/lua-nginx-module/tar.gz/$(LUANGINX_TAG)
LUARESTY_URL    = https://github.com/openresty/lua-resty-core/archive/refs/tags/$(LUARESTY_TAG).tar.gz
LUARESTY_L_URL  = https://github.com/openresty/lua-resty-lrucache/archive/refs/tags/$(LUARESTY_L_TAG).tar.gz
NGINX_URL       = http://nginx.org/download/nginx-$(NGINX_TAG).tar.gz
SOCKPROC_URL	= https://github.com/juce/sockproc/archive/$(SOCKPROC_TAG).tar.gz

WEBSOCKETPP_TAR = $(DL)/websocketpp-$(WEBSOCKETPP_TAG).tar.gz
LIBJSON_TAR     = $(DL)/libjson_7.6.3.zip
LUANGINX_TAR    = $(DL)/lua-nginx-module-$(LUANGINX_TAG).tar.gz
LUARESTY_TAR    = $(DL)/lua-resty-module-$(LUARESTY_TAG).tar.gz
LUARESTY_L_TAR  = $(DL)/lua-resty-lrucache-module-$(LUARESTY_L_TAG).tar.gz
NGINX_TAR       = $(DL)/nginx-$(NGINX_TAG).tar.gz
SOCKPROC_TAR	= $(DL)/sockproc-$(SOCKPROC_TAG).tar.gz

WEBSOCKETPP_DIR = Bazaar/nginx/ngx_ext_modules/ws_server/websocketpp
LIBJSON_DIR     = Bazaar/tools/libjson
LUANGINX_DIR    = Bazaar/nginx/ngx_ext_modules/lua-nginx-module
LUARESTY_DIR    = Bazaar/nginx/ngx_ext_modules/lua-resty-module
LUARESTY_L_DIR  = Bazaar/nginx/ngx_ext_modules/lua-resty-lrucache-module
NGINX_SRC_DIR   = Bazaar/nginx/nginx
SOCKPROC_DIR    = Bazaar/tools/sockproc

$(WEBSOCKETPP_TAR): $(DL)
	wget $(WEBSOCKETPP_URL) -O $@ --show-progress

$(WEBSOCKETPP_DIR): $(WEBSOCKETPP_TAR)
	mkdir -p $@
	tar -xzf $< --strip-components=1 --directory=$@

$(SOCKPROC_TAR): $(DL)
	wget $(SOCKPROC_URL) -O $@ --show-progress

$(SOCKPROC_DIR): $(SOCKPROC_TAR)
	mkdir -p $@
	tar -xzf $< --strip-components=1 --directory=$@

$(LIBJSON_TAR): $(DL)
	wget $(LIBJSON_URL) -O $@ --show-progress

$(LIBJSON_DIR): $(LIBJSON_TAR)
	mkdir -p $@
	tar -xzf $< --strip-components=1 --directory=$@
	patch -d $@ -p1 < patches/libjson.patch

$(LUANGINX_TAR): $(DL)
	wget $(LUANGINX_URL) -O $@ --show-progress

$(LUANGINX_DIR): $(LUANGINX_TAR)
	mkdir -p $@
	tar -xzf $< --strip-components=1 --directory=$@

$(LUARESTY_TAR): | $(DL)
	wget $(LUARESTY_URL) -O $@ --show-progress

$(LUARESTY_DIR): $(LUARESTY_TAR)
	mkdir -p $@
	tar -xzf $< --strip-components=1 --directory=$@
	$(MAKE) -C $(LUARESTY_DIR) install PREFIX=$(abspath $(INSTALL_DIR)/www/conf)

$(LUARESTY_L_TAR): | $(DL)
	wget $(LUARESTY_L_URL) -O $@ --show-progress

$(LUARESTY_L_DIR): $(LUARESTY_L_TAR)
	mkdir -p $@
	tar -xzf $< --strip-components=1 --directory=$@
	$(MAKE) -C $(LUARESTY_L_DIR) install PREFIX=$(abspath $(INSTALL_DIR)/www/conf)

$(NGINX_TAR): | $(DL)
	wget -c $(NGINX_URL) -O $@ --show-progress

$(NGINX_SRC_DIR): $(NGINX_TAR)
	mkdir -p $@
	tar -xzf $< --strip-components=1 --directory=$@
	cp -f apps-tools/nginx.conf $@/conf/
	cp -f apps-tools/nginx_server_common.conf $@/conf/server_common.conf
	mkdir -p $@/conf/lua/
	cp -fr patches/lua/* $@/conf/lua/

$(NGINX):  $(CRYPTOPP_DIR) $(WEBSOCKETPP_DIR) $(LIBJSON_DIR) $(LUARESTY_DIR) $(LUARESTY_L_DIR) $(LUANGINX_DIR) $(NGINX_SRC_DIR)
	$(MAKE) -C $(NGINX_DIR)
	$(MAKE) -C $(NGINX_DIR) install DESTDIR=$(abspath $(INSTALL_DIR))
	mkdir -p $(INSTALL_DIR)/www/conf/lua
	cp -fr $(NGINX_DIR)/nginx/conf/lua/* $(abspath $(INSTALL_DIR))/www/conf/lua


IDGEN_DIR = apps-tools/idgen

$(IDGEN):
	$(MAKE) -C $(IDGEN_DIR) clean
	$(MAKE) -C $(IDGEN_DIR)
	$(MAKE) -C $(IDGEN_DIR) install DESTDIR=$(abspath $(INSTALL_DIR))

$(SOCKPROC): $(SOCKPROC_DIR)
	$(MAKE) -C $<
	test -d $(INSTALL_DIR)/sbin || mkdir -p $(INSTALL_DIR)/sbin
	cp $</sockproc $@

nginx: $(NGINX) $(SOCKPROC)

nginx_clean:
	$(MAKE) -C $(NGINX_DIR) clean
	rm -rf $(WEBSOCKETPP_TAR)
	rm -rf $(LIBJSON_TAR)
	rm -rf $(LUANGINX_TAR)
	rm -rf $(LUARESTY_TAR)
	rm -rf $(LUARESTY_L_TAR)
	rm -rf $(NGINX_TAR)
	rm -rf $(SOCKPROC_TAR)


################################################################################
# SCPI server
################################################################################

SCPI_PARSER_TAG = master

SCPI_PARSER_URL = https://github.com/RedPitaya/scpi-parser/archive/$(SCPI_PARSER_TAG).tar.gz
SCPI_PARSER_TAR = $(DL)/scpi-parser-$(SCPI_PARSER_TAG).tar.gz
SCPI_SERVER_DIR = scpi-server
SCPI_PARSER_DIR = $(SCPI_SERVER_DIR)/scpi-parser

.PHONY: scpi

$(SCPI_PARSER_TAR): | $(DL)
	wget $(SCPI_PARSER_URL) -O $@ --show-progress

$(SCPI_PARSER_DIR): $(SCPI_PARSER_TAR)
	mkdir -p $@
	tar -xzf $< --strip-components=1 --directory=$@

scpi:  $(INSTALL_DIR) $(SCPI_PARSER_DIR) api
	cmake -B$(abspath $(SCPI_SERVER_DIR)/build) -S$(abspath $(SCPI_SERVER_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(SCPI_SERVER_DIR)/build install -j$(CPU_CORES)

scpi_clean:
	rm -rf $(SCPI_PARSER_TAR)
	rm -rf $(abspath $(SCPI_SERVER_DIR)/build)
	rm -rf $(abspath $(SCPI_PARSER_DIR))


################################################################################
# Red Pitaya tools
################################################################################

LA_DIR             = tools/la
LCR_DIR            = tools/lcr
BODE_DIR           = tools/bode
MONITOR_DIR        = tools/monitor
PROFILES_DIR       = tools/profiles
LEASE_DIR          = tools/lease
BOARD_CHECK_DIR    = tools/rp-board-check
DIO_DIR            = tools/dio
RP_GENERATE_DIR    = tools/rp-generate
RP_ACQUIRE_DIR     = tools/rp-acquire
RP_SPECTRUM_DIR    = tools/rp-spectrum
RP_MEASURE_DIR     = tools/rp-measure
RP_LA_DIR          = tools/rp-la
ACQUIRE_DIR        = tools/acquire
ACQUIRE_P_DIR      = tools/acquire_p
CALIB_DIR          = tools/calib
FILTER_CALIB_DIR   = tools/filter_calib
GENERATOR_DIR	   = tools/generate
SPECTRUM_DIR       = tools/spectrum
LED_CONTROL_DIR    = tools/led_control
XADC_DIR           = tools/xadc
UPDATER_DIR        = tools/updater
DAISY_TOOL_DIR     = tools/daisy_tool
E3_LED_CON_DIR     = tools/e3_led_controller
PTCC_CONTROL_DIR   = tools/ptcc_control
STARTUPSH          = $(INSTALL_DIR)/sbin/startup.sh

.PHONY: examples fpgautils
.PHONY: lcr bode monitor profiles lease rp_board_check dio rp_generate rp_acquire rp_spectrum rp_measure rp_la rp_agent generator acquire acquire_p calib spectrum led_control daisy_tool la e3_led_controller updater_tool filter_calib phytool ptcc_control

examples: lcr bode monitor profiles lease rp_board_check dio rp_generate rp_acquire rp_spectrum rp_measure rp_la rp_agent calib spectrum acquire acquire_p generator led_control fpgautils daisy_tool la e3_led_controller updater_tool filter_calib phytool ptcc_control


lcr: api
	cmake -B$(abspath $(LCR_DIR)/build) -S$(abspath $(LCR_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LCR_DIR)/build install -j$(CPU_CORES)

la: api
	cmake -B$(abspath $(LA_DIR)/build) -S$(abspath $(LA_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LA_DIR)/build install -j$(CPU_CORES)

bode: api
	cmake -B$(abspath $(BODE_DIR)/build) -S$(abspath $(BODE_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(BODE_DIR)/build install -j$(CPU_CORES)

monitor: api
	cmake -B$(abspath $(MONITOR_DIR)/build) -S$(abspath $(MONITOR_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(MONITOR_DIR)/build install -j$(CPU_CORES)

profiles: api
	cmake -B$(abspath $(PROFILES_DIR)/build) -S$(abspath $(PROFILES_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(PROFILES_DIR)/build install -j$(CPU_CORES)

lease: api
	cmake -B$(abspath $(LEASE_DIR)/build) -S$(abspath $(LEASE_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LEASE_DIR)/build install -j$(CPU_CORES)

rp_board_check: api
	cmake -B$(abspath $(BOARD_CHECK_DIR)/build) -S$(abspath $(BOARD_CHECK_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(BOARD_CHECK_DIR)/build install -j$(CPU_CORES)

dio: api
	cmake -B$(abspath $(DIO_DIR)/build) -S$(abspath $(DIO_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(DIO_DIR)/build install -j$(CPU_CORES)

rp_generate: api
	cmake -B$(abspath $(RP_GENERATE_DIR)/build) -S$(abspath $(RP_GENERATE_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(RP_GENERATE_DIR)/build install -j$(CPU_CORES)

rp_acquire: api
	cmake -B$(abspath $(RP_ACQUIRE_DIR)/build) -S$(abspath $(RP_ACQUIRE_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(RP_ACQUIRE_DIR)/build install -j$(CPU_CORES)

rp_spectrum: api
	cmake -B$(abspath $(RP_SPECTRUM_DIR)/build) -S$(abspath $(RP_SPECTRUM_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(RP_SPECTRUM_DIR)/build install -j$(CPU_CORES)

rp_measure: api
	cmake -B$(abspath $(RP_MEASURE_DIR)/build) -S$(abspath $(RP_MEASURE_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(RP_MEASURE_DIR)/build install -j$(CPU_CORES)

rp_la: api
	cmake -B$(abspath $(RP_LA_DIR)/build) -S$(abspath $(RP_LA_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(RP_LA_DIR)/build install -j$(CPU_CORES)

generator: api
	cmake -B$(abspath $(GENERATOR_DIR)/build) -S$(abspath $(GENERATOR_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(GENERATOR_DIR)/build install -j$(CPU_CORES)

acquire: api
	cmake -B$(abspath $(ACQUIRE_DIR)/build) -S$(abspath $(ACQUIRE_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(ACQUIRE_DIR)/build install -j$(CPU_CORES)

acquire_p: api
	cmake -B$(abspath $(ACQUIRE_P_DIR)/build) -S$(abspath $(ACQUIRE_P_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(ACQUIRE_P_DIR)/build install -j$(CPU_CORES)

calib: api
	cmake -B$(abspath $(CALIB_DIR)/build) -S$(abspath $(CALIB_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(CALIB_DIR)/build install -j$(CPU_CORES)

filter_calib: api
	cmake -B$(abspath $(FILTER_CALIB_DIR)/build) -S$(abspath $(FILTER_CALIB_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(FILTER_CALIB_DIR)/build install -j$(CPU_CORES)

daisy_tool: api
	cmake -B$(abspath $(DAISY_TOOL_DIR)/build) -S$(abspath $(DAISY_TOOL_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(DAISY_TOOL_DIR)/build install -j$(CPU_CORES)

spectrum: api
	cmake -B$(abspath $(SPECTRUM_DIR)/build) -S$(abspath $(SPECTRUM_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(SPECTRUM_DIR)/build install -j$(CPU_CORES)

led_control: api
	cmake -B$(abspath $(LED_CONTROL_DIR)/build) -S$(abspath $(LED_CONTROL_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(LED_CONTROL_DIR)/build install -j$(CPU_CORES)

fpgautils:
	mkdir -p $(abspath $(INSTALL_DIR))/bin
	$(CC) tools/fpgautils/fpgautil.c -o $(abspath $(INSTALL_DIR))/bin/fpgautil

phytool:
	mkdir -p $(abspath $(INSTALL_DIR))/bin
	cp -f tools/phytool/phytool $(abspath $(INSTALL_DIR))/bin/phytool

e3_led_controller: api
	cmake -B$(abspath $(E3_LED_CON_DIR)/build) -S$(abspath $(E3_LED_CON_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(E3_LED_CON_DIR)/build install -j$(CPU_CORES)

ptcc_control: api web-api
	cmake -B$(abspath $(PTCC_CONTROL_DIR)/build) -S$(abspath $(PTCC_CONTROL_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(PTCC_CONTROL_DIR)/build install -j$(CPU_CORES)

updater_tool: librpupdater librpwebsocket librp_cli
	cmake -B$(abspath $(UPDATER_DIR)/build) -S$(abspath $(UPDATER_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(UPDATER_DIR)/build install -j$(CPU_CORES)

# The MCP server for the user's PC (pure Python wheel with the golden describe files), offered by
# the board in share/rp-agent so that its version matches the tools: built offline, no downloads.
RP_AGENT_DIR = rp-agent
rp_agent:
	mkdir -p $(abspath $(INSTALL_DIR))/share/rp-agent
	rm -rf $(RP_AGENT_DIR)/build $(RP_AGENT_DIR)/src/*.egg-info $(abspath $(INSTALL_DIR))/share/rp-agent/*.whl
	cd $(RP_AGENT_DIR) && python3 -m pip wheel --no-deps --no-build-isolation --no-index -q \
		-w $(abspath $(INSTALL_DIR))/share/rp-agent .
	rm -rf $(RP_AGENT_DIR)/build $(RP_AGENT_DIR)/src/*.egg-info
	# the board's page /agent (patches/lua/agent.lua) quotes the hash next to the download link
	cd $(abspath $(INSTALL_DIR))/share/rp-agent && sha256sum rp_agent-*.whl > SHA256SUMS

startupsh:
	cp -f patches/startup/startup.sh $(STARTUPSH)

################################################################################
# Red Pitaya ecosystem and tools
################################################################################


APP_ECOSYSTEM_DIR        = apps-tools/ecosystem
APP_SCPIMANAGER_DIR      = apps-tools/scpi_manager
APP_NETWORKMANAGER_DIR   = apps-tools/network_manager
APP_UPDATER_DIR          = apps-tools/updater
APP_JUPYTERMANAGER_DIR   = apps-tools/jupyter_manager
APP_STREAMINGMANAGER_DIR = apps-tools/streaming_manager
APP_CALIB_DIR			 = apps-tools/calib_app
APP_MAIN_MENU_DIR        = apps-tools/main_menu
APP_ARB_MANAGER_DIR      = apps-tools/arb_manager

.PHONY: apps-tools ecosystem updater scpi_manager network_manager jupyter_manager streaming_manager calib_app main_menu arb_manager $(NGINX)


apps-tools: ecosystem updater network_manager scpi_manager streaming_manager jupyter_manager calib_app main_menu arb_manager


ecosystem:
	cmake -B$(abspath $(APP_ECOSYSTEM_DIR)/build) -S$(abspath $(APP_ECOSYSTEM_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_ECOSYSTEM_DIR)/build install -j$(CPU_CORES)

updater: web-api
	cmake -B$(abspath $(APP_UPDATER_DIR)/build) -S$(abspath $(APP_UPDATER_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_UPDATER_DIR)/build install -j$(CPU_CORES)

main_menu: ecosystem web-api api $(NGINX)
	cmake -B$(abspath $(APP_MAIN_MENU_DIR)/build) -S$(abspath $(APP_MAIN_MENU_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_MAIN_MENU_DIR)/build install -j$(CPU_CORES)

arb_manager: ecosystem web-api api $(NGINX)
	cmake -B$(abspath $(APP_ARB_MANAGER_DIR)/build) -S$(abspath $(APP_ARB_MANAGER_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_ARB_MANAGER_DIR)/build install -j$(CPU_CORES)

scpi_manager:
	cmake -B$(abspath $(APP_SCPIMANAGER_DIR)/build) -S$(abspath $(APP_SCPIMANAGER_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_SCPIMANAGER_DIR)/build install -j$(CPU_CORES)

streaming_manager: web-api api $(NGINX)
	$(MAKE) -i -C $(APP_STREAMINGMANAGER_DIR) clean
	$(MAKE) -C $(APP_STREAMINGMANAGER_DIR) INSTALL_DIR=$(abspath $(INSTALL_DIR)) BUILD_NUMBER=$(BUILD_NUMBER)
	$(MAKE) -C $(APP_STREAMINGMANAGER_DIR) install INSTALL_DIR=$(abspath $(INSTALL_DIR)) BUILD_NUMBER=$(BUILD_NUMBER)

calib_app: web-api api  $(NGINX)
	cmake -B$(abspath $(APP_CALIB_DIR)/build) -S$(abspath $(APP_CALIB_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_CALIB_DIR)/build install -j$(CPU_CORES)

network_manager: ecosystem
	cmake -B$(abspath $(APP_NETWORKMANAGER_DIR)/build) -S$(abspath $(APP_NETWORKMANAGER_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_NETWORKMANAGER_DIR)/build install -j$(CPU_CORES)

jupyter_manager:
	cmake -B$(abspath $(APP_JUPYTERMANAGER_DIR)/build) -S$(abspath $(APP_JUPYTERMANAGER_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_JUPYTERMANAGER_DIR)/build install -j$(CPU_CORES)


################################################################################
# Red Pitaya applications
################################################################################

APP_SCOPEGENPRO_DIR = apps-tools/scopegenpro
APP_SPECTRUMPRO_DIR = apps-tools/spectrumpro
APP_LCRMETER_DIR    = apps-tools/lcr_meter
APP_LA_PRO_DIR 		= apps-tools/la_pro
APP_BA_PRO_DIR 		= apps-tools/ba_pro
APP_IMP_ANAL_DIR 	= apps-tools/impedance_analyzer
APP_VIGO_DIR        = apps-tools/vigo_photonics
APP_VIGO_NDIR_DIR   = apps-tools/vigo_ndir

.PHONY: apps-pro scopegenpro spectrumpro lcr_meter la_pro ba_pro lcr_meter impedance_analyzer vigo_photonics vigo_ndir

apps-tools: scopegenpro spectrumpro la_pro ba_pro lcr_meter impedance_analyzer vigo_photonics vigo_ndir

scopegenpro: web-api api $(NGINX)
	cmake -B$(abspath $(APP_SCOPEGENPRO_DIR)/build) -S$(abspath $(APP_SCOPEGENPRO_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_SCOPEGENPRO_DIR)/build install -j$(CPU_CORES)

# Detector read-out for VIGO Photonics. Starts ptcc_control --service, so it
# needs the tool installed as well.
vigo_photonics: web-api api ptcc_control $(NGINX)
	cmake -B$(abspath $(APP_VIGO_DIR)/build) -S$(abspath $(APP_VIGO_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_VIGO_DIR)/build install -j$(CPU_CORES)

# NDIR gas detection demo for VIGO Photonics (emitter modulation on E1, IN1/IN2).
vigo_ndir: web-api api $(NGINX)
	cmake -B$(abspath $(APP_VIGO_NDIR_DIR)/build) -S$(abspath $(APP_VIGO_NDIR_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_VIGO_NDIR_DIR)/build install -j$(CPU_CORES)

spectrumpro: web-api api $(NGINX)
	cmake -B$(abspath $(APP_SPECTRUMPRO_DIR)/build) -S$(abspath $(APP_SPECTRUMPRO_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_SPECTRUMPRO_DIR)/build install -j$(CPU_CORES)

lcr_meter: web-api api $(NGINX)
	cmake -B$(abspath $(APP_LCRMETER_DIR)/build) -S$(abspath $(APP_LCRMETER_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_LCRMETER_DIR)/build install -j$(CPU_CORES)

la_pro: web-api api $(NGINX)
	cmake -B$(abspath $(APP_LA_PRO_DIR)/build) -S$(abspath $(APP_LA_PRO_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_LA_PRO_DIR)/build install -j$(CPU_CORES)

ba_pro: web-api api $(NGINX)
	cmake -B$(abspath $(APP_BA_PRO_DIR)/build) -S$(abspath $(APP_BA_PRO_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_BA_PRO_DIR)/build install -j$(CPU_CORES)

impedance_analyzer: web-api api $(NGINX)
	cmake -B$(abspath $(APP_IMP_ANAL_DIR)/build) -S$(abspath $(APP_IMP_ANAL_DIR)) $(CMAKEVAR)
	$(MAKE) -C $(APP_IMP_ANAL_DIR)/build install -j$(CPU_CORES)


################################################################################
#
################################################################################


clean: nginx_clean scpi_clean

	rm -rf $(abspath $(LIBRP_DIR)/build)
#	rm -rf $(abspath $(LIBRP2_DIR)/build)
	rm -rf $(abspath $(LIBRP_HW_DIR)/build)
	rm -rf $(abspath $(LIBRP_HW_CAN_DIR)/build)
	rm -rf $(abspath $(LIBRP_HW_PROFILES_DIR)/build)
	rm -rf $(abspath $(LIBRP250_12_DIR)/build)
	rm -rf $(abspath $(LIBRP_DSP_DIR)/build)
	rm -rf $(abspath $(LIBRP_SWEEP_DIR)/build)
	rm -rf $(abspath $(LIBRP_FORMATTER_DIR)/build)
	rm -rf $(abspath $(LIBRP_HW_CALIB_DIR)/build)
	rm -rf $(abspath $(LIBRP_LA_DIR)/build)
	rm -rf $(abspath $(LIBRP_CALIB_DIR)/build)
	rm -rf $(abspath $(LIBRP_ARB_DIR)/build)
	rm -rf $(abspath $(LIBRP_UPDATER_DIR)/build)
	rm -rf $(abspath $(LIBRP_PTCC_DIR)/build)

	rm -rf $(abspath $(LIBRP_SYSTEM_DIR)/build)
	rm -rf $(abspath $(LIBRP_CLIENT_DIR)/build)
	rm -rf $(abspath $(LIBRP_WEBSOCKET_DIR)/build)

	rm -rf $(abspath $(LCR_DIR)/build)
	rm -rf $(abspath $(LA_DIR)/build)
	rm -rf $(abspath $(CALIB_DIR)/build)
	rm -rf $(abspath $(FILTER_CALIB_DIR)/build)
	rm -rf $(abspath $(BODE_DIR)/build)
	rm -rf $(abspath $(ACQUIRE_DIR)/build)
	rm -rf $(abspath $(ACQUIRE_P_DIR)/build)
	rm -rf $(abspath $(DAISY_TOOL_DIR)/build)
	rm -rf $(abspath $(GENERATOR_DIR)/build)
	rm -rf $(abspath $(LED_CONTROL_DIR)/build)
	rm -rf $(abspath $(UPDATER_DIR)/build)
	rm -rf $(abspath $(MONITOR_DIR)/build)
	rm -rf $(abspath $(PROFILES_DIR)/build)
	rm -rf $(abspath $(SPECTRUM_DIR)/build)
	rm -rf $(abspath $(LIBRPAPP_DIR)/build)
	rm -rf $(abspath $(E3_LED_CON_DIR)/build)
	rm -rf $(abspath $(PTCC_CONTROL_DIR)/build)


	rm -rf $(abspath $(APP_ECOSYSTEM_DIR)/build)
	rm -rf $(abspath $(APP_ARB_MANAGER_DIR)/build)
	rm -rf $(abspath $(APP_BA_PRO_DIR)/build)
	rm -rf $(abspath $(APP_CALIB_DIR)/build)
	rm -rf $(abspath $(APP_IMP_ANAL_DIR)/build)
	rm -rf $(abspath $(APP_LA_PRO_DIR)/build)
	rm -rf $(abspath $(APP_LCRMETER_DIR)/build)
	rm -rf $(abspath $(APP_MAIN_MENU_DIR)/build)
	rm -rf $(abspath $(APP_NETWORKMANAGER_DIR)/build)
	rm -rf $(abspath $(APP_SCOPEGENPRO_DIR)/build)
	rm -rf $(abspath $(APP_SCPIMANAGER_DIR)/build)
	rm -rf $(abspath $(APP_SPECTRUMPRO_DIR)/build)
	rm -rf $(abspath $(APP_UPDATER_DIR)/build)
	rm -rf $(abspath $(APP_JUPYTERMANAGER_DIR)/build)


	$(MAKE) -C $(NGINX_DIR) clean
	$(MAKE) -C $(APP_STREAMINGMANAGER_DIR) clean

	rm -rf $(DL)









