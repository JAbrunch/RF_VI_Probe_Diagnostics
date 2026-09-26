%% RF V/I Probe Diagnostics
% FIR Reference Model
%
% Purpose:
%   Validate the baseband low-pass FIR mathematically before
%   implementing it with the Vivado FIR Compiler.
%
% Signal chain modeled:
%
%   14-bit ADC
%       x
%   12-bit DDS
%       |
%       v
%   I/Q Mixer
%       |
%       v
%   FIR Low-Pass
%
% Expected behavior for:
%
%   ADC = 4 MHz
%   DDS = 4 MHz
%
% Before FIR:
%   baseband / DC + 8 MHz sum term
%
% After FIR:
%   baseband / DC retained
%   8 MHz strongly attenuated
%
% Filter:
%   Fs    = 100 MHz
%   Fpass = 1 MHz
%   Fstop = 4 MHz
%   FIR Equiripple
%   Order = 66
%   Taps  = 67
%
% NOTE:
%   This is the floating-point FIR reference model.
%
%   FIR Compiler coefficient quantization, output-width growth,
%   rounding, and truncation will be modeled separately when we
%   create the later bit-true hardware reference model.

clearvars -except Num;
clc;
close all;

%% ============================================================
% Configuration
% =============================================================

Fs = 100e6;

f_signal = 4e6;
f_lo     = 4e6;

% Give the input some phase offset so both I and Q contain
% non-zero baseband components.
signal_phase_deg = 30;
signal_phase_rad = deg2rad(signal_phase_deg);

% Zmod nominal ADC range:
% +/-1 V = 2 Vpp full scale
%
% 200 mVpp input therefore uses about 10% of ADC full-scale
% peak amplitude.

input_vpp = 0.200;
adc_fullscale_vpp = 2.000;

ADC_BITS = 14;
DDS_BITS = 12;

ADC_MAX = 2^(ADC_BITS-1) - 1;    % +8191
DDS_MAX = 2^(DDS_BITS-1) - 1;    % +2047

adc_peak_fraction = ...
    input_vpp / adc_fullscale_vpp;

adc_peak_code = ...
    round(adc_peak_fraction * ADC_MAX);

%% ============================================================
% Simulation Length
%
% First 500 samples are discarded after filtering.
%
% The following 4000 samples are analyzed.
%
% 4000 samples is useful because:
%
%   4 MHz @ 100 MHz = 25 samples/cycle
%   4000 / 25 = 160 exact cycles
%
% This keeps the FFT bin-centered.
% =============================================================

settling_samples = 500;
analysis_samples = 4000;

N_total = ...
    settling_samples + analysis_samples;

n = (0:N_total-1).';

t = n / Fs;

%% ============================================================
% Load FIR Coefficients
%
% First attempt:
%   use Num if Filter Designer already exported it to workspace.
%
% Otherwise:
%   load the saved MAT file.
% =============================================================

if exist("Num", "var")

    fprintf("\nUsing FIR coefficients already stored in workspace variable Num.\n");

else

    coeff_file = fullfile( ...
        "fir_coeffs", ...
        "baseband_lpf_100Msps_1MHz_4MHz.coe.mat" ...
    );

    if ~isfile(coeff_file)

        error( ...
            "Could not find FIR coefficients. Expected:\n%s\n\n" + ...
            "Either export Num from Filter Designer or edit coeff_file.", ...
            coeff_file ...
        );

    end

    S = load(coeff_file);

    if ~isfield(S, "Num")

        error( ...
            "MAT file exists, but does not contain variable 'Num'." ...
        );

    end

    Num = S.Num;

end

