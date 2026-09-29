%% hw_iq_filtered_validation.m
% Validation plots for:
%   4 MHz sine
%   200 mVpp
%   DDS = 4 MHz
%   FIR decimation = 10
%
% Uses only samples where FIR m_axis_data_tvalid == 1.

clear;
clc;
close all;

%% ------------------------------------------------------------------------
% Configuration
% -------------------------------------------------------------------------

csv_file = fullfile( ...
    'captures', ...
    'hw_4MHz_200mVpp_IQ_filtered_decim10.csv');

fs_adc   = 100e6;     % ADC / DSP clock
M        = 10;        % FIR decimation factor
fs_out   = fs_adc/M;  % 10 MS/s FIR output rate

%% ------------------------------------------------------------------------
% Load ILA capture
% -------------------------------------------------------------------------

T = readtable(csv_file, 'VariableNamingRule', 'preserve');

% Exact ILA column names
valid_col = 'eclypse_test_i/fir_compiler_0_m_axis_data_tvalid';
i_col     = 'eclypse_test_i/slice_i_Dout[45:0]';
q_col     = 'eclypse_test_i/slice_q_Dout[45:0]';

% Vivado CSV has a first row containing radix/type information.
% str2double converts that row to NaN while converting actual samples.
valid_all = str2double(string(T.(valid_col)));
i_all     = str2double(string(T.(i_col)));
q_all     = str2double(string(T.(q_col)));

% Keep only real numeric rows
numeric_rows = ~isnan(valid_all) & ~isnan(i_all) & ~isnan(q_all);

valid_all = valid_all(numeric_rows);
i_all     = i_all(numeric_rows);
q_all     = q_all(numeric_rows);

%% ------------------------------------------------------------------------
% Extract only VALID FIR outputs
% -------------------------------------------------------------------------

valid_idx = find(valid_all == 1);

I = i_all(valid_idx);
Q = q_all(valid_idx);

N = length(I);

% Time axis at the decimated sample rate
t = (0:N-1).' / fs_out;
t_us = t * 1e6;

fprintf('\nFiltered I/Q Hardware Validation\n');
fprintf('--------------------------------\n');
fprintf('Input stimulus:      4 MHz, 200 mVpp\n');
fprintf('ADC sample rate:     %.1f MS/s\n', fs_adc/1e6);
fprintf('Decimation factor:   %d\n', M);
fprintf('FIR output rate:     %.1f MS/s\n', fs_out/1e6);
fprintf('Valid FIR samples:   %d\n\n', N);

%% ------------------------------------------------------------------------
% Calculate complex magnitude and phase
% -------------------------------------------------------------------------

magnitude = hypot(I, Q);

phase_rad = atan2(Q, I);

% Unwrap phase so small phase drift is easier to see
phase_unwrapped_rad = unwrap(phase_rad);
phase_deg = rad2deg(phase_unwrapped_rad);

%% ------------------------------------------------------------------------
% Statistics
% -------------------------------------------------------------------------

I_mean = mean(I);
Q_mean = mean(Q);

mag_mean = mean(magnitude);
mag_std  = std(magnitude);

mag_rms_variation_pct = 100 * mag_std / mag_mean;

mag_pp_variation_pct = ...
    100 * (max(magnitude) - min(magnitude)) / mag_mean;

phase_mean = mean(phase_deg);
phase_std  = std(phase_deg);
phase_pp   = max(phase_deg) - min(phase_deg);

fprintf('Mean I:                  %.6e codes\n', I_mean);
fprintf('Mean Q:                  %.6e codes\n', Q_mean);
fprintf('\n');

fprintf('Mean magnitude:          %.6e codes\n', mag_mean);
fprintf('Magnitude RMS variation: %.4f %%\n', mag_rms_variation_pct);
fprintf('Magnitude p-p variation: %.4f %%\n', mag_pp_variation_pct);
fprintf('\n');

fprintf('Mean phase:              %.4f deg\n', phase_mean);
fprintf('Phase standard dev:      %.4f deg\n', phase_std);
fprintf('Phase p-p variation:     %.4f deg\n\n', phase_pp);

%% ------------------------------------------------------------------------
% Plot 1 - Filtered I and Q
% -------------------------------------------------------------------------

figure;

plot(t_us, I, 'LineWidth', 1.2);
hold on;
plot(t_us, Q, 'LineWidth', 1.2);

grid on;

xlabel('Time (\mus)');
ylabel('Raw FIR Code');

title('Filtered I/Q Outputs - 4 MHz, 200 mVpp');

legend('I', 'Q', 'Location', 'best');

%% ------------------------------------------------------------------------
% Plot 2 - Complex magnitude
% -------------------------------------------------------------------------

figure;

plot(t_us, magnitude, 'LineWidth', 1.2);
hold on;
yline(mag_mean, '--', 'Mean');

grid on;

xlabel('Time (\mus)');
ylabel('Magnitude (Raw FIR Codes)');

title(sprintf( ...
    'I/Q Magnitude - Mean = %.3e, RMS Variation = %.3f%%', ...
    mag_mean, mag_rms_variation_pct));

%% ------------------------------------------------------------------------
% Plot 3 - Magnitude variation relative to mean
% -------------------------------------------------------------------------

mag_error_pct = ...
    100 * (magnitude - mag_mean) / mag_mean;

figure;

plot(t_us, mag_error_pct, 'LineWidth', 1.2);
yline(0, '--');

grid on;

xlabel('Time (\mus)');
ylabel('Deviation from Mean (%)');

title('Filtered I/Q Magnitude Stability');

%% ------------------------------------------------------------------------
% Plot 4 - Phase
% -------------------------------------------------------------------------

figure;

plot(t_us, phase_deg, 'LineWidth', 1.2);
hold on;
yline(phase_mean, '--', 'Mean');

grid on;

xlabel('Time (\mus)');
ylabel('Phase (degrees)');

title(sprintf( ...
    'I/Q Phase - Mean = %.2f deg, p-p = %.3f deg', ...
    phase_mean, phase_pp));

%% ------------------------------------------------------------------------
% Plot 5 - I/Q Plane
% -------------------------------------------------------------------------

figure;

plot(I, Q, '.-');

grid on;
axis equal;

xlabel('I (Raw FIR Codes)');
ylabel('Q (Raw FIR Codes)');

title('Filtered I/Q Plane - 4 MHz, 200 mVpp');