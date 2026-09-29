%% hw_fir_validation.m
% Hardware validation for the implemented Vivado FIR Compiler.
%
% This script:
%   1) Loads a Vivado ILA CSV capture.
%   2) Loads the exact signed 16-bit FIR coefficient codes used by Vivado.
%   3) Recomputes the FIR output from the captured i_mixed samples.
%   4) Automatically finds the FIR Compiler implementation latency.
%   5) Performs an exact integer, sample-for-sample comparison.
%   6) Saves plots and a CSV summary as verification evidence.
%
% Expected project layout:
%
%   matlab/
%     hw_fir_validation.m
%     captures/
%       hw_fir_LPF_4MHz_200mVpp.csv
%     vectors/
%       fir_coefficients_16b.mem
%
% The captured FIR output is the raw fixed-point accumulator result.
% Coefficients are signed 16-bit with 19 fractional bits.
% Therefore FIR output / 2^19 is in approximately the same numerical
% scale as the mixer input, which is useful for visualization only.
%
% IMPORTANT:
% The FIR was already running before the ILA capture began. Therefore
% the first 66 modeled samples cannot be compared because their complete
% 67-tap input history is not contained in the capture.

clear;
clc;
close all;

%% ------------------------------------------------------------------------
% Configuration
% -------------------------------------------------------------------------

FS_HZ = 100e6;

NUM_TAPS        = 67;
COEFF_WIDTH     = 16;
COEFF_FRAC_BITS = 19;

MAX_LATENCY_SEARCH = 128;

script_dir = fileparts(mfilename('fullpath'));

if isempty(script_dir)
    script_dir = pwd;
end

capture_file = fullfile( ...
    script_dir, ...
    'captures', ...
    'hw_fir_LPF_4MHz_200mVpp.csv');

coeff_file = fullfile( ...
    script_dir, ...
    'vectors', ...
    'fir_coefficients_16b.mem');

results_dir = fullfile( ...
    script_dir, ...
    'captures', ...
    'fir_validation_results');

if ~exist(results_dir, 'dir')
    mkdir(results_dir);
end


%% ------------------------------------------------------------------------
% Load Vivado ILA capture
% -------------------------------------------------------------------------

ila = read_vivado_ila_csv(capture_file);

sample_index = ila.sample_index;

i_mixed = ila.i_mixed;

input_valid = ila.input_valid;
input_ready = ila.input_ready;

fir_output = ila.fir_output;
output_valid = ila.output_valid;

N = length(i_mixed);

fprintf('Hardware FIR validation\n');
fprintf('=======================\n\n');

fprintf('Capture file:\n%s\n\n', capture_file);
fprintf('Captured samples: %d\n', N);


%% ------------------------------------------------------------------------
% Verify the captured AXI stream was continuous
% -------------------------------------------------------------------------

input_accepted = input_valid & input_ready;

num_input_accepted = nnz(input_accepted);
num_output_valid   = nnz(output_valid);

fprintf('Accepted FIR input samples: %d / %d\n', ...
    num_input_accepted, N);

fprintf('Valid FIR output samples:   %d / %d\n\n', ...
    num_output_valid, N);

% This validation script assumes the FIR accepted one sample every clock
% over the capture. That is true for this hardware capture and makes the
% sample-to-sample latency measurement unambiguous.
if ~all(input_accepted)
    error(['This capture contains FIR input stalls. ' ...
           'Use a capture with continuous TVALID/TREADY or extend the ' ...
           'script to track accepted AXI transactions explicitly.']);
end

if ~all(output_valid)
    error(['This capture contains invalid FIR output cycles. ' ...
           'Use a continuous capture or extend the comparison logic ' ...
           'to track output transactions explicitly.']);
end


%% ------------------------------------------------------------------------
% Load exact Vivado coefficient integer codes
% -------------------------------------------------------------------------

h_int = read_signed_mem(coeff_file, COEFF_WIDTH);

if length(h_int) ~= NUM_TAPS
    error( ...
        'Expected %d FIR coefficients but loaded %d.', ...
        NUM_TAPS, ...
        length(h_int));
end

fprintf('Loaded FIR coefficients: %d taps\n', length(h_int));
fprintf('Coefficient format: signed %d-bit, Q%d fractional bits\n\n', ...
    COEFF_WIDTH, COEFF_FRAC_BITS);


%% ------------------------------------------------------------------------
% Bit-true FIR model using captured hardware input
%
% All arithmetic below is performed on integer code values.
%
% The largest values in this experiment are well below 2^53, so MATLAB
% double precision represents every integer product and accumulator value
% exactly. The final model is converted back to int64 for comparison.
% -------------------------------------------------------------------------

modeled_output_double = filter( ...
    double(h_int), ...
    1, ...
    double(i_mixed));

if any(modeled_output_double ~= fix(modeled_output_double))
    error('Bit-true FIR model unexpectedly produced non-integer results.');
end

