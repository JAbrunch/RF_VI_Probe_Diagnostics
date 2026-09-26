%% RF V/I Probe Diagnostics
% Hardware Mixer ILA Capture Analysis
%
% Vivado capture:
%   ADC input       : 14-bit signed, exported as UNSIGNED decimal
%   DDS sine/cosine : 12-bit signed, exported as HEX
%   Mixer I/Q       : 26-bit signed, exported as HEX
%
% Expected directory:
%
% matlab/
% ├── plot_hw_mixer_capture.m
% └── captures/
%     └── hw_mixer_4MHz_200mVpp.csv

clear;
clc;
close all;

%% ============================================================
% Configuration
% =============================================================

Fs = 100e6;

filename = fullfile( ...
    "captures", ...
    "hw_mixer_4MHz_200mVpp.csv" ...
);

%% ============================================================
% Open Vivado CSV
%
% Every field is read as TEXT so MATLAB cannot reinterpret
% hexadecimal values such as 3E63 as scientific notation.
% =============================================================

fid = fopen(filename, 'r');

if fid == -1
    error("Could not open file: %s", filename);
end

% Read and preserve Vivado header information
header_line = fgetl(fid);
radix_line  = fgetl(fid);

headers = split(string(header_line), ",");
radix   = split(string(radix_line), ",");

% Read all remaining columns strictly as text
C = textscan( ...
    fid, ...
    '%s%s%s%s%s%s%s%s%s', ...
    'Delimiter', ',', ...
    'Whitespace', '', ...
    'ReturnOnError', false ...
);

fclose(fid);

%% ============================================================
% Extract Raw Columns
%
% Column 1 = Sample in Buffer
% Column 2 = Sample in Window
% Column 3 = Trigger
% Column 4 = ADC sample
% Column 5 = DDS sine
% Column 6 = DDS cosine
% Column 7 = I mixer
% Column 8 = Q mixer
% Column 9 = mixer_valid
% =============================================================

sample_raw = string(C{1});
adc_raw    = string(C{4});
sin_raw    = string(C{5});
cos_raw    = string(C{6});
i_raw      = string(C{7});
q_raw      = string(C{8});
valid_raw  = string(C{9});

%% ============================================================
% Remove Empty Rows
% =============================================================

valid_rows = strlength(strip(sample_raw)) > 0;

sample_raw = sample_raw(valid_rows);
adc_raw    = adc_raw(valid_rows);
sin_raw    = sin_raw(valid_rows);
cos_raw    = cos_raw(valid_rows);
i_raw      = i_raw(valid_rows);
q_raw      = q_raw(valid_rows);
valid_raw  = valid_raw(valid_rows);

%% ============================================================
% Sample Index
% =============================================================

sample = str2double(sample_raw);

%% ============================================================
% Parse ADC
%
% In THIS Vivado export, ADC radix is UNSIGNED decimal.
%
% Example:
%   16374 represents the 14-bit pattern corresponding to -10.
% =============================================================

adc_unsigned = str2double(adc_raw);

if any(isnan(adc_unsigned))
    error("ADC column contains values that could not be parsed.");
end

%% ============================================================
% Parse DDS + Mixer HEX
% =============================================================

sin_hex = upper(strip(sin_raw));
cos_hex = upper(strip(cos_raw));
i_hex   = upper(strip(i_raw));
q_hex   = upper(strip(q_raw));

sin_unsigned = hex2dec(cellstr(sin_hex));
cos_unsigned = hex2dec(cellstr(cos_hex));

i_unsigned = hex2dec(cellstr(i_hex));
q_unsigned = hex2dec(cellstr(q_hex));

mixer_valid = hex2dec(cellstr(upper(strip(valid_raw))));

%% ============================================================
% 14-bit ADC Two's-Complement Conversion
%
% Range:
%   -8192 ... +8191
% =============================================================

adc_sample = double(adc_unsigned);

negative = adc_unsigned >= 2^13;

adc_sample(negative) = ...
    adc_sample(negative) - 2^14;

%% ============================================================
% 12-bit DDS Sine Two's-Complement Conversion
% =============================================================

dds_sine = double(sin_unsigned);

negative = sin_unsigned >= 2^11;

dds_sine(negative) = ...
    dds_sine(negative) - 2^12;

%% ============================================================
% 12-bit DDS Cosine Two's-Complement Conversion
% =============================================================

dds_cosine = double(cos_unsigned);

negative = cos_unsigned >= 2^11;

dds_cosine(negative) = ...
    dds_cosine(negative) - 2^12;

%% ============================================================
% 26-bit I Mixer Two's-Complement Conversion
% =============================================================

i_mixed = double(i_unsigned);

negative = i_unsigned >= 2^25;

i_mixed(negative) = ...
    i_mixed(negative) - 2^26;

%% ============================================================
% 26-bit Q Mixer Two's-Complement Conversion
% =============================================================

q_mixed = double(q_unsigned);

negative = q_unsigned >= 2^25;

