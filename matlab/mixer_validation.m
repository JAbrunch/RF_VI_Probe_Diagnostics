%% RF V/I Probe Diagnostics
% Mixer Reference Model - Initial Validation
%
% Generates:
%   - 14-bit signed ADC input samples
%   - 12-bit signed DDS sine/cosine samples
%   - 26-bit signed I/Q mixer outputs
%   - FFTs of raw mixer outputs
%   - .mem files for RTL testbench verification

clear;
clc;
close all;

%% ------------------------------------------------------------
% Parameters
% -------------------------------------------------------------

Fs      = 100e6;        % ADC / DSP sample rate
f_sig   = 4e6;          % Simulated ADC input frequency
f_lo    = 4e6;          % DDS local oscillator frequency
N       = 4000;         % Integer number of 4 MHz cycles at 100 MS/s

phi_sig = 0;            % Input phase offset

ADC_BITS = 14;
DDS_BITS = 12;

% Fraction of ADC full-scale peak.
% 0.10 roughly represents a 200 mVpp signal on a 2 Vpp ADC range.
adc_amplitude = 0.10;

n = 0:N-1;

%% ------------------------------------------------------------
% Generate ideal floating-point waveforms
% -------------------------------------------------------------

adc_ideal = adc_amplitude * cos( ...
    2*pi*f_sig*n/Fs + phi_sig);

dds_cos_ideal = cos( ...
    2*pi*f_lo*n/Fs);

dds_sin_ideal = sin( ...
    2*pi*f_lo*n/Fs);

%% ------------------------------------------------------------
% Quantize to hardware integer representations
% -------------------------------------------------------------

ADC_MAX = 2^(ADC_BITS-1) - 1;       % +8191
DDS_MAX = 2^(DDS_BITS-1) - 1;       % +2047

adc_input = int16(round(ADC_MAX * adc_ideal));

dds_cosine = int16(round(DDS_MAX * dds_cos_ideal));
dds_sine   = int16(round(DDS_MAX * dds_sin_ideal));

%% ------------------------------------------------------------
% Mixer
%
% Downconversion convention:
%
%       I = ADC * cos(wt)
%       Q = ADC * -sin(wt)
%
% 14-bit x 12-bit -> 26-bit full-precision result
% -------------------------------------------------------------

i_mix = int32(adc_input) .* int32(dds_cosine);

q_mix = -( ...
    int32(adc_input) .* int32(dds_sine) ...
    );

%% ------------------------------------------------------------
% Plot input waveforms
% -------------------------------------------------------------

samples_to_plot = 150;

figure;

subplot(3,1,1);
plot(n(1:samples_to_plot), adc_input(1:samples_to_plot));
grid on;
title('14-bit ADC Input');
xlabel('Sample');
ylabel('ADC Code');

subplot(3,1,2);
plot(n(1:samples_to_plot), dds_cosine(1:samples_to_plot));
grid on;
title('12-bit DDS Cosine');
xlabel('Sample');
ylabel('DDS Code');

subplot(3,1,3);
plot(n(1:samples_to_plot), dds_sine(1:samples_to_plot));
grid on;
title('12-bit DDS Sine');
xlabel('Sample');
ylabel('DDS Code');

%% ------------------------------------------------------------
% Plot raw mixer outputs
% -------------------------------------------------------------

figure;

subplot(2,1,1);
plot(n(1:samples_to_plot), i_mix(1:samples_to_plot));
grid on;
title('Raw I Mixer Output');
xlabel('Sample');
ylabel('Mixer Code');

subplot(2,1,2);
plot(n(1:samples_to_plot), q_mix(1:samples_to_plot));
grid on;
title('Raw Q Mixer Output');
xlabel('Sample');
ylabel('Mixer Code');

%% ------------------------------------------------------------
% FFT
% -------------------------------------------------------------

I_fft = fft(double(i_mix));
Q_fft = fft(double(q_mix));

f_axis = (0:N/2) * Fs/N;

I_mag = abs(I_fft(1:N/2+1));
Q_mag = abs(Q_fft(1:N/2+1));

% Normalize independently for easy spectral inspection
I_dB = 20*log10(I_mag / max(I_mag) + eps);
Q_dB = 20*log10(Q_mag / max(Q_mag) + eps);

figure;

subplot(2,1,1);
plot(f_axis/1e6, I_dB);
grid on;
xlim([0 15]);
ylim([-120 5]);
title('I Mixer Spectrum');
xlabel('Frequency (MHz)');
ylabel('Magnitude (dB)');

subplot(2,1,2);
plot(f_axis/1e6, Q_dB);
grid on;
xlim([0 15]);
ylim([-120 5]);
title('Q Mixer Spectrum');
xlabel('Frequency (MHz)');
ylabel('Magnitude (dB)');

%% ------------------------------------------------------------
% Export test vectors
% -------------------------------------------------------------

vector_dir = "vectors";

if ~exist(vector_dir, "dir")
    mkdir(vector_dir);
end

write_signed_hex( ...
    fullfile(vector_dir, "adc_input.mem"), ...
    adc_input, ...
    ADC_BITS);

write_signed_hex( ...
    fullfile(vector_dir, "dds_cosine.mem"), ...
    dds_cosine, ...
    DDS_BITS);

write_signed_hex( ...
    fullfile(vector_dir, "dds_sine.mem"), ...
    dds_sine, ...
    DDS_BITS);

write_signed_hex( ...
    fullfile(vector_dir, "expected_i.mem"), ...
    i_mix, ...
    26);

write_signed_hex( ...
    fullfile(vector_dir, "expected_q.mem"), ...
    q_mix, ...
    26);

fprintf("Generated %d samples.\n", N);
fprintf("Test vectors written to ./vectors/\n");

%% ------------------------------------------------------------
% Local function: signed integer -> two's complement hex
% -------------------------------------------------------------

function write_signed_hex(filename, data, width)

    unsigned_data = mod(double(data(:)), 2^width);

    hex_digits = ceil(width / 4);

    hex_data = dec2hex(unsigned_data, hex_digits);

    fid = fopen(filename, 'w');

    for k = 1:size(hex_data,1)
        fprintf(fid, '%s\n', hex_data(k,:));
    end

    fclose(fid);

end