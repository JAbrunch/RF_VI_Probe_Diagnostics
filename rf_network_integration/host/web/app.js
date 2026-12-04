/*
 * RF V/I Probe: browser front end for host/bridge.py (same origin).
 * Polls /api/measurements at 4 Hz; Start/Stop, frequency and CSV export
 * go through the bridge, which talks to the board.
 */

let latest = null;
let busy = false;          // a Start/Stop/Set request is in flight
let pollInFlight = false;

const $ = id => document.getElementById(id);

// Decimal text x 10^exponent -> Hz, shifting the exponent in the string so
// "6.5" MHz becomes exactly 6500000 (no binary float rounding).
function toHz(text, exponent)
{
    const [digits, power = "0"] = String(text).trim().toLowerCase().split("e");
    return Number(`${digits}e${Number(power) + exponent}`);
}

const UNITS = [[6, "MHz"], [3, "kHz"], [0, "Hz"], [-3, "mHz"], [-6, "µHz"]];

// Largest unit that keeps the number >= 1, e.g. 6500000 -> "6.5 MHz", 0.25 -> "250 mHz".
function bestUnit(hz)
{
    return UNITS.find(([exp]) => hz >= 10 ** exp) || UNITS[UNITS.length - 1];
}

function formatFrequency(hz)
{
    const [exp, name] = bestUnit(hz);
    return `${Number((hz / 10 ** exp).toPrecision(9))} ${name}`;
}

function fixed(value, digits, unit)
{
    if (value == null) return "--";
    return unit === "°" ? `${value.toFixed(digits)}°` : `${value.toFixed(digits)} ${unit}`;
}

// Turn bridge/board error strings into something a user can act on.
function friendlyError(text)
{
    const t = String(text || "");
    if (/restart_application_after_fault|incomplete capture|acquisition fault/.test(t)) {
        return "The board stopped after a fault. Reload it (tools/run_on_board.sh), then restart the bridge.";
    }
    if (/healthy data receiver|connect_data_receiver_first|Connection reset|connection ended/i.test(t)) {
        return "Lost the data connection to the board. Restart the bridge.";
    }
    if (/frequency_hz must be|frequency_out_of_range/.test(t)) {
        const limits = latest?.frequency_limits_hz;
        if (!limits) return t;
        const note = latest?.source === "simulation" ? "" : " in whole hertz";
        return `Frequency must be between ${formatFrequency(limits[0])} and ${formatFrequency(limits[1])}${note}.`;
    }
    if (/busy_or_draining|stop_and_drain_first/.test(t)) {
        return "Still finishing the previous recording. Try again in a moment.";
    }
    return t;
}

function showMessage(text, isError = false)
{
    const box = $("message");
    box.hidden = !text;
    box.textContent = text || "";
    box.classList.toggle("error", isError);
}

function isLive(data)
{
    return Boolean(data && data.connected && !data.stale && !data.recording_error);
}

