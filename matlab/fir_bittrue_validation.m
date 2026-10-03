%% fir_bittrue_validation.m
% Bit-true reference model for Vivado FIR Compiler
%
% Vivado configuration:
%   Input data width              : 26 bits signed
%   Input fractional bits         : 0
%   Coefficient width             : 16 bits signed
%   Coefficient fractional bits   : 19
%   Coefficient quantization      : Quantize Only
%   Output rounding               : Full Precision
%   Output width                  : 46 bits signed
%   Filter type                   : Single Rate
%
% Quantize Only uses truncation toward zero:
%       coeff_int = fix(coeff * 2^19)
%
% The FIR output is kept as the raw integer accumulator result.
% DO NOT divide by 2^19 for the .mem golden vectors.

clear;
clc;

%% ------------------------------------------------------------------------
% Paths
% -------------------------------------------------------------------------

script_dir = fileparts(mfilename('fullpath'));

if isempty(script_dir)
    script_dir = pwd;
end

vector_dir = fullfile(script_dir, 'vectors');
coeff_dir  = fullfile(script_dir, 'fir_coeffs');

i_input_file = fullfile(vector_dir, 'expected_i.mem');
q_input_file = fullfile(vector_dir, 'expected_q.mem');

coeff_file = fullfile( ...
    coeff_dir, ...
    'baseband_lpf_100Msps_1MHz_4MHz.coe');

i_output_file = fullfile(vector_dir, 'expected_fir_i_46b.mem');
q_output_file = fullfile(vector_dir, 'expected_fir_q_46b.mem');

coeff_mem_file = fullfile(vector_dir, 'fir_coefficients_16b.mem');


%% ------------------------------------------------------------------------
% Vivado FIR fixed-point configuration
% -------------------------------------------------------------------------

DATA_WIDTH       = 26;
COEFF_WIDTH      = 16;
COEFF_FRAC_BITS  = 19;
OUTPUT_WIDTH     = 46;

fprintf('Vivado FIR bit-true model\n');
fprintf('-------------------------\n');
fprintf('Input:        signed %d-bit integer\n', DATA_WIDTH);
fprintf('Coefficients: signed %d-bit, %d fractional bits\n', ...
    COEFF_WIDTH, COEFF_FRAC_BITS);
fprintf('Quantization: Quantize Only (toward zero)\n');
fprintf('Output:       signed %d-bit Full Precision\n\n', OUTPUT_WIDTH);


%% ------------------------------------------------------------------------
% Load mixer output vectors
% -------------------------------------------------------------------------

i_in = read_signed_mem(i_input_file, DATA_WIDTH);
q_in = read_signed_mem(q_input_file, DATA_WIDTH);

if length(i_in) ~= length(q_in)
    error('I and Q input vectors have different lengths.');
end

N = length(i_in);

fprintf('Loaded %d mixer samples per channel.\n', N);


%% ------------------------------------------------------------------------
% Load floating-point coefficients from Vivado .COE file
% -------------------------------------------------------------------------

h_float = read_coe_decimal(coeff_file);
disp(h_float(1:min(10,end)))
disp(max(abs(h_float)))

NUM_TAPS = length(h_float);

fprintf('Loaded %d FIR coefficients from:\n%s\n\n', ...
    NUM_TAPS, coeff_file);


%% ------------------------------------------------------------------------
% Quantize coefficients exactly like FIR Compiler "Quantize Only"
%
% Example:
%
%       h = 0.039969...
%       code = fix(h * 2^19)
%
% NO Maximize Dynamic Range scaling is performed.
% -------------------------------------------------------------------------

coeff_scale = 2^COEFF_FRAC_BITS;

h_int = round(h_float * coeff_scale);

coeff_min = -2^(COEFF_WIDTH - 1);
coeff_max =  2^(COEFF_WIDTH - 1) - 1;

if any(h_int < coeff_min) || any(h_int > coeff_max)
    error('Quantized coefficient exceeds signed %d-bit range.', ...
        COEFF_WIDTH);
end

h_int = int64(h_int);


%% ------------------------------------------------------------------------
% Display coefficient quantization
% -------------------------------------------------------------------------

fprintf('First 10 coefficient conversions:\n\n');
fprintf(' Tap       Float coefficient       Integer code       Quantized value\n');
fprintf('-----------------------------------------------------------------------\n');

show_count = min(10, NUM_TAPS);

for k = 1:show_count

    reconstructed = double(h_int(k)) / coeff_scale;

    fprintf('%4d   %+18.12f   %+12d   %+18.12f\n', ...
        k-1, ...
        h_float(k), ...
        h_int(k), ...
        reconstructed);
end

fprintf('\nLargest absolute coefficient code = %d\n\n', ...
    max(abs(h_int)));


%% ------------------------------------------------------------------------
% Save actual 16-bit coefficient integers
%
% This file is useful for manually inspecting exactly what coefficients
% MATLAB believes Vivado should be using.
% -------------------------------------------------------------------------

