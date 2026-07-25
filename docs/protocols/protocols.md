# Network Protocol Specifications

The Aquila Exchange Engine enforces **strict, zero-copy wire protocol compliance** with industry standards. We do not use "inspired" or "similar" formats; the byte-layouts here perfectly map to the NASDAQ specifications. This allows standard HFT firm clients and hardware FPGA parsers to interface with the engine natively without any bridging proxies.

---

## 1. OUCH 4.2 (Order Entry)

OUCH is our primary order entry protocol. It is an inbound-only TCP protocol designed exclusively for speed.

### `EnterOrder` Message (Type 'O')
**Payload Length:** 49 bytes (Fixed)

| Field Name | Offset | Length (Bytes) | Type | Description |
|---|---|---|---|---|
| `type` | 0 | 1 | `char` | Always `'O'` |
| `order_token` | 1 | 14 | `char[14]` | Client-provided unique alphanumeric identifier |
| `side` | 15 | 1 | `char` | `'B'` (Buy) or `'S'` (Sell) |
| `shares` | 16 | 4 | `uint32_t` | Executable quantity (Big-Endian) |
| `stock` | 20 | 8 | `char[8]` | ASCII symbol (e.g. `AAPL    `) |
| `price` | 28 | 4 | `uint32_t` | Limit price in cents (Big-Endian) |
| `time_in_force` | 32 | 4 | `uint32_t` | TIF in seconds (99999 for GTC) |
| `firm` | 36 | 4 | `char[4]` | MPID of entering firm |
| `display` | 40 | 1 | `char` | `'Y'` (Visible) or `'N'` (Hidden) |
| `capacity` | 41 | 1 | `char` | `'O'` (Principal) or `'A'` (Agency) |
| `intermarket_sweep`| 42 | 1 | `char` | `'Y'` or `'N'` |
| `min_quantity` | 43 | 4 | `uint32_t` | Minimum execution quantity |
| `cross_type` | 47 | 1 | `char` | Cross identifier |
| `customer_type` | 48 | 1 | `char` | Retail vs Institutional |

*(Note: Legacy implementations embedded a 4-byte CRC32 `checksum` in this payload. This was removed in Phase 7 to achieve strict 49-byte adherence).*

### `CancelOrder` Message (Type 'X')
**Payload Length:** 19 bytes (Fixed)

| Field Name | Offset | Length (Bytes) | Type | Description |
|---|---|---|---|---|
| `type` | 0 | 1 | `char` | Always `'X'` |
| `order_token` | 1 | 14 | `char[14]` | The token from the original `EnterOrder` |
| `shares` | 15 | 4 | `uint32_t` | Amount to reduce (0 = full cancel) |

---

## 2. ITCH 5.0 (Market Data)

ITCH is our outbound, multicast UDP market data feed. It is highly optimized for mass dissemination. 

### `AddOrder` Message (Type 'A')
**Payload Length:** 36 bytes (Fixed)

| Field Name | Offset | Length (Bytes) | Type | Description |
|---|---|---|---|---|
| `type` | 0 | 1 | `char` | Always `'A'` |
| `stock_locate` | 1 | 2 | `uint16_t` | Instrument integer mapping |
| `tracking_number`| 3 | 2 | `uint16_t` | Internal tracking sequence |
| `timestamp` | 5 | 6 | `uint8_t[6]` | Nanoseconds since midnight (48-bit Big-Endian) |
| `order_ref_num` | 11 | 8 | `uint64_t` | Engine-generated unique integer ID |
| `side` | 19 | 1 | `char` | `'B'` or `'S'` |
| `shares` | 20 | 4 | `uint32_t` | Displayed volume |
| `stock` | 24 | 8 | `char[8]` | Alphanumeric ticker (e.g. `TSLA    `) |
| `price` | 32 | 4 | `uint32_t` | Order limit price |

*(Note: Wrapped inside the 2-byte SoupBin UDP logical `MessageHeader` containing the length field).*

### `ExecuteOrder` Message (Type 'E')
**Payload Length:** 31 bytes (Fixed)

| Field Name | Offset | Length (Bytes) | Type | Description |
|---|---|---|---|---|
| `type` | 0 | 1 | `char` | Always `'E'` |
| `stock_locate` | 1 | 2 | `uint16_t` | Instrument integer mapping |
| `tracking_number`| 3 | 2 | `uint16_t` | Internal tracking sequence |
| `timestamp` | 5 | 6 | `uint8_t[6]` | Nanoseconds since midnight |
| `order_ref_num` | 11 | 8 | `uint64_t` | Matches the `AddOrder` ref |
| `executed_shares`| 19 | 4 | `uint32_t` | Volume matched |
| `match_number` | 23 | 8 | `uint64_t` | Unique trade identifier |

---

## 3. SoupBinTCP (Session Management)

TCP requires framing and session authentication. We implement the SoupBinTCP standard to handle partial socket reads, fragmentation, and stateful reconnections.

### `LoginRequestPacket` (Type 'L')

| Field Name | Offset | Length (Bytes) | Type | Description |
|---|---|---|---|---|
| `length` | 0 | 2 | `uint16_t` | Packet length (46) |
| `type` | 2 | 1 | `char` | Always `'L'` |
| `username` | 3 | 6 | `char[6]` | Alphanumeric auth |
| `password` | 9 | 10 | `char[10]` | Alphanumeric auth |
| `requested_session` | 19 | 10 | `char[10]` | Desired logical session string |
| `requested_sequence`| 29 | 20 | `char[20]` | **Space-padded ASCII integer** (e.g. `                 123`) |

**Reconnect Logic:** 
The exchange engine natively parses the 20-byte `requested_sequence`. If a client disconnects and reconnects asserting sequence `10500`, the engine will flush out buffered packets from sequence `10500` before resuming live trading, maintaining strict deterministic state across network failures.
