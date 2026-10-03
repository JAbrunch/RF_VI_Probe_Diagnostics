%% hw_cordic_validation.m
%
% Hardware validation for:
%
%   FIR packed I/Q
%       ->
%   CORDIC Translate
%       ->
%   Magnitude + Phase
%
% Test stimulus:
%   4 MHz sine
%   200 mVpp
%
% Known configuration:
%
% FIR output:
%   2 parallel paths
%   I = [45:0] of lower 48-bit field
%   Q = [45:0] of upper 48-bit field
%
% CORDIC input numerical format:
%   I/Q = fix46_44
%
% CORDIC:
%   Functional mode       = Translate
%   Input width           = 46
%   Output width          = 48
%   Phase format          = Scaled Radians
%   Compensation scaling  = enabled
%   Latency               = 63 clocks
%
% CORDIC output packing:
%   [47:0]  = magnitude
%   [95:48] = phase
%
% Output formats:
%   Magnitude = fix48_46
%   Phase     = fix48_45
%
% Therefore:
%
%   expected_mag_code =
%       sqrt(I^2 + Q^2) * 2^(46-44)
%       = 4 * sqrt(I^2 + Q^2)
%
%   expected_phase_code =
%       (atan2(Q,I)/pi) * 2^45
%
%   phase_deg =
%       phase_code / 2^45 * 180
%

clear;
clc;
close all;

%% ------------------------------------------------------------------------
% Configuration
% -------------------------------------------------------------------------

csv_file = fullfile( ...
    'captures', ...
    'hw_4MHz_200mVpp_CORDIC.csv');

CORDIC_LATENCY = 63;

FIR_FRAC_BITS       = 44;
CORDIC_MAG_FRAC     = 46;
CORDIC_PHASE_FRAC   = 45;

fs_clk = 100e6;

save_plots = true;

plot_dir = fullfile( ...
    'plots', ...
    'cordic_validation');

if save_plots && ~exist(plot_dir, 'dir')
    mkdir(plot_dir);
end
%% ------------------------------------------------------------------------
% Load ILA CSV
%
% Force ALL columns to string.
%
% Vivado CSV exports include a radix row:
%
%   Radix - UNSIGNED, UNSIGNED, ..., HEX, HEX, ...
%
% MATLAB otherwise tries to infer some columns as numeric and others as
% text, which makes later parsing inconsistent.
% -------------------------------------------------------------------------

opts = detectImportOptions( ...
    csv_file, ...
    'VariableNamingRule', ...
    'preserve');

opts = setvartype( ...
    opts, ...
    opts.VariableNames, ...
    'string');

T = readtable( ...
    csv_file, ...
    opts);

sample_col = ...
    'Sample in Buffer';

fir_data_col = ...
    'eclypse_test_i/fir_compiler_0_m_axis_data_tdata[95:0]';

fir_valid_col = ...
    'eclypse_test_i/fir_compiler_0_m_axis_data_tvalid';

cordic_data_col = ...
    'eclypse_test_i/cordic_0_m_axis_dout_tdata[95:0]';

cordic_valid_col = ...
    'eclypse_test_i/cordic_0_m_axis_dout_tvalid';

%% ------------------------------------------------------------------------
% Remove Vivado radix/type row
% -------------------------------------------------------------------------

sample_number = ...
    str2double(T.(sample_col));

numeric_rows = ...
    ~isnan(sample_number);

T = ...
    T(numeric_rows, :);

sample_number = ...
    sample_number(numeric_rows);

Ncapture = ...
    height(T);

fprintf('\n');
fprintf( ...
    'Loaded %d captured clock cycles.\n\n', ...
    Ncapture);

%% ------------------------------------------------------------------------
% Parse TVALID signals
% -------------------------------------------------------------------------

fir_valid = zeros(Ncapture,1);
cordic_valid = zeros(Ncapture,1);

for n = 1:Ncapture

    fir_valid(n) = ...
        hex2dec(char(T.(fir_valid_col)(n)));

    cordic_valid(n) = ...
        hex2dec(char(T.(cordic_valid_col)(n)));