function render(data)
{
    latest = data;
    const live = isLive(data);
    const v = data.voltage || {};
    const i = data.current || {};

    // Status pill
    const status = $("systemStatus");
    let label = "Stopped", cls = "";
    if (data.recording_error) { label = "Error"; cls = "error"; }
    else if (!data.connected) { label = "Board not connected"; cls = "error"; }
    else if (live) { label = data.source === "simulation" ? "Live (simulation)" : `Live · ${formatFrequency(data.configured_frequency_hz)}`; cls = "live"; }
    status.textContent = label;
    status.className = `status ${cls}`;

    // Readouts: physical units when calibrated, otherwise ADC input mV.
    $("vpeak").textContent = fixed(v.peak_mv, 2, "mV");
    $("vrms").textContent = fixed(v.rms_mv, 2, "mV");
    $("ipeak").textContent = i.peak_ma != null ? fixed(i.peak_ma, 2, "mA") : fixed(i.input_peak_mv, 2, "mV");
    $("irms").textContent = i.rms_ma != null ? fixed(i.rms_ma, 2, "mA") : fixed(i.input_rms_mv, 2, "mV");
    $("phaseDifference").textContent = fixed(data.phase_difference_deg, 2, "°");
    const p = data.power;
    $("powerFactor").textContent = p ? p.power_factor.toFixed(3) : "--";
    $("apparentPower").textContent = p ? fixed(p.apparent, p.calibrated ? 4 : 1, p.apparent_unit) : "--";
    $("realPower").textContent = p ? fixed(p.real, p.calibrated ? 4 : 1, p.real_unit) : "--";
    $("unitsNote").hidden = !p || p.calibrated;

    // Start/Stop follows whether data is flowing.
    if (!busy) {
        const button = $("toggleAcquisition");
        button.textContent = live ? "Stop" : "Start";
        button.classList.toggle("stop", live);
        button.disabled = !data.connected || Boolean(data.recording_error);
    }
    if (data.recording_error) showMessage(friendlyError(data.recording_error), true);

    // Any frequency the DDS supports is allowed; flag readings outside the design range.
    const intended = data.intended_frequency_hz;
    const range = $("frequencyRange");
    if (intended) {
        const f = data.configured_frequency_hz;
        const outside = f < intended[0] || f > intended[1];
        range.textContent = outside ?
            `Outside the ${formatFrequency(intended[0]).replace(" MHz", "")}–${formatFrequency(intended[1])} design range: readings are not validated` :
            `Designed for ${formatFrequency(intended[0]).replace(" MHz", "")}–${formatFrequency(intended[1])}`;
        range.classList.toggle("warn", outside);
    }

    const n = data.recorded_records || 0;
    $("recordingStatus").textContent = `${n.toLocaleString()} samples recorded`;
    $("exportCsv").classList.toggle("disabled", n === 0);

    drawWaveforms($("waveformCanvas"), data);
}

async function poll()
{
    if (pollInFlight) return;
    pollInFlight = true;
    try {
        const response = await fetch("/api/measurements", {cache: "no-store"});
        if (!response.ok) throw new Error(`HTTP ${response.status}`);
        render(await response.json());
    } catch (error) {
        const status = $("systemStatus");
        status.textContent = "Bridge not running";
        status.className = "status error";
    } finally {
        pollInFlight = false;
    }
}

async function post(path, body)
{
    const response = await fetch(path, {
        method: "POST",
        headers: {"Content-Type": "application/json"},
        body: JSON.stringify(body)
    });
    const result = await response.json();
    if (!response.ok) throw new Error(result.error || `HTTP ${response.status}`);
    return result;
}

async function toggleAcquisition()
{
    const button = $("toggleAcquisition");
    const stopping = isLive(latest);
    busy = true;
    button.disabled = true;
    button.textContent = stopping ? "Stopping…" : "Starting…";
    showMessage("");
    try {
        await post("/api/acquisition", {action: stopping ? "stop" : "start"});
        if (stopping) showMessage("Recording stopped and verified. Export CSV to save it.");
    } catch (error) {
        showMessage(friendlyError(error.message), true);
    } finally {
        busy = false;
        await poll();
    }
}

async function setFrequency()
{
    const hz = toHz($("frequencyInput").value, Number($("frequencyUnit").value));
    if (!Number.isFinite(hz) || hz <= 0) {
        showMessage("Enter a positive frequency and pick its unit, for example 6.5 MHz.", true);
        return;
    }
    const button = $("setFrequencyButton");
    button.disabled = true;
    try {
        const result = await post("/api/frequency", {frequency_hz: hz});
        showMessage(`Frequency set to ${formatFrequency(result.configured_frequency_hz)}.`);
    } catch (error) {
        showMessage(friendlyError(error.message), true);
    } finally {
        button.disabled = false;
        await poll();
    }
}

$("toggleAcquisition").addEventListener("click", toggleAcquisition);
$("setFrequencyButton").addEventListener("click", setFrequency);
$("frequencyInput").addEventListener("keydown", event => {
    if (event.key === "Enter") setFrequency();
});
for (const id of ["timeWindow", "timeWindowUnit"]) {
    $(id).addEventListener("input", () => {
        if (latest) drawWaveforms($("waveformCanvas"), latest);
    });
}
window.addEventListener("resize", () => {
    if (latest) drawWaveforms($("waveformCanvas"), latest);
});

// Show the board's configured frequency in the box once, on first contact.
(async () => {
    await poll();
    if (latest?.configured_frequency_hz) {
        const [exp] = bestUnit(latest.configured_frequency_hz);
        $("frequencyInput").value = Number((latest.configured_frequency_hz / 10 ** exp).toPrecision(9));
        $("frequencyUnit").value = String(exp);
    }
})();
setInterval(poll, 250);