q_mixed(negative) = ...
    q_mixed(negative) - 2^26;

%% ============================================================
% Capture Information
% =============================================================

N = length(adc_sample);

time = sample / Fs;

fprintf("\n");
fprintf("========================================\n");
fprintf(" Hardware Mixer ILA Capture\n");
fprintf("========================================\n");

fprintf("Samples captured:       %d\n", N);
fprintf("Sample rate:            %.3f MHz\n", Fs/1e6);
fprintf("Capture duration:       %.3f us\n", N/Fs*1e6);

fprintf("\n");

fprintf("ADC unique values:      %d\n", ...
    numel(unique(adc_sample)));

fprintf("DDS sine unique:        %d\n", ...
    numel(unique(dds_sine)));

fprintf("DDS cosine unique:      %d\n", ...
    numel(unique(dds_cosine)));

fprintf("I mixer unique:         %d\n", ...
    numel(unique(i_mixed)));

fprintf("Q mixer unique:         %d\n", ...
    numel(unique(q_mixed)));

fprintf("\n");

fprintf("ADC range:              %d to %d\n", ...
    min(adc_sample), max(adc_sample));

fprintf("DDS sine range:         %d to %d\n", ...
    min(dds_sine), max(dds_sine));

fprintf("DDS cosine range:       %d to %d\n", ...
    min(dds_cosine), max(dds_cosine));

fprintf("I mixer range:          %d to %d\n", ...
    min(i_mixed), max(i_mixed));

fprintf("Q mixer range:          %d to %d\n", ...
    min(q_mixed), max(q_mixed));

fprintf("\n");

fprintf("Mixer valid high:       %d / %d samples\n", ...
    sum(mixer_valid == 1), N);

%% ============================================================
% DDS Period Check
%
% 100 MHz / 4 MHz = 25 samples per DDS period.
% =============================================================

fprintf("\n");
fprintf("========================================\n");
fprintf(" DDS Check\n");
fprintf("========================================\n");

fprintf("Unique sine values:     %d\n", ...
    numel(unique(dds_sine)));

fprintf("Unique cosine values:   %d\n", ...
    numel(unique(dds_cosine)));

if numel(unique(dds_sine)) == 25 && ...
   numel(unique(dds_cosine)) == 25

    fprintf( ...
        "PASS: DDS has 25 unique phase samples, consistent with 4 MHz at 100 MS/s.\n" ...
    );

end

%% ============================================================
% Hardware Mixer Arithmetic Verification
%
% RTL equations:
%
%   I = ADC * cosine
%   Q = -(ADC * sine)
% =============================================================

i_expected = ...
    adc_sample .* dds_cosine;

q_expected = ...
    -(adc_sample .* dds_sine);

i_error = ...
    i_mixed - i_expected;

q_error = ...
    q_mixed - q_expected;

max_i_error = max(abs(i_error));
max_q_error = max(abs(q_error));

fprintf("\n");
fprintf("========================================\n");
fprintf(" Mixer Arithmetic Check\n");
fprintf("========================================\n");

fprintf("Maximum I error:        %d\n", ...
    max_i_error);

fprintf("Maximum Q error:        %d\n", ...
    max_q_error);

if max_i_error == 0 && max_q_error == 0

    fprintf( ...
        "PASS: Hardware mixer exactly matches ADC x DDS arithmetic.\n" ...
    );

else

    fprintf( ...
        "FAIL: Hardware mixer mismatch detected.\n" ...
    );

end

%% ============================================================
% Time-Domain Plot Settings
% =============================================================

samples_to_plot = min(250, N);

plot_time = ...
    time(1:samples_to_plot) * 1e6;

%% ============================================================
% ADC Time-Domain Plot
% =============================================================

figure;

plot( ...
    plot_time, ...
    adc_sample(1:samples_to_plot), ...
    "LineWidth", 1.2 ...
);

grid on;

title("Hardware ADC Input");

xlabel("Time (\mus)");

ylabel("Signed ADC Code");

%% ============================================================
% DDS Time-Domain Plot
% =============================================================

figure;

plot( ...
    plot_time, ...
    dds_cosine(1:samples_to_plot), ...
    "LineWidth", 1.2 ...
);

hold on;

plot( ...
    plot_time, ...
    dds_sine(1:samples_to_plot), ...
    "LineWidth", 1.2 ...
);

grid on;

title("Hardware DDS Output");

xlabel("Time (\mus)");

ylabel("Signed DDS Code");

legend( ...
    "Cosine", ...
    "Sine" ...
);

%% ============================================================
% Mixer Time-Domain Plot
% =============================================================

figure;

tiledlayout(2,1);

nexttile;

plot( ...
    plot_time, ...
    i_mixed(1:samples_to_plot), ...
    "LineWidth", 1.2 ...
);

grid on;

title("Hardware I Mixer Output");

xlabel("Time (\mus)");

ylabel("Signed Mixer Code");


nexttile;

