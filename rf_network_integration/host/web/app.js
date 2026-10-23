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
        `${(data.configured_frequency_hz / 1e6).toFixed(3)} MHz`);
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
    const mhz = Number(input.value);
    if (!input.value.trim() || !Number.isFinite(mhz) || mhz < 4 || mhz > 8) {
        setText("frequencyMessage", "Enter a valid value from 4.000 to 8.000 MHz.");
        return;
    }

    try {
        const response = await fetch(`${API_BASE_URL}/api/frequency`, {
            method: "POST",
            headers: {"Content-Type": "application/json"},
            body: JSON.stringify({frequency_hz: Math.round(mhz * 1e6)})
        });
        const result = await response.json();
        if (!response.ok || !result.applied) {
            throw new Error(result.error || `HTTP ${response.status}`);
        }
        setText("frequencyMessage", result.source === "simulation" ?
            `SIMULATION: frequency changed to ${mhz.toFixed(3)} MHz` :
            `DDS GPIO register readback confirmed: ${mhz.toFixed(3)} MHz`);
        await updateMeasurement();
    } catch (error) {
        setText("frequencyMessage", `Frequency not applied: ${error.message}`);
    }
}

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
