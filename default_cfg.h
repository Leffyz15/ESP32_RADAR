#pragma once

// Default radar config. It is copied to the ESP32 flash on first boot.
// After that, edit it from the web page (it is stored in /radar.cfg).
const char DEFAULT_CFG[] PROGMEM = R"cfg(% ***************************************************************
% V-LD3 Radar Tracking with classifier and 3D output
% ***************************************************************
% LONG RANGE TEST: chirp slope lowered from 75 to 37.5 MHz/us (was 9.993m max range, 0.098m resolution)
% fstart: 59GHz, bandwidth: ~0.768GHz (256 samples @ 12.5MHz)
% max. unambiguous range: ~20m (estimated, not verified)
% max. unambiguous velocity: 3.123m/s
% range resolution: ~0.195m (estimated), velocity resolution: 0.195m/s
% range bins: 128, doppler bins: 32
% azimuth bins: 16, elevation bins: 16
% FCC frame on time: 12.8ms, frame rate: 150ms
% ***************************************************************
sensorStop 0
channelCfg 7 3 0
chirpComnCfg 8 0 0 256 4 28 0
chirpTimingCfg 6 38 0 37.5 59
frameCfg 2 0 400 32 150 0
antGeometryCfg 1 0 0 1 1 2 1 1 0 2 1 3 2.5 2.5
guiMonitor 2 3 0 0 0 1 1 0 1 1 1
sigProcChainCfg 16 16 3 2 8 8 1 0.3
cfarCfg 2 8 4 3 0 9.5 0 0.5 0 1 1 1
aoaFovCfg -70 70 -40 40
rangeSelCfg 0.1 20.0
clutterRemoval 1
compRangeBiasAndRxChanPhase 0.0 1.00000 0.00000 -1.00000 0.00000 1.00000 0.00000 -1.00000 0.00000 1.00000 0.00000 -1.00000 0.00000
adcLogging 0
lowPowerCfg 1
factoryCalibCfg 0 1 40 0 0x1ff000
boundaryBox -10 10 0 20 -0.5 3
sensorPosition 0 0 2.0 0 0
staticBoundaryBox -9 9 0.5 20 0 3
gatingParam 3 2 2 2 4
stateParam 3 3 12 50 5 200
allocationParam 6 10 0.1 4 0.5 20
maxAcceleration 0.4 0.4 0.1
trackingCfg 1 2 100 5 61.4 191.8 100
presenceBoundaryBox -9 9 0.5 20 0 3
microDopplerCfg 1 0 0.5 0 1 1 12.5 87.5 1
classifierCfg 1 3 4
baudRate 1250000
sensorStart 0 0 0 0
)cfg";