modeled_output = int64(modeled_output_double);


%% ------------------------------------------------------------------------
% Automatically determine FIR Compiler implementation latency
%
% The first valid model sample with complete captured history is sample
% NUM_TAPS-1 in zero-based indexing.
%
% For each possible hardware latency:
%
%   hardware_index = model_index + latency
%
% Select the latency that produces the greatest number of exact matches.
% -------------------------------------------------------------------------

max_latency = min( ...
    MAX_LATENCY_SEARCH, ...
    N - NUM_TAPS);

best_latency = -1;
best_matches = -1;
best_compared = 0;

for latency = 0:max_latency

    % MATLAB indices:
    % model index NUM_TAPS corresponds to zero-based sample NUM_TAPS-1.
    hw_indices = (NUM_TAPS + latency):N;
    model_indices = hw_indices - latency;

    if isempty(hw_indices)
        continue;
    end

    matches = nnz( ...
        fir_output(hw_indices) == ...
        modeled_output(model_indices));

    compared = length(hw_indices);

    if matches > best_matches
        best_matches = matches;
        best_compared = compared;
        best_latency = latency;
    end
end

if best_latency < 0
    error('Unable to determine FIR implementation latency.');
end


%% ------------------------------------------------------------------------
% Final aligned comparison
% -------------------------------------------------------------------------

hw_indices = (NUM_TAPS + best_latency):N;
model_indices = hw_indices - best_latency;

hardware_aligned = fir_output(hw_indices);
model_aligned    = modeled_output(model_indices);

error_codes = hardware_aligned - model_aligned;

exact_matches = nnz(error_codes == 0);
compared_samples = length(error_codes);

max_abs_error = max(abs(error_codes));

latency_seconds = best_latency / FS_HZ;
latency_ns = latency_seconds * 1e9;

validation_passed = ...
    exact_matches == compared_samples && ...
    max_abs_error == 0;


%% ------------------------------------------------------------------------
% Print verification summary
% -------------------------------------------------------------------------

fprintf('Detected FIR implementation latency: %d clocks\n', ...
    best_latency);

fprintf('Detected FIR implementation latency: %.0f ns at %.0f MHz\n\n', ...
    latency_ns, ...
    FS_HZ / 1e6);

fprintf('Comparable samples: %d\n', compared_samples);
fprintf('Exact matches:      %d\n', exact_matches);
fprintf('Maximum abs error:  %d codes\n\n', max_abs_error);

if validation_passed
    fprintf('PASS: Hardware FIR output matches the bit-true model exactly.\n');
else
    fprintf('FAIL: Hardware FIR output does not exactly match the model.\n');
end


%% ------------------------------------------------------------------------
% Save machine-readable validation summary
% -------------------------------------------------------------------------

summary = table( ...
    N, ...
    NUM_TAPS, ...
    COEFF_WIDTH, ...
    COEFF_FRAC_BITS, ...
    best_latency, ...
    latency_ns, ...
    compared_samples, ...
    exact_matches, ...
    max_abs_error, ...
    all(input_valid), ...
    all(input_ready), ...
    all(output_valid), ...
    validation_passed, ...
    'VariableNames', { ...
        'CaptureSamples', ...
        'NumTaps', ...
        'CoefficientWidthBits', ...
        'CoefficientFractionalBits', ...
        'PipelineLatencyClocks', ...
        'PipelineLatencyNs', ...
        'ComparedSamples', ...
        'ExactMatches', ...
        'MaxAbsErrorCodes', ...
        'InputValidAllCycles', ...
        'InputReadyAllCycles', ...
        'OutputValidAllCycles', ...
        'ValidationPassed'});

summary_file = fullfile( ...
    results_dir, ...
    'hw_fir_validation_summary.csv');

writetable(summary, summary_file);


%% ------------------------------------------------------------------------
% Plot 1 — Mixer input vs filtered hardware output
%
% FIR output is divided by 2^19 ONLY for visualization so that it is in
% approximately the same numerical scale as the mixer input.
% -------------------------------------------------------------------------

fir_output_scaled = double(fir_output) / 2^COEFF_FRAC_BITS;

fig1 = figure('Name', 'Mixer Input vs Hardware FIR Output');

plot(sample_index, double(i_mixed), 'DisplayName', 'Mixer I input');
hold on;
plot(sample_index, fir_output_scaled, ...
    'LineWidth', 1.5, ...
    'DisplayName', 'FIR output / 2^{19}');

grid on;

xlabel('Captured sample');
ylabel('Equivalent mixer-code amplitude');

title({ ...
    '4 MHz, 200 mV_{pp}: Mixer Output vs Hardware FIR LPF Output', ...
    'FIR output scaled by coefficient binary point for visualization'});

legend('Location', 'best');

fig1_file = fullfile( ...
    results_dir, ...
    '01_mixer_vs_fir_output.png');

exportgraphics(fig1, fig1_file, 'Resolution', 200);