plot( ...
    plot_time, ...
    q_mixed(1:samples_to_plot), ...
    "LineWidth", 1.2 ...
);

grid on;

title("Hardware Q Mixer Output");

xlabel("Time (\mus)");

ylabel("Signed Mixer Code");

%% ============================================================
% FFT Window
%
% Hardware capture is 1024 samples, so the input does not
% necessarily land exactly on an FFT bin.
%
% Use Hann window to reduce leakage.
% =============================================================

fft_index = (0:N-1)';

window = ...
    0.5 - 0.5*cos(2*pi*fft_index/(N-1));

adc_windowed = ...
    adc_sample(:) .* window;

sin_windowed = ...
    dds_sine(:) .* window;

cos_windowed = ...
    dds_cosine(:) .* window;

i_windowed = ...
    i_mixed(:) .* window;

q_windowed = ...
    q_mixed(:) .* window;

%% ============================================================
% FFT Calculation
% =============================================================

ADC_FFT = fft(adc_windowed);

SIN_FFT = fft(sin_windowed);

COS_FFT = fft(cos_windowed);

I_FFT = fft(i_windowed);

Q_FFT = fft(q_windowed);

half = floor(N/2) + 1;

f_axis = ...
    (0:half-1)' * Fs/N;

ADC_mag = abs(ADC_FFT(1:half));

SIN_mag = abs(SIN_FFT(1:half));

COS_mag = abs(COS_FFT(1:half));

I_mag = abs(I_FFT(1:half));

Q_mag = abs(Q_FFT(1:half));

%% ============================================================
% Normalize Spectra
% =============================================================

ADC_dB = ...
    20*log10( ...
        ADC_mag / max(ADC_mag) + eps ...
    );

SIN_dB = ...
    20*log10( ...
        SIN_mag / max(SIN_mag) + eps ...
    );

COS_dB = ...
    20*log10( ...
        COS_mag / max(COS_mag) + eps ...
    );

I_dB = ...
    20*log10( ...
        I_mag / max(I_mag) + eps ...
    );

Q_dB = ...
    20*log10( ...
        Q_mag / max(Q_mag) + eps ...
    );

%% ============================================================
% ADC Spectrum
% =============================================================

figure;

plot( ...
    f_axis/1e6, ...
    ADC_dB, ...
    "LineWidth", 1.2 ...
);

grid on;

xlim([0 15]);

ylim([-120 5]);

title("ADC Input Spectrum");

xlabel("Frequency (MHz)");

ylabel("Normalized Magnitude (dB)");

%% ============================================================
% DDS Spectrum
% =============================================================

figure;

plot( ...
    f_axis/1e6, ...
    COS_dB, ...
    "LineWidth", 1.2 ...
);

hold on;

plot( ...
    f_axis/1e6, ...
    SIN_dB, ...
    "LineWidth", 1.2 ...
);

grid on;

xlim([0 15]);

ylim([-120 5]);

title("DDS Spectrum");

xlabel("Frequency (MHz)");

ylabel("Normalized Magnitude (dB)");

legend( ...
    "Cosine", ...
    "Sine" ...
);

%% ============================================================
% Mixer Output Spectrum
% =============================================================

figure;

plot( ...
    f_axis/1e6, ...
    I_dB, ...
    "LineWidth", 1.2 ...
);

hold on;

plot( ...
    f_axis/1e6, ...
    Q_dB, ...
    "LineWidth", 1.2 ...
);

grid on;

xlim([0 15]);

ylim([-120 5]);

title("Hardware Mixer Output Spectrum");

xlabel("Frequency (MHz)");

ylabel("Normalized Magnitude (dB)");

legend( ...
    "I", ...
    "Q" ...
);

%% ============================================================
% Dominant Non-DC Frequencies
% =============================================================

[~, adc_peak_index] = ...
    max(ADC_mag(2:end));

adc_peak_index = ...
    adc_peak_index + 1;


[~, dds_peak_index] = ...
    max(COS_mag(2:end));

dds_peak_index = ...
    dds_peak_index + 1;


[~, i_peak_index] = ...
    max(I_mag(2:end));

i_peak_index = ...
    i_peak_index + 1;


[~, q_peak_index] = ...
    max(Q_mag(2:end));

q_peak_index = ...
    q_peak_index + 1;

fprintf("\n");
fprintf("========================================\n");
fprintf(" Dominant Non-DC Spectral Components\n");
fprintf("========================================\n");

fprintf("ADC peak:              %.4f MHz\n", ...
    f_axis(adc_peak_index)/1e6);

fprintf("DDS peak:              %.4f MHz\n", ...
    f_axis(dds_peak_index)/1e6);

fprintf("I mixer peak:          %.4f MHz\n", ...
    f_axis(i_peak_index)/1e6);

fprintf("Q mixer peak:          %.4f MHz\n", ...
    f_axis(q_peak_index)/1e6);

fprintf("\n");
fprintf("Analysis complete.\n");