end

%% ------------------------------------------------------------------------
% Unpack FIR {Q,I}
%
% FIR output:
%
%   [95:48] = Q field
%   [47:0]  = I field
%
% Each AXIS lane is 48 bits wide.
% Actual numerical data is signed 46-bit data with sign-extension/padding.
%
% Interpreting the full 48-bit lane as signed produces the same integer
% value because the padding bits are sign-extension bits.
% -------------------------------------------------------------------------

I_fir = zeros(Ncapture,1);
Q_fir = zeros(Ncapture,1);

for n = 1:Ncapture

    word = clean_hex_word( ...
        T.(fir_data_col)(n), ...
        24);

    q_hex = word(1:12);
    i_hex = word(13:24);

    I_fir(n) = ...
        hex48_to_signed(i_hex);

    Q_fir(n) = ...
        hex48_to_signed(q_hex);

end

%% ------------------------------------------------------------------------
% Unpack CORDIC {phase,magnitude}
%
% CORDIC output:
%
%   [95:48] = phase
%   [47:0]  = magnitude
% -------------------------------------------------------------------------

mag_hw = zeros(Ncapture,1);
phase_hw_code = zeros(Ncapture,1);

for n = 1:Ncapture

    word = clean_hex_word( ...
        T.(cordic_data_col)(n), ...
        24);

    phase_hex = word(1:12);
    mag_hex   = word(13:24);

    mag_hw(n) = ...
        hex48_to_signed(mag_hex);

    phase_hw_code(n) = ...
        hex48_to_signed(phase_hex);

end

%% ------------------------------------------------------------------------
% Locate valid FIR and CORDIC transactions
% -------------------------------------------------------------------------

fir_events = ...
    find(fir_valid == 1);

cordic_events = ...
    find(cordic_valid == 1);

fir_event_samples = ...
    sample_number(fir_events);

cordic_event_samples = ...
    sample_number(cordic_events);

fprintf('Raw valid counts\n');
fprintf('----------------\n');
fprintf('FIR valid samples:    %d\n', length(fir_events));
fprintf('CORDIC valid samples: %d\n\n', length(cordic_events));

%% ------------------------------------------------------------------------
% Align FIR inputs with CORDIC outputs
%
% The configured CORDIC latency is exactly 63 clocks.
%
% Therefore:
%
%       FIR sample N
%
% produces:
%
%       CORDIC sample N + 63
%
% Equivalently:
%
%       expected FIR sample =
%           CORDIC sample - 63
%
% We align using the actual Vivado "Sample in Buffer" values instead of
% relying on MATLAB table row positions.
% -------------------------------------------------------------------------

expected_fir_samples = ...
    cordic_event_samples - CORDIC_LATENCY;

[matched, fir_event_location] = ...
    ismember( ...
        expected_fir_samples, ...
        fir_event_samples);

cordic_indices = ...
    cordic_events(matched);

fir_indices = ...
    fir_events( ...
        fir_event_location(matched));

N = length(fir_indices);

fprintf('Alignment\n');
fprintf('---------\n');
fprintf('CORDIC latency:       %d clocks\n', CORDIC_LATENCY);
fprintf('Comparable samples:   %d\n\n', N);

if N == 0

    error( ...
        ['No aligned FIR/CORDIC samples found. ', ...
         'Check TVALID signals and CORDIC latency.']);

end

%% ------------------------------------------------------------------------
% Verify measured latency
% -------------------------------------------------------------------------

measured_latency = ...
    sample_number(cordic_indices) - ...
    sample_number(fir_indices);

fprintf('Measured latency values: ');

fprintf( ...
    '%d ', ...
    unique(measured_latency));

fprintf('\n\n');

if any(measured_latency ~= CORDIC_LATENCY)

    warning( ...
        'Not all aligned transactions have the expected latency.');

end

fprintf('First matched transactions\n');
fprintf('--------------------------\n');

