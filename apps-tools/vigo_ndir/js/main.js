// VIGO NDIR gas detection demo: page logic.
// Stage 1: settings menu (local only), board name from the back end.

(function(APP, $, undefined) {

    APP.param_callbacks = {};

    APP.param_callbacks['BOARD_NAME'] = function(params) {
        $('#board_name').text(params['BOARD_NAME'].value || '—');
    };

    var setMenuOpen = function(open) {
        $('#settings_menu').prop('hidden', !open);
        $('#settings_btn').attr('aria-expanded', open ? 'true' : 'false');
    };

    APP.initSettings = function() {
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
            }
        });

        // Input gain per channel; shown next to the input name on the card.
        $('#settings_menu .settings-row[data-input] .seg button').on('click', function() {
            var row = $(this).closest('.settings-row');
            row.find('button').removeClass('on');
            $(this).addClass('on');
            $('#ch_' + row.data('input') + ' .card-gain').text($(this).data('gain'));
        });

        $('#freq_row .seg button').on('click', function() {
            $('#freq_row button').removeClass('on');
            $(this).addClass('on');
        });
    };

}(window.APP = window.APP || {}, jQuery));

$(function() {
    APP.initSettings();
});
