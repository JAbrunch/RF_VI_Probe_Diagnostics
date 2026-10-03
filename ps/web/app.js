/*
 * RF V/I Probe Diagnostics
 *
 * Frontend prototype.
 *
 * Current mode:
 *     Fake/simulated measurement data.
 *
 * Future mode:
 *     Measurements will come from the Zynq PS
 *     through an HTTP endpoint such as:
 *
 *         GET /api/measurements
 *
 * Frequency will be sent using something like:
 *
 *         POST /api/frequency
 */


/*
 * Keep this structure close to the format
 * we eventually want from the Zynq PS.
 */

let measurement = {

    frequency_hz: 6500000,

    voltage: {
        magnitude: 12.40,
        phase_deg: 32.10
    },

    current: {
        magnitude: 1.82,
        phase_deg: 18.60
    },

    phase_difference_deg: 13.50,

    sequence_number: 0,

    status: "simulation"
};


/*
 * Normalize a phase angle into:
 *
 *     (-180, 180]
 */

function normalizePhase(angleDeg)
{
    while (angleDeg > 180)
    {
        angleDeg -= 360;
    }

    while (angleDeg <= -180)
    {
        angleDeg += 360;
    }

    return angleDeg;
}


/*
 * Calculate values that belong to the
 * application rather than the FPGA.
 */

function calculateDerivedValues(data)
{
    data.phase_difference_deg =
        normalizePhase(
            data.voltage.phase_deg -
            data.current.phase_deg
        );
}


/*
 * Update every display element using
 * one Measurement object.
 *
 * This is important because later it
 * does not matter whether data came
 * from fake values or the real Zynq.
 */

function renderMeasurement(data)
{
    const frequencyMHz =
        data.frequency_hz / 1e6;


    document
        .getElementById(
            "voltageMagnitude"
        )
        .textContent =
        `${data.voltage.magnitude.toFixed(3)} V`;


    document
        .getElementById(
            "voltagePhase"
        )
        .textContent =
        `${data.voltage.phase_deg.toFixed(3)}°`;


    document
        .getElementById(
            "currentMagnitude"
        )
        .textContent =
        `${data.current.magnitude.toFixed(3)} A`;


    document
        .getElementById(
            "currentPhase"
        )
        .textContent =
        `${data.current.phase_deg.toFixed(3)}°`;


    document
        .getElementById(
            "phaseDifference"
        )
        .textContent =
        `${data.phase_difference_deg.toFixed(3)}°`;


    /*
     * Update table
     */

    document
        .getElementById(
            "tableFrequency"
        )
        .textContent =
        `${frequencyMHz.toFixed(3)} MHz`;


    document
        .getElementById(
            "tableVoltageMagnitude"
        )
        .textContent =
        `${data.voltage.magnitude.toFixed(3)} V`;


    document
        .getElementById(
            "tableVoltagePhase"
        )
        .textContent =
        `${data.voltage.phase_deg.toFixed(3)}°`;


    document
        .getElementById(
            "tableCurrentMagnitude"
        )
        .textContent =
        `${data.current.magnitude.toFixed(3)} A`;


    document
        .getElementById(
            "tableCurrentPhase"
        )
        .textContent =
        `${data.current.phase_deg.toFixed(3)}°`;


    document
        .getElementById(
            "tablePhaseDifference"
        )
        .textContent =
        `${data.phase_difference_deg.toFixed(3)}°`;


    document
        .getElementById(
            "tableSequence"
        )
        .textContent =
        data.sequence_number;
}


/*
 * Handle operating-frequency input.
 *
 * Eventually this function will POST
 * the frequency to the Zynq.
 */

function setFrequency()
{
    const input =
        document.getElementById(
            "frequencyInput"
        );

    const message =
        document.getElementById(
            "frequencyMessage"
        );


    const frequencyMHz =
        Number(input.value);


    /*
     * Project operating range:
     *
     *     4 MHz <= f <= 8 MHz
     */

    if (
        Number.isNaN(frequencyMHz) ||
        frequencyMHz < 4 ||
        frequencyMHz > 8
    )
    {
        message.textContent =
            "Invalid frequency. Enter a value between 4 and 8 MHz.";

        message.className =
            "message error";

        return;
    }


    measurement.frequency_hz =
        frequencyMHz * 1e6;


    message.textContent =
        `Frequency set to ${frequencyMHz.toFixed(3)} MHz`;

    message.className =
        "message success";


    renderMeasurement(
        measurement
    );
}


/*
 * Fake measurement generator.
 *
 * This gives us moving data so we can
 * develop the frontend before the FPGA
 * and Ethernet backend are connected.
 */

function generateFakeMeasurement()
{
    measurement.sequence_number++;


    /*
     * Produce small variations around
     * nominal values.
     */

    measurement.voltage.magnitude =
        12.4 +
        (Math.random() - 0.5) * 0.10;


    measurement.voltage.phase_deg =
        32.1 +
        (Math.random() - 0.5) * 1.0;


    measurement.current.magnitude =
        1.82 +
        (Math.random() - 0.5) * 0.04;


    measurement.current.phase_deg =
        18.6 +
        (Math.random() - 0.5) * 1.0;


    calculateDerivedValues(
        measurement
    );


    renderMeasurement(
        measurement
    );
}


/*
 * Frequency button
 */

document
    .getElementById(
        "setFrequencyButton"
    )
    .addEventListener(
        "click",
        setFrequency
    );


/*
 * Initial calculation/render.
 */

calculateDerivedValues(
    measurement
);

renderMeasurement(
    measurement
);


/*
 * Simulate a new FPGA measurement
 * approximately four times per second.
 */

setInterval(
    generateFakeMeasurement,
    250
);