for k = 1:min(5,N)

    fprintf( ...
        'FIR sample %d -> CORDIC sample %d\n', ...
        sample_number(fir_indices(k)), ...
        sample_number(cordic_indices(k)));

end

fprintf('\n');

%% ------------------------------------------------------------------------
% Extract aligned hardware values
% -------------------------------------------------------------------------

I = ...
    I_fir(fir_indices);

Q = ...
    Q_fir(fir_indices);

mag_measured = ...
    mag_hw(cordic_indices);

phase_code_measured = ...
    phase_hw_code(cordic_indices);

%% ------------------------------------------------------------------------
% MATLAB magnitude reference
%
% CORDIC input:
%
%       x_real = I_code / 2^44
%       y_real = Q_code / 2^44
%
% Ideal vector magnitude:
%
%       R = sqrt(x_real^2 + y_real^2)
%
% CORDIC magnitude output is fix48_46:
%
%       R_code = R * 2^46
%
% Therefore:
%
%       R_code
%       =
%       sqrt(I_code^2 + Q_code^2)
%       * 2^(46 - 44)
%
%       =
%       4 * sqrt(I_code^2 + Q_code^2)
% -------------------------------------------------------------------------

mag_reference = ...
    hypot(I,Q) .* ...
    2^(CORDIC_MAG_FRAC - FIR_FRAC_BITS);

mag_error_codes = ...
    mag_measured - ...
    mag_reference;

mag_relative_error_pct = ...
    100 .* ...
    mag_error_codes ./ ...
    mag_reference;

%% ------------------------------------------------------------------------
% MATLAB phase reference
%
% CORDIC configured for Scaled Radians:
%
%       scaled phase =
%           atan2(Q,I) / pi
%
% Phase output format:
%
%       fix48_45
%
% Therefore:
%
%       phase_code =
%           atan2(Q,I)/pi * 2^45
%
% Conversion back to degrees:
%
%       phase_deg =
%           phase_code / 2^45 * 180
% -------------------------------------------------------------------------

phase_reference_rad = ...
    atan2(Q,I);

phase_reference_deg = ...
    rad2deg(phase_reference_rad);

phase_code_reference = ...
    (phase_reference_rad ./ pi) .* ...
    2^CORDIC_PHASE_FRAC;

phase_measured_deg = ...
    phase_code_measured ./ ...
    2^CORDIC_PHASE_FRAC .* ...
    180;

%% ------------------------------------------------------------------------
% Phase errors
%
% Wrap error into [-180,+180) so a +/-180 boundary crossing does not
% appear as a huge numerical error.
% -------------------------------------------------------------------------

phase_error_deg = ...
    mod( ...
        phase_measured_deg - ...
        phase_reference_deg + 180, ...
        360) ...
    - 180;

phase_error_codes = ...
    phase_code_measured - ...
    phase_code_reference;

%% ------------------------------------------------------------------------
% Transaction/time axis
% -------------------------------------------------------------------------

transaction = ...
    (0:N-1).';

t = ...
    ( ...
        sample_number(cordic_indices) - ...
        sample_number(cordic_indices(1)) ...
    ) ./ fs_clk;

t_us = ...
    t .* 1e6;

%% ------------------------------------------------------------------------
% Statistics
% -------------------------------------------------------------------------

fprintf('Magnitude Validation\n');
fprintf('--------------------\n');

fprintf( ...
    'Mean MATLAB magnitude code: %.12e\n', ...
    mean(mag_reference));

fprintf( ...
    'Mean CORDIC magnitude code: %.12e\n', ...
    mean(mag_measured));

fprintf( ...
    'Maximum absolute error:     %.9f codes\n', ...
    max(abs(mag_error_codes)));

fprintf( ...
    'Mean absolute error:        %.9f codes\n', ...
    mean(abs(mag_error_codes)));

fprintf( ...
    'Maximum relative error:     %.12e %%\n\n', ...
    max(abs(mag_relative_error_pct)));

fprintf('Phase Validation\n');
fprintf('----------------\n');