write_signed_mem(coeff_mem_file, h_int, COEFF_WIDTH);

fprintf('Wrote quantized coefficient vector:\n%s\n\n', coeff_mem_file);


%% ------------------------------------------------------------------------
% Bit-true FIR filtering
%
% MATLAB filter:
%
% y[n] = h[0]x[n] + h[1]x[n-1] + ...
%
% Both x and h are INTEGER CODE VALUES here.
%
% Because Vivado is configured for Full Precision, we preserve the entire
% accumulator result. The coefficient binary point is NOT removed here.
% -------------------------------------------------------------------------

i_fir_double = filter(double(h_int), 1, double(i_in));
q_fir_double = filter(double(h_int), 1, double(q_in));


%% ------------------------------------------------------------------------
% Confirm integer-exact arithmetic
% -------------------------------------------------------------------------

if any(i_fir_double ~= fix(i_fir_double))
    error('I FIR model produced a non-integer value.');
end

if any(q_fir_double ~= fix(q_fir_double))
    error('Q FIR model produced a non-integer value.');
end

i_fir = int64(i_fir_double);
q_fir = int64(q_fir_double);


%% ------------------------------------------------------------------------
% Check against Vivado's 46-bit signed Full Precision output width
% -------------------------------------------------------------------------

output_min = -2^(OUTPUT_WIDTH - 1);
output_max =  2^(OUTPUT_WIDTH - 1) - 1;

if any(double(i_fir) < output_min) || any(double(i_fir) > output_max)
    error('I FIR result exceeded signed %d-bit output range.', OUTPUT_WIDTH);
end

if any(double(q_fir) < output_min) || any(double(q_fir) > output_max)
    error('Q FIR result exceeded signed %d-bit output range.', OUTPUT_WIDTH);
end


%% ------------------------------------------------------------------------
% Write golden vectors
%
% These files contain exactly N outputs.
% If there are 4000 mixer input samples, there will be 4000 FIR outputs.
%
% FIR pipeline latency is NOT represented as leading zeros here.
% Your Verilog checker already waits for m_axis_data_tvalid, so output #0
% should be compared against golden output #0.
% -------------------------------------------------------------------------

write_signed_mem(i_output_file, i_fir, OUTPUT_WIDTH);
write_signed_mem(q_output_file, q_fir, OUTPUT_WIDTH);


%% ------------------------------------------------------------------------
% Summary
% -------------------------------------------------------------------------

fprintf('Generated FIR golden vectors successfully.\n\n');

fprintf('I output:\n%s\n', i_output_file);

fprintf('\nQ output:\n%s\n', q_output_file);

fprintf('\nSamples written per channel: %d\n', N);

fprintf('\nFirst 8 I FIR outputs:\n');

for k = 1:min(8, N)
    fprintf('  y[%d] = %d\n', k-1, i_fir(k));
end

fprintf('\nDone.\n');


%% ========================================================================
% Local functions
% ========================================================================

function values = read_signed_mem(filename, width)
% Read two's-complement hexadecimal .mem data and return signed int64 codes.

    lines = strip(readlines(filename));

    % Remove empty lines.
    lines(lines == "") = [];

    unsigned_values = hex2dec(cellstr(lines));

    sign_threshold = 2^(width - 1);
    modulus        = 2^width;

    signed_values = unsigned_values;

    negative = unsigned_values >= sign_threshold;

    signed_values(negative) = ...
        signed_values(negative) - modulus;

    values = int64(signed_values);
end


function write_signed_mem(filename, values, width)
% Write signed integer values as width-bit two's-complement hexadecimal.

    values = int64(values(:));

    modulus = 2^width;

    unsigned_values = double(values);

    negative = unsigned_values < 0;

    unsigned_values(negative) = ...
        unsigned_values(negative) + modulus;

    hex_digits = ceil(width / 4);

    hex_values = dec2hex(unsigned_values, hex_digits);

    fid = fopen(filename, 'w');

    if fid == -1
        error('Unable to open output file: %s', filename);
    end

    cleanup = onCleanup(@() fclose(fid));

    for n = 1:size(hex_values, 1)
        fprintf(fid, '%s\n', hex_values(n, :));
    end
end


function coeff = read_coe_decimal(filename)

    txt = fileread(filename);

    % Locate the CoefData assignment explicitly.
    tokens = regexp( ...
        txt, ...
        '(?is)CoefData\s*=\s*(.*?)(?:;|$)', ...
        'tokens', ...
        'once');

    if isempty(tokens)
        error('Could not locate CoefData in COE file.');
    end

    coeff_text = tokens{1};

    % Extract decimal/scientific-notation numbers.
    number_strings = regexp( ...
        coeff_text, ...
        '[-+]?(?:\d+\.\d*|\.\d+|\d+)(?:[eE][-+]?\d+)?', ...
        'match');

    coeff = str2double(number_strings);

    if isempty(coeff)
        error('CoefData was found, but no coefficients could be parsed.');
    end

    coeff = coeff(:).';
end