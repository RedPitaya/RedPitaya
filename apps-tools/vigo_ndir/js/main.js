// VIGO NDIR gas detection demo: page logic.
//
// The back end (src/main.cpp) sends only the parameters that changed. They are
// merged into P, and one render pass per animation frame draws the whole page
// from P, so the page never depends on the order the parameters arrive in.

(function(APP, $, undefined) {

    var CHANNELS = ['IN1', 'IN2'];
    var GAS_THRESHOLD = 5;        // %: the card shows GAS DETECTED above it (visual only, D12)
    var HISTORY_MS = 60000;       // plot span
    var CAL_MESSAGE_MS = 15000;   // how long the calibration outcome stays in the status line

    var P = {};                   // last value of every back end parameter
    var history = { IN1: [], IN2: [] };  // {t, v}; v = null breaks the trace
    var lastSeq = null;
    var lastPointTime = 0;
    var wasCalibrating = false;
    var calMessage = null;        // {text, cls, until}
    var calCounter = 0;
    var renderPending = false;

    APP.param_callbacks = {};

    var val = function(name, def) {
        return P[name] === undefined ? def : P[name];
    };

    var send = function(values) {
        for (var name in values) {
            CLIENT.parametersCache[name] = { value: values[name] };
        }
        CLIENT.sendParameters();
    };

    var scheduleRender = function() {
        if (!renderPending) {
            renderPending = true;
            window.requestAnimationFrame(render);
        }
    };

    APP.onParameters = function(params) {
        for (var name in params) {
            if (params[name] && params[name].value !== undefined) {
                P[name] = params[name].value;
            }
        }
        scheduleRender();
    };

    /* ---------- formatting ---------- */

    var fmtMv = function(mv) {
        if (!(mv > 0)) {
            return '—';
        }
        if (mv < 10) {
            return mv.toFixed(2) + ' mV';
        }
        return (mv < 1000 ? mv.toFixed(1) : mv.toFixed(0)) + ' mV';
    };

    var pad2 = function(n) {
        return (n < 10 ? '0' : '') + n;
    };

    var fmtCalTime = function(unix) {
        if (!(unix > 0)) {
            return 'never';
        }
        var d = new Date(unix * 1000);
        var now = new Date();
        var hm = pad2(d.getHours()) + ':' + pad2(d.getMinutes());
        if (d.toDateString() === now.toDateString()) {
            return 'today ' + hm;
        }
        return d.getFullYear() + '-' + pad2(d.getMonth() + 1) + '-' + pad2(d.getDate()) + ' ' + hm;
    };

    var gainText = function(g) {
        return g === 1 ? '1:1' : '1:20';
    };

    var isSignallab = function() {
        return String(val('BOARD_NAME', '')).indexOf('SIGNALlab') >= 0;
    };

    /* ---------- per channel view ---------- */

    var channelView = function(ch) {
        var state = val('NDIR_' + ch + '_STATE', 'STOPPED');
        var pct = val('NDIR_' + ch + '_PERCENT', -1);
        var gain = val('NDIR_GAIN_' + ch, 20);
        var v = { state: state, value: null, strip: state, stripCls: '', cardCls: '', overlay: null, dim: false, hideTrace: false };
        switch (state) {
            case 'MEASURING':
                if (pct >= 0) {
                    v.value = pct;
                }
                if (pct >= GAS_THRESHOLD) {
                    v.strip = 'GAS DETECTED';
                    v.stripCls = 'gas';
                    v.cardCls = 'gas';
                } else {
                    v.strip = 'CLEAN AIR';
                }
                break;
            case 'CALIBRATING':
                v.stripCls = 'cal';
                v.dim = true;
                v.overlay = { title: 'CALIBRATING', text: 'Keep the optical path free of gas.', cls: 'warn' };
                break;
            case 'WARMING_UP':
                v.strip = 'WARMING UP';
                v.stripCls = 'warn';
                v.dim = true;
                v.overlay = { title: 'WARMING UP', text: 'The emitter settles for a few periods after RUN or a settings change.', cls: 'warn' };
                break;
            case 'NOT_CALIBRATED':
                v.strip = 'NOT CALIBRATED';
                v.overlay = {
                    title: 'WAITING FOR CALIBRATION',
                    text: 'No baseline for this input gain and modulation frequency. With clean air in the optical path, press CALIBRATE.',
                    cls: ''
                };
                break;
            case 'NO_SIGNAL':
                v.strip = 'NO SIGNAL';
                v.stripCls = v.cardCls = 'fault';
                v.overlay = {
                    title: 'NO SIGNAL ON ' + ch,
                    text: 'Amplitude is below 5 mV. Check the emitter power, the detector module and the SMA cable.',
                    cls: 'error'
                };
                break;
            case 'CLIPPED':
                v.strip = 'CLIPPED';
                v.stripCls = v.cardCls = 'fault';
                v.overlay = {
                    title: 'INPUT CLIPPED ON ' + ch,
                    text: val('NDIR_HAS_LV_HV', false) && gain === 1
                        ? 'The signal is above the ±1 V range. Set the input gain to 1:20' + (isSignallab() ? '.' : ' and the input jumper to HV.')
                        : 'The signal is above the input range. Lower the detector output.',
                    cls: 'error'
                };
                break;
            case 'NO_TRIGGER':
                v.strip = 'NO TRIGGER';
                v.stripCls = v.cardCls = 'fault';
                v.overlay = {
                    title: 'NO TRIGGER',
                    text: isSignallab()
                        ? 'The modulation edges do not reach the TRIG connector. Wire E1 pin 3 (DIO0_P) to TRIG.'
                        : 'The modulation edges do not reach the trigger input. Nothing else may drive E1 pin 3 (DIO0_P).',
                    cls: 'error'
                };
                break;
            case 'BAD_INPUT':
                v.strip = 'INPUT ERROR';
                v.stripCls = v.cardCls = 'fault';
                v.overlay = { title: 'INPUT ERROR', text: 'The ADC data could not be read.', cls: 'error' };
                break;
            default:
                v.strip = 'STOPPED';
                break;
        }
        v.hideTrace = state === 'NOT_CALIBRATED' || v.cardCls === 'fault';
        return v;
    };

    var tracePath = function(points, now) {
        var d = '';
        var pen = false;
        for (var i = 0; i < points.length; i++) {
            var p = points[i];
            if (p.v === null) {
                pen = false;
                continue;
            }
            var x = 600 - (now - p.t) * 600 / HISTORY_MS;
            var y = 200 - Math.max(0, Math.min(100, p.v)) * 2;
            // "h0" after a move draws a lone point as a dot (round caps).
            d += (pen ? 'L' : 'M') + x.toFixed(1) + ' ' + y.toFixed(1) + (pen ? '' : 'h0');
            pen = true;
        }
        return d;
    };

    var drawChannel = function(ch, v, now) {
        var root = $('#ch_' + ch);
        var gain = val('NDIR_GAIN_' + ch, 20);

        // As in the design: no trace under a fault or a missing baseline, the
        // overlay text must stay readable.
        root.find('.trace').attr('d', v.hideTrace ? '' : tracePath(history[ch], now));
        root.find('.plot').toggleClass('dim', v.dim);
        var ov = root.find('.overlay');
        if (v.overlay) {
            ov.prop('hidden', false);
            ov.find('.overlay-title').text(v.overlay.title).attr('class', 'overlay-title ' + v.overlay.cls);
            ov.find('.overlay-text').text(v.overlay.text);
        } else {
            ov.prop('hidden', true);
        }

        root.find('.card').attr('class', 'card ' + v.cardCls);
        root.find('.card-gain').text(gainText(gain)).prop('hidden', !val('NDIR_HAS_LV_HV', false));
        root.find('.card-value .value').text(v.value === null ? '—' : v.value.toFixed(1));
        root.find('.gauge-fill').css('width', (v.value === null ? 0 : Math.max(0, Math.min(100, v.value))) + '%');
        root.find('.card-state').text(v.strip).attr('class', 'card-state ' + v.stripCls);
        root.find('.amp').text(fmtMv(val('NDIR_' + ch + '_AMP_MV', 0)));
        root.find('.base').text(fmtMv(val('NDIR_' + ch + '_A0_MV', 0)));
    };

    /* ---------- history ---------- */

    var recordHistory = function(views, now) {
        var running = val('NDIR_RUNNING', false);
        var seq = val('NDIR_SEQ', null);
        var fmod = val('NDIR_FMOD', 1);
        if (running && seq !== null && seq !== lastSeq) {
            // A gap longer than a few periods (STOP, missed edges) breaks the trace.
            var gap = lastPointTime > 0 && now - lastPointTime > 3000 / fmod;
            CHANNELS.forEach(function(ch) {
                var v = views[ch];
                if (gap) {
                    history[ch].push({ t: now, v: null });
                }
                history[ch].push({ t: now, v: v.state === 'MEASURING' && v.value !== null ? v.value : null });
            });
            lastPointTime = now;
        }
        lastSeq = seq;
        CHANNELS.forEach(function(ch) {
            var h = history[ch];
            while (h.length > 0 && now - h[0].t > HISTORY_MS + 2000) {
                h.shift();
            }
        });
    };

    /* ---------- status line ---------- */

    var CAL_REASON = {
        UNSTABLE: 'signal unstable',
        NO_SIGNAL: 'no signal',
        CLIPPED: 'input clipped',
        ABORTED: 'aborted',
        NONE: 'not run'
    };

    var watchCalibration = function(now) {
        var calibrating = val('NDIR_CAL_TOTAL', 0) > 0;
        if (wasCalibrating && !calibrating && val('NDIR_RUNNING', false)) {
            var failed = CHANNELS.filter(function(ch) {
                return val('NDIR_' + ch + '_CAL_RESULT', 'NONE') !== 'OK';
            });
            if (failed.length === 0) {
                calMessage = { text: 'Calibration done: new baseline on IN1 and IN2', cls: 'ok', until: now + CAL_MESSAGE_MS };
            } else {
                var parts = failed.map(function(ch) {
                    var r = val('NDIR_' + ch + '_CAL_RESULT', 'NONE');
                    return ch + ' (' + (CAL_REASON[r] || r.toLowerCase()) + ')';
                });
                calMessage = {
                    text: 'Calibration failed on ' + parts.join(', ') + '; the previous baseline is kept',
                    cls: 'warn',
                    until: now + CAL_MESSAGE_MS
                };
            }
        }
        if (calibrating || !val('NDIR_RUNNING', false)) {
            calMessage = null;
        }
        wasCalibrating = calibrating;
    };

    var statusView = function(views, now) {
        var running = val('NDIR_RUNNING', false);
        var error = val('NDIR_ERROR', '');
        var withState = function(state) {
            return CHANNELS.filter(function(ch) { return views[ch].state === state; });
        };
        if (error) {
            return { text: 'Error: ' + error, cls: 'error' };
        }
        if (!running) {
            return { text: 'Stopped, emitter off', cls: 'idle' };
        }
        if (withState('NO_TRIGGER').length > 0) {
            return { text: 'No trigger: the modulation edges are not seen on ' + (isSignallab() ? 'the TRIG connector' : 'E1 pin 3 (DIO0_P)'), cls: 'error' };
        }
        if (val('NDIR_WARMUP_LEFT', 0) > 0) {
            var n = val('NDIR_WARMUP_LEFT', 0);
            return { text: 'Warming up: ' + n + (n === 1 ? ' period' : ' periods') + ' left', cls: 'warn' };
        }
        if (val('NDIR_CAL_TOTAL', 0) > 0) {
            return { text: 'Calibrating: keep the optical path free of gas', cls: 'warn', progress: true };
        }
        var faults = [];
        [['NO_SIGNAL', 'No signal on '], ['CLIPPED', 'Input clipped on '], ['BAD_INPUT', 'Input error on ']].forEach(function(f) {
            var chs = withState(f[0]);
            if (chs.length > 0) {
                faults.push(f[1] + chs.join(' and '));
            }
        });
        if (faults.length > 0) {
            return { text: faults.join('; '), cls: 'error' };
        }
        if (calMessage && now < calMessage.until) {
            return { text: calMessage.text, cls: calMessage.cls };
        }
        if (withState('NOT_CALIBRATED').length > 0) {
            return { text: 'Not calibrated: with clean air in the optical path, press CALIBRATE', cls: 'idle' };
        }
        return { text: 'Measuring', cls: 'ok' };
    };

    var drawStatus = function(views, now) {
        var s = statusView(views, now);
        $('#status').attr('class', 'status ' + s.cls);
        $('#status .status-text').text(s.text);
        var prog = $('#status .status-progress');
        if (s.progress) {
            var total = Math.max(1, val('NDIR_CAL_TOTAL', 4));
            var done = Math.min(total, val('NDIR_CAL_DONE', 0));
            prog.prop('hidden', false);
            prog.find('.bar-fill').css('width', (done / total * 100) + '%');
            prog.find('.bar-text').text('period ' + Math.min(total, done + 1) + ' / ' + total);
        } else {
            prog.prop('hidden', true);
        }
        $('#board_name').text(val('BOARD_NAME', '') || '—');
        $('#last_cal').text(fmtCalTime(Math.max(val('NDIR_IN1_CAL_TIME', 0), val('NDIR_IN2_CAL_TIME', 0))));
        $('#emitter').text(val('NDIR_EMITTER', false) ? val('NDIR_FMOD', 1) + ' Hz' : 'off');
    };

    /* ---------- navbar ---------- */

    var drawNavbar = function() {
        var known = P['NDIR_RUNNING'] !== undefined;
        var running = val('NDIR_RUNNING', false);
        var calibrating = val('NDIR_CAL_TOTAL', 0) > 0;
        $('#run_btn').prop('disabled', !known).text(running ? 'STOP' : 'RUN').toggleClass('stop', running);
        $('#calibrate_btn').prop('disabled', !known || !running || calibrating).toggleClass('active', calibrating);

        var lvhv = val('NDIR_HAS_LV_HV', false);
        $('#gain_group').prop('hidden', !lvhv);
        $('#gain_note').text(!lvhv ? 'Recalibrate after a frequency change.' : isSignallab()
            ? '1:1 = LV, ±1 V. 1:20 = HV, ±20 V. The app switches the input attenuator. Recalibrate after any change here.'
            : '1:1 = LV, ±1 V. 1:20 = HV, ±20 V. Must match the input jumpers on the board. Recalibrate after any change here.');
        CHANNELS.forEach(function(ch) {
            var g = gainText(val('NDIR_GAIN_' + ch, 20));
            $('#settings_menu .settings-row[data-input="' + ch + '"] button').each(function() {
                $(this).toggleClass('on', $(this).data('gain') === g).attr('aria-pressed', $(this).data('gain') === g);
            });
        });
        var f = String(val('NDIR_FMOD', 1));
        $('#freq_row button').each(function() {
            $(this).toggleClass('on', String($(this).data('freq')) === f).attr('aria-pressed', String($(this).data('freq')) === f);
        });
    };

    /* ---------- render ---------- */

    function render() {
        renderPending = false;
        var now = Date.now();
        var views = {};
        CHANNELS.forEach(function(ch) {
            views[ch] = channelView(ch);
        });
        recordHistory(views, now);
        watchCalibration(now);
        CHANNELS.forEach(function(ch) {
            drawChannel(ch, views[ch], now);
        });
        drawStatus(views, now);
        drawNavbar();
    }

    /* ---------- controls ---------- */

    var setMenuOpen = function(open) {
        $('#settings_menu').prop('hidden', !open);
        $('#settings_btn').attr('aria-expanded', open ? 'true' : 'false');
    };

    /* The help text follows the board: SIGNALlab has its trigger on the TRIG connector and no jumpers. */
    var setHelpOpen = function(open) {
        if (open) {
            var ext = isSignallab();
            var lvhv = val('NDIR_HAS_LV_HV', false);
            $('#help_panel .help-trig-dio').prop('hidden', ext);
            $('#help_panel .help-trig-ext').prop('hidden', !ext);
            $('#help_panel .help-gain-jumper').prop('hidden', !lvhv || ext);
            $('#help_panel .help-gain-app').prop('hidden', !lvhv || !ext);
            $('#help_panel .help-notrig').text(ext
                ? 'No modulation edges on the TRIG connector: check the cable from E1 pin 3'
                : 'No modulation edges on E1 pin 3: nothing else may drive it');
        }
        $('#help_panel').prop('hidden', !open);
    };

    APP.initControls = function() {
        $('#settings_btn').on('click', function(e) {
            e.stopPropagation();
            setMenuOpen($('#settings_menu').prop('hidden'));
        });
        $('#settings_menu').on('click', function(e) {
            e.stopPropagation();
        });
        $(document).on('click', function() {
            setMenuOpen(false);
        });
        $(document).on('keydown', function(e) {
            if (e.key === 'Escape') {
                setMenuOpen(false);
                setHelpOpen(false);
            }
        });

        $('#settings_menu .settings-row[data-input] .seg button').on('click', function() {
            var ch = $(this).closest('.settings-row').data('input');
            var g = $(this).data('gain') === '1:1' ? 1 : 20;
            var values = {};
            values['NDIR_GAIN_' + ch] = g;
            send(values);
        });
        $('#freq_row .seg button').on('click', function() {
            send({ NDIR_FMOD: Number($(this).data('freq')) });
        });

        $('#run_btn').on('click', function() {
            send({ NDIR_RUN: !val('NDIR_RUNNING', false) });
        });
        $('#calibrate_btn').on('click', function() {
            // Every new value is one request (src/main.cpp).
            calCounter = Math.max(calCounter, val('NDIR_CALIBRATE', 0)) + 1;
            send({ NDIR_CALIBRATE: calCounter });
        });
        $('#help_btn').on('click', function(e) {
            e.preventDefault();
            e.stopPropagation();
            setMenuOpen(false);
            setHelpOpen(true);
        });
        $('#help_close').on('click', function() {
            setHelpOpen(false);
        });
        $('#help_panel').on('click', function(e) {
            if (e.target === this) {
                setHelpOpen(false);
            }
        });

        // Keep the plots moving while no new period arrives (e.g. after STOP).
        setInterval(scheduleRender, 250);
    };

}(window.APP = window.APP || {}, jQuery));

$(function() {
    APP.initControls();
});