fprintf( ...
    'Mean MATLAB phase:          %.12f deg\n', ...
    mean(phase_reference_deg));

fprintf( ...
    'Mean CORDIC phase:          %.12f deg\n', ...
    mean(phase_measured_deg));

fprintf( ...
    'Maximum phase error:        %.12e deg\n', ...
    max(abs(phase_error_deg)));

fprintf( ...
    'Mean absolute phase error:  %.12e deg\n', ...
    mean(abs(phase_error_deg)));

fprintf( ...
    'Maximum phase error:        %.6f output codes\n\n', ...
    max(abs(phase_error_codes)));

%% ------------------------------------------------------------------------
% PASS / CHECK summary
% -------------------------------------------------------------------------

fprintf('Validation Summary\n');
fprintf('------------------\n');

if max(abs(mag_error_codes)) < 2

    fprintf( ...
        'PASS: Magnitude agrees within 2 output codes.\n');

else

    fprintf( ...
        'CHECK: Magnitude error exceeds 2 output codes.\n');

end

if max(abs(phase_error_codes)) < 3

    fprintf( ...
        'PASS: Phase agrees within 3 output codes.\n');

else

    fprintf( ...
        'CHECK: Phase error exceeds 3 output codes.\n');

end

fprintf('\n');

%% ------------------------------------------------------------------------
% Plot 1 - Magnitude MATLAB vs hardware
% -------------------------------------------------------------------------

figure;

plot( ...
    transaction, ...
    mag_reference, ...
    'LineWidth', 1.4);

hold on;

plot( ...
    transaction, ...
    mag_measured, ...
    '--', ...
    'LineWidth', 1.2);

grid on;

xlabel('CORDIC Output Transaction');
ylabel('Magnitude Code');

title( ...
    'CORDIC Magnitude Validation - MATLAB vs Hardware');

legend( ...
    'MATLAB Reference', ...
    'CORDIC Hardware', ...
    'Location', ...
    'best');

if save_plots

    exportgraphics( ...
        gcf, ...
        fullfile( ...
            plot_dir, ...
            'cordic_magnitude_validation.png'), ...
        'Resolution', ...
        300);

end

%% ------------------------------------------------------------------------
% Plot 2 - Magnitude error in output codes
% -------------------------------------------------------------------------

figure;

plot( ...
    transaction, ...
    mag_error_codes, ...
    '.-');

grid on;

xlabel('CORDIC Output Transaction');
ylabel('Magnitude Error (codes)');

title( ...
    'CORDIC Magnitude Error');

yline(0,'--');

if save_plots

    exportgraphics( ...
        gcf, ...
        fullfile( ...
            plot_dir, ...
            'cordic_magnitude_error.png'), ...
        'Resolution', ...
        300);

end

%% ------------------------------------------------------------------------
% Plot 3 - Phase MATLAB vs hardware
% -------------------------------------------------------------------------

figure;

plot( ...
    transaction, ...
    phase_reference_deg, ...
    'LineWidth', ...
    1.4);

hold on;

plot( ...
    transaction, ...
    phase_measured_deg, ...
    '--', ...
    'LineWidth', ...
    1.2);

grid on;

xlabel('CORDIC Output Transaction');
ylabel('Phase (degrees)');

title( ...
    'CORDIC Phase Validation - MATLAB vs Hardware');

legend( ...
    'MATLAB atan2(Q,I)', ...
    'CORDIC Hardware', ...
    'Location', ...
    'best');

if save_plots

    exportgraphics( ...
        gcf, ...
        fullfile( ...
            plot_dir, ...
            'cordic_phase_validation.png'), ...
        'Resolution', ...
        300);

end

%% ------------------------------------------------------------------------
% Plot 4 - Phase error
% -------------------------------------------------------------------------

figure;

plot( ...
    transaction, ...
    phase_error_deg, ...
    '.-');

grid on;

xlabel('CORDIC Output Transaction');
ylabel('Phase Error (degrees)');

title( ...
    'CORDIC Phase Error');

yline(0,'--');