fir_coeffs = double(Num(:).');

fir_order = length(fir_coeffs) - 1;
fir_taps  = length(fir_coeffs);

%% ============================================================
% FIR Information
% =============================================================

fprintf("\n");
fprintf("========================================\n");
fprintf(" FIR Reference Model\n");
fprintf("========================================\n");

fprintf("Sample rate:            %.3f MHz\n", Fs/1e6);

fprintf("Signal frequency:       %.3f MHz\n", ...
    f_signal/1e6);

fprintf("DDS frequency:          %.3f MHz\n", ...
    f_lo/1e6);

fprintf("Input amplitude:        %.3f Vpp\n", ...
    input_vpp);

fprintf("ADC peak code:          %d\n", ...
    adc_peak_code);

fprintf("\n");

fprintf("FIR order:              %d\n", ...
    fir_order);

fprintf("FIR taps:               %d\n", ...
    fir_taps);

fprintf("Linear-phase delay:     %.1f samples\n", ...
    fir_order/2);

fprintf("Linear-phase delay:     %.1f ns\n", ...
    fir_order/2/Fs*1e9);

if fir_taps ~= 67

    warning( ...
        "Expected 67 taps for the order-66 filter, found %d.", ...
        fir_taps ...
    );

end

%% ============================================================
% Generate Quantized ADC Input
%
% ADC:
%   signed 14-bit integer codes
%
% Input:
%   4 MHz cosine
%   200 mVpp equivalent
%   configurable phase offset
% =============================================================

adc_float = ...
    adc_peak_code .* ...
    cos( ...
        2*pi*f_signal*t + ...
        signal_phase_rad ...
    );

adc_sample = ...
    round(adc_float);

% Clamp to legal ADC range

adc_sample = ...
    min( ...
        max(adc_sample, -2^(ADC_BITS-1)), ...
        2^(ADC_BITS-1)-1 ...
    );

%% ============================================================
% Generate Quantized 12-bit DDS
%
% Same mathematical convention as RTL:
%
%   I = ADC * cosine
%   Q = -(ADC * sine)
% =============================================================

dds_cosine = ...
    round( ...
        DDS_MAX .* ...
        cos(2*pi*f_lo*t) ...
    );

dds_sine = ...
    round( ...
        DDS_MAX .* ...
        sin(2*pi*f_lo*t) ...
    );

%% ============================================================
% Integer Mixer Reference
%
% 14-bit x 12-bit = 26-bit full-precision result.
%
% MATLAB doubles represent these integer products exactly because
% the values are far below the 53-bit integer precision limit.
% =============================================================

i_mixed = ...
    double(adc_sample) .* ...
    double(dds_cosine);

q_mixed = ...
    -( ...
        double(adc_sample) .* ...
        double(dds_sine) ...
    );

%% ============================================================
% Apply Floating-Point FIR Reference
%
% Exact MATLAB Filter Designer coefficients are used here.
% =============================================================

i_filtered = ...
    filter( ...
        fir_coeffs, ...
        1, ...
        i_mixed ...
    );

q_filtered = ...
    filter( ...
        fir_coeffs, ...
        1, ...
        q_mixed ...
    );

%% ============================================================
% Extract Settled Region
%
% Remove startup transient before doing spectral measurements.
% =============================================================

analysis_index = ...
    settling_samples + ...
    (1:analysis_samples);

adc_analysis = ...
    adc_sample(analysis_index);

dds_cos_analysis = ...
    dds_cosine(analysis_index);

dds_sin_analysis = ...
    dds_sine(analysis_index);

i_before = ...
    i_mixed(analysis_index);

q_before = ...
    q_mixed(analysis_index);

i_after = ...
    i_filtered(analysis_index);

q_after = ...
    q_filtered(analysis_index);

t_analysis = ...
    (0:analysis_samples-1).' / Fs;

%% ============================================================
% FIR Frequency Response
% =============================================================

response_points = 65536;

[H, F] = ...
    freqz( ...
        fir_coeffs, ...
        1, ...
        response_points, ...
        Fs ...
    );

H_mag = abs(H);

H_dB = ...
    20*log10( ...
        H_mag + eps ...
    );

%% ============================================================
% Measure FIR Specifications
% =============================================================

Fpass = 1e6;
Fstop = 4e6;

passband = ...
    F <= Fpass;

stopband = ...
    F >= Fstop;

passband_dB = ...
    H_dB(passband);

stopband_dB = ...
    H_dB(stopband);

passband_ripple = ...
    max(passband_dB) - ...
    min(passband_dB);

stopband_attenuation = ...
    -max(stopband_dB);

gain_dc_dB = ...
    H_dB(1);

gain_8MHz_dB = ...
    interp1( ...
        F, ...
        H_dB, ...
        8e6 ...
    );

fprintf("\n");
fprintf("========================================\n");
fprintf(" FIR Frequency Response\n");
fprintf("========================================\n");

fprintf("DC gain:                %.4f dB\n", ...
    gain_dc_dB);

fprintf("Passband ripple:        %.4f dB\n", ...
    passband_ripple);

fprintf("Stopband attenuation:   %.2f dB\n", ...
    stopband_attenuation);

fprintf("Gain at 8 MHz:          %.2f dB\n", ...
    gain_8MHz_dB);

%% ============================================================
% Plot FIR Frequency Response
% =============================================================

figure;

plot( ...
    F/1e6, ...
    H_dB, ...
    "LineWidth", 1.2 ...
);

grid on;

xlim([0 15]);

ylim([-120 5]);

title("Baseband FIR Frequency Response");

xlabel("Frequency (MHz)");

ylabel("Magnitude (dB)");

%% ============================================================
% ADC + DDS Time Domain
% =============================================================

samples_to_plot = 150;

plot_time = ...
    t_analysis(1:samples_to_plot) * 1e6;

figure;

plot( ...
    plot_time, ...
    adc_analysis(1:samples_to_plot) ./ ...
    max(abs(adc_analysis)), ...
    "LineWidth", 1.2 ...
);

hold on;

plot( ...
    plot_time, ...
    dds_cos_analysis(1:samples_to_plot) ./ DDS_MAX, ...
    "LineWidth", 1.2 ...
);

plot( ...
    plot_time, ...
    dds_sin_analysis(1:samples_to_plot) ./ DDS_MAX, ...
    "LineWidth", 1.2 ...
);

grid on;

title("ADC and DDS Reference Signals");

xlabel("Time (\mus)");

ylabel("Normalized Amplitude");

legend( ...
    "ADC", ...
    "DDS Cosine", ...
    "DDS Sine" ...
);

%% ============================================================
% Mixer Before FIR
% =============================================================

figure;

tiledlayout(2,1);

nexttile;

plot( ...
    plot_time, ...
    i_before(1:samples_to_plot), ...
    "LineWidth", 1.2 ...
);

grid on;

title("I Mixer Output Before FIR");

xlabel("Time (\mus)");

ylabel("Mixer Code");


nexttile;

plot( ...
    plot_time, ...
    q_before(1:samples_to_plot), ...
    "LineWidth", 1.2 ...
);

grid on;

title("Q Mixer Output Before FIR");

xlabel("Time (\mus)");

ylabel("Mixer Code");

%% ============================================================
% Mixer After FIR
%
% With matched 4 MHz signal / LO frequencies, the desired
% baseband component should be approximately DC.
% =============================================================

figure;

tiledlayout(2,1);

nexttile;

plot( ...
    plot_time, ...
    i_after(1:samples_to_plot), ...
    "LineWidth", 1.2 ...
);

grid on;

title("I Output After Baseband FIR");

xlabel("Time (\mus)");

ylabel("Filtered Value");


nexttile;

plot( ...
    plot_time, ...
    q_after(1:samples_to_plot), ...
    "LineWidth", 1.2 ...
);

grid on;

title("Q Output After Baseband FIR");

xlabel("Time (\mus)");

ylabel("Filtered Value");

%% ============================================================
% FFT
%
% 4000 samples gives:
%
%   bin spacing = 25 kHz
%
% Both:
%
%   4 MHz
%   8 MHz
%
% land exactly on FFT bins.
% =============================================================

Nfft = analysis_samples;

f_axis = ...
    (0:Nfft/2).' * Fs/Nfft;

I_BEFORE_FFT = ...
    fft(i_before);

Q_BEFORE_FFT = ...
    fft(q_before);

I_AFTER_FFT = ...
    fft(i_after);

Q_AFTER_FFT = ...
    fft(q_after);

I_before_mag = ...
    abs(I_BEFORE_FFT(1:Nfft/2+1));

Q_before_mag = ...
    abs(Q_BEFORE_FFT(1:Nfft/2+1));

I_after_mag = ...
    abs(I_AFTER_FFT(1:Nfft/2+1));

Q_after_mag = ...
    abs(Q_AFTER_FFT(1:Nfft/2+1));

%% ============================================================
% Spectrum Relative to Each Channel's DC / Maximum Reference
% =============================================================

I_before_dB = ...
    20*log10( ...
        I_before_mag / ...
        max(I_before_mag) + eps ...
    );

Q_before_dB = ...
    20*log10( ...
        Q_before_mag / ...
        max(Q_before_mag) + eps ...
    );

I_after_dB = ...
    20*log10( ...
        I_after_mag / ...
        max(I_after_mag) + eps ...
    );

Q_after_dB = ...
    20*log10( ...
        Q_after_mag / ...
        max(Q_after_mag) + eps ...
    );

%% ============================================================
% I Spectrum Before / After
% =============================================================

figure;

plot( ...
    f_axis/1e6, ...
    I_before_dB, ...
    "LineWidth", 1.2 ...
);

hold on;

plot( ...
    f_axis/1e6, ...
    I_after_dB, ...
    "LineWidth", 1.2 ...
);

grid on;

xlim([0 15]);

ylim([-120 5]);

title("I Channel Spectrum: Before vs After FIR");

xlabel("Frequency (MHz)");

ylabel("Normalized Magnitude (dB)");

legend( ...
    "Before FIR", ...
    "After FIR" ...
);

%% ============================================================
% Q Spectrum Before / After
% =============================================================

figure;

plot( ...
    f_axis/1e6, ...
    Q_before_dB, ...
    "LineWidth", 1.2 ...
);

hold on;

plot( ...
    f_axis/1e6, ...
    Q_after_dB, ...
    "LineWidth", 1.2 ...
);

grid on;

xlim([0 15]);

ylim([-120 5]);

title("Q Channel Spectrum: Before vs After FIR");

xlabel("Frequency (MHz)");

ylabel("Normalized Magnitude (dB)");

legend( ...
    "Before FIR", ...
    "After FIR" ...
);

%% ============================================================
% Direct 8 MHz Suppression Measurement
%
% FFT bin spacing:
%
%   100 MHz / 4000 = 25 kHz
%
% 8 MHz therefore lands exactly on a bin.
% =============================================================

bin_spacing = ...
    Fs / Nfft;

bin_8MHz = ...
    round(8e6 / bin_spacing) + 1;

i_8_before = ...
    I_before_mag(bin_8MHz);

i_8_after = ...
    I_after_mag(bin_8MHz);

q_8_before = ...
    Q_before_mag(bin_8MHz);

q_8_after = ...
    Q_after_mag(bin_8MHz);

i_8_suppression = ...
    20*log10( ...
        i_8_after / i_8_before ...
    );

q_8_suppression = ...
    20*log10( ...
        q_8_after / q_8_before ...
    );

%% ============================================================
% Baseband / DC Measurement
% =============================================================

I_dc_before = ...
    mean(i_before);

Q_dc_before = ...
    mean(q_before);

I_dc_after = ...
    mean(i_after);

Q_dc_after = ...
    mean(q_after);

I_dc_gain = ...
    I_dc_after / I_dc_before;

Q_dc_gain = ...
    Q_dc_after / Q_dc_before;

%% ============================================================
% Results
% =============================================================

fprintf("\n");
fprintf("========================================\n");
fprintf(" FIR Mixer Test Results\n");
fprintf("========================================\n");

fprintf("FFT bin spacing:        %.3f kHz\n", ...
    bin_spacing/1e3);

fprintf("\n");

fprintf("I DC before FIR:        %.2f\n", ...
    I_dc_before);

fprintf("I DC after FIR:         %.2f\n", ...
    I_dc_after);

fprintf("I DC gain:              %.6f\n", ...
    I_dc_gain);

fprintf("\n");

fprintf("Q DC before FIR:        %.2f\n", ...
    Q_dc_before);

fprintf("Q DC after FIR:         %.2f\n", ...
    Q_dc_after);

fprintf("Q DC gain:              %.6f\n", ...
    Q_dc_gain);

fprintf("\n");

fprintf("I 8 MHz suppression:    %.2f dB\n", ...
    i_8_suppression);

fprintf("Q 8 MHz suppression:    %.2f dB\n", ...
    q_8_suppression);

%% ============================================================
% Basic Pass / Fail Checks
% =============================================================

fprintf("\n");
fprintf("========================================\n");
fprintf(" Reference Model Checks\n");
fprintf("========================================\n");

if abs(gain_dc_dB) < 0.1

    fprintf("PASS: FIR preserves DC/baseband gain.\n");

else

    fprintf("CHECK: Unexpected DC gain.\n");

end


if gain_8MHz_dB <= -50

    fprintf("PASS: 8 MHz lies deep in FIR stopband.\n");

else

    fprintf("CHECK: 8 MHz attenuation is lower than expected.\n");

end


if i_8_suppression <= -50

    fprintf("PASS: I-channel 8 MHz mixer term is strongly suppressed.\n");

else

    fprintf("CHECK: I-channel 8 MHz rejection is lower than expected.\n");

end


if q_8_suppression <= -50

    fprintf("PASS: Q-channel 8 MHz mixer term is strongly suppressed.\n");

else

    fprintf("CHECK: Q-channel 8 MHz rejection is lower than expected.\n");

end

fprintf("\n");
fprintf("Floating-point FIR reference validation complete.\n");