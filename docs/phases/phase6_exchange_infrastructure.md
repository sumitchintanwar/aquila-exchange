# Design Document: Exchange Infrastructure & Protocols (Phase 6)

**Status:** DRAFT
**Author:** Principal Software Engineer, Gateway & Connectivity
**Audience:** Network Engineers, Client Integration Teams

## 1. Executive Summary

The Core Matching Engine is isolated from the chaos of external networks. The Exchange Infrastructure layer (Gateways) acts as the intermediary. It speaks standard wire protocols, enforces risk limits, maintains session state, and buffers against network anomalies.

This document details the binary protocols and session management for Order Entry (OUCH-variant) and Market Data Dissemination (ITCH-variant).

---

## 2. Order Entry Gateway (TCP / SoupBinTCP)

We use a custom, fixed-length binary protocol inspired by Nasdaq OUCH, wrapped in a lightweight session protocol inspired by SoupBinTCP.

### 2.1 Why Not FIX?
The FIX (Financial Information eXchange) protocol is text-based (tag=value). Parsing it requires string scanning, delimiter searching (`0x01`), and string-to-integer conversions (e.g., `atoi`). This is computationally expensive and introduces unacceptable latency variance.

### 2.2 Session Layer (SoupBinTCP Variant)
TCP provides a reliable stream, but no message boundaries. SoupBinTCP provides framing and sequencing.

**Packet Structure:**
`[Length: 2 bytes (uint16)] [Packet Type: 1 byte (char)] [Payload: N bytes]`

**Session State Machine:**
1.  **Login:** Client sends `Login Request` (Type 'L'). Gateway validates credentials and responds with `Login Accepted` (Type 'A') and the next expected sequence number.
2.  **Unsequenced Messages:** Used for heartbeats ('R', 'H').
3.  **Sequenced Messages:** Contains OUCH payloads ('U'). The Gateway tracks the incoming sequence number.

### 2.3 OUCH Payload Definition (Zero-Copy Parsing)
The OUCH payload is designed such that the raw bytes off the network card can be cast directly to a C++ struct.

```cpp
#pragma pack(push, 1) // Disable padding to ensure wire format matches struct exactly

struct EnterOrderMessage {
    char     msg_type;       // 'O'
    char     order_token[14];// Client-assigned unique ID (alphanumeric)
    char     side;           // 'B' or 'S'
    uint32_t shares;         // Unsigned integer (network byte order / Big Endian)
    char     symbol[8];      // Ticker symbol, right-padded with spaces
    uint32_t price;          // Integer representation (e.g., $150.25 -> 1502500)
    char     time_in_force;  // '0' (Day), '3' (IOC)
    // ...
};

#pragma pack(pop)
```

**Endianness:** While network byte order is traditionally Big Endian, many modern HFT exchanges mandate Little Endian (matching the x86 architecture). This eliminates the `ntohl()` (byte-swap) instruction on every integer read, saving a few cycles. We will implement **Little Endian** payloads.

---

## 3. Pre-Trade Risk Engine

Before an order reaches the sequencer, it must pass through the Risk Engine. This runs inline within the Gateway thread to minimize hops.

### 3.1 Complexity Requirement
Risk checks must execute in O(1) time and take less than 100ns.

### 3.2 Implemented Checks
1.  **Fat Finger (Price):** Is `order.price` within X% of the Last Traded Price (LTP) or the reference price?
2.  **Fat Finger (Size):** Is `order.shares` > `MAX_ORDER_SIZE`?
3.  **Notional Limit:** Does `(order.shares * order.price)` exceed the firm's available notional credit limit?
    *   *Implementation:* Requires an atomic decrement of a shared credit pool if multiple gateways process orders for the same firm. We use lock-free CAS (Compare-And-Swap) loops.

```cpp
// Fast-path risk check
bool validate_risk(const EnterOrderMessage& msg, FirmContext* firm) {
    if (unlikely(msg.shares > MAX_ORDER_SIZE)) return false;
    
    uint64_t notional = (uint64_t)msg.shares * msg.price;
    
    // Lock-free credit check
    uint64_t current_credit = firm->available_credit.load(std::memory_order_relaxed);
    do {
        if (unlikely(current_credit < notional)) {
            return false; // Reject
        }
    } while (!firm->available_credit.compare_exchange_weak(
                current_credit, current_credit - notional, 
                std::memory_order_release, std::memory_order_relaxed));
                
    return true; // Accept
}
```

---

## 4. Market Data Dissemination (UDP Multicast / ITCH)

Outbound market data is disseminated via UDP Multicast. This allows an unlimited number of clients to receive the data simultaneously with zero additional overhead on the exchange infrastructure.

### 4.1 ITCH Variant Protocol
Similar to OUCH, ITCH is a fixed-length binary protocol.

**Core Messages:**
*   `Add Order`: A new visible order is on the book.
*   `Modify Order`: An order reduced its quantity.
*   `Delete Order`: An order was canceled.
*   `Trade`: An execution occurred.

### 4.2 MTU Batching & Kernel Bypass
A standard Ethernet MTU is 1500 bytes. Sending a UDP packet for a single 40-byte ITCH message wastes massive bandwidth on IP/UDP headers (28 bytes) and incurs excessive kernel syscall overhead (`sendto`).

**Design Decision:** We batch ITCH messages into a single UDP datagram up to the MTU limit. 

Furthermore, we utilize **Kernel Bypass** (e.g., Solarflare OpenOnload or DPDK) to write the UDP packet directly into the NIC's transmit ring buffer from user space, completely skipping the Linux TCP/IP stack.

```cpp
// Pseudo-code for Kernel Bypass Tx
struct MulticastBuffer {
    char payload[1400]; // Max payload to fit within MTU
    int offset = 0;
};

void flush_buffer(MulticastBuffer& buf) {
    if (buf.offset > 0) {
        // Direct NIC write via kernel bypass API (e.g., ef_vi)
        ef_vi_transmit(&nic_interface, buf.payload, buf.offset);
        buf.offset = 0;
    }
}

void send_itch(const char* itch_msg, int len, MulticastBuffer& buf) {
    if (unlikely(buf.offset + len > 1400)) {
        flush_buffer(buf);
    }
    memcpy(buf.payload + buf.offset, itch_msg, len);
    buf.offset += len;
}
```
*Note: A timer thread must periodically call `flush_buffer` even if it's not full to prevent messages from stalling during low-volume periods.*