if save_plots

    exportgraphics( ...
        gcf, ...
        fullfile( ...
            plot_dir, ...
            'cordic_phase_error.png'), ...
        'Resolution', ...
        300);

end

%% ------------------------------------------------------------------------
% Plot 5 - FIR I/Q plane
% -------------------------------------------------------------------------

figure;

plot( ...
    I, ...
    Q, ...
    '.-');

grid on;
axis equal;

xlabel('Filtered I Code');
ylabel('Filtered Q Code');

title( ...
    'CORDIC Input I/Q Plane');

if save_plots

    exportgraphics( ...
        gcf, ...
        fullfile( ...
            plot_dir, ...
            'cordic_input_iq_plane.png'), ...
        'Resolution', ...
        300);

end

%% ------------------------------------------------------------------------
% Plot 6 - Phase versus elapsed time
%
% Useful for observing slow FG-vs-DDS phase drift.
% -------------------------------------------------------------------------

figure;

plot( ...
    t_us, ...
    phase_measured_deg, ...
    '.-');

grid on;

xlabel('Elapsed Time (\mus)');
ylabel('CORDIC Phase (degrees)');

title( ...
    'Measured Baseband Phase vs Time');

if save_plots

    exportgraphics( ...
        gcf, ...
        fullfile( ...
            plot_dir, ...
            'cordic_phase_vs_time.png'), ...
        'Resolution', ...
        300);

end

%% ------------------------------------------------------------------------
% Save aligned numerical results
% -------------------------------------------------------------------------

results = table( ...
    transaction, ...
    sample_number(fir_indices), ...
    sample_number(cordic_indices), ...
    I, ...
    Q, ...
    mag_reference, ...
    mag_measured, ...
    mag_error_codes, ...
    mag_relative_error_pct, ...
    phase_reference_deg, ...
    phase_measured_deg, ...
    phase_error_deg, ...
    phase_code_reference, ...
    phase_code_measured, ...
    phase_error_codes, ...
    'VariableNames', { ...
        'Transaction', ...
        'FIR_Sample', ...
        'CORDIC_Sample', ...
        'I_FIR', ...
        'Q_FIR', ...
        'Magnitude_MATLAB', ...
        'Magnitude_CORDIC', ...
        'Magnitude_Error_Codes', ...
        'Magnitude_Error_Percent', ...
        'Phase_MATLAB_deg', ...
        'Phase_CORDIC_deg', ...
        'Phase_Error_deg', ...
        'Phase_Code_MATLAB', ...
        'Phase_Code_CORDIC', ...
        'Phase_Error_Codes' ...
    });

if save_plots

    writetable( ...
        results, ...
        fullfile( ...
            plot_dir, ...
            'cordic_validation_results.csv'));

end

fprintf( ...
    'Validation complete.\n');

if save_plots

    fprintf( ...
        'Plots/results saved to:\n%s\n\n', ...
        plot_dir);

end

%% ========================================================================
% Local functions
% ========================================================================

function value = hex48_to_signed(hex_string)

    % 48-bit values are below MATLAB double's exact integer limit (2^53).

    hex_string = ...
        char(hex_string);

    hex_string = ...
        strtrim(hex_string);

    if startsWith(lower(hex_string), '0x')
        hex_string = hex_string(3:end);
    end

    u = ...
        hex2dec(hex_string);

    if u >= 2^47

        value = ...
            u - 2^48;

    else

        value = ...
            u;

    end

end


function word = clean_hex_word(input_string, num_hex_digits)

    word = ...
        char(input_string);

    word = ...
        strtrim(word);

    if startsWith(lower(word), '0x')
        word = word(3:end);
    end

    if length(word) < num_hex_digits

        word = ...
            [ ...
                repmat( ...
                    '0', ...
                    1, ...
                    num_hex_digits - length(word)), ...
                word ...
            ];

    elseif length(word) > num_hex_digits

        % Keep least-significant requested digits if Vivado prepends
        % anything unexpected.
        word = ...
            word( ...
                end-num_hex_digits+1:end);

    end

end