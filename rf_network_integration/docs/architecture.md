# RF V/I system — C4 views with PS/PL deployment boundaries

These diagrams describe the supplied integration package. C4 normally models software systems, containers, and components; PL and PS labels here add explicit hardware deployment boundaries. A C4 container means an application or data store, not a Docker container. No PL RTL change is proposed.

## C1 — System context

```mermaid
flowchart TD
    Person["Operator / sponsor\nPerson: controls tests and reviews results"]
    RF["RF circuit under test\nExternal system"]
    System["RF V/I measurement system\nAcquires paired measurements and records results"]
    Files["Exported measurement files\nExternal analysis input"]
    Person -->|"Configure / inspect"| System
    RF -->|"Voltage and current sensing"| System
    System -->|"Binary capture and CSV"| Files
```

## C2 — Containers and hardware deployment

```mermaid
flowchart TD
    Operator["Operator\nPerson"]
    subgraph RFSystem["RF V/I measurement system"]
        subgraph Board["Eclypse Z7 hardware"]
            PL["PL acquisition pipeline\nFPGA logic: DDS, mixers, FIRs, CORDIC, packetizer"]
            PS["PS acquisition application\nStandalone C on Cortex-A9"]
            DDR["DDR capture ring\nData store: completed DMA blocks"]
            PL -->|"AXI DMA writes"| DDR
            DDR -->|"Read and release"| PS
            PS -->|"AXI GPIO: DDS tuning"| PL
        end
        subgraph Laptop["Ubuntu laptop"]
            Bridge["Measurement bridge\nPython application"]
            Browser["Dashboard\nBrowser JavaScript application"]
            Store["Capture files\nBinary journal, manifest, CSV"]
            Bridge -->|"HTTP measurements"| Browser
            Browser -->|"HTTP commands"| Bridge
            Bridge -->|"Record / export"| Store
        end
        PS -->|"TCP 7001: binary blocks"| Bridge
        Bridge -->|"TCP 7000: commands"| PS
        PS -->|"TCP 7000: responses"| Bridge
    end
    Operator -->|"Use"| Browser
```

DDR is physically external memory attached to the PS memory system. The boundary above indicates board placement, not memory inside the ARM core. The PL controls data acquisition; the PS controls configuration and transport.

## C3 — Components inside the PS application

```mermaid
flowchart TD
    Host["Python bridge\nExternal container"]
    subgraph PS["PS standalone C application"]
        Network["Network adapter\nrf_network.c: TCP listeners and lwIP servicing"]
        Commands["Acquisition controller\nmain.c: START, STOP, frequency and status"]
        Ring["DMA capture component\ncapture_ring.c: ISR, slots, ownership and faults"]
        DDS["DDS configuration adapter\ndds_control.c: phase increment and GPIO readback"]
        Cal["ADC calibration reader\nzmod_calibration.c: factory gains"]
        Network -->|"Validated command line"| Commands
        Commands -->|"Start / request stop"| Ring
        Commands -->|"Configure when drained"| DDS
        Cal -->|"Gain metadata"| Commands
        Ring -->|"Completed block"| Network
    end
    Host <-->|"TCP commands / data"| Network
    Ring -->|"AXI DMA driver"| Hardware["PL and DDR\nHardware outside application"]
    DDS -->|"AXI GPIO"| Hardware
```

## Frequency command sequence

```mermaid
sequenceDiagram
    participant UI as Browser
    participant Host as Python bridge
    participant PS as ARM application
    participant PL as PL DDS
    UI->>Host: POST requested frequency
    Host->>PS: STOP
    PS-->>Host: Status and completed block count
    Host->>Host: Drain, compare counts, sync recording
    Host->>PS: SET_FREQUENCY
    PS->>PL: Write phase increment through GPIO
    PS-->>Host: GPIO readback result
    Host->>PS: START if previously running
    Host-->>UI: Confirm setting or report failure
```

GPIO readback is not an independent DDS handshake acknowledgment. The first four blocks are marked potentially settling; hardware tests must establish the real FIFO/FIR transition boundary. The frequency value is a configured digital reference, not a measured input frequency.
