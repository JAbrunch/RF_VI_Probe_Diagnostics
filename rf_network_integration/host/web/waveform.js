/*
 * RF V/I Probe Diagnostics
 *
 * Reconstructed waveform display.
 *
 * A sine wave is generated from CALIBRATED peak magnitudes and
 * phase difference. These are not actual raw ADC time samples.
 *
 * Voltage is the 0-degree reference:
 *     v(t) = Vpeak cos(2*pi*f*t)
 *     i(t) = Ipeak cos(2*pi*f*t - delta_phi)
 *
 * Curves are normalized because volts and amperes use different units.
 */

function drawWaveforms(canvas, data)
{
    const dpr = window.devicePixelRatio || 1;
    const width = Math.max(300, canvas.clientWidth);
    const height = Math.max(220, canvas.clientHeight);

    canvas.width = Math.round(width * dpr);
    canvas.height = Math.round(height * dpr);

    const ctx = canvas.getContext("2d");
    ctx.scale(dpr, dpr);
    ctx.clearRect(0, 0, width, height);

    const left = 18;
    const right = width - 18;
    const top = 30;
    const bottom = height - 36;
    const mid = (top + bottom) / 2;
    const amplitude = (bottom - top) * 0.43;
    // Window = number x unit (seconds); default 1 µs if the box is empty or invalid.
    const amount = Number(document.getElementById("timeWindow").value);
    const unitSeconds = Number(document.getElementById("timeWindowUnit").value);
    const unitLabel = document.getElementById("timeWindowUnit").selectedOptions[0].textContent;
    const valid = Number.isFinite(amount) && amount > 0;
    const windowSeconds = valid ? amount * unitSeconds : 1e-6;
    const windowLabel = valid ? `${amount} ${unitLabel}` : "1 µs";
    const cycles = data.configured_frequency_hz * windowSeconds;

    /*
     * Draw a neutral reference grid.
     */
    ctx.strokeStyle = "#e6e9ec";
    ctx.lineWidth = 1;

    for (let j = 0; j <= 6; j++) {
        const y = top + (bottom - top) * (j / 6);
        ctx.beginPath();
        ctx.moveTo(left, y);
        ctx.lineTo(right, y);
        ctx.stroke();
    }

    ctx.fillStyle = "#66717d";
    ctx.font = "12px system-ui, Arial, sans-serif";
    ctx.fillText("0 µs", left, height - 10);
    const endLabel = windowLabel;
    ctx.fillText(endLabel, right - ctx.measureText(endLabel).width, height - 10);

    const validVoltage =
        data.voltage && typeof data.voltage.peak_mv === "number";

    if (!validVoltage) {
        ctx.fillText("Press Start to see the waveform", left + 10, mid - 10);
        return;
    }

    // Beyond ~200 cycles the lines merge into a solid band; ask for a shorter window.
    if (cycles > 200) {
        ctx.fillText(`${Math.round(cycles).toLocaleString()} cycles in this window: shorten it to see the waveform`, left + 10, mid - 10);
        return;
    }
    const points = Math.max(600, Math.ceil(cycles * 60));

    const validCurrent =
        data.current &&
        (typeof data.current.peak_ma === "number" ||
         typeof data.current.input_peak_mv === "number") &&
        typeof data.phase_difference_deg === "number";

    /*
     * Plot a reference voltage wave normalized to +/-1.
     */
    function plot(phaseRadians, color)
    {
        ctx.strokeStyle = color;
        ctx.lineWidth = 2;
        ctx.beginPath();

        for (let i = 0; i <= points; i++) {
            const fraction = i / points;
            const angle = 2 * Math.PI * cycles * fraction - phaseRadians;
            const x = left + (right - left) * fraction;
            const y = mid - Math.cos(angle) * amplitude;

            if (i === 0) {
                ctx.moveTo(x, y);
            } else {
                ctx.lineTo(x, y);
            }
        }
        ctx.stroke();
    }

    plot(0, "#2373c5");

    /*
     * Positive delta = voltage leads current, so current lags.
     */
    if (validCurrent) {
        plot(data.phase_difference_deg * Math.PI / 180, "#d96b2b");
    }

    ctx.fillStyle = "#2373c5";
    ctx.fillText("Voltage", left, 18);
    if (validCurrent) {
        ctx.fillStyle = "#d96b2b";
        ctx.fillText("Current", left + 95, 18);
    }
}
