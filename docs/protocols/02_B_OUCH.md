# B-OUCH (Binary Order Entry) Architecture

## 1. Overview
B-OUCH is our proprietary, binary-only inbound order entry protocol, inspired by Nasdaq OUCH 5.0. It is designed for one singular purpose: injecting Limit Orders into the Matching Engine with the absolute lowest possible latency.

## 2. Architectural Decisions
*   **Hardware Checksumming**: To prevent memory corruption or malicious payloads, every B-OUCH payload ends with a CRC32c checksum. This is validated using the CPU's SSE4.2 `_mm_crc32_u64` hardware instruction, costing less than 1 nanosecond.
*   **Struct Alignment (`#pragma pack(1)`)**: The B-OUCH struct disables compiler padding. The wire format perfectly maps to the C++ memory layout, allowing the parser to simply `reinterpret_cast` the incoming byte array directly into an `EnterOrder` struct. Zero parsing overhead.
*   **Fixed Width Only**: Strings (like the `OrderToken`) are strictly fixed-width 14-byte arrays. There are no variable-length fields, eliminating branching and loop conditions on the hot path.

## 3. Real-World Comparison
Nasdaq OUCH dominates the high-frequency trading landscape because it is completely asynchronous. Unlike FIX, OUCH does not force the client to wait for a synchronous acknowledgement before sending the next order. This allows HFT algorithms to pipeline thousands of orders in-flight. Our B-OUCH implementation perfectly replicates this pipelining architecture.