%% ------------------------------------------------------------------------
% Plot 2 — Bit-true model vs hardware FIR output
%
% These are raw integer FIR output codes after latency alignment.
% The two traces should overlap exactly.
% -------------------------------------------------------------------------

comparison_sample = sample_index(hw_indices);

fig2 = figure('Name', 'Hardware FIR vs Bit-True Model');

plot( ...
    comparison_sample, ...
    double(hardware_aligned), ...
    'LineWidth', 1.5, ...
    'DisplayName', 'Hardware FIR');

hold on;

plot( ...
    comparison_sample, ...
    double(model_aligned), ...
    '--', ...
    'LineWidth', 1.0, ...
    'DisplayName', 'Bit-true MATLAB model');

grid on;

xlabel('Captured sample');
ylabel('Raw FIR output code');

title(sprintf( ...
    'Hardware vs Bit-True FIR Model — %d / %d Exact Matches', ...
    exact_matches, ...
    compared_samples));

legend('Location', 'best');

fig2_file = fullfile( ...
    results_dir, ...
    '02_hardware_vs_bittrue_model.png');

exportgraphics(fig2, fig2_file, 'Resolution', 200);


%% ------------------------------------------------------------------------
% Plot 3 — Sample-by-sample integer error
% -------------------------------------------------------------------------

fig3 = figure('Name', 'Hardware FIR Integer Error');

plot( ...
    comparison_sample, ...
    double(error_codes), ...
    'LineWidth', 1.25);

grid on;

xlabel('Captured sample');
ylabel('Hardware - model (codes)');

title(sprintf( ...
    'Hardware FIR Validation Error — Max |error| = %d Code(s)', ...
    max_abs_error));

fig3_file = fullfile( ...
    results_dir, ...
    '03_hardware_model_error.png');

exportgraphics(fig3, fig3_file, 'Resolution', 200);


%% ------------------------------------------------------------------------
% Console artifact locations
% -------------------------------------------------------------------------

fprintf('\nSaved validation evidence:\n');
fprintf('  %s\n', summary_file);
fprintf('  %s\n', fig1_file);
fprintf('  %s\n', fig2_file);
fprintf('  %s\n', fig3_file);


%% ========================================================================
% Local functions
% ========================================================================

function ila = read_vivado_ila_csv(filename)
% Parse the numeric rows of a Vivado ILA CSV export.
%
% Vivado exports:
%   line 1: signal names
%   line 2: radix descriptions
%   line 3+: captured data
%
% Signal columns are located by name rather than fixed numeric position.

    lines = readlines(filename);

    if length(lines) < 3
        error('ILA CSV does not contain enough rows.');
    end

    headers = strip(split(lines(1), ',')).';

    data_lines = strip(lines(3:end));
    data_lines(data_lines == "") = [];

    fields = split(data_lines, ',');

    if size(fields, 2) ~= length(headers)
        error( ...
            'ILA CSV column count does not match header count.');
    end

    numeric = str2double(fields);

    if any(isnan(numeric), 'all')
        error('ILA CSV contains non-numeric capture data.');
    end

    sample_col = find(strcmp(headers, 'Sample in Buffer'), 1);

    i_col = find(contains(headers, 'iq_mixer_0_i_mixed'), 1);

    input_valid_col = find( ...
        contains(headers, 'axis_wrapper_0_m_axis_tvalid'), ...
        1);

    input_ready_col = find( ...
        contains(headers, 'fir_compiler_0_s_axis_data_tready'), ...
        1);

    fir_output_col = find( ...
        contains(headers, 'fir_compiler_0_m_axis_data_tdata'), ...
        1);

    output_valid_col = find( ...
        contains(headers, 'fir_compiler_0_m_axis_data_tvalid'), ...
        1);

    required = [ ...
        sample_col, ...
        i_col, ...
        input_valid_col, ...
        input_ready_col, ...
        fir_output_col, ...
        output_valid_col];

    if length(required) ~= 6
        error( ...
            ['One or more required ILA signals were not found. ' ...
             'Check the exported probe names.']);
    end

    ila.sample_index = numeric(:, sample_col);

    ila.i_mixed = int64(numeric(:, i_col));

    ila.input_valid = logical(numeric(:, input_valid_col));
    ila.input_ready = logical(numeric(:, input_ready_col));

    ila.fir_output = int64(numeric(:, fir_output_col));
    ila.output_valid = logical(numeric(:, output_valid_col));
end


function values = read_signed_mem(filename, width)
% Read width-bit two's-complement hexadecimal .mem data.

    lines = strip(readlines(filename));
    lines(lines == "") = [];

    unsigned_values = hex2dec(cellstr(lines));

    sign_threshold = 2^(width - 1);
    modulus = 2^width;

    signed_values = unsigned_values;

    negative = unsigned_values >= sign_threshold;

    signed_values(negative) = ...
        signed_values(negative) - modulus;

    values = int64(signed_values(:));
end
