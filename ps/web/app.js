/*
 * RF V/I Probe Diagnostics
 *
 * Frontend prototype.
 *
 * Current mode:
 *     Fake/simulated single-channel measurement data.
 *
 * Current hardware format:
 *     One DMA sample contains:
 *
 *         Bytes 0-5:
 *             48-bit magnitude
 *
 *         Bytes 6-11:
 *             48-bit phase
 *
 *     Total:
 *         96 bits
 *         12 bytes per sample
 *
 * Current PL output rate:
 *     Approximately 100 kSps after
 *     multistage decimation.
 *
 * Current ARM responsibilities:
 *     Unpack the DMA data.
 *     Convert the 48-bit values.
 *     Apply ADC calibration.
 *     Convert the results into
 *     engineering quantities.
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
 * Keep structure close to the format
 * eventually provided by the Zynq PS.
 *
 * Raw magnitude and phase are produced
 * by the PL and transferred through DMA.
 *
 * ADC conversion and calibration are
 * performed on the ARM.
 *
 * The browser should receive already
 * converted/calibrated measurement data.
 */

let measurement = {
    sample_index: 48,

    frequency_hz: 6500000,

    channel: "voltage",

    dma: {
        sample_size_bytes: 12,
        magnitude_bits: 48,
        phase_bits: 48,
        sample_rate_sps: 100000
    },

    raw: {
        magnitude_hex: "0x00D09DC1241E",
        phase_hex: "0xB40F8773964"
    },

    adc: {
        peak_raw_codes: 754.513,
        peak_cal_codes: 817.915
    },

    voltage: {
        peak_mv: 99.843,
        pp_mv: 199.686,
        rms_mv: 70.600
    },

    phase_deg: -26.697,

    status: "simulation"
};


/*
 * Update the system status display.
 */

function renderStatus(status)
{
    const statusElement =
        document.getElementById(
            "systemStatus"
        );


    statusElement.textContent =
        status.toUpperCase();


    statusElement.className =
        `status ${status}`;
}


/*
 * Update every display element using
 * one Measurement object.
 */

function renderMeasurement(data)
{
    const frequencyMHz =
        data.frequency_hz / 1e6;


    /*
     * Main voltage measurement values
     */

    document
        .getElementById(
            "vpeak"
        )
        .textContent =
        `${data.voltage.peak_mv.toFixed(3)} mV`;


    document
        .getElementById(
            "vpp"
        )
        .textContent =
        `${data.voltage.pp_mv.toFixed(3)} mV`;


    document
        .getElementById(
            "vrms"
        )
        .textContent =
        `${data.voltage.rms_mv.toFixed(3)} mV`;


    document
        .getElementById(
            "phase"
        )
        .textContent =
        `${data.phase_deg.toFixed(3)}°`;


    /*
     * Frequency
     */

    document
        .getElementById(
            "tableFrequency"
        )
        .textContent =
        `${frequencyMHz.toFixed(3)} MHz`;


    /*
     * Raw / debug values
     */

    document
        .getElementById(
            "sampleIndex"
        )
        .textContent =
        data.sample_index;


    document
        .getElementById(
            "magnitudeRaw"
        )
        .textContent =
        data.raw.magnitude_hex;


    document
        .getElementById(
            "phaseRaw"
        )
        .textContent =
        data.raw.phase_hex;


    document
        .getElementById(
            "adcPeakRaw"
        )
        .textContent =
        `${data.adc.peak_raw_codes.toFixed(3)} codes`;


    document
        .getElementById(
            "adcPeakCal"
        )
        .textContent =
        `${data.adc.peak_cal_codes.toFixed(3)} codes`;


    /*
     * DMA information
     */

    document
        .getElementById(
            "dmaSampleSize"
        )
        .textContent =
        `${data.dma.sample_size_bytes} bytes`;


    document
        .getElementById(
            "magnitudeWidth"
        )
        .textContent =
        `${data.dma.magnitude_bits} bits`;


    document
        .getElementById(
            "phaseWidth"
        )
        .textContent =
        `${data.dma.phase_bits} bits`;


    document
        .getElementById(
            "sampleRate"
        )
        .textContent =
        `${(data.dma.sample_rate_sps / 1000).toFixed(0)} kSps`;


    /*
     * Status
     */

    renderStatus(
        data.status
    );
}


/*
 * Handle operating-frequency input.
 *
 * Function will eventually POST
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
 * This simulates already-converted
 * ARM measurement data.
 *
 * It does not attempt to reproduce
 * the actual 48-bit fixed-point
 * conversion performed by the Zynq.
 *
 * Real conversion and calibration
 * remain responsibilities of the
 * ARM C application.
 */

function generateFakeMeasurement()
{
    measurement.sample_index++;


    /*
     * Produce small variations around
     * Josh's current measured values.
     */

    measurement.adc.peak_raw_codes =
        754.513 +
        (Math.random() - 0.5) * 4.0;


    /*
     * Preserve approximately the same
     * calibration relationship seen in
     * the current ARM output.
     *
     * This is only for GUI simulation.
     */

    const calibrationRatio =
        817.915 / 754.513;


    measurement.adc.peak_cal_codes =
        measurement.adc.peak_raw_codes *
        calibrationRatio;


    /*
     * Preserve approximately the same
     * voltage-per-code relationship
     * seen in the current ARM output.
     *
     * This is only for GUI simulation.
     *
     * Real calibration will remain
     * in the ARM C code.
     */

    const mvPerCode =
        99.843 / 817.915;


    measurement.voltage.peak_mv =
        measurement.adc.peak_cal_codes *
        mvPerCode;


    measurement.voltage.pp_mv =
        measurement.voltage.peak_mv *
        2.0;


    measurement.voltage.rms_mv =
        measurement.voltage.peak_mv /
        Math.sqrt(2);


    /*
     * Simulate slight phase variation.
     */

    measurement.phase_deg =
        -26.697 +
        (Math.random() - 0.5) * 0.8;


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
 * Allow the Enter key to submit
 * the operating frequency.
 */

document
    .getElementById(
        "frequencyInput"
    )
    .addEventListener(
        "keydown",
        function(event)
        {
            if (event.key === "Enter")
            {
                setFrequency();
            }
        }
    );


/*
 * Initial render.
 */

renderMeasurement(
    measurement
);


/*
 * Simulate a new ARM measurement
 * approximately four times per second.
 *
 * The FPGA / DMA path operates at
 * approximately 100 kSps.
 *
 * The browser does not need to redraw
 * at the FPGA measurement rate.
 */

setInterval(
    generateFakeMeasurement,
    250
);