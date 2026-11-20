/*
 * RF V/I Probe Diagnostics
 *
 * This page is an end-to-end networking demonstration.
 *
 * Local test:
 *     API on http://localhost:8765
 *     Web page on http://localhost:8000
 *
 * For a real board, replace the address below with the board's IP.
 */

const API_BASE_URL = ""; // Same-origin bridge; board transport stays behind it.

let latestMeasurement = null;
let requestInProgress = false;

// Shift the decimal exponent before converting to a Number. Values expressed
// in different units then produce the same Hz value in the JSON request.
function scaleFrequency(value, exponent)
{
    const [digits, power = "0"] = String(value).toLowerCase().split("e");
    return Number(`${digits}e${Number(power) + exponent}`);
}

function formatFrequency(hz)
{
    const options = Array.from(document.getElementById("frequencyUnit").options);
    const unit = options.slice().reverse().find(option => hz >= scaleFrequency(1, Number(option.value)))
        || options[0];
    return `${scaleFrequency(hz, -Number(unit.value))} ${unit.textContent}`;
}

function updateFrequencyRange()
{
    const limits = latestMeasurement?.frequency_limits_hz;
    const exponent = Number(document.getElementById("frequencyUnit").value);
    const input = document.getElementById("frequencyInput");
    // A numeric step also enables the native arrow controls. Manual entry
    // is validated at the device resolution when Set Frequency is pressed.
    input.step = exponent === -6 ? "1" : "0.001";
    if (!limits) return;
    const [minimum, maximum] = limits;
    input.min = scaleFrequency(minimum, -exponent);
    input.max = scaleFrequency(maximum, -exponent);
    setText("frequencyRange", `${formatFrequency(minimum)}–${formatFrequency(maximum)}`);
}

function setText(id, value)
{
    document.getElementById(id).textContent = value;
}

/*
 * Update page from a single JSON measurement object.
 */
function renderMeasurement(data)
{
    latestMeasurement = data;
    updateFrequencyRange();

    const voltage = data.voltage || {};
    const current = data.current || {};

    setText("vpeak", voltage.peak_mv == null ? "--" :
        `${voltage.peak_mv.toFixed(3)} mV`);
    setText("vrms", voltage.rms_mv == null ? "--" :
        `${voltage.rms_mv.toFixed(3)} mV`);

    setText("ipeak", current.peak_ma == null ? "PENDING" :
        `${current.peak_ma.toFixed(3)} mA`);
    setText("irms", current.rms_ma == null ? "PENDING" :
        `${current.rms_ma.toFixed(3)} mA`);

    setText("phaseDifference", data.phase_difference_deg == null ?
        "PENDING" : `${data.phase_difference_deg.toFixed(3)}°`);

    setText("sequenceNumber", String(data.sequence_number));
    setText("configuredFrequency",
        formatFrequency(data.configured_frequency_hz));
    setText("dataSource", data.source === "simulation" ?
        "SIMULATED PS (not hardware)" : "Zynq PS");

    setText("voltageKind", `${data.voltage_kind || "ADC input"}; ${data.calibration_valid ? "factory gain available" : "factory gain unavailable"}; ${data.settling ? "settling interval" : ""}`);
    setText("realPower", data.real_power_w == null ? "PENDING SENSOR CALIBRATION" : `${data.real_power_w.toFixed(6)} W`);
    setText("recordingStatus", `${data.recorded_records || 0} records saved; ${data.recording_error || "no recorder error"}`);
    setText("systemStatus", data.recording_error ? "RECORDING ERROR" :
        (!data.connected ? "DISCONNECTED" : (data.stale ? "STOPPED / STALE" :
            (data.source === "simulation" ? "SIMULATION" : "LIVE ADC MEASUREMENTS"))));

    drawWaveforms(document.getElementById("waveformCanvas"), data);

    setText("waveformCaption",
        data.phase_difference_deg == null ?
        "Voltage reconstruction only; second channel pending." :
        `Voltage is the reference; phase difference = ${data.phase_difference_deg.toFixed(3)}°.`);
}

/*
 * Poll the ARM HTTP server at 4 Hz.
 */
async function updateMeasurement()
{
    if (requestInProgress) {
        return;
    }

    requestInProgress = true;
    try {
        const response = await fetch(`${API_BASE_URL}/api/measurements`, {
            cache: "no-store"
        });
        if (!response.ok) {
            throw new Error(`HTTP ${response.status}`);
        }
        renderMeasurement(await response.json());
    } catch (error) {
        setText("systemStatus", "DISCONNECTED");
        setText("dataSource", `Connection error: ${error.message}`);
    } finally {
        requestInProgress = false;
    }
}

/*
 * Set Frequency button.
 *
 * Do not display success unless the server confirms it.
 */
async function setFrequency()
{
    const input = document.getElementById("frequencyInput");
    const unit = document.getElementById("frequencyUnit");
    const hz = scaleFrequency(input.value, Number(unit.value));
    if (!input.value.trim() || !Number.isFinite(hz) || hz <= 0) {
        setText("frequencyMessage", "Enter a positive frequency and choose its unit.");
        return;
    }
    // The bridge validates range and resolution for its current mode, even
    // when the page has not received its first measurement snapshot yet.
    setText("frequencyMessage", "Applying frequency…");
    try {
        const response = await fetch(`${API_BASE_URL}/api/frequency`, {
            method: "POST",
            headers: {"Content-Type": "application/json"},
            body: JSON.stringify({frequency_hz: hz})
        });
        const result = await response.json();
        if (!response.ok || !result.applied) {
            throw new Error(result.error || `HTTP ${response.status}`);
        }
        setText("frequencyMessage", result.source === "simulation" ?
            `SIMULATION: frequency changed to ${formatFrequency(result.configured_frequency_hz)}` :
            `DDS GPIO register readback confirmed: ${formatFrequency(result.configured_frequency_hz)}`);
        await updateMeasurement();
    } catch (error) {
        setText("frequencyMessage", `Frequency not applied: ${error.message}`);
    }
}

document.getElementById("frequencyUnit").addEventListener("change", updateFrequencyRange);
document.getElementById("setFrequencyButton")
    .addEventListener("click", setFrequency);
document.getElementById("frequencyInput")
    .addEventListener("keydown", event => {
        if (event.key === "Enter") {
            setFrequency();
        }
    });
setText("apiAddress", window.location.origin);
for (const action of ["start", "stop"]) {
    document.getElementById(`${action}Acquisition`).addEventListener("click", async () => {
        try {
            const response = await fetch("/api/acquisition", {
                method: "POST", headers: {"Content-Type": "application/json"},
                body: JSON.stringify({action})
            });
            const result = await response.json();
            if (!response.ok) throw new Error(result.error);
            setText("commandStatus", action === "stop" ? "Stopped; received record count verified." : "Acquisition started.");
        } catch (error) { setText("commandStatus", error.message); }
    });
}
document.getElementById("timeWindow").addEventListener("input", () => {
    if (latestMeasurement) drawWaveforms(document.getElementById("waveformCanvas"), latestMeasurement);
});
updateMeasurement();
setInterval(updateMeasurement, 250);
window.addEventListener("resize", () => {
    if (latestMeasurement !== null) {
        drawWaveforms(document.getElementById("waveformCanvas"), latestMeasurement);
    }
});
