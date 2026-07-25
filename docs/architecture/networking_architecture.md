# Aquila Exchange Engine: Networking Architecture

This document details the highly optimized networking subsystems responsible for ingesting client orders and disseminating public market data. The network layer strictly separates transport and session concerns (TCP/UDP, SoupBinTCP) from business logic protocols (OUCH, ITCH).

---

## 1. Network Gateway (Epoll)

The engine utilizes the Linux `epoll` facility (or `kqueue` on BSD/macOS equivalents) for non-blocking asynchronous socket I/O. 

### Gateway Responsibilities
- Multiplex thousands of concurrent client TCP connections onto a single pinned Ingress Core.
- Read raw bytes directly into zero-copy ring buffers (`TcpFramer`).
- Slice continuous byte streams into discrete application-level packets based on fixed-length headers.

---

## 2. Session Management (SoupBinTCP)

Because standard TCP does not enforce application-level message boundaries, we wrap the payload in **SoupBinTCP**. This protocol acts as a lightweight session layer over TCP.

### SoupBinTCP Responsibilities
- Delineating message boundaries (2-byte length headers).
- Establishing logical session authenticity (Login Request/Accepted).
- Detecting dead connections via client/server Heartbeats (1000ms idle timeout).
- Sequencing logic to detect dropped TCP packets across session disconnects.

### Connection Lifecycle (Sequence Diagram)
```mermaid
sequenceDiagram
    participant C as "Client"
    participant S as "Engine (SoupBinTCP)"
    
    C->>S: TCP SYN
    S->>C: TCP SYN-ACK
    C->>S: TCP ACK
    C->>S: Login Request Packet ('L')
    Note over S: Validate Username & Password
    S->>C: Login Accepted Packet ('A')
    
    loop Trading Phase
        C->>S: Unsequenced Data Packet ('U') containing OUCH
        Note over S: Process Trade
    end
    
    loop Idle Phase
        C->>S: Client Heartbeat Packet ('R')
        S->>C: Server Heartbeat Packet ('H')
    end
    
    C->>S: Logout Request Packet ('O')
    S->>C: TCP FIN
```

### Session State Machine
```mermaid
flowchart TD
    Disconnected((Disconnected)) -->|"TCP Accepted"| Connected["TCP Connected (Wait for Login)"]
    Connected -->|"Login Request (Valid)"| LoggedIn["Logged In (Active)"]
    Connected -->|"Login Request (Invalid)"| Disconnected
    LoggedIn -->|"Receive Client Heartbeat"| LoggedIn
    LoggedIn -->|"Heartbeat Timeout (> 1s)"| Disconnected
    LoggedIn -->|"Logout Request"| Disconnected
```

---

## 3. Ingress Trading Protocol (OUCH 4.2)

Once SoupBinTCP has validated the session and extracted the payload, the payload bytes are instantly cast into an **OUCH 4.2** C++ `struct`. OUCH is the ultra-low latency, native binary protocol for order entry.

### OUCH Responsibilities
- Map byte sequences to C++ native types (e.g., `uint64_t` Order Token, `uint32_t` Shares).
- Perform endianness swaps (`ntohs`, `ntohl`) because the wire format is strictly Big-Endian.

### OUCH Packet Flow
```mermaid
flowchart LR
    Bytes["Raw Byte Stream (TCP Rx)"] -->|"TcpFramer slices length"| Soup["SoupBinTCP Payload"]
    Soup -->|"reinterpret_cast"| Struct["struct OuchEnterOrder"]
    Struct -->|"ntohs() / ntohl()"| Native["Native Host Endianness"]
    Native --> Risk["RiskGateway Validator"]
```

### Protocol Byte Layout
```mermaid
block-beta
    columns 1
    Title["OUCH 4.2 Enter Order Message (alignas 1)"]
    block:Header
        columns 4
        T["Type: 'O' (1 byte)"] Token["Order Token (14 bytes)"] B["Buy/Sell (1 byte)"] Shares["Shares (4 bytes)"]
    end
    block:Body
        columns 3
        Stock["Stock Symbol (8 bytes)"] Price["Price (4 bytes)"] TIF["Time In Force (4 bytes)"]
    end
```

---

## 4. Market Data Egress (ITCH 5.0)

Executions and order book updates are published to the public via **ITCH 5.0**. Unlike OUCH (which is private TCP), ITCH operates over UDP Multicast, guaranteeing that all market participants receive pricing updates at the exact same nanosecond.

### ITCH Responsibilities
- Convert internal `ExecutionReport` structs into public ITCH `OrderExecuted` or `AddOrder` messages.
- Convert host-endian integers back to network-endian (Big-Endian).
- Blast UDP datagrams out to the Multicast IP group.

### Multicast Flow Diagram
```mermaid
flowchart TD
    Matcher["Matching Core"] -->|"SpscQueue (Egress)"| Pub["Publisher Thread"]
    Pub -->|"Serialize to ITCH 5.0"| UDP["UDP Socket (sendto)"]
    
    UDP -->|"Multicast Switch"| Switch["Network Hardware"]
    
    Switch --> ClientA["Client A (UDP Rx)"]
    Switch --> ClientB["Client B (UDP Rx)"]
    Switch --> ClientC["Client C (UDP Rx)"]
```

---

## 5. Recovery & Sequence Management

UDP Multicast is inherently lossy. TCP sessions can drop during volatile market spikes. The networking layer provides robust sequence management to guarantee lossless data reconstruction for clients.

### The Problem
If a client reconnects after a dropped TCP session, they may have missed executing orders. If a UDP switch drops a packet, a client's local shadow order book will become corrupted.

### The Solution: Sequence Recovery
Every message emitted by the engine carries a monotonically increasing Sequence Number. 

1. **Gap Detection:** The client observes ITCH Sequence 100, then Sequence 102. The client realizes Sequence 101 was dropped.
2. **Out-of-Band TCP Request:** The client connects to the **Recovery Server** via a dedicated TCP socket.
3. **Re-transmission:** The client requests "Send me messages from Sequence 100 to 105".
4. **Historical Read:** The Recovery Server reads from the memory-mapped WAL on disk and streams the requested messages over the TCP socket.

### Sequence Recovery Flow (Sequence Diagram)
```mermaid
sequenceDiagram
    participant C as "Client (Market Data)"
    participant E as "Engine (UDP ITCH)"
    participant R as "Recovery Server (TCP)"
    participant W as "WAL (NVMe Disk)"

    E-->>C: ITCH Message [Seq 100]
    Note over E,C: Hardware drops ITCH Message [Seq 101]
    E-->>C: ITCH Message [Seq 102]
    
    Note over C: Sequence Gap Detected! (102 != 100 + 1)
    
    C->>R: TCP Connect (SoupBinTCP Login)
    R->>C: Login Accepted
    C->>R: Sequenced Data Request (Start: 101, Count: 1)
    
    R->>W: Seek to Sequence 101 in WAL
    W-->>R: Binary Execution Payload
    
    R->>C: TCP SoupBinTCP Payload [Seq 101]
    Note over C: Client heals local Order Book
```
